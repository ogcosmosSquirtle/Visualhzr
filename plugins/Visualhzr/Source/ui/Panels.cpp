#include "Panels.h"

namespace visualhzr
{
using suite::Role;

//==============================================================================
//  TOP BAR
//==============================================================================
TopBar::TopBar (VisualhzrProcessor& p) : rec (p), proc (p)
{
    addAndMakeVisible (rec);
    rec.onSizeChanged = [this] { resized(); };
    tabs.setShowShortcuts (false);
    tabs.setShortItems ({ "Ovw", "Mst", "Ster", "Spec", "All", "Free" });
    addAndMakeVisible (tabs);
    for (auto* b : { &addButton, &pageButton, &freezeButton, &windowsButton, &miniButton, &themeButton, &settingsButton, &helpButton })
        addAndMakeVisible (b);
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    r.removeFromLeft (166);                     // logo
    const int b = r.getHeight();
    for (auto* btn : { &helpButton, &settingsButton, &themeButton, &miniButton, &windowsButton, &freezeButton, &pageButton, &addButton })
    {
        btn->setBounds (r.removeFromRight (b));
        r.removeFromRight (2);
    }
    const auto rw = rec.getPreferredWidth();
    rec.setBounds (r.removeFromRight (rw).withSizeKeepingCentre (rw, 24));
    r.removeFromRight (8);
    r.removeFromRight (96);                     // signal LED area
    tabs.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 560), r.getHeight()));
}

void TopBar::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();

    g.setColour (t[Role::chassisEdge].withAlpha (0.7f));
    g.fillRect (r.removeFromBottom (1.0f));

    // logo: a beam glyph + wordmark, on a subtle plate so busy theme backgrounds never get in the way
    const auto logoFontForPlate = suite::titleFont (17.5f);
    {
        const auto h = r.getHeight() - 16.0f;
        auto plate = juce::Rectangle<float> (h + 8.0f + suite::textWidth (logoFontForPlate, "VISUALHZR") + 14.0f, h + 6.0f)
                         .withPosition (7.0f, r.getCentreY() - (h + 6.0f) * 0.5f);
        g.setColour (t[Role::screen].withAlpha (t.isLightChassis() ? 0.10f : 0.55f));
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour ((t.isLightChassis() ? t[Role::label] : t[Role::chassisEdge].brighter (0.3f)).withAlpha (0.25f));
        g.drawRoundedRectangle (plate.reduced (0.5f), 6.0f, 1.0f);
    }
    auto logo = getLocalBounds().toFloat().reduced (12.0f, 8.0f).withWidth (154.0f);
    auto glyph = logo.removeFromLeft (logo.getHeight()).reduced (2.0f);
    g.setColour (t[Role::screen]);
    g.fillRoundedRectangle (glyph, 4.0f);
    juce::Path beam;
    for (int i = 0; i <= 24; ++i)
    {
        const auto fx = (float) i / 24.0f;
        const auto x = glyph.getX() + 3.0f + fx * (glyph.getWidth() - 6.0f);
        const auto y = glyph.getCentreY() - std::sin (fx * juce::MathConstants<float>::twoPi * 1.5f) * glyph.getHeight() * 0.28f * (1.0f - fx * 0.4f);
        if (i == 0) beam.startNewSubPath (x, y); else beam.lineTo (x, y);
    }
    auto small = t; small.beamWidth = 1.2f;
    suite::draw::beam (g, beam, t[Role::beam], small);

    logo.removeFromLeft (8.0f);
    // "VISUAL" in the text colour, "HZR" in the brand colour (never orange): the name reads as two parts
    // the wordmark font sits a little high in its box: nudge it down to centre it on the plate
    const auto logoFont = suite::titleFont (17.5f);
    const auto word = logo.translated (0.0f, 1.0f);
    suite::draw::glitchText (g, "VISUAL", word, t[Role::label], logoFont, juce::Justification::centredLeft, t.grit);
    suite::draw::glitchText (g, "HZR", word.withTrimmedLeft (suite::textWidth (logoFont, "VISUAL")), suite::draw::brandColour (t), logoFont,
                             juce::Justification::centredLeft, t.grit);

    // signal LED
    const auto& a = proc.analyzer;
    auto led = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    led.removeFromRight ((float) (7 * (led.getHeight() + 2.0f)) + (float) rec.getPreferredWidth() + 8.0f);
    led = led.removeFromRight (92.0f);
    const bool live = ! a.isStandby();
    const auto col = live ? t[Role::good] : t[Role::labelDim];
    suite::draw::led (g, { led.getX() + 8.0f, led.getCentreY() }, 3.5f, col, live, t);
    suite::draw::label (g, a.meters.hostIdle ? "idle" : (live ? (a.meters.playing ? "playing" : "signal") : "standby"),
                        led.withTrimmedLeft (18.0f), live ? t[Role::label] : t[Role::labelDim], 9.0f);
}

