#pragma once

namespace suite
{

/** Look and feel shared by every plugin of the suite; follows the active theme. */
class SuiteLookAndFeel : public juce::LookAndFeel_V4,
                         private ThemeListener
{
public:
    SuiteLookAndFeel();

    void applyTheme (const Theme& t);

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;

    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    juce::Font getPopupMenuFont() override;

    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;

    void drawTooltip (juce::Graphics&, const juce::String& text, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;

    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;

private:
    void themeChanged() override   { applyTheme (theme()); }
    juce::SharedResourcePointer<Fonts> fonts;       // keeps embedded typefaces alive
    juce::SharedResourcePointer<Textures> textures; // keeps procedural textures alive
};

} // namespace suite
