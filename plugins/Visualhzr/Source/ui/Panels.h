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

    /** The program on its own (no DAW): this bar is the window's title bar as well.  It is dragged by any empty part of it,
        closes and minimises the window, and the name plate opens the program's own menu. */
    struct Window { std::function<void()> minimise, close; std::function<void (juce::PopupMenu&)> fillMenu; };
    void setWindow (Window);
    /** Whether the window may be dragged here: an empty part of the bar (`p` in its own coordinates). */
    bool isGrip (juce::Point<int> p) const;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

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
    /** In a narrow window, one button with a list of names in the place of the seven above. */
    suite::IconButton menuButton   { suite::Icon::menu,    "Add, page, detached windows, mini bar, theme, settings, guide" };
    suite::IconButton minimiseButton { suite::Icon::minimise, "Minimise" };
    suite::IconButton closeButton    { suite::Icon::close,    "Close Visualhzr" };
    /** The part of the bar that changes by itself: the signal light and the REC control. */
    juce::Rectangle<int> liveArea() const   { return getLocalBounds().withLeft (tabs.getRight()).withRight (rec.getRight() + 2); }

private:
    void themeChanged() override   { repaint(); }
    VisualhzrProcessor& proc;
    void showNames();
    juce::Rectangle<float> namePlate() const;
    float namePlateWidth (bool wholeName) const;
    static constexpr float titleHeight = 16.0f;      // of the name in the bar
    std::optional<Window> window;
    juce::ComponentDragger dragger;
    bool plateHot = false, dragging = false;
    bool wordmark = true, statusWord = true;       // left out of a narrow window: the page tabs need the room
    std::vector<int> separators;                   // x of the thin lines between the groups of buttons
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
    juce::Rectangle<int> sourceChip() const   { return chips().source.toNearestInt(); }

private:
    void themeChanged() override   { repaint(); }
    struct Chips { juce::Rectangle<float> target, source, reset; };
    Chips chips() const;
    /** What the line says right now, from the most complete wording to the shortest (the first that fits is shown). */
    struct Line { juce::Colour dot; juce::String title; juce::StringArray wordings; bool sourceProblem = false; };
    Line line() const;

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
    void themeChanged() override   { body.invalidate(); sendLookAndFeelChange(); repaint(); }
    void parentHierarchyChanged() override   { sendLookAndFeelChange(); }       // (the sliders' number boxes take the window's look)

    struct Row { juce::String label; juce::Component* comp; int height; juce::String section; };

    VisualhzrProcessor& proc;
    suite::draw::ChassisCache body;          // (behind every control that lights up under the mouse)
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
    juce::ToggleButton art3d { "3D Art (graphics card)" };
    juce::TextButton art3dThemes;            // "4 of 8 themes": a menu to choose them
    juce::ComboBox gpuCard;                  // (only where there is a choice)
    void syncArt3D();
    juce::TextButton copyDiag { "COPY DIAGNOSTICS" };

    /** Click, then press the new shortcut (Esc cancels, right-click restores the default). */
    struct KeyCapture : public juce::TextButton
    {
        juce::SharedResourcePointer<GhostMode> ghost;
        bool capturing = false;
        KeyCapture()   { setWantsKeyboardFocus (true); refresh(); }
        void refresh()   { setButtonText (capturing ? juce::String ("PRESS THE KEYS...") : ghost->getKey().getTextDescription().toUpperCase() + (ghost->isKeyTaken() ? "  (IN USE)" : "")); }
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
    juce::Slider ghostClearness;

    std::vector<Row> rows;
    juce::Viewport viewport;
    juce::Component content;
};

//==============================================================================
/** The very first time: one thing to do (play something), next to where to change what is listened to, and three
    pointers.  It watches the sound: it says so as soon as some arrives, and leaves by itself a little later. */
class FirstSteps : public juce::Component,
                   private suite::ThemeListener
{
public:
    explicit FirstSteps (VisualhzrProcessor& p) : proc (p)   { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override   { if (onClose) onClose(); }
    /** Call it a few times a second. */
    void tick();
    /** Over the bottom of `area`, its arrow on the source chip (both in the parent's coordinates). */
    void place (juce::Rectangle<int> areaToUse, juce::Rectangle<int> sourceChip);

private:
    void themeChanged() override   { repaint(); }
    juce::String advice() const;
    struct Texts { juce::TextLayout say; std::vector<std::pair<suite::Icon, juce::TextLayout>> pointers; float height = 0.0f; };
    Texts texts (float width) const;         // laid out for a card this wide, and how high that makes it

    static constexpr float arrowH = 11.0f, padX = 18.0f, padY = 12.0f;
    VisualhzrProcessor& proc;
    juce::Rectangle<int> area, chip;
    juce::String said;
    double lastMs = 0.0, soundMs = 0.0, measured = 0.0;       // soundMs: how long sound has been arriving
};

/** The guide: what can be done, and the shortcuts (H).  Dismissed with a click. */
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
                             "by hyzer", "v" VHZ_VERSION_STRING);
        painted = true;
    }

    bool hasPainted() const noexcept   { return painted; }
    double shownAt = 0.0, fadeFrom = -1.0;

private:
    void themeChanged() override   { repaint(); }
    bool painted = false;
};

} // namespace visualhzr