//==============================================================================
//  STATUS BAR
//==============================================================================
StatusBar::StatusBar (VisualhzrProcessor& p) : proc (p) {}

StatusBar::Chips StatusBar::chips() const
{
    Chips c;
    auto r = getLocalBounds().toFloat().reduced (6.0f, 4.0f);
    c.target = r.removeFromRight (juce::jmin (290.0f, r.getWidth() * 0.34f));
    r.removeFromRight (6.0f);
    c.source = r.removeFromRight (getWidth() > 640 ? 178.0f : 120.0f);
    r.removeFromRight (6.0f);
    const bool resetMakesSense = proc.getSource() == VisualhzrProcessor::Source::daw;
    c.reset = r.removeFromRight (resetMakesSense && getWidth() > 860 ? 118.0f : 0.0f);
    return c;
}

static suite::Icon iconFor (VisualhzrProcessor::Source s)
{
    switch (s)
    {
        case VisualhzrProcessor::Source::daw:    return suite::Icon::daw;
        case VisualhzrProcessor::Source::system: return suite::Icon::speaker;
        case VisualhzrProcessor::Source::input:  return suite::Icon::mic;
    }
    return suite::Icon::speaker;
}

void StatusBar::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto& a = proc.analyzer;
    const auto ch = chips();
    const auto source = proc.getSource();
    auto r = getLocalBounds().toFloat();

    g.setColour (t[Role::chassisEdge].withAlpha (0.7f));
    g.fillRect (r.removeFromTop (1.0f));

    auto left = r.reduced (10.0f, 4.0f).withRight (juce::jmin (ch.reset.getWidth() > 0 ? ch.reset.getX() : ch.source.getX(), r.getRight()) - 10.0f);

    juce::Colour dot;
    juce::String title, detail;
    const auto sourceStatus = proc.getSourceStatus();
    const bool captureProblem = source != VisualhzrProcessor::Source::daw && ! sourceStatus.startsWith ("Listening");

    if (auto* al = a.topAlert())
    {
        dot = al->severity >= 2 ? t[Role::bad] : (al->severity == 1 ? t[Role::warn] : t[Role::accent]);
        title = al->title;
        detail = al->detail + (a.alerts.size() > 1 ? "  (+" + juce::String ((int) a.alerts.size() - 1) + ")" : juce::String());
    }
    else if (captureProblem)
    {
        dot = t[Role::warn];
        title = VisualhzrProcessor::sourceName (source);
        detail = sourceStatus;
    }
    else if (a.meters.hostIdle)
    {
        dot = t[Role::labelDim];
        title = "Idle";
        detail = source == VisualhzrProcessor::Source::daw ? "The DAW is not sending audio. Press play: Visualhzr wakes up instantly."
                                                           : "No audio is arriving from the selected source.";
    }
    else if (a.meters.silent)
    {
        dot = t[Role::labelDim];
        title = "Standby";
        detail = source == VisualhzrProcessor::Source::system ? "Nothing is playing on this computer right now."
               : source == VisualhzrProcessor::Source::input  ? "No signal on the audio input."
                                                              : "Waiting for signal. Measurements continue in the background.";
    }
    else
    {
        dot = t[Role::good];
        title = "All good";
        detail = proc.settings.getBool (id::smart) ? "Everything is within your " + proc.settings.targetName() + " target." : "Smart alerts are off.";
    }

    if (hoverZone == 1 && a.topAlert() != nullptr)
    {
        g.setColour (dot.withAlpha (0.12f));
        g.fillRoundedRectangle (left.expanded (4.0f, 2.0f), 4.0f);
    }

    suite::draw::led (g, { left.getX() + 5.0f, left.getCentreY() }, 3.5f, dot, true, t);
    left.removeFromLeft (16.0f);
    g.setFont (suite::labelFont (10.5f, true));
    g.setColour (t[Role::label]);
    const auto tw = suite::textWidth (g.getCurrentFont(), title.toUpperCase()) + 12.0f;
    g.drawText (title.toUpperCase(), left.removeFromLeft (tw), juce::Justification::centredLeft);
    g.setFont (suite::mono (11.0f));
    g.setColour (t[Role::labelDim]);
    g.drawText (detail + (a.topAlert() != nullptr ? "  > inspect" : ""), left, juce::Justification::centredLeft, true);

    // auto-reset chip (only meaningful with a DAW transport)
    if (auto rc = ch.reset; rc.getWidth() > 0)
    {
        const bool on = proc.settings.getBool (id::autoReset);
        g.setColour (hoverZone == 3 ? t[Role::label].withAlpha (0.08f) : juce::Colours::transparentBlack);
        g.fillRoundedRectangle (rc, 4.0f);
        suite::drawIcon (g, suite::Icon::reset, rc.removeFromLeft (rc.getHeight()).reduced (2.0f), on ? t[Role::accent] : t[Role::labelDim], 1.3f);
        suite::draw::label (g, on ? "auto-reset" : "manual reset", rc, on ? t[Role::label] : t[Role::labelDim], 8.5f);
    }

    // source chip: what Visualhzr is listening to
    {
        auto sc = ch.source;
        g.setColour (hoverZone == 4 ? t[Role::accent].withAlpha (0.18f) : t[Role::chassisEdge].withAlpha (0.35f));
        g.fillRoundedRectangle (sc, juce::jmin (t.cornerRadius, sc.getHeight() * 0.5f));
        auto c = sc.reduced (8.0f, 0.0f);
        suite::drawIcon (g, iconFor (source), c.removeFromLeft (c.getHeight()).reduced (1.0f), captureProblem ? t[Role::warn] : t[Role::accent], 1.3f);
        c.removeFromLeft (5.0f);
        suite::draw::label (g, VisualhzrProcessor::sourceName (source) + "  v", c, t[Role::label], 9.0f);
    }

    // target chip
    auto chip = ch.target;
    g.setColour (hoverZone == 2 ? t[Role::accent].withAlpha (0.18f) : t[Role::chassisEdge].withAlpha (0.35f));
    g.fillRoundedRectangle (chip, juce::jmin (t.cornerRadius, chip.getHeight() * 0.5f));
    auto c = chip.reduced (8.0f, 0.0f);
    suite::drawIcon (g, suite::Icon::target, c.removeFromLeft (c.getHeight()).reduced (2.0f), t[Role::accent], 1.3f);
    c.removeFromLeft (6.0f);
    suite::draw::label (g, proc.settings.targetName(), c, t[Role::label], 9.5f);
    g.setFont (suite::mono (10.5f));
    g.setColour (t[Role::labelDim]);
    g.drawText (juce::String (proc.settings.targetLufs(), 0) + " LUFS  " + juce::String (proc.settings.ceiling(), 1) + " dBTP  v",
                c, juce::Justification::centredRight);
}

