#pragma once

#include "../PluginProcessor.h"
#include "Views.h"
#include "MeterBlocks.h"
#include "Panels.h"

namespace visualhzr
{

/**
    Layout
    ┌──────────────────────────────────────────────────────────────┐
    │ VISUALHZR Scope X-Y Spectrum Spectro Loudness Wave   ● signal ▣ │  top bar
    ├───────────────────────────────────────────────────┬──────────┤
    │                                                   │  LEVELS  │
    │        display (or two, split)                    │  L R  M  │
    ├─────────┬─────────┬─────────┬─────────┬─────────┬─┴──────────┤
    │MOMENTARY│SHORT-T. │INTEGRAT.│TRUE PEAK│DYNAMICS │CORRELATION │  6 meter blocks
    ├─────────┴─────────┴─────────┴─────────┴─────────┴────────────┤
    │ ● ALL GOOD  everything is within target...     ◎ STREAMING ▾ │  context line
    └──────────────────────────────────────────────────────────────┘
*/
class VisualhzrEditor : public juce::AudioProcessorEditor,
                   private suite::ThemeListener,
                   private juce::ValueTree::Listener,
                   private juce::AsyncUpdater
{
public:
    explicit VisualhzrEditor (VisualhzrProcessor&);
    ~VisualhzrEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override   { grabKeyboardFocus(); }

    /** Shows a display on the focused half of the screen. */
    void showView (ViewType);

private:
    enum class Overlay { none, theme, settings, help };

    void onFrame();
    void syncDisplays();
    void setOverlay (Overlay);
    void layoutOverlay();
    void setFocusSlot (int);
    juce::Rectangle<int> diagBounds() const;

    //==========================================================================
    // Adjustable layout: remembered per tab (or shared by all tabs)
    struct Layout
    {
        float levels = 0.12f;   // width of the levels panel  (fraction of the content width)
        float blocks = 0.19f;   // height of the meter blocks (fraction of the content height)
        float split  = 0.50f;   // left display share in split screen
        bool showLevels = true, showBlocks = true;
    };
    int layoutSlot() const;
    Layout getLayout() const;
    void setLayout (const Layout&);
    void showLayoutMenu();
    void showBlockMenu (int kind);

    void themeChanged() override   { repaint(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void handleAsyncUpdate() override;

    VisualhzrProcessor& proc;
    Settings& settings;

    suite::SuiteLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 650 };

    TopBar topBar;
    StatusBar statusBar;
    LevelsPanel levels;
    juce::OwnedArray<MeterBlock> blocks;
    std::array<std::unique_ptr<Display>, 2> displays;
    suite::Divider dividerBlocks { false }, dividerLevels { true }, dividerSplit { true };
    juce::Rectangle<int> contentArea, mainArea, displayArea;   // filled by resized(), used by the dividers

    Overlay overlay = Overlay::none;
    std::unique_ptr<suite::ThemeEditor> themeEditor;
    std::unique_ptr<SettingsPanel> settingsPanel;
    std::unique_ptr<HelpOverlay> help;

    juce::VBlankAttachment vblank;
    uint32_t frameIndex = 0;
    bool wasStandby = false, constructed = false;

    // performance overlay (D)
    float workMs = 0.0f, measuredFps = 0.0f;
    int framesCounted = 0;
    double fpsWindowStart = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisualhzrEditor)
};

} // namespace visualhzr
