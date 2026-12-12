#include "PluginEditor.h"

namespace visualhzr
{
using suite::Role;

VisualhzrEditor::VisualhzrEditor (VisualhzrProcessor& p)
    : AudioProcessorEditor (p), proc (p), settings (p.settings),
      topBar (p), statusBar (p), levels (p),
      vblank (this, [this] { onFrame(); })
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);

    addAndMakeVisible (topBar);
    addAndMakeVisible (statusBar);
    addAndMakeVisible (levels);

    for (int i = 0; i < 6; ++i)
    {
        auto* b = blocks.add (new MeterBlock (proc, (MeterBlock::Kind) i));
        b->onInspect = [this] (ViewType v) { showView (v); };
        b->onContextMenu = [this, i] { showBlockMenu (i); };
        addAndMakeVisible (b);
    }
    levels.onContextMenu = [this]
    {
        juce::PopupMenu m;
        m.addItem ("Hide levels panel", [this] { auto l = getLayout(); l.showLevels = false; setLayout (l); });
        m.addItem ("Layout options...", [this] { showLayoutMenu(); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&levels).withMousePosition());
    };

    // draggable dividers: every panel can be resized, per tab
    for (auto* d : { &dividerBlocks, &dividerLevels, &dividerSplit })
        addChildComponent (d);

    dividerBlocks.onMove = [this] (float y)
    {
        auto l = getLayout();
        l.blocks = juce::jlimit (0.08f, 0.6f, ((float) contentArea.getBottom() - y - 4.0f) / (float) juce::jmax (1, contentArea.getHeight()));
        setLayout (l);
    };
    dividerLevels.onMove = [this] (float x)
    {
        auto l = getLayout();
        l.levels = juce::jlimit (0.05f, 0.45f, ((float) mainArea.getRight() - x - 4.0f) / (float) juce::jmax (1, mainArea.getWidth()));
        setLayout (l);
    };
    dividerSplit.onMove = [this] (float x)
    {
        auto l = getLayout();
        l.split = juce::jlimit (0.15f, 0.85f, (x - (float) displayArea.getX() - 4.0f) / (float) juce::jmax (1, displayArea.getWidth() - 8));
        setLayout (l);
    };
    dividerBlocks.onReset = [this] { auto l = getLayout(); l.blocks = Layout().blocks; setLayout (l); };
    dividerLevels.onReset = [this] { auto l = getLayout(); l.levels = Layout().levels; setLayout (l); };
    dividerSplit.onReset  = [this] { auto l = getLayout(); l.split  = Layout().split;  setLayout (l); };

    statusBar.onInspect = [this] (ViewType v) { showView (v); };

    topBar.tabs.onChange = [this] (int i)
    {
        const auto slot = settings.getBool (id::split) ? settings.getInt (id::focus) : 0;
        settings.set (slot == 0 ? id::viewA : id::viewB, i);
    };
    topBar.splitButton.onClick    = [this] { settings.set (id::split, topBar.splitButton.getToggleState()); };
    topBar.freezeButton.onClick   = [this] { proc.analyzer.frozen = topBar.freezeButton.getToggleState(); };
    topBar.miniButton.onClick     = [this] { proc.setMiniBarVisible (topBar.miniButton.getToggleState()); };
    topBar.themeButton.onClick    = [this] { setOverlay (overlay == Overlay::theme ? Overlay::none : Overlay::theme); };
    topBar.settingsButton.onClick = [this] { setOverlay (overlay == Overlay::settings ? Overlay::none : Overlay::settings); };
    topBar.helpButton.onClick     = [this] { setOverlay (overlay == Overlay::help ? Overlay::none : Overlay::help); };
    topBar.layoutButton.onClick   = [this] { showLayoutMenu(); };

    const auto initialW = juce::jlimit (620, 3000, settings.getInt (id::width));
    const auto initialH = juce::jlimit (400, 2000, settings.getInt (id::height));

    settings.tree.addListener (this);
    syncDisplays();

    setResizable (true, true);
    setResizeLimits (620, 400, 3000, 2000);
    setSize (initialW, initialH);
    constructed = true;

    // first run ever (across the whole suite): show the quick guide once
    auto& suiteSettings = themeManager().getSuiteSettings();
    if (! suiteSettings.getBoolValue ("guideSeen", false))
    {
        suiteSettings.setValue ("guideSeen", true);
        suiteSettings.saveIfNeeded();
        setOverlay (Overlay::help);
    }
}

