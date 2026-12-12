#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace visualhzr
{

/**
    Magnetic floating windows (detached panels and the mini bar).

    - While dragging, a window snaps to the edges of the other floating
      windows and of the screen (they "fall" into place next to each other).
    - Windows whose edges touch form a group: dragging one moves the whole
      group, so a corner arrangement stays together.
    - Shift + drag moves only that window: take it out of the group or
      re-arrange the group.
*/
class WindowGroupDrag
{
public:
    /** `all` = every floating window of this plugin instance (screen-space components). */
    void begin (juce::Component& dragged, const std::vector<juce::Component*>& all, juce::Point<int> mouseOnScreen, bool soloMove);
    void drag (juce::Point<int> mouseOnScreen);
    void end();

    bool isActive() const noexcept   { return primary != nullptr; }

    /** Edge-touching windows, transitively (the group `w` belongs to, including w). */
    static std::vector<juce::Component*> groupOf (juce::Component& w, const std::vector<juce::Component*>& all);

    /** Snap a rectangle being resized (only the edges in `edges`: 1 left, 2 right, 4 top, 8 bottom). */
    static juce::Rectangle<int> snapResize (juce::Rectangle<int> r, int edges, juce::Component& self,
                                            const std::vector<juce::Component*>& all);

    static constexpr int snapDistance = 14;

private:
    juce::Component* primary = nullptr;
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> members;   // moved together (start bounds)
    std::vector<juce::Rectangle<int>> targets;                                // everything else
    juce::Point<int> startMouse;
};

} // namespace visualhzr
