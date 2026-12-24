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
static juce::Point<int> minBodyOf (const juce::Component& c)
{
    return { (int) c.getProperties().getWithDefault ("vhzMinBodyW", 60), (int) c.getProperties().getWithDefault ("vhzMinBodyH", 40) };
}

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
    startMouse = pointer = mouse;
    snapping = ! noSnap;
    members.clear();
    targets.clear();

    const auto group = solo ? std::vector<juce::Component*> { &dragged } : groupOf (dragged, all);
    for (auto* c : group)
    {
        WindowGlider::cancel (c);              // picked up while still settling: it stops where it is
        members.push_back ({ c, c->getScreenBounds() });
    }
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
        if (c != nullptr) bodies.push_back ({ c, start.reduced (marginOf (*c)) });

    // everything below is worked out along one axis: x for a row of windows, y for a column
    struct Span { int lo, hi; int size() const { return hi - lo; } int mid() const { return (lo + hi) / 2; } };
    auto along  = [] (juce::Rectangle<int> r, bool row) { return row ? Span { r.getX(), r.getRight() } : Span { r.getY(), r.getBottom() }; };
    auto across = [&] (juce::Rectangle<int> r, bool row) { return along (r, ! row); };
    // beside each other, rather than above or below: the middle of one within the other, or the tops (left edges) near
    auto level = [&] (juce::Rectangle<int> a, bool row)
    {
        const auto d = across (D, row), s = across (a, row);
        return (d.mid() > s.lo && d.mid() < s.hi) || std::abs (d.lo - s.lo) < s.size() / 2;
    };

    // where it could go: before / after which window, at which position
    enum Side { between, atEnd, atStart };
    struct Seam { bool row; int pos; juce::Rectangle<int> a; Side side; int dist; };
    std::optional<Seam> seams[2], ends[2];                                      // the nearest of each, [row]
    auto offer = [&] (const Seam& s)
    {
        auto& nearest = (s.side == between ? seams : ends)[s.row ? 1 : 0];
        if (! nearest || s.dist < nearest->dist) nearest = s;
    };

    for (auto& [ca, a] : bodies)
        for (const bool row : { true, false })
        {
            const auto sa = along (a, row), ca2 = across (a, row);
            for (auto& [cb, b] : bodies)
            {
                // a | b glued together, sharing a good part of their side, D's middle on the seam
                const auto sb = along (b, row), cb2 = across (b, row);
                if (ca == cb || std::abs (sa.hi - sb.lo) > 2) continue;
                if (juce::jmin (ca2.hi, cb2.hi) - juce::jmax (ca2.lo, cb2.lo) <= 30 || ! level (a, row)) continue;
                const int dist = std::abs (along (D, row).mid() - sb.lo);
                if (dist < along (D, row).size() * 2 / 5) offer ({ row, sb.lo, a, between, dist });
            }
        }

    for (auto& [ca, a] : bodies)
    {
        if ((bool) ca->getProperties().getWithDefault ("vhzFixedSize", false)) continue;
        const auto area = screenAreaFor (a);
        if (area.isEmpty()) continue;
        bool besideOne = false, stackedOne = false;
        for (auto& [cb, b] : bodies)
            if (cb != ca && touching (a, b))
            {
                const bool beside = std::abs (a.getRight() - b.getX()) <= 2 || std::abs (b.getRight() - a.getX()) <= 2;
                (beside ? besideOne : stackedOne) = true;
            }
        for (const bool row : { true, false })
        {
            // the end of a row takes windows beside it, the end of a column above or below it; a lone
            // window takes them beside it (they join by their tops)
            if (row ? (stackedOne && ! besideOne) : ! stackedOne) continue;
            if (! level (a, row)) continue;
            const auto sa = along (a, row), sd = along (D, row), sc = along (area, row);
            bool freeAfter = true, freeBefore = true;                    // nobody glued to that end
            for (auto& [cb, b] : bodies)
                if (cb != ca && touching (a, b))
                {
                    if (std::abs (along (b, row).lo - sa.hi) <= 2) freeAfter = false;
                    if (std::abs (along (b, row).hi - sa.lo) <= 2) freeBefore = false;
                }
            // pushed against the edge of the screen: it is meant for that end, and there is less room there
            // than it needs (one as long as the screen touches both edges: the mouse says which end)
            const bool atHi = sc.hi - sd.hi <= 3, atLo = sd.lo - sc.lo <= 3;
            const bool pastMiddle = (row ? pointer.x : pointer.y) >= sc.mid();
            if (freeAfter && atHi && (! atLo || pastMiddle) && sc.hi - sa.hi < sd.size())
                offer ({ row, sa.hi, a, atEnd, juce::jmax (0, sa.hi - sd.lo) });
            if (freeBefore && atLo && (! atHi || ! pastMiddle) && sa.lo - sc.lo < sd.size())
                offer ({ row, sa.lo, a, atStart, juce::jmax (0, sd.hi - sa.lo) });
        }
    }
    // pushed all the way to the end of a row, a wide window has its middle over the seam before the last one:
    // the end is what is meant (a little before the edge, it goes between those two)
    std::optional<Seam> best;
    auto take = [&best] (const std::optional<Seam>& s) { if (s && (! best || s->dist < best->dist)) best = s; };
    for (int i : { 0, 1 }) if (! ends[i]) take (seams[i]);
    if (! best) for (int i : { 0, 1 }) take (ends[i]);
    if (! best) return false;
    const bool row = best->row;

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
    juce::Rectangle<int> all;
    bool resizable = true;
    for (auto i : grp)
    {
        const auto& b = bodies[i].second;
        const auto s = along (b, row);
        if (s.lo >= best->pos - 2) after.push_back (i);
        else if (s.hi <= best->pos + 2) before.push_back (i);
        else return false;
        all = all.isEmpty() ? b : all.getUnion (b);
        resizable = resizable && ! (bool) bodies[i].first->getProperties().getWithDefault ("vhzFixedSize", false);
    }

    // it slots into the row with the row's height (into a column with the column's width)
    auto* pc = members.front().first;
    const auto minBody = minBodyOf (*pc);
    if (row) D.setHeight (juce::jmax (minBody.y, best->a.getHeight()));
    else     D.setWidth  (juce::jmax (minBody.x, best->a.getWidth()));
    const int gap = along (D, row).size();
    const auto area = screenAreaFor (best->a);
    if (! area.isEmpty() && ! area.expanded (2).contains (all)) return false;      // a group across two monitors stays as it is
    const auto screen = along (area, row), whole = along (all, row);
    const auto dir = row ? juce::Point<int> (1, 0) : juce::Point<int> (0, 1);
    auto place = [&] (juce::Rectangle<int> r, int lo, int hi)
    {
        return row ? juce::Rectangle<int>::leftTopRightBottom (lo, r.getY(), hi, r.getBottom())
                   : juce::Rectangle<int>::leftTopRightBottom (r.getX(), lo, r.getRight(), hi);
    };
    const auto level0 = row ? D.withY (best->a.getY()) : D.withX (best->a.getX());

    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> moved;         // the others' new bodies
    juce::Rectangle<int> slot;
    if (area.isEmpty() || whole.size() + gap <= screen.size())
    {
        // Both sides move apart by half the gap each; a side that meets the screen edge moves less and the other
        // side makes up the rest.  At an end there is only one side, and the room beyond it is used first.
        int moveAfter = 0, moveBefore = 0;
        if (best->side == atEnd)        moveBefore = juce::jmax (0, gap - (screen.hi - best->pos));
        else if (best->side == atStart) moveAfter  = juce::jmax (0, gap - (best->pos - screen.lo));
        else
        {
            const int roomAfter  = area.isEmpty() ? gap : screen.hi - whole.hi;
            const int roomBefore = area.isEmpty() ? gap : whole.lo - screen.lo;
            moveAfter  = juce::jlimit (gap - roomBefore, juce::jmax (gap - roomBefore, roomAfter), gap / 2);
            moveBefore = gap - moveAfter;
        }
        for (auto i : after)  moved.push_back ({ bodies[i].first, bodies[i].second + dir * moveAfter });
        for (auto i : before) moved.push_back ({ bodies[i].first, bodies[i].second - dir * moveBefore });
        const int lo = best->side == atStart ? best->pos + moveAfter - gap : best->pos - moveBefore;
        slot = place (level0, lo, lo + gap);
    }
    else
    {
        // more windows than the screen is wide: all of them a little smaller, side by side from edge to edge
        if (! resizable) return false;
        const double k = (double) screen.size() / (double) (whole.size() + gap);
        auto at = [&] (int distance) { return screen.lo + juce::roundToInt ((double) distance * k); };
        auto shrunk = [&] (juce::Component& c, juce::Rectangle<int> b, int lo, int hi)
        {
            const auto r = place (b, at (lo), at (hi));
            const auto least = minBodyOf (c);
            return (row ? r.getWidth() >= least.x : r.getHeight() >= least.y) ? r : juce::Rectangle<int>();
        };
        for (auto i : grp)
        {
            const auto s = along (bodies[i].second, row);
            const int shift = s.lo >= best->pos - 2 ? gap : 0;
            const auto r = shrunk (*bodies[i].first, bodies[i].second, s.lo - whole.lo + shift, s.hi - whole.lo + shift);
            if (r.isEmpty()) return false;                                        // too small to be useful
            moved.push_back ({ bodies[i].first, r });
        }
        slot = shrunk (*pc, level0, best->pos - whole.lo, best->pos - whole.lo + gap);
        if (slot.isEmpty()) return false;
    }
    if (! area.isEmpty() && ! area.contains (slot)) return false;

    // the same plan as before: let the running animations finish
    const auto plan = juce::String (row ? "r" : "c") + juce::String ((int) best->side) + ":" + slot.toString() + ":" + best->a.toString();
    if (inserting && plan == insertPlan) return true;

    undoInsert (false);
    for (auto& [c, body] : moved)
    {
        WindowGlider::glide (c, body.expanded (marginOf (*c)), 240.0);            // a short slide, easing into place
        shifted.push_back (c);
    }
    WindowGlider::glide (pc, slot.expanded (marginOf (*pc)), 240.0);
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