VisualhzrEditor::~VisualhzrEditor()
{
    settings.tree.removeListener (this);
    cancelPendingUpdate();
    setLookAndFeel (nullptr);
}

//==============================================================================
void VisualhzrEditor::onFrame()
{
    auto& an = proc.analyzer;

    // cheap check every vblank (two atomics) so we wake up instantly on signal;
    // the real work only happens on frames that are drawn
    const bool standby = settings.getBool (id::standby) && an.peekStandby();

    ++frameIndex;
    const auto divider = standby ? 6u : (settings.getInt (id::fps) <= 30 ? 2u : 1u);
    if (! (standby != wasStandby) && (frameIndex % divider) != 0) return;
    wasStandby = standby;

    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    an.tick();
    for (auto& d : displays)
        if (d != nullptr && d->isVisible()) d->frame();
    const auto work = (float) (juce::Time::getMillisecondCounterHiRes() - t0);
    workMs += (work - workMs) * 0.1f;

    ++framesCounted;
    if (t0 - fpsWindowStart >= 1000.0)
    {
        measuredFps = (float) (framesCounted * 1000.0 / (t0 - fpsWindowStart));
        framesCounted = 0;
        fpsWindowStart = t0;
    }
    if (settings.getBool (id::diag))
        repaint (diagBounds());

    levels.repaint();
    for (auto* b : blocks) b->repaint();
    statusBar.repaint();
    topBar.repaint (topBar.getLocalBounds().withTrimmedLeft (topBar.getWidth() - 360));

    if (topBar.miniButton.getToggleState() != proc.isMiniBarVisible())
        topBar.miniButton.setToggleState (proc.isMiniBarVisible(), juce::dontSendNotification);
}

//==============================================================================
void VisualhzrEditor::syncDisplays()
{
    const bool split = settings.getBool (id::split);
    const ViewType wanted[2] = { (ViewType) juce::jlimit (0, (int) ViewType::count - 1, settings.getInt (id::viewA)),
                                 (ViewType) juce::jlimit (0, (int) ViewType::count - 1, settings.getInt (id::viewB)) };

    for (int slot = 0; slot < 2; ++slot)
    {
        const bool needed = slot == 0 || split;
        if (! needed) { displays[(size_t) slot].reset(); continue; }

        auto& d = displays[(size_t) slot];
        if (d == nullptr || d->type() != wanted[slot])
        {
            d = createDisplay (wanted[slot], proc);
            d->onFocus  = [this, slot] { setFocusSlot (slot); };
            d->onSwitch = [this, slot] (ViewType v) { settings.set (slot == 0 ? id::viewA : id::viewB, (int) v); };
            addAndMakeVisible (*d);
        }
    }

    const auto focus = split ? settings.getInt (id::focus) : 0;
    for (int slot = 0; slot < 2; ++slot)
        if (auto& d = displays[(size_t) slot])
        {
            d->showFocus = split;
            d->focused = slot == focus;
        }

    topBar.splitButton.setToggleState (split, juce::dontSendNotification);
    topBar.tabs.setSelected ((int) wanted[focus], juce::dontSendNotification);
    resized();
    if (overlay != Overlay::none) layoutOverlay();
}

void VisualhzrEditor::setFocusSlot (int slot)
{
    if (! settings.getBool (id::split)) slot = 0;
    if (settings.getInt (id::focus) != slot) settings.set (id::focus, slot);
}

void VisualhzrEditor::showView (ViewType v)
{
    const auto slot = settings.getBool (id::split) ? settings.getInt (id::focus) : 0;
    settings.set (slot == 0 ? id::viewA : id::viewB, (int) v);
}

void VisualhzrEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop)
{
    if (prop == id::viewA || prop == id::viewB || prop == id::split || prop == id::focus)
        triggerAsyncUpdate();   // never destroy a display from inside its own callback
    if (settingsPanel != nullptr && prop != id::width && prop != id::height)
        settingsPanel->syncFromSettings();
}

