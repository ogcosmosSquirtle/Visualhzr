#pragma once

#include "../PluginProcessor.h"

namespace visualhzr
{

//==============================================================================
/**
    One of the six big readouts under the display.
    Click = inspect it on the main display.  Double-click = reset it.
    It lights up by itself when the context engine flags its measurement.
*/
class MeterBlock : public juce::Component,
                   public juce::SettableTooltipClient,
                   private suite::ThemeListener
{
public:
    enum class Kind { momentary = 0, shortTerm, integrated, truePeak, dynamics, correlation };

    MeterBlock (VisualhzrProcessor&, Kind);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override  { hover = true;  repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { hover = false; repaint(); }

    std::function<void (ViewType)> onInspect;
    std::function<void()> onContextMenu;     // right-click: hide / layout options
    float compactness = 0.0f;    // 0 normal, 1 very small

private:
    void themeChanged() override   { cardCache.invalidate(); repaint(); }
    juce::Colour statusColour (float& normForBar, juce::String& value, juce::String& unit, juce::String& foot) const;

    VisualhzrProcessor& proc;
    Kind kind;
    bool hover = false;
    float pulse = 0.0f;
    suite::draw::CardCache cardCache;
};

//==============================================================================
/** Vertical L / R level meters (peak + RMS + hold + clip) and a momentary LUFS bar. */
class LevelsPanel : public juce::Component,
                    public juce::SettableTooltipClient,
                    private suite::ThemeListener
{
public:
    explicit LevelsPanel (VisualhzrProcessor&);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    std::function<void()> onContextMenu;

private:
    void themeChanged() override   { cardCache.invalidate(); repaint(); }
    float yFor (float db, juce::Rectangle<float> r) const;
    void drawBar (juce::Graphics&, juce::Rectangle<float> r, float peakDb, float rmsDb, float holdDb, bool clip);

    VisualhzrProcessor& proc;
    suite::draw::CardCache cardCache;
    static constexpr float minDb = -60.0f, maxDb = 3.0f;
};

} // namespace visualhzr
