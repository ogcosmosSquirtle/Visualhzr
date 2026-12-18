#include "WindowGroup.h"
#include <optional>

namespace visualhzr
{

//==============================================================================
std::vector<WindowGlider::Glide>& WindowGlider::glides()
{
    static std::vector<Glide> g;
    return g;
}

void WindowGlider::glide (juce::Component* c, juce::Rectangle<int> target, double ms)
{
    if (c == nullptr) return;
    auto& g = glides();
    g.erase (std::remove_if (g.begin(), g.end(), [c] (const Glide& x) { return x.c == c || x.c == nullptr; }), g.end());
    if (c->getBounds() == target) return;
    g.push_back ({ c, c->getBounds(), target, juce::Time::getMillisecondCounterHiRes(), juce::jmax (1.0, ms) });
}

void WindowGlider::cancel (juce::Component* c, bool jumpToEnd)
{
    auto& g = glides();
    for (auto& x : g)
        if (x.c == c && jumpToEnd && x.c != nullptr) x.c->setBounds (x.to);
    g.erase (std::remove_if (g.begin(), g.end(), [c] (const Glide& x) { return x.c == c || x.c == nullptr; }), g.end());
}

bool WindowGlider::isGliding (const juce::Component* c)
{
    for (auto& x : glides()) if (x.c == c) return true;
    return false;
}

bool WindowGlider::any()   { return ! glides().empty(); }

void WindowGlider::step()
{
    static double lastStep = 0.0;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastStep < 2.0) return;          // every window calls this on its frame: once is enough
    lastStep = now;
    auto& g = glides();
    for (auto& x : g)
    {
        if (x.c == nullptr) continue;
        const double t = juce::jlimit (0.0, 1.0, (now - x.t0) / x.ms);
        const double e = 1.0 - std::pow (1.0 - t, 3.0);                 // ease out (cubic): it settles gently
        auto lerp = [e] (int a, int b) { return juce::roundToInt ((double) a + ((double) b - (double) a) * e); };
        const juce::Rectangle<int> b (lerp (x.from.getX(), x.to.getX()), lerp (x.from.getY(), x.to.getY()),
                                      lerp (x.from.getWidth(), x.to.getWidth()), lerp (x.from.getHeight(), x.to.getHeight()));
        if (b != x.c->getBounds()) x.c->setBounds (b);
        if (t >= 1.0) x.ms = -1.0;
    }
    g.erase (std::remove_if (g.begin(), g.end(), [] (const Glide& x) { return x.c == nullptr || x.ms < 0.0; }), g.end());
}


static int marginOf (const juce::Component& c)   { return (int) c.getProperties().getWithDefault ("vhzLiquidMargin", 0); }

juce::Rectangle<int> WindowGroupDrag::bodyOf (const juce::Component& c)
{
    return c.getScreenBounds().reduced (marginOf (c));
}

static juce::Rectangle<int> screenAreaFor (juce::Rectangle<int> r)
{
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (r))
        return d->userBounds.toNearestInt();
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        return d->userBounds.toNearestInt();
    return {};
}

/** Offset that brings `body` inside `area` (zero if it already is). */
static juce::Point<int> insideOffset (juce::Rectangle<int> body, juce::Rectangle<int> area)
{
    if (area.isEmpty()) return {};
    juce::Point<int> d;
    if (body.getRight() > area.getRight())   d.x = area.getRight() - body.getRight();
    if (body.getX() + d.x < area.getX())     d.x = area.getX() - body.getX();
    if (body.getBottom() > area.getBottom()) d.y = area.getBottom() - body.getBottom();
    if (body.getY() + d.y < area.getY())     d.y = area.getY() - body.getY();
    return d;
}

juce::Rectangle<int> WindowGroupDrag::keepOnScreen (juce::Rectangle<int> windowBounds, int margin)
{
    const auto body = windowBounds.reduced (margin);
    return windowBounds + insideOffset (body, screenAreaFor (body));
}

juce::Rectangle<int> WindowGroupDrag::screenArea (juce::Rectangle<int> r)   { return screenAreaFor (r); }