juce::Point<int> WindowGroupDrag::keepMoveOnScreen (juce::Point<int> move) const
{
    juce::Rectangle<int> groupBody;
    for (auto& [c, start] : members)
    {
        const auto b = start.reduced (marginOf (*c)) + move;
        groupBody = groupBody.isEmpty() ? b : groupBody.getUnion (b);
    }
    const auto primaryBody = members.front().second.reduced (marginOf (*members.front().first)) + move;
    const auto area = screenAreaFor (primaryBody);
    if (! area.isEmpty() && groupBody.getWidth() <= area.getWidth() && groupBody.getHeight() <= area.getHeight())
        move += insideOffset (groupBody, area);
    return move;
}

void WindowGroupDrag::drag (juce::Point<int> mouse)
{
    if (primary == nullptr || members.empty()) return;
    pointer = mouse;
    // the group is kept on the screen FIRST, and the magnet works from there: worked out from where the
    // mouse would have put it (above the top edge, say) the pull that was left for the release was added
    // after the clamp, and pushed a group that was against the top edge down
    const auto delta = keepMoveOnScreen (mouse - startMouse);
    const auto primaryBody = members.front().second.reduced (marginOf (*members.front().first)) + delta;

    // a single window over the seam of two glued ones: make room and slot it in
    if (snapping && members.size() == 1)
    {
        if (tryInsert (primaryBody)) return;
        if (inserting) undoInsert (true);       // the others glide back
    }
    // the magnet pulls gradually: nothing at the edge of its reach, the whole way when close - the window
    // glides onto its neighbour instead of jumping (what is left is finished with a glide on release)
    auto move = delta;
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
        move = keepMoveOnScreen (delta + juce::Point<int> (part (full.x), part (full.y)));
        // the rest of the way, also on the screen
        pendingSnap = keepMoveOnScreen (delta + full) - move;
    }

    for (auto& [c, start] : members)
        c->setBounds (start + move);
}

