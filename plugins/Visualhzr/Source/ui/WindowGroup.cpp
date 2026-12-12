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

void WindowGroupDrag::begin (juce::Component& dragged, const std::vector<juce::Component*>& all, juce::Point<int> mouse, bool solo)
{
    primary = &dragged;
    startMouse = mouse;
    members.clear();
    targets.clear();

    const auto group = solo ? std::vector<juce::Component*> { &dragged } : groupOf (dragged, all);
    for (auto* c : group)
        members.push_back ({ c, c->getScreenBounds() });
    for (auto* c : all)
        if (c != nullptr && std::find (group.begin(), group.end(), c) == group.end())
            targets.push_back (c->getScreenBounds());
}

void WindowGroupDrag::drag (juce::Point<int> mouse)
{
    if (primary == nullptr || members.empty()) return;
    const auto delta = mouse - startMouse;
    auto moved = members.front().second + delta;    // the dragged window drives the snapping

    // candidate edges: other windows (side by side / aligned) and the screen work area
    std::vector<int> xs, ys;
    for (auto& t : targets)
    {
        xs.insert (xs.end(), { t.getX(), t.getRight() });
        ys.insert (ys.end(), { t.getY(), t.getBottom() });
    }
    if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (moved))
    {
        const auto ua = d->userBounds.toNearestInt();
        xs.insert (xs.end(), { ua.getX(), ua.getRight() });
        ys.insert (ys.end(), { ua.getY(), ua.getBottom() });
    }

    auto best = [] (int a, int b, const std::vector<int>& cands)
    {
        int d = snapDistance + 1;
        for (auto c : cands)
        {
            if (std::abs (c - a) < std::abs (d)) d = c - a;
            if (std::abs (c - b) < std::abs (d)) d = c - b;
        }
        return std::abs (d) <= snapDistance ? d : 0;
    };

    const auto sx = best (moved.getX(), moved.getRight(), xs);
    const auto sy = best (moved.getY(), moved.getBottom(), ys);
    const auto finalDelta = delta + juce::Point<int> (sx, sy);

    for (auto& [c, start] : members)
        c->setBounds (start + finalDelta);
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

} // namespace visualhzr