void WindowGroupDrag::keepGroupsOnScreen (const std::vector<juce::Component*>& all)
{
    std::vector<juce::Component*> done;
    for (auto* w : all)
    {
        if (w == nullptr || std::find (done.begin(), done.end(), w) != done.end()) continue;
        const auto group = groupOf (*w, all);
        done.insert (done.end(), group.begin(), group.end());

        juce::Rectangle<int> u;
        for (auto* c : group) u = u.isEmpty() ? bodyOf (*c) : u.getUnion (bodyOf (*c));
        if (u.isEmpty()) continue;
        // the screen under the group's centre (or the nearest one)
        auto& displays = juce::Desktop::getInstance().getDisplays();
        const auto* d = displays.getDisplayForPoint (u.getCentre().toFloat());
        if (d == nullptr) d = displays.getDisplayForRect (u);
        if (d == nullptr) d = displays.getPrimaryDisplay();
        if (d == nullptr) continue;
        const auto area = d->userBounds.toNearestInt();
        if (area.contains (u)) continue;

        if (u.getWidth() > area.getWidth() || u.getHeight() > area.getHeight())
        {
            // bigger than the screen: shrink the whole arrangement around its top-left corner
            const double k = juce::jmin ((double) area.getWidth() / u.getWidth(), (double) area.getHeight() / u.getHeight());
            for (auto* c : group)
            {
                const auto b = bodyOf (*c);
                const bool fixed = (bool) c->getProperties().getWithDefault ("vhzFixedSize", false);
                const int x = u.getX() + juce::roundToInt ((b.getX() - u.getX()) * k);
                const int y = u.getY() + juce::roundToInt ((b.getY() - u.getY()) * k);
                const int wdt = fixed ? b.getWidth()  : juce::jmax (60, juce::roundToInt (b.getWidth() * k));
                const int hgt = fixed ? b.getHeight() : juce::jmax (40, juce::roundToInt (b.getHeight() * k));
                c->setBounds (juce::Rectangle<int> (x, y, wdt, hgt).expanded (marginOf (*c)));
            }
            u = {};
            for (auto* c : group) u = u.isEmpty() ? bodyOf (*c) : u.getUnion (bodyOf (*c));
        }
        const auto off = insideOffset (u, area);
        if (! off.isOrigin())
            for (auto* c : group)
                c->setBounds (c->getBounds() + off);
    }
}

static bool touching (juce::Rectangle<int> a, juce::Rectangle<int> b)
{
    const int tol = 2;
    const bool vOverlap = a.getY() < b.getBottom() - 4 && b.getY() < a.getBottom() - 4;
    const bool hOverlap = a.getX() < b.getRight() - 4 && b.getX() < a.getRight() - 4;
    const bool sideBySide = vOverlap && (std::abs (a.getRight() - b.getX()) <= tol || std::abs (b.getRight() - a.getX()) <= tol);
    const bool stacked    = hOverlap && (std::abs (a.getBottom() - b.getY()) <= tol || std::abs (b.getBottom() - a.getY()) <= tol);
    return sideBySide || stacked;
}

std::vector<juce::Component*> WindowGroupDrag::groupOf (juce::Component& w, const std::vector<juce::Component*>& all)
{
    std::vector<juce::Component*> group { &w }, queue { &w };
    while (! queue.empty())
    {
        auto* c = queue.back();
        queue.pop_back();
        for (auto* o : all)
        {
            if (o == nullptr || std::find (group.begin(), group.end(), o) != group.end()) continue;
            if (touching (bodyOf (*c), bodyOf (*o)))
            {
                group.push_back (o);
                queue.push_back (o);
            }
        }
    }
    return group;
}

void WindowGroupDrag::begin (juce::Component& dragged, const std::vector<juce::Component*>& all, juce::Point<int> mouse, bool solo, bool noSnap)
{
    primary = &dragged;
    startMouse = mouse;
    snapping = ! noSnap;
    members.clear();
    targets.clear();

    const auto group = solo ? std::vector<juce::Component*> { &dragged } : groupOf (dragged, all);
    for (auto* c : group)
        members.push_back ({ c, c->getScreenBounds() });
    others.clear();
    shifted.clear();
    inserting = false;
    for (auto* c : all)
        if (c != nullptr && std::find (group.begin(), group.end(), c) == group.end())
        {
            targets.push_back (bodyOf (*c));
            others.push_back ({ c, c->getScreenBounds() });
        }
}