void StatusBar::mouseMove (const juce::MouseEvent& e)
{
    const auto ch = chips();
    int z = 1;
    if (ch.target.contains (e.position)) z = 2;
    else if (ch.reset.contains (e.position)) z = 3;
    else if (ch.source.contains (e.position)) z = 4;
    setMouseCursor (z == 1 && proc.analyzer.topAlert() == nullptr ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    setTooltip (z == 2 ? "Loudness target: one click to switch platform / standard"
              : z == 3 ? "Reset integrated loudness automatically every time playback starts"
              : z == 4 ? "Source: what Visualhzr listens to. " + proc.getSourceStatus()
                       : "Context: Visualhzr tells you what needs attention. Click to inspect it.");
    if (z != hoverZone) { hoverZone = z; repaint(); }
}

void StatusBar::showSourceMenu()
{
    using Source = VisualhzrProcessor::Source;
    juce::PopupMenu m;
    m.addSectionHeader ("What Visualhzr listens to");

    const auto current = proc.getSource();
    auto add = [&] (Source s, const juce::String& text)
    {
        if (! proc.canUseSource (s) && s != Source::system) return;
        const bool possible = proc.canUseSource (s);
       #if JUCE_MAC
        const juce::String why ("   (needs macOS 14.2 or later; or use a loopback device as Audio input)");
       #else
        const juce::String why ("   (not available on this system yet; use a loopback device as Audio input)");
       #endif
        m.addItem (text + (possible ? juce::String() : why), possible, current == s,
                   [this, s] { proc.settings.set (id::source, (int) s); repaint(); });
    };

    add (Source::daw,    "DAW track  -  the track or bus Visualhzr is inserted on");
    add (Source::system, "System audio  -  everything this computer plays (no microphone)");
    add (Source::input,  "Audio input  -  microphone / interface, never played back");

    m.addSeparator();
    m.addItem (proc.getSourceStatus(), false, false, [] {});
    if (proc.isStandalone())
        m.addItem ("Audio device settings...", [this] { proc.showAudioDeviceSettings(); });

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (chips().source.toNearestInt())));
}

