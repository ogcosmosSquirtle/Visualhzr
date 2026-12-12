#include "PluginEditor.h"

namespace luma
{
using suite::Role;

LumaEditor::LumaEditor (LumaProcessor& p)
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
        addAndMakeVisible (b);
    }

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
    if (! suiteSettings.getBoolValue ("lumaGuideSeen", false))
    {
        suiteSettings.setValue ("lumaGuideSeen", true);
        suiteSettings.saveIfNeeded();
        setOverlay (Overlay::help);
    }
}

LumaEditor::~LumaEditor()
{
    settings.tree.removeListener (this);
    cancelPendingUpdate();
    setLookAndFeel (nullptr);
}

//==============================================================================
void LumaEditor::onFrame()
{
    auto& an = proc.analyzer;

    // cheap check every vblank so we wake up instantly on signal
    const bool standbyAllowed = settings.getBool (id::standby);
    an.tick();
    const bool standby = standbyAllowed && an.isStandby();

    ++frameIndex;
    const auto divider = standby ? 6u : (settings.getInt (id::fps) <= 30 ? 2u : 1u);
    if (! (standby != wasStandby) && (frameIndex % divider) != 0) return;
    wasStandby = standby;

    for (auto& d : displays)
        if (d != nullptr && d->isVisible()) d->frame();

    levels.repaint();
    for (auto* b : blocks) b->repaint();
    statusBar.repaint();
    topBar.repaint (topBar.getLocalBounds().withTrimmedLeft (topBar.getWidth() - 360));

    if (topBar.miniButton.getToggleState() != proc.isMiniBarVisible())
        topBar.miniButton.setToggleState (proc.isMiniBarVisible(), juce::dontSendNotification);
}

//==============================================================================
void LumaEditor::syncDisplays()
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

void LumaEditor::setFocusSlot (int slot)
{
    if (! settings.getBool (id::split)) slot = 0;
    if (settings.getInt (id::focus) != slot) settings.set (id::focus, slot);
}

void LumaEditor::showView (ViewType v)
{
    const auto slot = settings.getBool (id::split) ? settings.getInt (id::focus) : 0;
    settings.set (slot == 0 ? id::viewA : id::viewB, (int) v);
}

void LumaEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop)
{
    if (prop == id::viewA || prop == id::viewB || prop == id::split || prop == id::focus)
        triggerAsyncUpdate();   // never destroy a display from inside its own callback
    if (settingsPanel != nullptr && prop != id::width && prop != id::height)
        settingsPanel->syncFromSettings();
}

void LumaEditor::handleAsyncUpdate()
{
    syncDisplays();
}

//==============================================================================
void LumaEditor::setOverlay (Overlay o)
{
    overlay = o;
    themeEditor.reset();
    settingsPanel.reset();
    help.reset();

    switch (o)
    {
        case Overlay::theme:
            themeEditor = std::make_unique<suite::ThemeEditor>();
            themeEditor->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<LumaEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
            addAndMakeVisible (*themeEditor);
            break;
        case Overlay::settings:
            settingsPanel = std::make_unique<SettingsPanel> (proc);
            settingsPanel->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<LumaEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
            addAndMakeVisible (*settingsPanel);
            break;
        case Overlay::help:
            help = std::make_unique<HelpOverlay>();
            help->onClose = [this] { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<LumaEditor> (this)] { if (sp) sp->setOverlay (Overlay::none); }); };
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

void LumaEditor::layoutOverlay()
{
    auto r = getLocalBounds().withTrimmedTop (topBar.getHeight());
    if (themeEditor)   themeEditor->setBounds (r.removeFromRight (juce::jmin (suite::ThemeEditor::preferredWidth + 6, getWidth() / 2 + 60)));
    if (settingsPanel) settingsPanel->setBounds (r.removeFromRight (juce::jmin (SettingsPanel::preferredWidth + 6, getWidth() / 2 + 60)));
    if (help)          help->setBounds (getLocalBounds());
}

//==============================================================================
void LumaEditor::paint (juce::Graphics& g)
{
    suite::draw::chassis (g, getLocalBounds().toFloat(), theme());
}

void LumaEditor::resized()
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

    const auto blockH = juce::jlimit (58, 96, (int) ((float) r.getHeight() * 0.2f));
    auto blockRow = r.removeFromBottom (blockH);
    r.removeFromBottom (8);

    const int gap = 8;
    const int bw = (blockRow.getWidth() - gap * 5) / 6;
    for (int i = 0; i < blocks.size(); ++i)
    {
        blocks[i]->setBounds (i == 5 ? blockRow : blockRow.removeFromLeft (bw));
        blockRow.removeFromLeft (gap);
    }

    const auto levelsW = juce::jlimit (96, 132, (int) ((float) getWidth() * 0.12f));
    levels.setBounds (r.removeFromRight (levelsW));
    r.removeFromRight (gap);

    if (displays[1] != nullptr)
    {
        auto left = r.removeFromLeft ((r.getWidth() - gap) / 2);
        r.removeFromLeft (gap);
        if (displays[0]) displays[0]->setBounds (left);
        displays[1]->setBounds (r);
    }
    else if (displays[0])
        displays[0]->setBounds (r);

    if (overlay != Overlay::none) layoutOverlay();
}

//==============================================================================
bool LumaEditor::keyPressed (const juce::KeyPress& k)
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
        case 'h':
        case '?': setOverlay (overlay == Overlay::help ? Overlay::none : Overlay::help); return true;
        default: break;
    }
    return false;
}

} // namespace luma