void VisualhzrEditor::handleAsyncUpdate()
{
    syncDisplays();   // also re-applies the layout of the newly selected tab
}

//==============================================================================
void VisualhzrEditor::setOverlay (Overlay o)
{
    overlay = o;
    themeEditor.reset();
    settingsPanel.reset();
    help.reset();

    switch (o)
    {
        case Overlay::theme:
            themeEditor = std::make_unique<suite::ThemeEditor>();
            themeEditor->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VisualhzrEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
            addAndMakeVisible (*themeEditor);
            break;
        case Overlay::settings:
            settingsPanel = std::make_unique<SettingsPanel> (proc);
            settingsPanel->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VisualhzrEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
            addAndMakeVisible (*settingsPanel);
            break;
        case Overlay::help:
            help = std::make_unique<HelpOverlay>();
            help->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<VisualhzrEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
            addAndMakeVisible (*help);
            break;
        case Overlay::none:
            break;
    }

    topBar.themeButton.setToggleState (o == Overlay::theme, juce::dontSendNotification);
    topBar.settingsButton.setToggleState (o == Overlay::settings, juce::dontSendNotification);
    topBar.helpButton.setToggleState (o == Overlay::help, juce::dontSendNotification);
    layoutOverlay();
    if (help) help->grabKeyboardFocus();
}

void VisualhzrEditor::layoutOverlay()
{
    auto r = getLocalBounds().withTrimmedTop (topBar.getHeight());
    if (themeEditor)   themeEditor->setBounds (r.removeFromRight (juce::jmin (suite::ThemeEditor::preferredWidth + 6, getWidth() / 2 + 60)));
    if (settingsPanel) settingsPanel->setBounds (r.removeFromRight (juce::jmin (SettingsPanel::preferredWidth + 6, getWidth() / 2 + 60)));
    if (help)          help->setBounds (getLocalBounds());
}

//==============================================================================
void VisualhzrEditor::paint (juce::Graphics& g)
{
    suite::draw::chassis (g, getLocalBounds().toFloat(), theme());
}

juce::Rectangle<int> VisualhzrEditor::diagBounds() const
{
    const auto area = displays[0] != nullptr ? displays[0]->getBounds() : getLocalBounds();
    return { area.getX() + 10, area.getBottom() - 74, juce::jmin (430, area.getWidth() - 20), 64 };
}

