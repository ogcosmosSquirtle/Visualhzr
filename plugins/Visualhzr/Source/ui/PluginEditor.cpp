#include "PluginEditor.h"

namespace visualhzr
{
using suite::Role;

VisualhzrEditor::VisualhzrEditor (VisualhzrProcessor& p)
    : AudioProcessorEditor (p), proc (p), settings (p.settings),
      topBar (p), statusBar (p), workspace (p),
      vblank (this, [this] (double seconds) { onFrame (1000.0 * seconds); })
{
    proc.editorOpen = true;
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    setOpaque (true);

    addAndMakeVisible (topBar);
    addAndMakeVisible (statusBar);
    addAndMakeVisible (workspace);

    statusBar.onInspect = [this] (ViewType v) { showView (v); };
    workspace.onPagesChanged = [this] { syncTabs(); };

    topBar.tabs.onChange          = [this] (int i) { workspace.setPage (i); };
    topBar.addButton.onClick      = [this] { workspace.showAddMenu (&topBar.addButton); };
    topBar.pageButton.onClick     = [this] { workspace.showPageMenu (&topBar.pageButton); };
    topBar.freezeButton.onClick   = [this] { proc.analyzer.frozen = topBar.freezeButton.getToggleState(); };
    topBar.miniButton.onClick     = [this] { proc.setMiniBarVisible (topBar.miniButton.getToggleState()); };
    topBar.windowsButton.onClick  = [this] { showDetachedWindowsMenu (proc, &topBar.windowsButton); };
    topBar.themeButton.onClick    = [this] { setOverlay (overlay == Overlay::theme ? Overlay::none : Overlay::theme); };
    topBar.settingsButton.onClick = [this] { setOverlay (overlay == Overlay::settings ? Overlay::none : Overlay::settings); };
    topBar.helpButton.onClick     = [this] { setOverlay (overlay == Overlay::help ? Overlay::none : Overlay::help); };

    syncTabs();
    settings.tree.addListener (this);

    const auto initialW = juce::jlimit (620, 3000, settings.getInt (id::width));
    const auto initialH = juce::jlimit (400, 2000, settings.getInt (id::height));
    setResizable (true, true);
    setResizeLimits (620, 400, 3600, 2400);
    setSize (initialW, initialH);
    constructed = true;

    // the first time ever (across the whole suite): one thing to do, once
    auto& suiteSettings = themeManager().getSuiteSettings();
    if (! suiteSettings.getBoolValue ("guideSeen3", false))
    {
        suiteSettings.setValue ("guideSeen3", true);
        suiteSettings.saveIfNeeded();
        firstSteps = std::make_unique<FirstSteps> (proc);
        firstSteps->onClose = [this]
        {
            juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VisualhzrEditor> (this)] { if (sp) sp->firstSteps.reset(); });
        };
        addAndMakeVisible (*firstSteps);
        layoutOverlay();
    }

    // waiting screen on top of everything; the panels are built once it is on screen (see updateSplash)
    splash = std::make_unique<SplashOverlay>();
    addAndMakeVisible (*splash);
    splash->setBounds (getLocalBounds());
}

VisualhzrEditor::~VisualhzrEditor()
{
    proc.editorOpen = false;                  // (no scene waits for another window any more: its thread and the graphics card go now)
    proc.artsInWaiting.clear();
    settings.tree.removeListener (this);
    cancelPendingUpdate();
    setLookAndFeel (nullptr);
}

void VisualhzrEditor::syncTabs()
{
    topBar.tabs.setItems (workspace.getPageNames(),
                          { "Spectrum, levels and all meters (1)", "Loudness history, waveform and the mastering meters (2)",
                            "Stereo image: X-Y, scope, correlation (3)", "Spectrum and spectrogram (4)",
                            "All eight displays at once (5)", "Your own page: add and arrange anything (6)" });
    topBar.tabs.setSelected (workspace.getPage(), juce::dontSendNotification);
}

//==============================================================================
namespace { bool splashSeenThisSession = false; }

