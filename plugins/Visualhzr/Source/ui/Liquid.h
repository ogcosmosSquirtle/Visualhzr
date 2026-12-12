#pragma once

#include <suite_core/suite_core.h>
#include <map>

namespace visualhzr
{

/**
    "Two drops of water" between floating windows.

    - Approaching: the edges facing each other start to glow and bulge, more
      the closer they get (surface tension reaching across the gap).
    - Touching: a short liquid merge (the bridge swells, wobbles and relaxes).
    - Grouped: a thin luminous seam stays on the shared edge.

    Each window draws its half on its own edge; side by side the halves form
    one continuous shape across the seam.  Pure geometry from window bounds,
    updated once per frame for all windows.
*/
class LiquidField
{
public:
    void update (const std::vector<juce::Component*>& windows);
    void paint (juce::Graphics&, const juce::Component& window, const suite::Theme&) const;
    /** True while something on this window is moving (needs full-rate frames). */
    bool isAnimating (const juce::Component* window) const;
    bool touchesAnything (const juce::Component* window) const;

    static constexpr int reach = 56;          // px: where the attraction starts
    static constexpr double mergeMs = 760.0;  // length of the merge animation

private:
    struct Link
    {
        const juce::Component* a = nullptr;
        const juce::Component* b = nullptr;
        int sideA = 0;                  // side of a facing b: 0 left, 1 right, 2 top, 3 bottom
        juce::Range<int> span;          // shared stretch along the edge, screen coordinates
        int distance = 0;               // gap in px (0 = touching)
        double touchStart = 0.0;
    };

    std::vector<Link> links;
    std::map<std::pair<const juce::Component*, const juce::Component*>, double> touchingSince;
    double lastUpdate = 0.0;
    bool first = true;
};

} // namespace visualhzr