void VisualhzrEditor::paintOverChildren (juce::Graphics& g)
{
    if (! settings.getBool (id::diag) || overlay == Overlay::help) return;

    const auto& t = theme();
    auto r = diagBounds().toFloat();
    g.setColour (t[Role::screen].withAlpha (0.88f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (t[Role::accent].withAlpha (0.6f));
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);

    const auto& m = proc.analyzer.meters;
    juce::String l1, l2, l3;
    l1 << "Visualhzr " << VisualhzrProcessor::getVersionString() << "  |  " << juce::AudioProcessor::getWrapperTypeDescription (proc.wrapperType)
       << "  |  " << juce::PluginHostType().getHostDescription();
    l2 << juce::String (proc.getSampleRate() / 1000.0, 1) << " kHz  |  block " << proc.lastBlockSize.load() << " (max " << proc.maxBlockSize.load()
       << ")  |  " << proc.getTotalNumInputChannels() << " ch" << (proc.isNonRealtime() ? "  |  OFFLINE" : "")
       << (m.hostIdle ? "  |  host idle" : "");
    l3 << "UI " << juce::roundToInt (measuredFps) << " fps  |  frame work " << juce::String (workMs, 2) << " ms  |  DSP "
       << juce::String (proc.loadMeasurer.getLoadAsPercentage(), 2) << " %  |  xruns " << proc.loadMeasurer.getXRunCount();

    g.setFont (suite::mono (11.0f));
    g.setColour (t[Role::screenText]);
    auto text = r.reduced (10.0f, 6.0f);
    for (auto* line : { &l1, &l2, &l3 })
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
    r.reduce (10, 8);
    contentArea = r;

    const auto L = getLayout();
    const int gap = 8;

    // --- meter blocks row (only the blocks the user wants)
    const auto mask = settings.getInt (id::blocksMask) & 63;
    const bool blocksVisible = L.showBlocks && mask != 0;
    for (auto* b : blocks) b->setVisible (false);
    dividerBlocks.setVisible (blocksVisible);

    if (blocksVisible)
    {
        const int blockH = juce::jlimit (48, juce::jmax (48, r.getHeight() - 140), juce::roundToInt ((float) r.getHeight() * L.blocks));
        auto blockRow = r.removeFromBottom (blockH);
        dividerBlocks.setBounds (r.getX(), r.getBottom(), r.getWidth(), gap);
        r.removeFromBottom (gap);

        juce::Array<MeterBlock*> shown;
        for (int i = 0; i < blocks.size(); ++i)
            if ((mask >> i) & 1) shown.add (blocks[i]);

        const int n = shown.size();
        const int bw = (blockRow.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
        for (int i = 0; i < n; ++i)
        {
            shown[i]->setBounds (i == n - 1 ? blockRow : blockRow.removeFromLeft (bw));
            shown[i]->setVisible (true);
            blockRow.removeFromLeft (gap);
        }
    }
    mainArea = r;

    // --- levels panel
    levels.setVisible (L.showLevels);
    dividerLevels.setVisible (L.showLevels);
    if (L.showLevels)
    {
        const int lw = juce::jlimit (72, juce::jmax (72, r.getWidth() - 220), juce::roundToInt ((float) r.getWidth() * L.levels));
        levels.setBounds (r.removeFromRight (lw));
        dividerLevels.setBounds (r.getRight() - gap, r.getY(), gap, r.getHeight());
        r.removeFromRight (gap);
    }
    displayArea = r;

    // --- one or two displays
    dividerSplit.setVisible (displays[1] != nullptr);
    if (displays[1] != nullptr)
    {
        const int aw = juce::jlimit (120, juce::jmax (120, r.getWidth() - gap - 120), juce::roundToInt ((float) (r.getWidth() - gap) * L.split));
        auto left = r.removeFromLeft (aw);
        dividerSplit.setBounds (left.getRight(), r.getY(), gap, r.getHeight());
        r.removeFromLeft (gap);
        if (displays[0]) displays[0]->setBounds (left);
        displays[1]->setBounds (r);
    }
    else if (displays[0])
        displays[0]->setBounds (r);

    for (auto* d : { &dividerBlocks, &dividerLevels, &dividerSplit })
        d->toFront (false);

    if (overlay != Overlay::none) layoutOverlay();
}

//==============================================================================
int VisualhzrEditor::layoutSlot() const
{
    return settings.getBool (id::sameLayout) ? (int) ViewType::count
                                             : juce::jlimit (0, (int) ViewType::count - 1, settings.getInt (id::viewA));
}

VisualhzrEditor::Layout VisualhzrEditor::getLayout() const
{
    const auto entries = juce::StringArray::fromTokens (settings.get (id::layouts).toString(), ";", "");
    const auto v = juce::StringArray::fromTokens (entries[layoutSlot()], ",", "");
    Layout l;
    if (v.size() == 5)
    {
        l.levels = juce::jlimit (0.05f, 0.45f, v[0].getFloatValue());
        l.blocks = juce::jlimit (0.08f, 0.6f, v[1].getFloatValue());
        l.split  = juce::jlimit (0.15f, 0.85f, v[2].getFloatValue());
        l.showLevels = v[3].getIntValue() != 0;
        l.showBlocks = v[4].getIntValue() != 0;
    }
    return l;
}

void VisualhzrEditor::setLayout (const Layout& l)
{
    auto entries = juce::StringArray::fromTokens (settings.get (id::layouts).toString(), ";", "");
    while (entries.size() <= (int) ViewType::count) entries.add ({});
    entries.set (layoutSlot(), juce::String (l.levels, 3) + "," + juce::String (l.blocks, 3) + "," + juce::String (l.split, 3)
                                   + "," + juce::String (l.showLevels ? 1 : 0) + "," + juce::String (l.showBlocks ? 1 : 0));
    settings.set (id::layouts, entries.joinIntoString (";"));
    resized();
}

void VisualhzrEditor::showLayoutMenu()
{
    const auto L = getLayout();
    const bool same = settings.getBool (id::sameLayout);
    juce::PopupMenu m;
    m.addSectionHeader (same ? juce::String ("Layout (all tabs)") : "Layout of the " + viewNames()[settings.getInt (id::viewA)] + " tab");
    m.addItem ("Levels panel", true, L.showLevels, [this] { auto l = getLayout(); l.showLevels = ! l.showLevels; setLayout (l); });
    m.addItem ("Meter blocks", true, L.showBlocks, [this] { auto l = getLayout(); l.showBlocks = ! l.showBlocks; setLayout (l); });

    juce::PopupMenu which;
    const auto mask = settings.getInt (id::blocksMask) & 63;
    const char* names[] = { "Momentary", "Short-term", "Integrated", "True peak", "Dynamics", "Correlation" };
    for (int i = 0; i < 6; ++i)
        which.addItem (names[i], true, ((mask >> i) & 1) != 0, [this, i]
        {
            settings.set (id::blocksMask, (settings.getInt (id::blocksMask) & 63) ^ (1 << i));
            resized();
        });
    which.addSeparator();
    which.addItem ("Show all", [this] { settings.set (id::blocksMask, 63); resized(); });
    m.addSubMenu ("Which meter blocks", which);

    m.addSeparator();
    m.addItem ("Same layout for every tab", true, same, [this] { settings.set (id::sameLayout, ! settings.getBool (id::sameLayout)); resized(); });
    m.addItem ("Reset this layout", [this] { setLayout (Layout()); });
    m.addSeparator();
    m.addItem ("Tip: drag the dividers between panels to resize them; double-click a divider to reset it", false, false, [] {});
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&topBar.layoutButton));
}