void StatusBar::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mouseWasClicked()) return;
    const auto ch = chips();

    if (ch.target.contains (e.position))
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Loudness target");
        const auto cur = proc.settings.getInt (id::target);
        for (int i = 0; i < (int) targetPresets().size(); ++i)
        {
            const auto& tp = targetPresets()[(size_t) i];
            m.addItem (juce::String (tp.name) + "   " + juce::String (i == (int) targetPresets().size() - 1 ? proc.settings.getFloat (id::customLufs) : tp.lufs, 0) + " LUFS",
                       true, i == cur, [this, i] { proc.settings.set (id::target, i); repaint(); });
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (ch.target.toNearestInt())));
        return;
    }
    if (ch.source.contains (e.position)) { showSourceMenu(); return; }
    if (ch.reset.contains (e.position))
    {
        proc.settings.set (id::autoReset, ! proc.settings.getBool (id::autoReset));
        repaint();
        return;
    }
    if (auto* al = proc.analyzer.topAlert(); al != nullptr && onInspect)
        onInspect (al->inspect);
}

//==============================================================================
//  SETTINGS
//==============================================================================
SettingsPanel::SettingsPanel (VisualhzrProcessor& p) : proc (p)
{
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    for (int i = 0; i < (int) targetPresets().size(); ++i)
        target.addItem (targetPresets()[(size_t) i].name, i + 1);
    target.setTooltip ("Which loudness standard to compare against");
    target.onChange = [this] { proc.settings.set (id::target, target.getSelectedId() - 1); syncFromSettings(); };

    auto setupSlider = [] (juce::Slider& sl, double lo, double hi, double step, const juce::String& suffix)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        sl.setRange (lo, hi, step);
        sl.setTextValueSuffix (suffix);
    };
    setupSlider (customLufs, -30.0, -5.0, 0.5, " LUFS");
    setupSlider (customCeiling, -6.0, 0.0, 0.1, " dBTP");
    customLufs.onValueChange    = [this] { proc.settings.set (id::customLufs, (float) customLufs.getValue()); };
    customCeiling.onValueChange = [this] { proc.settings.set (id::customCeiling, (float) customCeiling.getValue()); };

    autoReset.setTooltip ("Every time you press play in the DAW, the integrated loudness starts fresh");
    smart.setTooltip ("Visualhzr watches peaks, phase, balance and loudness and tells you when something needs attention");
    standby.setTooltip ("Displays sleep after a moment of silence (less CPU) and wake instantly on signal");
    autoReset.onClick = [this] { proc.settings.set (id::autoReset, autoReset.getToggleState()); };
    smart.onClick     = [this] { proc.settings.set (id::smart, smart.getToggleState()); };
    standby.onClick   = [this] { proc.settings.set (id::standby, standby.getToggleState()); };
    peakHold.onClick  = [this] { proc.settings.set (id::peakHold, peakHold.getToggleState()); };

    specMode.setStyle (false);   specMode.onChange   = [this] (int i) { proc.settings.set (id::specMode, i); };
    slope.setStyle (false);      slope.onChange      = [this] (int i) { const float v[] = { 0.0f, 3.0f, 4.5f, 6.0f }; proc.settings.set (id::slope, v[i]); };
    resolution.setStyle (false); resolution.onChange = [this] (int i) { proc.settings.set (id::fftOrder, 11 + i); };
    smoothing.setStyle (false);  smoothing.onChange  = [this] (int i) { proc.settings.set (id::specSmoothing, i); };
    fps.setStyle (false);        fps.onChange        = [this] (int i) { proc.settings.set (id::fps, i == 0 ? 30 : 60); };

    specMode.setTooltip ("Mid: mono sum. L/R: two traces. M/S: mid and side traces");
    slope.setTooltip ("Tilt in dB per octave. 4.5 makes a balanced mix look roughly flat");
    resolution.setTooltip ("FFT size: higher = more detail in the low end, slower response");

    resetMeters.setTooltip ("Reset integrated loudness, LRA, maxima and clip counters (R)");
    resetMeters.onClick = [this] { proc.engine.requestReset(); proc.engine.requestTruePeakReset(); proc.analyzer.clearClips(); proc.analyzer.resetPeakHolds(); };
    defaults.setTooltip ("Restore every setting of this instance to its default");
    defaults.onClick = [this]
    {
        const auto w = proc.settings.get (id::width), h = proc.settings.get (id::height);
        proc.settings.tree.removeAllProperties (nullptr);
        proc.settings.applyDefaults();
        proc.settings.set (id::width, w);
        proc.settings.set (id::height, h);
        syncFromSettings();
    };

    version.setText ("Visualhzr " + VisualhzrProcessor::getVersionString(), juce::dontSendNotification);
    version.setFont (suite::mono (12.0f));
    version.setTooltip ("Include this when you report a bug");
    diag.setTooltip ("Shows frame rate, UI cost, DSP load, host, format and audio settings over the display");
    diag.onClick = [this] { proc.settings.set (id::diag, diag.getToggleState()); if (auto* parent = getParentComponent()) parent->repaint(); };
    copyDiag.setTooltip ("Copies a technical report (version, DAW, format, OS, sample rate, block size, load, settings) to paste into a bug report");
    copyDiag.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (proc.getDiagnostics());
        copyDiag.setButtonText ("COPIED");
        juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<juce::TextButton> (&copyDiag)] { if (sp) sp->setButtonText ("COPY DIAGNOSTICS"); });
    };

    ghostKey.setTooltip ("Shortcut that makes the detached monitors and the mini bar see-through and click-through, "
                         "so you can use what is behind them (works from any app). Click, then press the keys. Right-click: default (Ctrl+Alt+V)");
    ghostNow.setTooltip ("Detached monitors faint and click-through right now (same as the shortcut)");
    ghostNow.onClick = [this] { juce::SharedResourcePointer<GhostMode> g; g->setActive (ghostNow.getToggleState()); };

    rows = {
        { "Target",        &target,        28, "Loudness" },
        { "Custom",        &customLufs,    28, "" },
        { "Ceiling",       &customCeiling, 28, "" },
        { "",              &autoReset,     26, "" },
        { "Channels",      &specMode,      26, "Analyser" },
        { "Slope dB/oct",  &slope,         26, "" },
        { "Resolution",    &resolution,    26, "" },
        { "Smoothing",     &smoothing,     26, "" },
        { "",              &peakHold,      26, "" },
        { "",              &smart,         26, "Behaviour" },
        { "",              &standby,       26, "" },
        { "Frame rate",    &fps,           26, "" },
        { "See-through",   &ghostKey,      28, "Floating windows" },
        { "",              &ghostNow,      26, "" },
        { "",              &resetMeters,   28, "Actions" },
        { "",              &defaults,      28, "" },
        { "",              &version,       22, "About" },
        { "",              &copyDiag,      28, "" },
        { "",              &diag,          26, "" },
    };
    for (auto& r : rows) content.addAndMakeVisible (r.comp);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    addAndMakeVisible (viewport);

    syncFromSettings();
}