void WindowGroupDrag::undoInsert (bool animated)
{
    for (auto* c : shifted)
        for (auto& [o, start] : others)
            if (o == c)
            {
                if (animated) WindowGlider::glide (c, start, 220.0);
                else          WindowGlider::cancel (c);
            }
    if (! members.empty()) WindowGlider::cancel (members.front().first);
    shifted.clear();
    inserting = false;
    insertPlan = {};
}

bool WindowGroupDrag::tryInsert (juce::Rectangle<int> D)
{
    // the bodies as they were when the drag started (previews move them)
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> bodies;
    for (auto& [c, start] : others)
        bodies.push_back ({ c, start.reduced (marginOf (*c)) });

    struct Seam { bool vertical; int pos; juce::Rectangle<int> a; int dist; };
    std::optional<Seam> best;
    const auto dc = D.getCentre();
    for (auto& [ca, a] : bodies)
        for (auto& [cb, b] : bodies)
        {
            if (ca == cb) continue;
            // side by side: a | b, sharing a good part of their height, D's centre on the seam
            if (std::abs (a.getRight() - b.getX()) <= 2)
            {
                const int top = juce::jmax (a.getY(), b.getY()), bot = juce::jmin (a.getBottom(), b.getBottom());
                if (bot - top > 30 && dc.y > top && dc.y < bot && std::abs (dc.x - b.getX()) < D.getWidth() * 2 / 5)
                {
                    const int dist = std::abs (dc.x - b.getX());
                    if (! best || dist < best->dist) best = Seam { true, b.getX(), a, dist };
                }
            }
            // stacked: a above b
            if (std::abs (a.getBottom() - b.getY()) <= 2)
            {
                const int l = juce::jmax (a.getX(), b.getX()), r = juce::jmin (a.getRight(), b.getRight());
                if (r - l > 30 && dc.x > l && dc.x < r && std::abs (dc.y - b.getY()) < D.getHeight() * 2 / 5)
                {
                    const int dist = std::abs (dc.y - b.getY());
                    if (! best || dist < best->dist) best = Seam { false, b.getY(), a, dist };
                }
            }
        }
    if (! best) return false;

    // the group the seam belongs to (by the start positions)
    std::vector<size_t> grp;
    {
        std::vector<size_t> queue;
        for (size_t i = 0; i < bodies.size(); ++i)
            if (bodies[i].second == best->a) { grp.push_back (i); queue.push_back (i); }
        while (! queue.empty())
        {
            const auto i = queue.back(); queue.pop_back();
            for (size_t j = 0; j < bodies.size(); ++j)
                if (std::find (grp.begin(), grp.end(), j) == grp.end() && touching (bodies[i].second, bodies[j].second))
                { grp.push_back (j); queue.push_back (j); }
        }
    }
    // split the group at the seam; a window straddling the seam means there is no clean slot
    std::vector<size_t> after, before;
    for (auto i : grp)
    {
        const auto& b = bodies[i].second;
        const int lo = best->vertical ? b.getX() : b.getY(), hi = best->vertical ? b.getRight() : b.getBottom();
        if (lo >= best->pos - 2) after.push_back (i);
        else if (hi <= best->pos + 2) before.push_back (i);
        else return false;
    }
    const int gap = best->vertical ? D.getWidth() : D.getHeight();
    const auto area = screenAreaFor (best->a);
    auto unionOf = [&] (const std::vector<size_t>& v)
    {
        juce::Rectangle<int> u;
        for (auto i : v) { const auto& b = bodies[i].second; u = u.isEmpty() ? b : u.getUnion (b); }
        return u;
    };
    // both sides move apart by half the gap each; a side that meets the screen edge moves less
    // and the other side makes up the rest
    const auto ua = unionOf (after), ub = unionOf (before);
    const int roomAfter  = area.isEmpty() ? gap : (best->vertical ? area.getRight() - ua.getRight()  : area.getBottom() - ua.getBottom());
    const int roomBefore = area.isEmpty() ? gap : (best->vertical ? ub.getX() - area.getX()          : ub.getY() - area.getY());
    if (roomAfter + roomBefore < gap) return false;
    const int moveAfter  = juce::jlimit (gap - roomBefore, roomAfter, gap / 2);
    const int moveBefore = gap - moveAfter;
    const auto dir = best->vertical ? juce::Point<int> (1, 0) : juce::Point<int> (0, 1);
    const auto slot = best->vertical ? juce::Rectangle<int> (best->pos - moveBefore, best->a.getY(), D.getWidth(), D.getHeight())
                                     : juce::Rectangle<int> (best->a.getX(), best->pos - moveBefore, D.getWidth(), D.getHeight());
    if (! area.isEmpty() && ! area.contains (slot)) return false;

    // the same plan as before: let the running animations finish
    const auto plan = juce::String (best->vertical ? "v" : "h") + juce::String (best->pos) + ":" + juce::String (best->a.getY()) + ":" + juce::String (best->a.getX());
    if (inserting && plan == insertPlan) return true;

    undoInsert (false);
    auto glide = [&] (juce::Component* c, juce::Rectangle<int> target)
    {
        WindowGlider::glide (c, target, 240.0);                                     // a short slide, easing into place
    };
    for (auto i : after)
        for (auto& [o, start] : others)
            if (o == bodies[i].first) { glide (o, start + dir * moveAfter); shifted.push_back (o); }
    for (auto i : before)
        for (auto& [o, start] : others)
            if (o == bodies[i].first) { glide (o, start - dir * moveBefore); shifted.push_back (o); }
    auto* pc = members.front().first;
    glide (pc, slot.expanded (marginOf (*pc)));
    insertPlan = plan;
    inserting = true;
    return true;
}

