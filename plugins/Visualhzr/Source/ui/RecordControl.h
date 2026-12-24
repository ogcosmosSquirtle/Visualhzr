#pragma once

#include <optional>

#include "../PluginProcessor.h"

namespace visualhzr
{

/**
    Small REC control that can sit on any monitor (also a tiny floating one in a
    corner of the screen):

      ( o )                     idle: click to record what Visualhzr is hearing
      ( ■ )  REC 00:42          recording: click to stop
      ( o )  [≡ CLIP 0:42 ⇢ DAW] [x]   the clip: drag it onto a DAW track,
                                        click for "show in folder" / delete

    Neutral off-white, opaque, so it never fights with a theme. On monitors it
    auto-hides: it only appears while the mouse is in the button's corner, so it
    never covers the picture. Hidden, a recording shows as a tiny pulsing dot and
    a pending clip as a tiny square.
*/
class RecordControl : public juce::Component,
                      public juce::SettableTooltipClient,
                      private suite::ThemeListener,
                      private juce::Timer
{
public:
    explicit RecordControl (VisualhzrProcessor&);
    ~RecordControl() override;

    /** Width this control wants right now (it grows while recording / with a clip). */
    int getPreferredWidth() const;
    /** Monitors: hide unless the mouse is in the button's corner. (The top bar keeps it visible.) */
    /** In a bar of icons: idle, an outline like its neighbours; the bright disc only while the mouse is on it or it records. */
    void setQuiet()   { quiet = true; }
    void setAutoHide (bool);
    /** Owner feeds the mouse position, in the owner's coordinates (nullopt = mouse elsewhere). */
    void trackMouse (std::optional<juce::Point<int>> mouseInParent);

    std::function<void()> onSizeChanged;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void themeChanged() override   { repaint(); }
    bool myClip() const;
    juce::Rectangle<float> recArea() const;
    juce::Rectangle<float> chipArea() const;
    juce::Rectangle<float> closeArea() const;
    int zoneAt (juce::Point<float>) const;
    void showClipMenu();
    void setRevealed (bool);
    void paintControl (juce::Graphics&);
    void paintHiddenMarker (juce::Graphics&, float alpha);

    VisualhzrProcessor& proc;
    bool quiet = false;
    bool autoHide = false, revealed = true, dragStarted = false;
    float reveal = 1.0f;                    // animated 0..1
    double lastTick = 0.0;
    int hoverZone = 0, lastWidth = 0, pressZone = 0;
};

} // namespace visualhzr