void SettingsPanel::syncFromSettings()
{
    auto& s = proc.settings;
    target.setSelectedId (s.getInt (id::target) + 1, juce::dontSendNotification);
    const bool custom = s.getInt (id::target) == (int) targetPresets().size() - 1;
    customLufs.setValue (s.getFloat (id::customLufs), juce::dontSendNotification);
    customCeiling.setValue (s.getFloat (id::customCeiling), juce::dontSendNotification);
    customLufs.setEnabled (custom);
    customCeiling.setEnabled (custom);
    customLufs.setAlpha (custom ? 1.0f : 0.4f);
    customCeiling.setAlpha (custom ? 1.0f : 0.4f);

    autoReset.setToggleState (s.getBool (id::autoReset), juce::dontSendNotification);
    smart.setToggleState (s.getBool (id::smart), juce::dontSendNotification);
    standby.setToggleState (s.getBool (id::standby), juce::dontSendNotification);
    peakHold.setToggleState (s.getBool (id::peakHold), juce::dontSendNotification);
    specMode.setSelected (s.getInt (id::specMode), juce::dontSendNotification);
    const auto sl = s.getFloat (id::slope);
    slope.setSelected (sl < 1.5f ? 0 : (sl < 3.7f ? 1 : (sl < 5.2f ? 2 : 3)), juce::dontSendNotification);
    resolution.setSelected (s.getInt (id::fftOrder) - 11, juce::dontSendNotification);
    smoothing.setSelected (s.getInt (id::specSmoothing), juce::dontSendNotification);
    fps.setSelected (s.getInt (id::fps) <= 30 ? 0 : 1, juce::dontSendNotification);
    diag.setToggleState (s.getBool (id::diag), juce::dontSendNotification);
    {
        juce::SharedResourcePointer<GhostMode> g;
        ghostNow.setToggleState (g->isActive(), juce::dontSendNotification);
        ghostKey.refresh();
    }
    version.setColour (juce::Label::textColourId, theme()[suite::Role::label]);
    repaint();
}

