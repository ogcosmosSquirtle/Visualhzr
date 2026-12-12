#include "WindowGroup.h"

namespace visualhzr
{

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
            if (touching (c->getScreenBounds(), o->getScreenBounds()))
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
            targets.push_back (c->getScreenBounds());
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
    const auto moved = members.front().second + delta;
    const auto snap = snapping ? snapOffset (moved, targets) : juce::Point<int>();
    for (auto& [c, start] : members)
        c->setBounds (start + delta + snap);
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
    std::vector<int> xs, ys;
    for (auto* c : all)
    {
        if (c == nullptr || c == &self) continue;
        const auto b = c->getScreenBounds();
        xs.insert (xs.end(), { b.getX(), b.getRight() });
        ys.insert (ys.end(), { b.getY(), b.getBottom() });
    }
    auto snap = [] (int v, const std::vector<int>& cands)
    {
        for (auto c : cands) if (std::abs (c - v) <= snapDistance) return c;
        return v;
    };
    if (edges & 1) r.setLeft (snap (r.getX(), xs));
    if (edges & 2) r.setRight (snap (r.getRight(), xs));
    if (edges & 4) r.setTop (snap (r.getY(), ys));
    if (edges & 8) r.setBottom (snap (r.getBottom(), ys));
    return r;
}

juce::Rectangle<int> WindowGroupDrag::unstuckBounds (juce::Component& w, const std::vector<juce::Component*>& all)
{
    // the smallest hop that leaves the window clear of the windows it was glued to
    const auto r = w.getScreenBounds();
    const auto group = groupOf (w, all);
    if (group.size() < 2) return r;

    juce::Point<int> pref;
    for (auto* o : group)
    {
        if (o == &w) continue;
        const auto b = o->getScreenBounds();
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

    juce::Rectangle<int> area;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (r))
        area = d->userBounds.toNearestInt();

    auto clear = [&] (juce::Rectangle<int> m)
    {
        for (auto* o : all)
        {
            if (o == nullptr || o == &w) continue;
            const auto b = o->getScreenBounds();
            if (touching (m, b)) return false;
            const bool wasGlued = std::find (group.begin(), group.end(), o) != group.end();
            if (wasGlued && b.expanded (snapDistance + 4).intersects (m)) return false;
        }
        return true;
    };

    for (int dist = snapDistance + 26; dist < 2400; dist += 12)
        for (auto d : dirs)
        {
            auto m = r.translated (d.x * dist, d.y * dist);
            if (! area.isEmpty()) m = m.constrainedWithin (area);
            if (clear (m)) return m;
        }
    return r.translated (snapDistance + 26, snapDistance + 26);
}

} // namespace visualhzr
