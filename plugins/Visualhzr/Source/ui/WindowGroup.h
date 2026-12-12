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
      re-arrange the group.  Alt + drag moves without the magnet.
    - Joining is aligned by the top of the windows.
*/
class WindowGroupDrag
{
public:
    /** `all` = every floating window of this plugin instance (screen-space components). */
    void begin (juce::Component& dragged, const std::vector<juce::Component*>& all, juce::Point<int> mouseOnScreen,
                bool soloMove, bool noSnap = false);
    void drag (juce::Point<int> mouseOnScreen);
    void end();

    bool isActive() const noexcept   { return primary != nullptr; }

    /** Edge-touching windows, transitively (the group `w` belongs to, including w). */
    static std::vector<juce::Component*> groupOf (juce::Component& w, const std::vector<juce::Component*>& all);

    /** Snap a rectangle being resized (only the edges in `edges`: 1 left, 2 right, 4 top, 8 bottom). */
    static juce::Rectangle<int> snapResize (juce::Rectangle<int> r, int edges, juce::Component& self,
                                            const std::vector<juce::Component*>& all);

    /** Where a window goes when "unstuck" from its group (a short hop away from its neighbours). */
    static juce::Rectangle<int> unstuckBounds (juce::Component& w, const std::vector<juce::Component*>& all);

    /** Magnet: offset that makes r join a neighbour, aligned by the top (0,0 = nothing near). */
    static juce::Point<int> snapOffset (juce::Rectangle<int> r, const std::vector<juce::Rectangle<int>>& others);

    /** The visible body of a floating window (its bounds minus the transparent liquid margin,
        stored by the window in the "vhzLiquidMargin" property).  Windows touch body to body. */
    static juce::Rectangle<int> bodyOf (const juce::Component& c);
    static void setMargin (juce::Component& c, int margin)   { c.getProperties().set ("vhzLiquidMargin", margin); }

    /** Window bounds moved (not resized) so that the body stays inside the screen it is on. */
    static juce::Rectangle<int> keepOnScreen (juce::Rectangle<int> windowBounds, int margin);

    static constexpr int snapDistance = 14;

private:
    juce::Component* primary = nullptr;
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> members;   // moved together (start bounds)
    std::vector<juce::Rectangle<int>> targets;                                // everything else
    juce::Point<int> startMouse;
    bool snapping = true;
};

} // namespace visualhzr