juce::Point<int> WindowGroupDrag::snapOffset (juce::Rectangle<int> r, const std::vector<juce::Rectangle<int>>& others)
{
    // Joining is decided by the TOP of the window:
    //  - side by side: my left/right edge meets theirs, and my top aligns with their top
    //  - stacked:      my top meets their bottom (or my bottom their top), left edges align
    // Only windows that are actually next to me attract (no far-away alignments).
    int bestX = snapDistance + 1, bestY = snapDistance + 1;
    auto consider = [] (int& best, int d) { if (std::abs (d) < std::abs (best)) best = d; };

    for (auto& o : others)
    {
        const bool nearVert  = r.getY() < o.getBottom() + snapDistance && o.getY() < r.getBottom() + snapDistance;
        const bool nearHoriz = r.getX() < o.getRight() + snapDistance && o.getX() < r.getRight() + snapDistance;

        if (nearVert)
        {
            consider (bestX, o.getRight() - r.getX());              // join on my left
            consider (bestX, o.getX() - r.getRight());              // join on my right
        }
        if (nearHoriz)
        {
            consider (bestY, o.getBottom() - r.getY());             // sit below it
            consider (bestY, o.getY() - r.getBottom());             // sit above it
        }
        const bool sideBySide = nearVert && (std::abs (o.getRight() - r.getX()) <= snapDistance || std::abs (o.getX() - r.getRight()) <= snapDistance);
        const bool stacked    = nearHoriz && (std::abs (o.getBottom() - r.getY()) <= snapDistance || std::abs (o.getY() - r.getBottom()) <= snapDistance);
        if (sideBySide) consider (bestY, o.getY() - r.getY());       // align tops
        if (stacked)    consider (bestX, o.getX() - r.getX());       // align left edges
    }

    return { std::abs (bestX) <= snapDistance ? bestX : 0, std::abs (bestY) <= snapDistance ? bestY : 0 };
}

