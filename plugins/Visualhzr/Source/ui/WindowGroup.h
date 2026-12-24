#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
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
    - A window joins ONE neighbour, the one it shares the most side with, and lines up with it: next to it,
      the same top and height (a row keeps one height); above or below it, the same left edge and width (a
      column keeps one width).  A whole group dropped next to another only lines up (no resizing).
    - The mini bar keeps its size, and gives it to nobody.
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
    bool isInserting() const noexcept   { return inserting; }

    /** Edge-touching windows, transitively (the group `w` belongs to, including w). */
    static std::vector<juce::Component*> groupOf (juce::Component& w, const std::vector<juce::Component*>& all);

    /** Snap a rectangle being resized (only the edges in `edges`: 1 left, 2 right, 4 top, 8 bottom). */
    static juce::Rectangle<int> snapResize (juce::Rectangle<int> r, int edges, juce::Component& self,
                                            const std::vector<juce::Component*>& all);

    /** Where a window goes when "unstuck" from its group (a short hop away from its neighbours). */
    static juce::Rectangle<int> unstuckBounds (juce::Component& w, const std::vector<juce::Component*>& all);

    /** The visible body of a floating window (its bounds minus the transparent liquid margin,
        stored by the window in the "vhzLiquidMargin" property).  Windows touch body to body. */
    static juce::Rectangle<int> bodyOf (const juce::Component& c);
    static void setMargin (juce::Component& c, int margin)   { c.getProperties().set ("vhzLiquidMargin", margin); }
    /** The smallest body the window may have (a window joining a group never gets smaller than this). */
    static void setMinBody (juce::Component& c, juce::Point<int> minBody)
    {
        c.getProperties().set ("vhzMinBodyW", minBody.x);
        c.getProperties().set ("vhzMinBodyH", minBody.y);
    }

    /** Window bounds moved (not resized) so that the body stays inside the screen it is on. */
    static juce::Rectangle<int> keepOnScreen (juce::Rectangle<int> windowBounds, int margin);

    /** `body` moved off the windows it covers: below them, above them, to their right or to their left, whichever
        comes first that is free and on the same screen (left where it is if none is). */
    static juce::Rectangle<int> clearOf (juce::Rectangle<int> body, const std::vector<juce::Component*>& windows);

    /** Every group of windows entirely inside one screen (the one under its centre): moved in,
        and shrunk if it is bigger than the screen.  Nothing may ever end up out of reach. */
    static void keepGroupsOnScreen (const std::vector<juce::Component*>& all);

    /** The usable area of the screen a rectangle is on (the primary screen if none). */
    static juce::Rectangle<int> screenArea (juce::Rectangle<int> r);

    static constexpr int snapDistance = 14;

    /** Windows that must keep their size when a group is resized (the mini bar). */
    static void setFixedSize (juce::Component& c)   { c.getProperties().set ("vhzFixedSize", true); }

private:
    /** Slotting a single window into a group: over the seam between two glued windows, or pushed against the
        edge of the screen over the end of a row (column) that leaves less room there than the window needs.
        The windows move apart - away from that edge - and it slots in, level with them; if they and it are
        wider than the screen, all of them shrink alike to fit.  Returns true if it is inserting. */
    bool tryInsert (juce::Rectangle<int> draggedBody);
    void undoInsert (bool animated);
    /** The drag offset moved so the whole group stays on the screen the dragged window is on. */
    juce::Point<int> keepMoveOnScreen (juce::Point<int> move) const;

    /** What dropping the windows here would do.  One neighbour decides all of it - which edges meet, the level
        and the size - for the magnet and for where they come to rest: decided apart, axis by axis, a window
        next to a row could stick to the corner of the mini bar under it, glued to nobody and out of level. */
    struct Join
    {
        juce::Point<int> pull;                        // where the magnet leads: edge to edge, and level if that is close too
        std::vector<juce::Rectangle<int>> rest;       // where the moved windows come to rest (window bounds)
    };
    /** The best neighbour within reach for the moved windows, `move` away from where they were picked up. */
    std::optional<Join> findJoin (juce::Point<int> move) const;

    juce::Component* primary = nullptr;
    std::optional<Join> join;                                                 // for where the windows are now
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> members;   // moved together (start bounds)
    std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> others;    // everything else (start bounds)
    std::vector<juce::Component*> shifted;                                    // moved aside to make room
    juce::Point<int> startMouse, pointer;                                     // the mouse when picked up, and now
    bool snapping = true, inserting = false;
    juce::String insertPlan;                                                  // which slot is being opened
};

//==============================================================================
/**
    Window glides driven by the screen's own refresh (the detached windows step it from their
    vertical-blank callback), with a curve that slows down into place: JUCE's animator moved them
    50 times a second on a 60 or 144 Hz screen - a slight judder - and its curves ended fast.
*/
class WindowGlider
{
public:
    /** Glides `c` to `target` (screen bounds) over `ms`, easing out; a glide already running for it
        continues from where it is. */
    static void glide (juce::Component* c, juce::Rectangle<int> target, double ms = 240.0);
    /** Stops a glide where it is now (or at its end). */
    static void cancel (juce::Component* c, bool jumpToEnd = false);
    static bool isGliding (const juce::Component* c);
    static bool any();
    /** One step for every glide (called once per screen frame; extra calls in the same frame do nothing). */
    static void step();

private:
    struct Glide { juce::Component::SafePointer<juce::Component> c; juce::Rectangle<int> from, to; double t0, ms; };
    static std::vector<Glide>& glides();
};

//==============================================================================
/**
    Resizing a window that is in a group resizes the group with it:
      - edges lined up with the edge being dragged follow it (a row shares its
        height, a column its width);
      - windows beyond the dragged edge slide along, so the group stays glued.
    Shift / Ctrl + resize changes only that window (the caller simply does not use this).
*/
class GroupResize
{
public:
    void begin (juce::Component& w, const std::vector<juce::Component*>& all);
    /** Moves the group for the dragged window's new bounds.  Returns false (and changes nothing)
        if that would push any window of the group off the screen: the caller keeps the old size. */
    bool apply (juce::Rectangle<int> newBoundsOfDragged);
    void end()                                       { members.clear(); primary = nullptr; }
    bool isActive() const noexcept                   { return primary != nullptr; }

    /** Everything that is not in the group (what the dragged edge may snap to). */
    std::vector<juce::Component*> outsiders (const std::vector<juce::Component*>& all) const;

private:
    struct Member { juce::Component* c; juce::Rectangle<int> body; int margin; bool fixed; };
    juce::Component* primary = nullptr;
    juce::Rectangle<int> startBody;
    std::vector<Member> members;
};

} // namespace visualhzr