void VisualhzrEditor::showBlockMenu (int kind)
{
    juce::PopupMenu m;
    m.addItem ("Hide this block", [this, kind]
    {
        const auto mask = (settings.getInt (id::blocksMask) & 63) & ~(1 << kind);
        settings.set (id::blocksMask, mask == 0 ? 63 : mask);
        if (mask == 0) { auto l = getLayout(); l.showBlocks = false; setLayout (l); } else resized();
    });
    m.addItem ("Hide all meter blocks", [this] { auto l = getLayout(); l.showBlocks = false; setLayout (l); });
    m.addItem ("Show all blocks", [this] { settings.set (id::blocksMask, 63); auto l = getLayout(); l.showBlocks = true; setLayout (l); });
    m.addSeparator();
    m.addItem ("Layout options...", [this] { showLayoutMenu(); });
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (blocks[kind]).withMousePosition());
}

//==============================================================================
bool VisualhzrEditor::keyPressed (const juce::KeyPress& k)
{
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());

    if (k == juce::KeyPress::escapeKey && overlay != Overlay::none) { setOverlay (Overlay::none); return true; }
    if (c >= '1' && c <= '6') { showView ((ViewType) (c - '1')); return true; }

    switch (c)
    {
        case 's': settings.set (id::split, ! settings.getBool (id::split)); return true;
        case 'f': proc.analyzer.frozen = ! proc.analyzer.frozen; topBar.freezeButton.setToggleState (proc.analyzer.frozen, juce::dontSendNotification); return true;
        case 'r': proc.engine.requestReset(); return true;
        case 'm': proc.setMiniBarVisible (! proc.isMiniBarVisible()); return true;
        case 't': setOverlay (overlay == Overlay::theme ? Overlay::none : Overlay::theme); return true;
        case 'g': setOverlay (overlay == Overlay::settings ? Overlay::none : Overlay::settings); return true;
        case 'd': settings.set (id::diag, ! settings.getBool (id::diag)); repaint(); return true;
        case 'l': showLayoutMenu(); return true;
        case 'h':
        case '?': setOverlay (overlay == Overlay::help ? Overlay::none : Overlay::help); return true;
        default: break;
    }
    return false;
}

} // namespace visualhzr
