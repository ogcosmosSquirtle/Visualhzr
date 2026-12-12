#pragma once

#include "../PluginProcessor.h"

namespace visualhzr
{

//==============================================================================
/** Logo, display tabs, live signal LED and the tool buttons. */
class TopBar : public juce::Component,
               private suite::ThemeListener
{
public:
    explicit TopBar (VisualhzrProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    suite::Segmented tabs { viewNames(), viewTooltips() };
    suite::IconButton layoutButton { suite::Icon::layout,  "Layout: show/hide panels and meter blocks. Drag the dividers to resize (L)" };
    suite::IconButton splitButton  { suite::Icon::split,   "Split screen: two displays side by side (S)", true };
    suite::IconButton freezeButton { suite::Icon::freeze,  "Freeze the displays (F). Meters keep measuring.", true };
    suite::IconButton miniButton   { suite::Icon::popout,  "Mini bar: a compact always-on-top meter strip that stays open while you work (M)", true };
    suite::IconButton themeButton  { suite::Icon::palette, "Theme: presets, colours, glow... (T)", true };
    suite::IconButton settingsButton { suite::Icon::gear,  "Settings: targets, analyser, behaviour (G)", true };
    suite::IconButton helpButton   { suite::Icon::help,    "Quick guide and shortcuts (H)", true };

private:
    void themeChanged() override   { repaint(); }
    VisualhzrProcessor& proc;
};

//==============================================================================
/** The context line: what matters right now, the active target, the session clock. */
class StatusBar : public juce::Component,
                  public juce::SettableTooltipClient,
                  private suite::ThemeListener
{
public:
    explicit StatusBar (VisualhzrProcessor&);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override  { hoverZone = 0; repaint(); }

    std::function<void (ViewType)> onInspect;
    void showSourceMenu();

private:
    void themeChanged() override   { repaint(); }
    struct Chips { juce::Rectangle<float> target, source, reset; };
    Chips chips() const;

    VisualhzrProcessor& proc;
    int hoverZone = 0;   // 1 alert, 2 target, 3 auto-reset, 4 source
};

//==============================================================================
/** Settings side panel. */
class SettingsPanel : public juce::Component,
                      private suite::ThemeListener
{
public:
    explicit SettingsPanel (VisualhzrProcessor&);

    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void resized() override;
    void syncFromSettings();

    static constexpr int preferredWidth = 330;

private:
    void themeChanged() override   { repaint(); }

    struct Row { juce::String label; juce::Component* comp; int height; juce::String section; };

    VisualhzrProcessor& proc;
    suite::IconButton closeButton { suite::Icon::close, "Close settings (G)" };

    juce::ComboBox target;
    juce::Slider customLufs, customCeiling;
    juce::ToggleButton autoReset { "Reset integrated on play" }, smart { "Smart alerts" }, standby { "Standby when silent" }, peakHold { "Spectrum peak hold" };
    suite::Segmented specMode { { "Mid", "L / R", "M / S" } },
                     slope { { "0", "3", "4.5", "6" } },
                     resolution { { "2k", "4k", "8k", "16k" } },
                     smoothing { { "Fast", "Med", "Slow" } },
                     fps { { "30 fps", "60 fps" } };
    juce::TextButton resetMeters { "RESET METERS" }, defaults { "DEFAULTS" };
    juce::Label version;
    juce::ToggleButton diag { "Performance overlay (D)" };
    juce::TextButton copyDiag { "COPY DIAGNOSTICS" };

    std::vector<Row> rows;
    juce::Viewport viewport;
    juce::Component content;
};

//==============================================================================
/** First-run guide + shortcuts, dismissed with a click. */
class HelpOverlay : public juce::Component,
                    private suite::ThemeListener
{
public:
    HelpOverlay();
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override   { if (onClose) onClose(); }
    bool keyPressed (const juce::KeyPress&) override  { if (onClose) onClose(); return true; }

private:
    void themeChanged() override   { repaint(); }
};

} // namespace visualhzr
