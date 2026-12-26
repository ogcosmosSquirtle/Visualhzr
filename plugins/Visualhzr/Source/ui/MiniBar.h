#pragma once

#include "../PluginProcessor.h"
#include "WindowGroup.h"
#include "GhostMode.h"
#include "Rest.h"

namespace visualhzr
{

/**
    The compact strip: a borderless, always-on-top window that floats over the
    DAW (like a hardware meter bridge).  Drag it anywhere; near the top or the
    bottom of the screen it docks to the edge.  It belongs to the processor, so
    it stays open after you close the plugin window.
*/
class MiniBar : public juce::Component,
                private suite::ThemeListener
{
public:
    explicit MiniBar (VisualhzrProcessor&);
    ~MiniBar() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void moved() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    GhostFollower ghost { *this };

    void themeChanged() override   { body.invalidate(); glass.invalidate(); repaint(); }
    void onFrame (double refreshMs);
    void snapToEdges();
    void showMenu();
    juce::Rectangle<float> closeArea() const;

    VisualhzrProcessor& proc;
    suite::SuiteLookAndFeel lnf;
    suite::draw::ChassisCache body;       // its materials, painted once: it is redrawn with every frame
    suite::draw::DrawingCache glass;
    WindowGroupDrag groupDrag;
    OutOfSight sight;
    juce::VBlankAttachment vblank;
    uint32_t topCheck = 0;
    uint32_t frameIndex = 0;
    bool overClose = false;
    bool placed = false;                 // from here on, wherever it goes is where it opens next time
    suite::draw::FramePacer pacer;
    Rest rest;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MiniBar)
};

} // namespace visualhzr
