#pragma once

#include <suite_core/suite_core.h>
#include <map>

namespace visualhzr
{

/**
    "Two drops of water" between floating windows.

    Detached monitors have a thin transparent margin around their body.  In
    that margin the side of the window deforms like liquid:
      - approaching: the facing sides swell towards each other (surface
        tension reaching across the gap), more the closer they get;
      - touching: the two swellings meet and fuse into a liquid bridge that
        wobbles and settles;
      - grouped: the bridge stays, the windows look fused together.
    Each window draws its own half of the bridge; both halves are computed
    from the same shared geometry, so they meet exactly at the boundary.
    Windows without a margin (the mini bar) show the effect as a glow inside.
*/
class LiquidField
{
public:
    struct Win { const juce::Component* component = nullptr; int margin = 0; };

    void update (const std::vector<Win>& windows);
    void paint (juce::Graphics&, const juce::Component& window, const suite::Theme&) const;
    /** True while something on this window is moving (needs full-rate frames). */
    bool isAnimating (const juce::Component* window) const;
    bool touchesAnything (const juce::Component* window) const;

    static constexpr int floatingMargin = 12;   // transparent margin of detached monitors
    static constexpr int reach = 64;            // px: where the attraction starts
    static constexpr double mergeMs = 950.0;    // length of the merge animation

private:
    struct Link
    {
        const juce::Component* a = nullptr;
        const juce::Component* b = nullptr;
        int marginA = 0, marginB = 0;
        int sideA = 0;                  // side of a facing b: 0 left, 1 right, 2 top, 3 bottom
        juce::Range<int> span;          // shared stretch along the edge (bodies), screen coordinates
        int distance = 0;               // gap between the window rectangles (0 = touching)
        double touchStart = 0.0;
    };

    std::vector<Link> links;
    std::map<std::pair<const juce::Component*, const juce::Component*>, double> touchingSince;
    double lastUpdate = 0.0;
    bool first = true;
};

} // namespace visualhzr