void SettingsPanel::resized()
{
    auto r = getLocalBounds().withTrimmedLeft (6);
    auto header = r.removeFromTop (44);
    closeButton.setBounds (header.removeFromRight (44).reduced (10));
    viewport.setBounds (r);

    const int w = viewport.getMaximumVisibleWidth();
    int y = 4;
    for (auto& row : rows)
    {
        if (row.section.isNotEmpty()) y += 30;
        const int labelW = row.label.isEmpty() ? 0 : 96;
        row.comp->setBounds (14 + labelW, y, w - 28 - labelW, row.height);
        y += row.height + 6;
    }
    content.setSize (w, y + 16);
}

void SettingsPanel::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.25f));
    g.fillRect (r.removeFromLeft (6.0f));
    suite::draw::chassis (g, r, t);
    g.setColour (t[Role::chassisEdge]);
    g.fillRect (r.getX(), r.getY(), 1.0f, r.getHeight());
    suite::draw::label (g, "Settings", r.removeFromTop (44.0f).reduced (14.0f, 0.0f), t[Role::label], 13.0f);
    g.fillRect (r.getX(), r.getY(), r.getWidth(), 1.0f);

    // row labels + section titles are painted relative to the scrolled content
    const auto offset = viewport.getViewPosition();
    const auto top = (float) viewport.getY();
    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (viewport.getBounds());
    for (auto& row : rows)
    {
        const auto b = row.comp->getBounds().toFloat().translated ((float) viewport.getX() - (float) offset.x, top - (float) offset.y);
        if (row.section.isNotEmpty())
            suite::draw::label (g, row.section, juce::Rectangle<float> (20.0f, b.getY() - 26.0f, 200.0f, 20.0f), t[Role::labelDim], 10.0f);
        if (row.label.isNotEmpty())
        {
            g.setColour (t[Role::label]);
            g.setFont (suite::mono (12.0f));
            g.drawText (row.label, juce::Rectangle<float> (20.0f, b.getY(), 92.0f, b.getHeight()), juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
//  HELP
//==============================================================================
HelpOverlay::HelpOverlay()
{
    setWantsKeyboardFocus (true);
}

void HelpOverlay::paint (juce::Graphics& g)
{
    const auto& t = theme();
    g.fillAll (t[Role::screen].withAlpha (0.88f));

    auto r = getLocalBounds().toFloat().withSizeKeepingCentre (juce::jmin (700.0f, (float) getWidth() - 40.0f),
                                                                 juce::jmin (470.0f, (float) getHeight() - 40.0f));
    suite::draw::card (g, r, t, true, t[Role::accent].withAlpha (0.6f));
    r = r.reduced (26.0f, 20.0f);

    {
        auto titleRow = r.removeFromTop (22.0f);
        const auto f = suite::labelFont (14.0f, true);
        suite::draw::label (g, "Visual", titleRow, t[Role::label], 14.0f);
        suite::draw::label (g, "hzr", titleRow.withTrimmedLeft (suite::textWidth (f, "VISUAL")), suite::draw::brandColour (t), 14.0f);
        suite::draw::label (g, "  -  quick guide", titleRow.withTrimmedLeft (suite::textWidth (f, "VISUALHZR")), t[Role::label], 14.0f);
    }
    r.removeFromTop (8.0f);

    const std::pair<const char*, const char*> tips[] = {
        { "Pages",          "The tabs at the top are pages. Each one is a free arrangement of displays and meters (All shows the six displays at once)." },
        { "Move & resize",  "Hover a panel: drag its top edge to move it anywhere, drag any edge or corner to resize. Panels snap to each other." },
        { "Add / remove",   "+ adds displays, level meters and meter blocks. The x on a panel removes it. Right-click a display for its options." },
        { "Detach",         "The arrow on a panel pulls it into its own window: put it anywhere on screen, even on another monitor." },
        { "Source",         "Bottom chip: listen to the DAW track, to everything the computer plays, or to an input. Never played back." },
        { "Always on",      "Measures in the background, even with this window closed. The context line tells you what needs attention." },
    };
    for (auto& [k, v] : tips)
    {
        auto row = r.removeFromTop (36.0f);
        suite::draw::label (g, k, row.removeFromLeft (130.0f), t[Role::accent], 10.0f, juce::Justification::topLeft);
        g.setColour (t[Role::label]);
        g.setFont (suite::mono (12.0f));
        g.drawFittedText (v, row.toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
    }

    r.removeFromTop (4.0f);
    suite::draw::label (g, "Shortcuts", r.removeFromTop (18.0f), t[Role::labelDim], 10.0f);
    g.setFont (suite::mono (12.0f));
    g.setColour (t[Role::label]);
    g.drawFittedText ("1-6 pages    A add panel    L page menu    F freeze    R reset loudness\n"
                      "M mini bar   T theme        G settings     D diagnostics  H this guide",
                      r.removeFromTop (40.0f).toNearestInt(), juce::Justification::topLeft, 2, 1.0f);

    suite::draw::label (g, "click anywhere to start", r.removeFromBottom (14.0f), t[Role::labelDim], 9.0f, juce::Justification::centredRight, false);
}

} // namespace visualhzr
