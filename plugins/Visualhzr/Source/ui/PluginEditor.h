#pragma once

#include "../PluginProcessor.h"
#include "Views.h"
#include "MeterBlocks.h"
#include "Panels.h"
#include "Workspace.h"
#include "GhostMode.h"

namespace visualhzr
{

/**
    ┌──────────────────────────────────────────────────────────────┐
    │ VISUALHZR  Overview Master Stereo Spectral All Free   + ▤ ...│  pages (tabs) + tools
    ├──────────────────────────────────────────────────────────────┤
    │   free workspace: any number of displays, level meters and   │
    │   meter blocks; drag, resize, snap, detach to own windows    │
    ├──────────────────────────────────────────────────────────────┤
    │ ● ALL GOOD  everything is within target...  ♪ SOURCE  ◎ TGT  │  context line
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

    /** Brings a display into view (highlights it, or switches to a page that has it). */
    void showView (ViewType);

    /** The program on its own: the top bar is the window's title bar (see TopBar::Window). */
    TopBar& windowBar()   { return topBar; }

    /** Tools without a display refresh signal (headless previews) drive the animation with this. */
    void driveFrame()   { onFrame (juce::Time::getMillisecondCounterHiRes()); }

private:
    enum class Overlay { none, theme, settings, help };

    void onFrame (double refreshMs);         // (when the screen was refreshed)
    void syncTabs();
    void setOverlay (Overlay);
    void layoutOverlay();
    juce::Rectangle<int> diagBounds() const;

    void themeChanged() override   { chassisCache = {}; repaint(); }
    int sidePanelWidth (int preferred) const    { return juce::jmin (preferred + 6, getWidth() / 2 + 60); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void handleAsyncUpdate() override;

    VisualhzrProcessor& proc;
    Settings& settings;

    suite::SuiteLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 650 };

    TopBar topBar;
    StatusBar statusBar;
    Workspace workspace;

    Overlay overlay = Overlay::none;
    suite::ThemeThumbnailKeeper themeThumbnails;          // before themeEditor: outlives it
    std::unique_ptr<suite::ThemeEditor> themeEditor;
    std::unique_ptr<SettingsPanel> settingsPanel;
    std::unique_ptr<HelpOverlay> help;
    std::unique_ptr<FirstSteps> firstSteps;    // the first time only
    std::unique_ptr<SplashOverlay> splash;     // waiting screen until the panels are ready
    bool updateSplash (double nowMs);           // true while the content is not built yet

    juce::Image chassisCache;
    juce::RectangleList<int> chassisMade;           // the parts of it that were needed when it was made
    OutOfSight sight;
    juce::VBlankAttachment vblank;
    uint32_t frameIndex = 0;
    suite::draw::FramePacer pacer;
    double paintStart = 0.0;
    bool constructed = false, pagesDirty = false;

    // performance overlay (D)
    float workMs = 0.0f, measuredFps = 0.0f;
    int framesCounted = 0;
    double fpsWindowStart = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisualhzrEditor)
};

} // namespace visualhzr
