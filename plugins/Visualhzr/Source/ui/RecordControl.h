#pragma once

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
    /** Show the idle REC button (e.g. only while the panel is hovered). */
    void setShowIdle (bool);
    bool isShowingSomething() const;

    std::function<void()> onSizeChanged;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override   { hoverZone = 0; repaint(); }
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

    VisualhzrProcessor& proc;
    bool showIdle = true, dragStarted = false;
    int hoverZone = 0, lastWidth = 0, pressZone = 0;
};

} // namespace visualhzr