void WindowGroupDrag::drag (juce::Point<int> mouse)
{
    if (primary == nullptr || members.empty()) return;
    const auto delta = mouse - startMouse;
    const auto primaryBody = members.front().second.reduced (marginOf (*members.front().first)) + delta;

    // a single window over the seam of two glued ones: make room and slot it in
    if (snapping && members.size() == 1)
    {
        if (tryInsert (primaryBody)) return;
        if (inserting) undoInsert (true);       // the others glide back
    }
    // the magnet pulls gradually: nothing at the edge of its reach, the whole way when close - the window
    // glides onto its neighbour instead of jumping (what is left is finished with a glide on release)
    juce::Point<int> pull;
    pendingSnap = {};
    if (snapping)
    {
        const auto full = snapOffset (primaryBody, targets);
        auto part = [] (int d)
        {
            const float a = (float) std::abs (d) / (float) snapDistance;          // 0 = there .. 1 = edge of the reach
            const float k = juce::jlimit (0.0f, 1.0f, (1.0f - a) / 0.6f);         // full pull in the nearer 40 %
            return juce::roundToInt ((float) d * k * k * (3.0f - 2.0f * k));
        };
        pull = { part (full.x), part (full.y) };
        pendingSnap = full - pull;
    }
    auto move = delta + pull;

    // the whole group stays on the screen the dragged window is on
    juce::Rectangle<int> groupBody;
    for (auto& [c, start] : members)
    {
        const auto b = start.reduced (marginOf (*c)) + move;
        groupBody = groupBody.isEmpty() ? b : groupBody.getUnion (b);
    }
    const auto area = screenAreaFor (primaryBody + (move - delta));
    if (! area.isEmpty() && groupBody.getWidth() <= area.getWidth() && groupBody.getHeight() <= area.getHeight())
        move += insideOffset (groupBody, area);

    for (auto& [c, start] : members)
        c->setBounds (start + move);
}

void WindowGroupDrag::end()
{
    // released inside the magnet's reach: the rest of the way, as a glide
    if (pendingSnap != juce::Point<int>() && ! inserting)
        for (auto& [c, start] : members)
            WindowGlider::glide (c, c->getBounds() + pendingSnap, 160.0);
    pendingSnap = {};
    primary = nullptr;
    members.clear();
    targets.clear();
    others.clear();
    shifted.clear();
    inserting = false;
    insertPlan = {};
}

juce::Rectangle<int> WindowGroupDrag::snapResize (juce::Rectangle<int> r, int edges, juce::Component& self,
                                                  const std::vector<juce::Component*>& all)
{
    // r is the window being resized; edges snap body to body, and the body stays on screen
    const int m = marginOf (self);
    auto body = r.reduced (m);
    std::vector<int> xs, ys;
    for (auto* c : all)
    {
        if (c == nullptr || c == &self) continue;
        const auto b = bodyOf (*c);
        xs.insert (xs.end(), { b.getX(), b.getRight() });
        ys.insert (ys.end(), { b.getY(), b.getBottom() });
    }
    auto snap = [] (int v, const std::vector<int>& cands)
    {
        for (auto c : cands) if (std::abs (c - v) <= snapDistance) return c;
        return v;
    };
    if (edges & 1) body.setLeft (snap (body.getX(), xs));
    if (edges & 2) body.setRight (snap (body.getRight(), xs));
    if (edges & 4) body.setTop (snap (body.getY(), ys));
    if (edges & 8) body.setBottom (snap (body.getBottom(), ys));

    const auto area = screenAreaFor (body);
    if (! area.isEmpty())
    {
        if (edges & 1) body.setLeft (juce::jmax (body.getX(), area.getX()));
        if (edges & 2) body.setRight (juce::jmin (body.getRight(), area.getRight()));
        if (edges & 4) body.setTop (juce::jmax (body.getY(), area.getY()));
        if (edges & 8) body.setBottom (juce::jmin (body.getBottom(), area.getBottom()));
    }
    return body.expanded (m);
}

