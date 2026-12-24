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

    /** The windows that the processor paints (all but the main one on Windows) use our faster renderer. */
    std::unique_ptr<juce::LowLevelGraphicsContext> createGraphicsContext (const juce::Image& image, juce::Point<int> origin, const juce::RectangleList<int>& clip) override
    {
        return std::make_unique<draw::FastRenderer> (image, origin, clip, false);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;

    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;

    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted,
                            bool isTicked, bool hasSubMenu, const juce::String& text, const juce::String& shortcut,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardHeight, int& width, int& height) override;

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

/** Shows a menu in the look of the component it belongs to.  (On its own a menu takes JUCE's default look:
    grey-blue and another font, whatever the theme.) */
void showMenu (juce::PopupMenu& menu, const juce::Component& owner, const juce::PopupMenu::Options& options);

} // namespace suite