void WindowGroupDrag::settle (std::vector<juce::Rectangle<int>>& rest) const
{
    if (members.empty() || rest.size() != members.size()) return;

    // the neighbour the moved windows share the longest edge with
    struct Join { size_t m; juce::Rectangle<int> o; bool side; int shared; bool fixedNeighbour; };
    std::optional<Join> best;
    for (size_t i = 0; i < members.size(); ++i)
    {
        const auto b = rest[i].reduced (marginOf (*members[i].first));
        for (auto& [oc, ostart] : others)
        {
            if (oc == nullptr) continue;
            const auto o = bodyOf (*oc);
            const bool fixedO = (bool) oc->getProperties().getWithDefault ("vhzFixedSize", false);
            const int vShare = juce::jmin (b.getBottom(), o.getBottom()) - juce::jmax (b.getY(), o.getY());
            const int hShare = juce::jmin (b.getRight(), o.getRight()) - juce::jmax (b.getX(), o.getX());
            const bool side  = vShare > 4 && (std::abs (b.getRight() - o.getX()) <= 2 || std::abs (o.getRight() - b.getX()) <= 2);
            const bool stack = hShare > 4 && (std::abs (b.getBottom() - o.getY()) <= 2 || std::abs (o.getBottom() - b.getY()) <= 2);
            if (side  && (! best || vShare > best->shared)) best = Join { i, o, true,  vShare, fixedO };
            if (stack && (! best || hShare > best->shared)) best = Join { i, o, false, hShare, fixedO };
        }
    }
    if (! best) return;

    // a proposal is taken only if it stays on the screen and overlaps nobody
    auto fits = [&] (const std::vector<juce::Rectangle<int>>& cand)
    {
        juce::Rectangle<int> u;
        for (size_t i = 0; i < members.size(); ++i)
        {
            const auto b = cand[i].reduced (marginOf (*members[i].first));
            u = u.isEmpty() ? b : u.getUnion (b);
            for (auto& [oc, ostart] : others)
                if (oc != nullptr && b.reduced (1).intersects (bodyOf (*oc).reduced (1))) return false;
        }
        const auto area = screenAreaFor (u);
        return area.isEmpty() || area.contains (u);
    };

    const auto& [m, o, side, shared, fixedNeighbour] = *best;
    const auto mb = rest[m].reduced (marginOf (*members[m].first));
    const auto align = side ? juce::Point<int> (0, o.getY() - mb.getY()) : juce::Point<int> (o.getX() - mb.getX(), 0);

    auto* c = members[m].first;
    if (members.size() == 1 && ! fixedNeighbour && ! (bool) c->getProperties().getWithDefault ("vhzFixedSize", false))
    {
        // a single window joining a group: a row's height, or a column's width (never the mini bar's)
        const auto minBody = minBodyOf (*c);
        const auto sized = side ? mb.withY (o.getY()).withHeight (juce::jmax (minBody.y, o.getHeight()))
                                : mb.withX (o.getX()).withWidth  (juce::jmax (minBody.x, o.getWidth()));
        std::vector<juce::Rectangle<int>> cand { sized.expanded (marginOf (*c)) };
        if (fits (cand)) { rest = cand; return; }
    }
    // a group (or no room to resize): only lined up
    auto cand = rest;
    for (auto& r : cand) r += align;
    if (fits (cand)) rest = cand;
}

void WindowGroupDrag::end()
{
    // where the windows come to rest: the rest of the magnet's pull, then lined up with the neighbour
    // they join (a single window also takes the row's height or the column's width) - as one glide
    if (! inserting && ! members.empty())
    {
        std::vector<juce::Rectangle<int>> rest;
        for (auto& [c, start] : members) rest.push_back (c->getBounds() + pendingSnap);
        if (snapping) settle (rest);
        for (size_t i = 0; i < members.size(); ++i)
            if (rest[i] != members[i].first->getBounds())
                WindowGlider::glide (members[i].first, rest[i], 200.0);
    }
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
