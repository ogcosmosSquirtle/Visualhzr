#pragma once

#include <suite_core/suite_core.h>
#include <map>

namespace visualhzr
{

/**
    "Two drops of water" between floating windows.

    Detached monitors have a thin transparent margin around their body.  In it,
    the sides behave like liquid:
      - approaching: the facing sides swell towards each other, and when close
        the two swellings meet halfway - like drops pulling together;
      - joining: the windows snap body to body and the liquid surges out at both
        ends of the seam and rings down (coalescence), with a flash on the seam;
      - joined: nothing in between, the group reads as one block.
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
    static constexpr double mergeMs = 760.0;    // length of the merge animation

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
        float bulge = 0.0f;             // eased: how far each side's drop reaches out (px)
        float neck = 0.0f;              // eased: the bridge's width at the midline, as a share of its foot
        float seed = 0.0f;              // a phase for the gentle wobble of this pair
    };
    struct Eased { float bulge = 0.0f, neck = 0.0f; };

    std::vector<Link> links;
    std::map<std::pair<const juce::Component*, const juce::Component*>, double> touchingSince;
    std::map<std::pair<const juce::Component*, const juce::Component*>, Eased> eased;   // per pair, frame to frame
    double lastUpdate = 0.0;
    bool first = true;
};

} // namespace visualhzr
