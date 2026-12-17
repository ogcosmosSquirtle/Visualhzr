#pragma once

#include "../PluginProcessor.h"
#include "RecordControl.h"
#include "GhostMode.h"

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

    suite::Segmented tabs { {} };
    RecordControl rec;
    suite::IconButton addButton    { suite::Icon::plus,    "Add a display, levels or a meter to this page (A)" };
    suite::IconButton pageButton   { suite::Icon::layout,  "Page: lock layout, reset, tips (L)" };
    suite::IconButton freezeButton { suite::Icon::freeze,  "Freeze the displays (F). Meters keep measuring.", true };
    suite::IconButton miniButton   { suite::Icon::popout,  "Mini bar: a compact always-on-top meter strip that stays open while you work (M)", true };
    suite::IconButton windowsButton { suite::Icon::windows, "Detached windows: line them all up along the top or a side of the screen in one click; save and load window sets (W)" };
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

    /** Click, then press the new shortcut (Esc cancels, right-click restores the default). */
    struct KeyCapture : public juce::TextButton
    {
        juce::SharedResourcePointer<GhostMode> ghost;
        bool capturing = false;
        KeyCapture()   { setWantsKeyboardFocus (true); refresh(); }
        void refresh()   { setButtonText (capturing ? juce::String ("PRESS THE KEYS...") : ghost->getKey().getTextDescription().toUpperCase()); }
        void clicked() override   { capturing = true; refresh(); grabKeyboardFocus(); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu()) { ghost->setKey (GhostMode::defaultKey()); capturing = false; refresh(); return; }
            juce::TextButton::mouseDown (e);
        }
        bool keyPressed (const juce::KeyPress& k) override
        {
            if (! capturing) return false;
            if (k != juce::KeyPress (juce::KeyPress::escapeKey)) ghost->setKey (k);
            capturing = false;
            refresh();
            return true;
        }
        void focusLost (FocusChangeType) override   { if (capturing) { capturing = false; refresh(); } }
    };
    KeyCapture ghostKey;
    juce::ToggleButton ghostNow { "See-through now" };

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

//==============================================================================
/** Waiting screen shown while the window gets ready: the logo and "by hyzer". */
class SplashOverlay : public juce::Component,
                      private suite::ThemeListener
{
public:
    SplashOverlay()   { setOpaque (true); shownAt = juce::Time::getMillisecondCounterHiRes(); }

    void paint (juce::Graphics& g) override
    {
        suite::draw::splash (g, getLocalBounds().toFloat(), theme(), (juce::Time::getMillisecondCounterHiRes() - shownAt) / 1000.0,
                             "VISUAL", "HZR", "by hyzer", "v" VHZ_VERSION_STRING);
        painted = true;
    }

    bool hasPainted() const noexcept   { return painted; }
    double shownAt = 0.0, fadeFrom = -1.0;

private:
    void themeChanged() override   { repaint(); }
    bool painted = false;
};

} // namespace visualhzr