bool VisualhzrEditor::updateSplash (double now)
{
    if (splash == nullptr) return false;
    splash->repaint();

    if (! workspace.isBuilt())
    {
        if (! splash->hasPainted()) return true;          // let the waiting screen reach the screen first
        workspace.build();
        // draw every panel once off-screen: bezels, cards and backgrounds are cached before the reveal
        juce::ignoreUnused (workspace.createComponentSnapshot (workspace.getLocalBounds(), true, 1.0f));
        return true;
    }

    // first window of the session: keep the logo readable for a moment; afterwards no extra wait
    const double minShow = splashSeenThisSession ? 0.0 : 350.0;
    if (now - splash->shownAt < minShow) return false;
    if (splash->fadeFrom < 0.0) splash->fadeFrom = now;
    const auto a = 1.0f - (float) ((now - splash->fadeFrom) / 220.0);
    if (a <= 0.0f)
    {
        removeChildComponent (splash.get());
        splash.reset();
        splashSeenThisSession = true;
        // once the window is up and running: the theme selector's pictures, in the background, so that it opens with them
        juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<VisualhzrEditor> (this)]
        {
            if (sp == nullptr) return;
            float scale = suite::draw::pixelScale (*sp);
           #if JUCE_MAC
            if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (sp->getScreenBounds())) scale *= (float) d->scale;
           #endif
            sp->themeThumbnails.prepare (sp->sidePanelWidth (suite::ThemeEditor::preferredWidth), scale);
        });
        return false;
    }
    splash->setAlpha (a);
    return false;
}

void VisualhzrEditor::onFrame (double refreshMs)
{
    auto& an = proc.analyzer;
    if (updateSplash (juce::Time::getMillisecondCounterHiRes())) return;

    // a whole number of refreshes from one picture to the next: a 165 Hz screen neither costs 165 paints a
    // second nor gets them unevenly
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    pacer.follow (*this);
    // (the same pace without sound: only the meters rest then, each on its own)
    if (! pacer.due (refreshMs, sight.rate (*this, settings.getInt (id::fps) <= 30 ? 30.0 : 60.0))) return;
    ++frameIndex;
    const auto divider = 1u;

    an.tick();
    const bool evenFrame = (frameIndex / divider) % 2 == 0;
    workspace.frame (evenFrame);
    const auto work = (float) (juce::Time::getMillisecondCounterHiRes() - t0);
    workMs += (work - workMs) * 0.1f;

    ++framesCounted;
    if (t0 - fpsWindowStart >= 1000.0)
    {
        measuredFps = (float) (framesCounted * 1000.0 / (t0 - fpsWindowStart));
        framesCounted = 0;
        fpsWindowStart = t0;
    }

    // text-only areas: 15 fps is plenty
    if ((frameIndex / divider) % 4 == 0)
    {
        statusBar.repaint();
        topBar.repaint (topBar.liveArea());
    }

    if (settings.getBool (id::diag))
        repaint (diagBounds());
    if (firstSteps != nullptr && frameIndex % 8 == 0)
        firstSteps->tick();

    if (topBar.miniButton.getToggleState() != proc.isMiniBarVisible())
        topBar.miniButton.setToggleState (proc.isMiniBarVisible(), juce::dontSendNotification);
}

//==============================================================================
void VisualhzrEditor::showView (ViewType v)
{
    workspace.reveal (v);
    syncTabs();
}

void VisualhzrEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop)
{
    // pages changed by someone else (docking a floating panel, host state restore):
    // rebuild.  Changes the workspace made itself are already on screen.
    if ((prop == id::pages || prop == id::page) && ! workspace.isSaving())
    {
        pagesDirty = true;
        triggerAsyncUpdate();   // never rebuild panels from inside their own callbacks
    }
    if (settingsPanel != nullptr && prop != id::width && prop != id::height && prop != id::pages && prop != id::floating)
        settingsPanel->syncFromSettings();
}

void VisualhzrEditor::handleAsyncUpdate()
{
    if (pagesDirty)
    {
        pagesDirty = false;
        workspace.reloadFromSettings();   // ignored when the workspace itself saved
        syncTabs();
    }
}