juce::Rectangle<int> WindowGroupDrag::unstuckBounds (juce::Component& w, const std::vector<juce::Component*>& all)
{
    // the smallest hop that leaves the window clear of the windows it was glued to
    const int m = marginOf (w);
    const auto r = bodyOf (w);
    const auto group = groupOf (w, all);
    if (group.size() < 2) return w.getScreenBounds();

    juce::Point<int> pref;
    for (auto* o : group)
    {
        if (o == &w) continue;
        const auto b = bodyOf (*o);
        if (std::abs (b.getRight() - r.getX()) <= 2)  pref.x += 1;
        if (std::abs (r.getRight() - b.getX()) <= 2)  pref.x -= 1;
        if (std::abs (b.getBottom() - r.getY()) <= 2) pref.y += 1;
        if (std::abs (r.getBottom() - b.getY()) <= 2) pref.y -= 1;
    }
    pref = { juce::jlimit (-1, 1, pref.x), juce::jlimit (-1, 1, pref.y) };

    std::vector<juce::Point<int>> dirs;
    if (! pref.isOrigin()) dirs.push_back (pref);
    for (auto d : { juce::Point<int> (0, 1), { 1, 0 }, { -1, 0 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } })
        if (d != pref) dirs.push_back (d);

    const auto area = screenAreaFor (r);
    auto clear = [&] (juce::Rectangle<int> mb)
    {
        for (auto* o : all)
        {
            if (o == nullptr || o == &w) continue;
            const auto b = bodyOf (*o);
            if (touching (mb, b)) return false;
            const bool wasGlued = std::find (group.begin(), group.end(), o) != group.end();
            if (wasGlued && b.expanded (snapDistance + 4).intersects (mb)) return false;
        }
        return true;
    };

    for (int dist = snapDistance + 26; dist < 2400; dist += 12)
        for (auto d : dirs)
        {
            auto mb = r.translated (d.x * dist, d.y * dist);
            if (! area.isEmpty()) mb = mb.constrainedWithin (area);
            if (clear (mb)) return mb.expanded (m);
        }
    return r.translated (snapDistance + 26, snapDistance + 26).expanded (m);
}

//==============================================================================
void GroupResize::begin (juce::Component& w, const std::vector<juce::Component*>& all)
{
    primary = &w;
    startBody = WindowGroupDrag::bodyOf (w);
    members.clear();
    for (auto* c : WindowGroupDrag::groupOf (w, all))
        if (c != &w)
            members.push_back ({ c, WindowGroupDrag::bodyOf (*c), marginOf (*c), (bool) c->getProperties().getWithDefault ("vhzFixedSize", false) });
}

std::vector<juce::Component*> GroupResize::outsiders (const std::vector<juce::Component*>& all) const
{
    std::vector<juce::Component*> v;
    for (auto* c : all)
        if (c != primary && std::none_of (members.begin(), members.end(), [c] (const Member& m) { return m.c == c; }))
            v.push_back (c);
    return v;
}

bool GroupResize::apply (juce::Rectangle<int> newBounds)
{
    if (primary == nullptr) return true;
    const auto nb = newBounds.reduced (marginOf (*primary));
    const int dl = nb.getX() - startBody.getX(), dr = nb.getRight() - startBody.getRight();
    const int dt = nb.getY() - startBody.getY(), db = nb.getBottom() - startBody.getBottom();
    const auto& S = startBody;

    const auto area = screenAreaFor (startBody);
    std::vector<std::pair<Member*, juce::Rectangle<int>>> plan;
    for (auto& m : members)
    {
        const auto b = m.body;
        int l = b.getX(), r = b.getRight(), t = b.getY(), bot = b.getBottom();

        if (! m.fixed)
        {
            // edges lined up with mine follow mine: a row keeps one height, a column one width
            if (std::abs (b.getY() - S.getY()) <= 2)           t += dt;
            if (std::abs (b.getBottom() - S.getBottom()) <= 2) bot += db;
            if (std::abs (b.getX() - S.getX()) <= 2)           l += dl;
            if (std::abs (b.getRight() - S.getRight()) <= 2)   r += dr;
        }
        // windows beyond the edge I moved slide with it, so nothing comes unstuck
        if (b.getX() >= S.getRight() - 2)        { l += dr; r += dr; }
        else if (b.getRight() <= S.getX() + 2)   { l += dl; r += dl; }
        if (b.getY() >= S.getBottom() - 2)       { t += db; bot += db; }
        else if (b.getBottom() <= S.getY() + 2)  { t += dt; bot += dt; }

        if (r - l < 60 || bot - t < 40) continue;          // never squash a neighbour to nothing
        const auto nb2 = juce::Rectangle<int>::leftTopRightBottom (l, t, r, bot);
        if (! area.isEmpty() && ! area.contains (nb2)) return false;     // would leave the screen: refuse
        plan.push_back ({ &m, nb2 });
    }
    if (! area.isEmpty() && ! area.contains (nb)) return false;
    for (auto& [m, b] : plan)
        m->c->setBounds (b.expanded (m->margin));
    return true;
}

} // namespace visualhzr
