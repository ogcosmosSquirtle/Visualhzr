#include "WindowGroup.h"

namespace visualhzr
{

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
    for (auto* c : all)
        if (c != nullptr && std::find (group.begin(), group.end(), c) == group.end())
            targets.push_back (bodyOf (*c));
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
    auto move = delta + (snapping ? snapOffset (primaryBody, targets) : juce::Point<int>());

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
    primary = nullptr;
    members.clear();
    targets.clear();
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

void GroupResize::apply (juce::Rectangle<int> newBounds)
{
    if (primary == nullptr) return;
    const auto nb = newBounds.reduced (marginOf (*primary));
    const int dl = nb.getX() - startBody.getX(), dr = nb.getRight() - startBody.getRight();
    const int dt = nb.getY() - startBody.getY(), db = nb.getBottom() - startBody.getBottom();
    const auto& S = startBody;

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
        m.c->setBounds (juce::Rectangle<int>::leftTopRightBottom (l, t, r, bot).expanded (m.margin));
    }
}

} // namespace visualhzr