//==============================================================================
void VisualhzrEditor::setOverlay (Overlay o)
{
    overlay = o;
    themeEditor.reset();
    settingsPanel.reset();
    help.reset();

    auto closer = [this]
    {
        juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VisualhzrEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); });
    };

    switch (o)
    {
        case Overlay::theme:
            themeEditor = std::make_unique<suite::ThemeEditor>();
            themeEditor->onClose = closer;
            addAndMakeVisible (*themeEditor);
            break;
        case Overlay::settings:
            settingsPanel = std::make_unique<SettingsPanel> (proc);
            settingsPanel->onClose = closer;
            addAndMakeVisible (*settingsPanel);
            break;
        case Overlay::help:
            help = std::make_unique<HelpOverlay>();
            help->onClose = closer;
            addAndMakeVisible (*help);
            break;
        case Overlay::none:
            break;
    }

    if (o == Overlay::help) firstSteps.reset();        // the whole guide instead
    topBar.themeButton.setToggleState (o == Overlay::theme, juce::dontSendNotification);
    topBar.settingsButton.setToggleState (o == Overlay::settings, juce::dontSendNotification);
    topBar.helpButton.setToggleState (o == Overlay::help, juce::dontSendNotification);
    layoutOverlay();
    if (help) help->grabKeyboardFocus();
}

void VisualhzrEditor::layoutOverlay()
{
    // a side panel (themes, settings) sits BESIDE the meters, which make room for it: over them, it had to be
    // drawn again with every frame of every meter under it - on Windows' GPU renderer the whole app slowed down
    auto r = getLocalBounds().withTrimmedTop (topBar.getHeight()).withTrimmedBottom (statusBar.getHeight());
    if (themeEditor)   themeEditor->setBounds (r.removeFromRight (sidePanelWidth (suite::ThemeEditor::preferredWidth)));
    if (settingsPanel) settingsPanel->setBounds (r.removeFromRight (sidePanelWidth (SettingsPanel::preferredWidth)));
    workspace.setBounds (r);
    if (help)          help->setBounds (getLocalBounds());
    if (firstSteps)    firstSteps->place (r, statusBar.sourceChip() + statusBar.getPosition());
}

//==============================================================================
void VisualhzrEditor::paint (juce::Graphics& g)
{
    paintStart = juce::Time::getMillisecondCounterHiRes();
    // only what is not behind the page: with a theme that is chosen, or a window that is resized, this is made again
    juce::RectangleList<int> shows (getLocalBounds());
    // (a little of it behind the page's edges too: stretched on a screen at 150 %, they would show what is not there)
    if (workspace.isVisible() && workspace.isOpaque()) shows.subtract (workspace.getBounds().reduced (3));
    const bool there = std::all_of (shows.begin(), shows.end(), [this] (const juce::Rectangle<int>& r) { return chassisMade.containsRectangle (r); });
    const float scale = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));
    const int w = juce::roundToInt ((float) getWidth() * scale), h = juce::roundToInt ((float) getHeight() * scale);
    if (! chassisCache.isValid() || chassisCache.getWidth() != w || chassisCache.getHeight() != h || ! there)
    {
        chassisMade = shows;
        chassisCache = suite::draw::painted (*this, juce::Image::RGB, w, h, [&] (juce::Graphics& cg)
        {
            cg.addTransform (juce::AffineTransform::scale (scale));
            cg.reduceClipRegion (shows);
            suite::draw::chassis (cg, getLocalBounds().toFloat(), theme());
        });
    }
    suite::draw::blit (g, chassisCache, getLocalBounds().toFloat(), *this);
}

juce::Rectangle<int> VisualhzrEditor::diagBounds() const
{
    const auto area = workspace.getBounds();
    return { area.getX() + 14, area.getBottom() - 129, juce::jmin (450, area.getWidth() - 28), 115 };
}

void VisualhzrEditor::paintOverChildren (juce::Graphics& g)
{
    pacer.painted (juce::Time::getMillisecondCounterHiRes() - paintStart);
    if (! settings.getBool (id::diag) || overlay == Overlay::help) return;

    const auto& t = theme();
    auto r = diagBounds().toFloat();
    g.setColour (t[Role::screen].withAlpha (0.9f));
    g.fillPath (suite::draw::shape (r, t));
    g.setColour (t[Role::accent].withAlpha (0.6f));
    g.strokePath (suite::draw::shape (r, t, 0.5f), juce::PathStrokeType (1.0f));

    const auto& m = proc.analyzer.meters;
    juce::String l1, l2, l3;
    l1 << "Visualhzr " << VisualhzrProcessor::getVersionString() << "  |  " << juce::AudioProcessor::getWrapperTypeDescription (proc.wrapperType)
       << "  |  " << juce::PluginHostType().getHostDescription() << "  |  " << VisualhzrProcessor::sourceName (proc.getSource());
    l2 << juce::String (proc.getSampleRate() / 1000.0, 1) << " kHz  |  block " << proc.lastBlockSize.load() << " (max " << proc.maxBlockSize.load()
       << ")  |  " << proc.getTotalNumInputChannels() << " ch" << (proc.isNonRealtime() ? "  |  OFFLINE" : "")
       << (m.hostIdle ? "  |  idle" : "");
    const auto load = pacer.load();
    l3 << "UI " << juce::roundToInt (measuredFps) << " fps  |  frame work " << juce::String (workMs, 2) << " ms  |  DSP "
       << juce::String (proc.loadMeasurer.getLoadAsPercentage(), 2) << " %  |  xruns " << proc.loadMeasurer.getXRunCount();
    // what painting all windows takes, and the most of it that falls into one refresh of the screen: over what there is, refreshes are lost
    juce::String painting;
    painting << "painting " << load.windows << (load.windows == 1 ? " window: " : " windows: ") << juce::String (load.together, 1) << " ms  |  at most "
             << juce::String (load.fullest, 1) << " in one refresh (" << juce::String (load.refresh, 1) << " ms)";

    g.setFont (suite::mono (11.0f));
    g.setColour (t[Role::screenText]);
    auto text = r.reduced (12.0f, 6.0f);
    const auto scenes = suite::scene::Stage::report();
    juce::String l4 = scenes.isEmpty() ? juce::String ("scenes: none") : scenes[0], l5 = scenes[1];
    for (auto* line : { &l1, &l2, &l3, &painting, &l4, &l5 })
        g.drawText (*line, text.removeFromTop (17.0f), juce::Justification::centredLeft, true);
}

void VisualhzrEditor::resized()
{
    if (constructed)
    {
        settings.set (id::width, getWidth());
        settings.set (id::height, getHeight());
    }

    auto r = getLocalBounds();
    topBar.setBounds (r.removeFromTop (44));
    statusBar.setBounds (r.removeFromBottom (32));
    layoutOverlay();
    if (splash != nullptr) splash->setBounds (getLocalBounds());
}

//==============================================================================
bool VisualhzrEditor::keyPressed (const juce::KeyPress& k)
{
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());

    if (themeEditor != nullptr && themeEditor->keyPressed (k)) return true;                 // undo and redo, wherever the focus is
    if (k == juce::KeyPress::escapeKey && overlay != Overlay::none) { setOverlay (Overlay::none); return true; }
    if (k == juce::KeyPress::escapeKey && firstSteps != nullptr)    { firstSteps.reset(); return true; }
    if (c >= '1' && c <= '9' && (int) (c - '1') < workspace.getNumPages()) { workspace.setPage ((int) (c - '1')); syncTabs(); return true; }

    switch (c)
    {
        case 'a':
        case '+': workspace.showAddMenu (&topBar.addButton); return true;
        case 'l': workspace.showPageMenu (&topBar.pageButton); return true;
        case 'f': proc.analyzer.frozen = ! proc.analyzer.frozen; topBar.freezeButton.setToggleState (proc.analyzer.frozen, juce::dontSendNotification); return true;
        case 'r': proc.engine.requestReset(); return true;
        case 'm': proc.setMiniBarVisible (! proc.isMiniBarVisible()); return true;
        case 'w': showDetachedWindowsMenu (proc, &topBar.windowsButton); return true;
        case 't': setOverlay (overlay == Overlay::theme ? Overlay::none : Overlay::theme); return true;
        case 'g': setOverlay (overlay == Overlay::settings ? Overlay::none : Overlay::settings); return true;
        case 'd': settings.set (id::diag, ! settings.getBool (id::diag)); repaint(); return true;
        case 'h':
        case '?': setOverlay (overlay == Overlay::help ? Overlay::none : Overlay::help); return true;
        default: break;
    }
    return false;
}

} // namespace visualhzr
