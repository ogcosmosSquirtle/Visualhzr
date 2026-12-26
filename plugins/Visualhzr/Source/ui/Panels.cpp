#include "Panels.h"
#include "GhostMode.h"
#include "Art3D.h"
#include "GraphicsCard.h"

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
    addChildComponent (menuButton);
    addChildComponent (minimiseButton);
    addChildComponent (closeButton);
    closeButton.setWarns();
    menuButton.onClick = [this] { showNames(); };
    rec.setQuiet();
}

void TopBar::setWindow (Window w)
{
    window = std::move (w);
    minimiseButton.onClick = [this] { if (window && window->minimise) window->minimise(); };
    closeButton.onClick    = [this] { if (window && window->close) window->close(); };
    minimiseButton.setVisible (true);
    closeButton.setVisible (true);
    resized();
    repaint();
}

juce::Rectangle<float> TopBar::namePlate() const
{
    const auto r = getLocalBounds().toFloat().withTrimmedBottom (1.0f);
    const auto h = r.getHeight() - 16.0f, arrow = window ? 13.0f : 0.0f;
    return juce::Rectangle<float> ((wordmark ? h + 8.0f + suite::textWidth (suite::titleFont (17.5f), "VISUALHZR") + 14.0f : h + 10.0f) + arrow, h + 6.0f)
               .withPosition (7.0f, r.getCentreY() - (h + 6.0f) * 0.5f);
}

bool TopBar::isGrip (juce::Point<int> p) const
{
    if (! window || ! getLocalBounds().contains (p) || namePlate().contains (p.toFloat())) return false;
    for (auto* c : getChildren()) if (c->isVisible() && c->getBounds().contains (p)) return false;
    return true;
}

void TopBar::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    if (! window) return;
    if (namePlate().contains (e.position))
    {
        juce::PopupMenu m;
        if (window->fillMenu) window->fillMenu (m);
        suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (namePlate().toNearestInt())));
        return;
    }
    // (on Windows the system moves the window itself, and none of this is asked: see StandaloneApp)
    if (auto* top = getTopLevelComponent(); top != nullptr && isGrip (e.getPosition())) { dragging = true; dragger.startDraggingComponent (top, e.getEventRelativeTo (top)); }
}

void TopBar::mouseDrag (const juce::MouseEvent& e)
{
    if (auto* top = getTopLevelComponent(); dragging && top != nullptr) dragger.dragComponent (top, e.getEventRelativeTo (top), nullptr);
}

void TopBar::mouseMove (const juce::MouseEvent& e)
{
    const bool hot = window && namePlate().contains (e.position);
    if (hot == plateHot) return;
    plateHot = hot;
    setMouseCursor (hot ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void TopBar::mouseExit (const juce::MouseEvent&)
{
    if (plateHot) { plateHot = false; repaint(); }
}

void TopBar::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    const int b = r.getHeight();
    const int rw = rec.getPreferredWidth();
    // the page tabs come first, with their names whole.  When the bar is too narrow for everything, this goes, in
    // this order: the word beside the signal light, the wordmark beside its glyph, then the row of icons becomes
    // one menu of names; only then are the tabs abbreviated
    constexpr int sep = 13, grip = 34;           // (grip: an empty part at least, to drag the window by)
    struct Plan { bool word, mark, icons; };
    const Plan plans[] = { { true, true, true }, { false, true, true }, { false, false, true }, { false, true, false }, { false, false, false } };
    const int tabsNeed = juce::roundToInt (std::ceil (tabs.fullWidth())), name = window ? 180 : 166, glyphOnly = b + (window ? 24 : 10), own = window ? 2 * (b + 2) + sep + grip : 0;
    auto othersFor = [&] (const Plan& p)
    {
        const int buttons = p.icons ? 8 * (b + 2) + 2 * sep : 2 * (b + 2) + sep;
        return own + (p.mark ? name : glyphOnly) + 8 + (p.word ? 96 : 20) + rw + 2 + buttons;
    };
    auto plan = plans[4];
    for (auto& p : plans)
        if (othersFor (p) + tabsNeed <= r.getWidth()) { plan = p; break; }
    statusWord = plan.word;
    wordmark = plan.mark;

    r.removeFromLeft (wordmark ? name : glyphOnly);  // logo
    if (window) r.removeFromLeft (grip);
    separators.clear();
    auto place = [&] (suite::IconButton& button) { button.setBounds (r.removeFromRight (b)); r.removeFromRight (2); };
    auto separate = [&] { r.removeFromRight (sep); separators.push_back (r.getRight() + sep / 2); };
    if (window) { place (closeButton); place (minimiseButton); separate(); }
    for (auto* button : { &addButton, &pageButton, &windowsButton, &miniButton, &themeButton, &settingsButton, &helpButton })
        button->setVisible (plan.icons);
    menuButton.setVisible (! plan.icons);
    if (plan.icons)
    {
        // what belongs together stands together: the look and the help | the page and its windows | the sound
        for (auto* button : { &helpButton, &settingsButton, &themeButton }) place (*button);
        separate();
        for (auto* button : { &miniButton, &windowsButton, &pageButton, &addButton }) place (*button);
    }
    else
    {
        place (menuButton);
        for (auto* button : { &addButton, &pageButton, &windowsButton, &miniButton, &themeButton, &settingsButton, &helpButton })
            button->setBounds (menuButton.getBounds());         // (their own menus open from here)
    }
    separate();
    place (freezeButton);
    rec.setBounds (r.removeFromRight (rw).withSizeKeepingCentre (rw, 24));
    r.removeFromRight (8);
    r.removeFromRight (statusWord ? 96 : 20);   // signal LED area
    tabs.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 560), r.getHeight()));
}

void TopBar::showNames()
{
    juce::PopupMenu m;
    auto add = [&m] (const char* name, const char* key, suite::IconButton& button, bool ticked)
    {
        juce::PopupMenu::Item item (name);
        item.shortcutKeyDescription = key;
        item.isTicked = ticked;
        item.action = [safe = juce::Component::SafePointer<suite::IconButton> (&button)] { if (safe != nullptr) safe->triggerClick(); };
        m.addItem (std::move (item));
    };
    add ("Add a display or a meter", "A", addButton, false);
    add ("This page: lock, reset", "L", pageButton, false);
    add ("Detached windows", "W", windowsButton, false);
    add ("Mini bar", "M", miniButton, miniButton.getToggleState());
    m.addSeparator();
    add ("Theme", "T", themeButton, themeButton.getToggleState());
    add ("Settings", "G", settingsButton, settingsButton.getToggleState());
    add ("Guide and shortcuts", "H", helpButton, helpButton.getToggleState());
    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (&menuButton));
}

void TopBar::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat();

    g.setColour (t[Role::chassisEdge].withAlpha (0.7f));
    g.fillRect (r.removeFromBottom (1.0f));
    g.setColour (t[Role::labelDim].withAlpha (0.35f));
    for (auto x : separators) g.fillRect ((float) x, r.getCentreY() - 9.0f, 1.0f, 18.0f);

    // logo: a beam glyph + wordmark, on a subtle plate so busy theme backgrounds never get in the way
    {
        const auto plate = namePlate();
        g.setColour (t[Role::screen].withAlpha (t.isLightChassis() ? 0.10f : 0.55f));
        g.fillRoundedRectangle (plate, 6.0f);
        if (plateHot) { g.setColour (t[Role::label].withAlpha (0.07f)); g.fillRoundedRectangle (plate, 6.0f); }
        g.setColour ((t.isLightChassis() ? t[Role::label] : t[Role::chassisEdge].brighter (0.3f)).withAlpha (plateHot ? 0.6f : 0.25f));
        g.drawRoundedRectangle (plate.reduced (0.5f), 6.0f, 1.0f);
        if (window) suite::drawIcon (g, suite::Icon::chevron, plate.withTrimmedLeft (plate.getWidth() - 15.0f).withSizeKeepingCentre (9.0f, 9.0f).translated (-2.0f, 0.0f), plateHot ? t[Role::label] : t[Role::labelDim], 1.3f);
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
    if (wordmark)
    {
    // "VISUAL" in the text colour, "HZR" in the brand colour (never orange): the name reads as two parts
    // the wordmark font sits a little high in its box: nudge it down to centre it on the plate
    const auto logoFont = suite::titleFont (17.5f);
    const auto word = logo.translated (0.0f, 1.0f);
    suite::draw::glitchText (g, "VISUAL", word, t[Role::label], logoFont, juce::Justification::centredLeft, t.grit);
    suite::draw::glitchText (g, "HZR", word.withTrimmedLeft (suite::textWidth (logoFont, "VISUAL")), suite::draw::brandColour (t), logoFont,
                             juce::Justification::centredLeft, t.grit);
    }

    // signal LED
    const auto& a = proc.analyzer;
    auto led = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    led.setRight ((float) rec.getX() - 8.0f);
    led = led.removeFromRight (statusWord ? 92.0f : 18.0f);
    const bool live = ! a.isStandby();
    const auto col = live ? t[Role::good] : t[Role::labelDim];
    suite::draw::led (g, { led.getX() + 8.0f, led.getCentreY() }, 3.5f, col, live, t);
    if (statusWord)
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
    // with its name in a wide window, only the icon in a narrow one: the sentence on the left needs the room
    const bool resetMakesSense = proc.getSource() == VisualhzrProcessor::Source::daw;
    c.reset = r.removeFromRight (! resetMakesSense || getWidth() < 640 ? 0.0f : (getWidth() >= 1100 ? 118.0f : 26.0f));
    return c;
}

StatusBar::Line StatusBar::line() const
{
    using Source = VisualhzrProcessor::Source;
    const auto& t = theme();
    const auto& a = proc.analyzer;
    const auto source = proc.getSource();
    const auto status = proc.getSourceStatus();
    const auto target = proc.settings.targetName();

    // trouble with the source comes first: every number on the screen depends on it
    if (source != Source::daw && ! status.startsWith ("Listening"))
        return { t[Role::warn], VisualhzrProcessor::sourceName (source), { status, "No sound from it: click here" }, true };
    if (const auto note = proc.getInputNote(); note.isNotEmpty())
        return { t[Role::warn], VisualhzrProcessor::sourceName (source), { note + ": listening to " + proc.getInputDevice() + " instead", note, "Another input: click here" }, true };
    if (auto* al = a.topAlert())
    {
        const auto more = a.alerts.size() > 1 ? "  (+" + juce::String ((int) a.alerts.size() - 1) + ")" : juce::String();
        return { al->severity >= 2 ? t[Role::bad] : (al->severity == 1 ? t[Role::warn] : t[Role::accent]), al->title,
                 { al->detail + more + "  > inspect", al->detail + more, al->brief + more, al->brief } };
    }
    if (source == Source::system && a.isStandby() && status.contains ("no sound yet"))
        return { t[Role::warn], "No sound yet", { status.fromFirstOccurrenceOf ("no sound yet. ", false, true), "Playing something? Click here" }, true };
    if (a.meters.hostIdle)
        return source == Source::daw
                 ? Line { t[Role::labelDim], "Idle", { "The DAW is not sending audio. Press play: Visualhzr wakes up instantly.", "Press play in the DAW." } }
                 : Line { t[Role::labelDim], "Idle", { "No audio is arriving from the selected source.", "No audio is arriving." } };
    if (a.meters.silent)
        return { t[Role::labelDim], "Standby",
                 source == Source::system ? juce::StringArray { "Nothing is playing on this computer right now.", "Nothing is playing." }
               : source == Source::input  ? juce::StringArray { "No sound on the audio input.", "No sound on the input." }
                                          : juce::StringArray { "Waiting for sound. Measurements continue in the background.", "Waiting for sound." } };
    if (! proc.settings.getBool (id::smart))
        return { t[Role::good], "Signal", { "Smart alerts are off (Settings, G).", "Alerts are off." } };
    if (! a.hasVerdict())
    {
        // too early to say whether it is within the target: say so instead of "all good"
        const auto left = juce::String (juce::jmax (1, juce::roundToInt (std::ceil (VisualAnalyzer::verdictSeconds - a.meters.soundSeconds))));
        if (a.meters.soundSeconds >= VisualAnalyzer::verdictSeconds)
            return { t[Role::labelDim], "Very quiet", { "Too quiet to compare with " + target + " (below -70 LUFS).", "Below -70 LUFS." } };
        return { t[Role::labelDim], "Measuring", { "Comparing with " + target + " needs " + left + " more seconds of sound.", left + " more seconds of sound..." } };
    }
    return { t[Role::good], "All good", { "Everything is within your " + target + " target.", "Within your " + target + " target.", "Within " + target + "." } };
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

    const auto now = line();
    if (hoverZone == 1 && (a.topAlert() != nullptr || now.sourceProblem))
    {
        g.setColour (now.dot.withAlpha (0.12f));
        g.fillRoundedRectangle (left.expanded (4.0f, 2.0f), 4.0f);
    }

    suite::draw::led (g, { left.getX() + 5.0f, left.getCentreY() }, 3.5f, now.dot, true, t);
    left.removeFromLeft (16.0f);
    g.setFont (suite::labelFont (11.0f, true));
    g.setColour (t[Role::label]);
    const auto titleText = suite::draw::capitals (now.title);
    const auto tw = suite::textWidth (g.getCurrentFont(), titleText) + 12.0f;
    g.drawText (titleText, left.removeFromLeft (tw), juce::Justification::centredLeft);
    {
        // the most complete wording that fits on one line; if none does, the full one on two small lines
        const auto font = suite::mono (12.0f), small = suite::mono (10.5f);
        g.setColour (t.figures());
        const juce::String* text = nullptr;
        for (auto& w : now.wordings)
            if (suite::textWidth (font, w) <= left.getWidth()) { text = &w; break; }
        const auto& full = now.wordings[0];
        if (text != nullptr && (text == &now.wordings.getReference (0) || ! now.sourceProblem))
        {
            g.setFont (font);
            g.drawText (*text, left, juce::Justification::centredLeft, true);
        }
        else if (suite::textWidth (small, full) <= left.getWidth() * 1.85f)
        {
            g.setFont (small);
            g.drawFittedText (full, left.expanded (0.0f, 2.0f).toNearestInt(), juce::Justification::centredLeft, 2, 1.0f);
        }
        else
        {
            g.setFont (font);
            g.drawText (text != nullptr ? *text : now.wordings[now.wordings.size() - 1], left, juce::Justification::centredLeft, true);
        }
    }

    // auto-reset chip (only meaningful with a DAW transport)
    if (auto rc = ch.reset; rc.getWidth() > 0)
    {
        const bool on = proc.settings.getBool (id::autoReset);
        g.setColour (hoverZone == 3 ? t[Role::label].withAlpha (0.08f) : juce::Colours::transparentBlack);
        g.fillRoundedRectangle (rc, 4.0f);
        suite::drawIcon (g, suite::Icon::reset, rc.removeFromLeft (rc.getHeight()).reduced (2.0f), on ? t[Role::accent] : t[Role::labelDim], 1.3f);
        if (rc.getWidth() > 40.0f)
            suite::draw::label (g, on ? "auto-reset" : "manual reset", rc, on ? t[Role::label] : t[Role::labelDim], 10.0f);
    }

    // the chips' own surface: their text is made readable on it
    const auto chipColour = [&] (bool hovered) { return hovered ? t[Role::accent].withAlpha (0.18f) : t[Role::chassisEdge].withAlpha (0.35f); };
    const auto chipText = [&] (juce::Colour c, bool hovered, float ratio) { return suite::draw::readable (c, t.bodySeen.overlaidWith (chipColour (hovered)), ratio); };

    // source chip: what Visualhzr is listening to
    {
        auto sc = ch.source;
        const bool captureProblem = now.sourceProblem;
        g.setColour (chipColour (hoverZone == 4));
        g.fillRoundedRectangle (sc, juce::jmin (t.cornerRadius, sc.getHeight() * 0.5f));
        auto c = sc.reduced (8.0f, 0.0f);
        suite::drawIcon (g, iconFor (source), c.removeFromLeft (c.getHeight()).reduced (1.0f), captureProblem ? t[Role::warn] : t[Role::accent], 1.3f);
        c.removeFromLeft (5.0f);
        const auto name = VisualhzrProcessor::sourceName (source);
        const auto col = chipText (t[Role::label], hoverZone == 4, 6.0f);
        suite::draw::label (g, name, c, col, 10.5f);
        c.removeFromLeft (suite::textWidth (suite::labelFont (10.5f, true), suite::draw::capitals (name)) + 5.0f);
        if (c.getWidth() >= 9.0f) suite::drawIcon (g, suite::Icon::chevron, c.removeFromLeft (12.0f), col, 1.4f);
    }

    // target chip
    auto chip = ch.target;
    g.setColour (chipColour (hoverZone == 2));
    g.fillRoundedRectangle (chip, juce::jmin (t.cornerRadius, chip.getHeight() * 0.5f));
    auto c = chip.reduced (8.0f, 0.0f);
    suite::drawIcon (g, suite::Icon::target, c.removeFromLeft (c.getHeight()).reduced (2.0f), t[Role::accent], 1.3f);
    c.removeFromLeft (6.0f);
    suite::draw::label (g, proc.settings.targetName(), c, chipText (t[Role::label], hoverZone == 2, 6.0f), 10.5f);
    // its numbers on the right, as many as fit beside the name
    const auto numbers = suite::mono (11.0f);
    const float room = c.getWidth() - suite::textWidth (suite::labelFont (10.5f), suite::draw::capitals (proc.settings.targetName())) - 26.0f;
    const auto loud = juce::String (proc.settings.targetLufs(), 0) + " LUFS";
    g.setFont (numbers);
    g.setColour (chipText (t[Role::labelDim], hoverZone == 2, 7.5f));
    suite::drawIcon (g, suite::Icon::chevron, c.removeFromRight (12.0f), chipText (t[Role::label], hoverZone == 2, 6.0f), 1.4f);
    c.removeFromRight (4.0f);
    g.setColour (chipText (t[Role::labelDim], hoverZone == 2, 7.5f));
    for (auto& text : { loud + "  " + juce::String (proc.settings.ceiling(), 1) + " dBTP", loud })
        if (suite::textWidth (numbers, text) <= room)
        {
            g.drawText (text, c, juce::Justification::centredRight, false);
            break;
        }
}

void StatusBar::mouseMove (const juce::MouseEvent& e)
{
    const auto ch = chips();
    int z = 1;
    if (ch.target.contains (e.position)) z = 2;
    else if (ch.reset.contains (e.position)) z = 3;
    else if (ch.source.contains (e.position)) z = 4;
    const auto now = line();
    const bool inspect = ! now.sourceProblem && proc.analyzer.topAlert() != nullptr;
    setMouseCursor (z == 1 && ! inspect && ! now.sourceProblem ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    // the whole sentence, however narrow the window is
    setTooltip (z == 2 ? "Loudness target: one click to switch platform / standard"
              : z == 3 ? juce::String (proc.settings.getBool (id::autoReset) ? "Auto-reset is on" : "Auto-reset is off") + ": integrated loudness starts again every time playback starts. Click to switch"
              : z == 4 ? "Source: what Visualhzr listens to. " + proc.getSourceStatus()
                       : now.title + ": " + now.wordings[0].upToFirstOccurrenceOf ("  > ", false, false)
                           + (inspect ? "\nClick to inspect it." : (now.sourceProblem ? "\nClick to choose the source." : "")));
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

    // which input: one click listens to it
    if (proc.canUseSource (Source::input))
    {
        juce::PopupMenu inputs;
        const auto devices = proc.getInputDevices();
        const auto chosen = proc.getInputDevice();
        for (auto& name : devices)
            inputs.addItem (name, true, current == Source::input && name == chosen, [this, name] { proc.useInputDevice (name); repaint(); });
        if (devices.isEmpty())
            inputs.addItem ("No microphone or interface found", false, false, [] {});
        if (const auto missing = proc.getChosenInput(); missing.isNotEmpty() && ! devices.contains (missing))
            inputs.addItem (missing + "   (not connected: Visualhzr goes back to it when it is)", false, false, [] {});
        if (current == Source::input)
        {
            inputs.addSeparator();
            inputs.addItem ("Channels and sample rate...", [this] { proc.showInputSettings(); });
        }
        m.addSubMenu ("Choose the input", inputs);
    }

    m.addSeparator();
    const auto status = proc.getSourceStatus();
    m.addItem (status.contains (" - no sound yet") ? status.upToFirstOccurrenceOf (" - no sound yet", true, false) : status, false, false, [] {});
    if (line().sourceProblem && VisualhzrProcessor::privacySettings (current).isNotEmpty())
        m.addItem ("Open the system's privacy settings...", [current] { juce::Process::openDocument (VisualhzrProcessor::privacySettings (current), {}); });

    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (chips().source.toNearestInt())));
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
        suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (ch.target.toNearestInt())));
        return;
    }
    if (ch.source.contains (e.position)) { showSourceMenu(); return; }
    if (ch.reset.contains (e.position))
    {
        proc.settings.set (id::autoReset, ! proc.settings.getBool (id::autoReset));
        repaint();
        return;
    }
    if (line().sourceProblem)
        showSourceMenu();
    else if (auto* al = proc.analyzer.topAlert())
    {
        if (onInspect) onInspect (al->inspect);
    }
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
        sl.setScrollWheelEnabled (false);               // (the wheel scrolls the settings: over a slider it changed the target)
    };
    setupSlider (customLufs, -30.0, -5.0, 0.5, " LUFS");
    setupSlider (customCeiling, -6.0, 0.0, 0.1, " dBTP");
    customLufs.onValueChange    = [this] { proc.settings.set (id::customLufs, (float) customLufs.getValue()); };
    customCeiling.onValueChange = [this] { proc.settings.set (id::customCeiling, (float) customCeiling.getValue()); };

    autoReset.setTooltip ("Every time you press play in the DAW, the integrated loudness starts fresh");
    smart.setTooltip ("Visualhzr watches peaks, phase, balance and loudness and tells you when something needs attention");
    standby.setTooltip ("Without sound the meters rest (less CPU) and wake with the first sound; the pictures keep moving");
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
    art3d.setTooltip ("The Art of some themes drawn in 3D by the graphics card, with more detail and less work for the processor. "
                      "If the card cannot keep up, the scene goes back to its basic version on its own. Remembered on this computer");
    art3d.onClick = [this] { Art3D::enable (art3d.getToggleState()); syncArt3D(); };
    art3dThemes.setTooltip ("Which themes: Night Drive, OG Towers, Hyperdrive and Fighter Jet to begin with; the 3D versions of Carbon, Lab Cream, Dusk and Rust can be tried here");
    art3dThemes.onClick = [this]
    {
        juce::PopupMenu m;
        for (int w = 0; w < Art3D::numWorlds; ++w)
            m.addItem (Art3D::name (w), true, Art3D::chosen (w), [this, w] { Art3D::choose (w, ! Art3D::chosen (w)); syncArt3D(); });
        suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (&art3dThemes));
    };
    gpuCard.setTooltip ("Which graphics card draws it. Automatic: the one the screen is on. The stronger card of a laptop uses more battery. Remembered on this computer");
    gpuCard.addItem (GraphicsCard::automatic(), 1);
    for (auto& name : GraphicsCard::list()) gpuCard.addItem (name, gpuCard.getNumItems() + 1);
    gpuCard.onChange = [this] { const int i = gpuCard.getSelectedId() - 2; GraphicsCard::choose (i >= 0 ? GraphicsCard::list()[i] : juce::String()); Art3D::tooSlowAt (0.0f); };      // (another card: tried again)
    copyDiag.setTooltip ("Copies a technical report (version, DAW, format, OS, sample rate, block size, load, settings) to paste into a bug report");
    copyDiag.onClick = [this]
    {
        juce::SystemClipboard::copyTextToClipboard (proc.getDiagnostics());
        copyDiag.setButtonText ("COPIED");
        juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<juce::TextButton> (&copyDiag)] { if (sp) sp->setButtonText ("COPY DIAGNOSTICS"); });
    };

    ghostKey.setTooltip ("Shortcut that makes the detached monitors and the mini bar see-through and click-through, "
                         "so you can use what is behind them (works from any app). Click, then press the keys. Right-click: default (Ctrl+Alt+V). \"In use\": another program has these keys, choose others");
    ghostNow.setTooltip ("Detached monitors faint and click-through right now (same as the shortcut)");
    ghostNow.onClick = [this] { juce::SharedResourcePointer<GhostMode> g; g->setActive (ghostNow.getToggleState()); };
    setupSlider (ghostClearness, GhostMode::least, GhostMode::most, 1.0, " %");
    ghostClearness.setDoubleClickReturnValue (true, GhostMode::usual);
    ghostClearness.setTooltip ("How much of what is behind them shows through the floating windows in see-through mode: they show it while you drag. "
                               "Double-click: 70 %. Remembered on this computer");
    ghostClearness.onValueChange = [this] { juce::SharedResourcePointer<GhostMode> g; g->setClearness (juce::roundToInt (ghostClearness.getValue())); };
    ghostClearness.onDragStart   = [] { juce::SharedResourcePointer<GhostMode> g; g->setTrying (true); };
    ghostClearness.onDragEnd     = [] { juce::SharedResourcePointer<GhostMode> g; g->setTrying (false); };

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
        { "Transparency",  &ghostClearness, 28, "" },
        { "",              &ghostNow,      26, "" },
        { "",              &art3d,         26, "3D" },
        { "Themes",        &art3dThemes,   28, "" },
        { "Card",          &gpuCard,       28, "" },
        { "",              &resetMeters,   28, "Actions" },
        { "",              &defaults,      28, "" },
        { "",              &version,       22, "About" },
        { "",              &copyDiag,      28, "" },
        { "",              &diag,          26, "" },
    };
    if (GraphicsCard::list().size() < 2) std::erase_if (rows, [this] (const Row& r) { return r.comp == &gpuCard; });
    for (auto& r : rows) content.addAndMakeVisible (r.comp);

    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollBarThickness (6);
    addAndMakeVisible (viewport);

    syncFromSettings();
}

void SettingsPanel::syncArt3D()
{
    const bool on = Art3D::enabled();
    art3d.setToggleState (on, juce::dontSendNotification);
    art3d.setButtonText (Art3D::note().isEmpty() ? "3D Art (graphics card)" : "3D Art (off: a driver closed the program)");
    art3dThemes.setButtonText (juce::String (Art3D::numChosen()) + " OF " + juce::String (Art3D::numWorlds));
    art3dThemes.setEnabled (on);
    gpuCard.setEnabled (on);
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
    syncArt3D();
    gpuCard.setSelectedId (GraphicsCard::list().indexOf (GraphicsCard::chosen()) + 2, juce::dontSendNotification);
    {
        juce::SharedResourcePointer<GhostMode> g;
        ghostNow.setToggleState (g->isActive(), juce::dontSendNotification);
        ghostKey.refresh();
        ghostClearness.setValue (g->getClearness(), juce::dontSendNotification);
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
    body.draw (g, r, t, *this);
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
//  FIRST STEPS
//==============================================================================
/** Text wrapped to a width: laid out once to know its height, then drawn. */
static juce::TextLayout wrapped (const juce::String& text, const juce::Font& f, juce::Colour c, float width)
{
    juce::AttributedString a;
    a.append (text, f, c);
    a.setWordWrap (juce::AttributedString::byWord);
    juce::TextLayout l;
    l.createLayout (a, width);
    return l;
}

juce::String FirstSteps::advice() const
{
    using Source = VisualhzrProcessor::Source;
    if (soundMs > 0.0) return "The displays follow what you hear. There is nothing else to set up.";
    const auto source = proc.getSource();
    if (source == Source::daw) return "Press play in the DAW: Visualhzr shows the track it sits on.";
    if (! proc.getSourceStatus().startsWith ("Listening")) return "There is no sound source yet: choose one right below.";
    return source == Source::system ? "Any song or video will do: Visualhzr listens to everything this computer plays."
                                    : "Make some noise: Visualhzr is listening to the audio input.";
}

FirstSteps::Texts FirstSteps::texts (float width) const
{
    const auto& t = theme();
    const auto inner = suite::draw::cardInner (juce::Rectangle<float> (width, 200.0f), t);
    const float w = inner.getWidth() - 2.0f * padX;
    const std::pair<suite::Icon, const char*> pointers[] = {
        { suite::Icon::speaker, "Wrong sound, or none? The button right below chooses what it listens to." },
        { suite::Icon::popout,  "Mouse over a display: drag its top edge to move it, or pull it out into its own window." },
        { suite::Icon::palette, "Themes, settings and the guide (H) are at the top right." },
    };
    Texts r;
    r.say = wrapped (advice(), suite::mono (14.0f), t[Role::label], w);
    r.height = 200.0f - inner.getHeight() + 2.0f * padY + 23.0f + r.say.getHeight() + 9.0f;
    for (auto& [icon, text] : pointers)
    {
        r.pointers.emplace_back (icon, wrapped (text, suite::mono (13.0f), t[Role::labelDim], w - 26.0f));
        r.height += juce::jmax (16.0f, r.pointers.back().second.getHeight()) + 6.0f;
    }
    return r;
}

void FirstSteps::place (juce::Rectangle<int> areaToUse, juce::Rectangle<int> sourceChip)
{
    area = areaToUse;
    chip = sourceChip;
    const int w = juce::jmin (490, area.getWidth() - 24);
    const int h = juce::jmin (juce::roundToInt (std::ceil (texts ((float) w - 2.0f).height + arrowH + 2.0f)), area.getHeight() - 8);
    const int x = juce::jlimit (area.getX() + 12, juce::jmax (area.getX() + 12, area.getRight() - 12 - w), chip.getCentreX() - w / 2);
    setBounds (x, area.getBottom() - h, w, h);
    repaint();
}

void FirstSteps::tick()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto dt = lastMs > 0.0 ? juce::jlimit (0.0, 1000.0, now - lastMs) : 0.0;
    lastMs = now;
    // sound = what the loudness meter counts as sound (above its -70 LUFS gate); "not in standby" is also true
    // in the first moments of silence, and the card said that sound was coming in when none was
    if (proc.analyzer.meters.soundSeconds > measured) soundMs += dt;
    measured = proc.analyzer.meters.soundSeconds;
    if (const auto say = advice(); say != said)              // another sentence, maybe a line longer or shorter
    {
        said = say;
        place (area, chip);
    }
    if (soundMs > 15000.0 && onClose) onClose();          // it works, and it has had the time to be read
}

void FirstSteps::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat();
    const auto card = r.withTrimmedBottom (arrowH).reduced (1.0f);
    const auto edge = suite::draw::readable (t[Role::accent], t.bodySeen, 2.0f);

    // the arrow to the source chip, under the card
    juce::Path arrow;
    const float ax = juce::jlimit (card.getX() + 24.0f, card.getRight() - 24.0f, (float) (chip.getCentreX() - getX()));
    arrow.addTriangle (ax - 11.0f, card.getBottom() - 1.0f, ax + 11.0f, card.getBottom() - 1.0f, ax, r.getBottom());
    g.setColour (edge);
    g.fillPath (arrow);
    suite::draw::card (g, card, t, true, edge);

    auto c = suite::draw::cardInner (card, t).reduced (padX, padY);
    const auto text = texts (card.getWidth());
    const bool hearing = soundMs > 0.0;
    auto title = c.removeFromTop (20.0f);
    suite::draw::led (g, { title.getX() + 5.0f, title.getCentreY() }, 4.0f, hearing ? t[Role::good] : t[Role::accent], true, t);
    suite::draw::label (g, hearing ? "sound is coming in" : "play something", title.withTrimmedLeft (18.0f), t[Role::label], 15.0f);
    suite::draw::label (g, "click to close", title, t[Role::labelDim], 10.0f, juce::Justification::centredRight, false);

    c.removeFromTop (3.0f);
    text.say.draw (g, c.removeFromTop (text.say.getHeight() + 9.0f));
    for (auto& [icon, l] : text.pointers)
    {
        if (l.getHeight() > c.getHeight() + 1.0f) break;         // a very small window: the first ones matter most
        auto row = c.removeFromTop (juce::jmax (16.0f, l.getHeight()) + 6.0f);
        suite::drawIcon (g, icon, row.removeFromLeft (18.0f).withHeight (18.0f).translated (0.0f, -1.0f), suite::draw::readable (t[Role::accent], t.cardSeen, 3.0f), 1.4f);
        row.removeFromLeft (8.0f);
        l.draw (g, row);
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

    const auto seeThrough = juce::SharedResourcePointer<GhostMode>()->getKey().getTextDescription();
    const std::pair<juce::String, juce::String> tips[] = {
        { "Sound source",   "The button at the bottom: the DAW track, everything the computer plays, or a microphone. It is never played back." },
        { "Pages",          "The tabs at the top. Each is a free arrangement of displays and meters; All shows the eight displays at once." },
        { "Arrange",        "Mouse over a panel: drag its top edge to move it, any edge or corner to resize it. A adds one, x removes it." },
        { "Options",        "Right-click a display for its options: ranges, speeds, channels, what it shows." },
        { "Own window",     "The arrow on a panel pulls it out into a window of its own, on any screen. x puts it back." },
        { "Join windows",   "Bring two windows together: they hold on to each other, move and resize as one. Shift+drag takes one out." },
        { "Line them up",   "W puts them all in a row along the top or in a column at a side, and keeps sets of them." },
        { "Pin",            "The pin in a window's header keeps it above the other apps." },
        { "See-through",    seeThrough + " makes the windows faint and lets clicks through to what is behind. Again: back to normal. The keys can be changed in the settings (G)." },
        { "Record",         "REC keeps what is being heard as a clip, ready to be dragged into the DAW." },
    };
    const juce::String shortcuts[] = { "1-6 pages", "W windows", "T theme", "G settings", "F freeze", "R reset loudness", "M mini bar", "A add panel", "L page menu", "D diagnostics", "H this guide" };

    const auto window = getLocalBounds().toFloat();
    const float w = juce::jmin (980.0f, window.getWidth() - 24.0f), maxH = window.getHeight() - 20.0f;
    const float colGap = 26.0f, colW = (w - 52.0f - colGap) * 0.5f;

    // the largest text with which all of it fits this window
    float size = 15.0f, height = 0.0f;
    std::vector<juce::TextLayout> texts;
    float rowH[5] {}, keysH = 0.0f;
    juce::TextLayout keys;
    for (; size >= 9.5f; size -= 0.5f)
    {
        texts.clear();
        for (auto& tip : tips) texts.push_back (wrapped (tip.second, suite::mono (size), t[Role::label], colW));
        height = 34.0f + 30.0f + 26.0f;                                            // margins, title, foot
        for (int i = 0; i < 5; ++i)
        {
            rowH[i] = juce::jmax (texts[(size_t) i * 2].getHeight(), texts[(size_t) i * 2 + 1].getHeight()) + size * 1.45f + 9.0f;
            height += rowH[i];
        }
        juce::StringArray all;
        for (auto& k : shortcuts) all.add (k.replaceCharacter (' ', (juce::juce_wchar) 0xa0));       // no break inside one
        keys = wrapped (all.joinIntoString ("    "), suite::mono (size), t[Role::label], w - 52.0f);
        keysH = size * 1.5f + keys.getHeight() + 6.0f;
        height += keysH;
        if (height <= maxH) break;
    }

    auto r = window.withSizeKeepingCentre (w, juce::jmin (maxH, height));
    suite::draw::card (g, r, t, true, t[Role::accent].withAlpha (0.6f));
    r = suite::draw::cardInner (r, t).reduced (26.0f, 17.0f);
    {
        auto titleRow = r.removeFromTop (22.0f);
        const auto f = suite::labelFont (15.0f, true);
        suite::draw::label (g, "Visual", titleRow, t[Role::label], 15.0f);
        suite::draw::label (g, "hzr", titleRow.withTrimmedLeft (suite::textWidth (f, "VISUAL")), suite::draw::readable (suite::draw::brandColour (t), t.cardSeen, 3.0f), 15.0f);
        suite::draw::label (g, "  -  guide", titleRow.withTrimmedLeft (suite::textWidth (f, "VISUALHZR")), t[Role::label], 15.0f);
    }
    r.removeFromTop (8.0f);
    const auto heading = suite::draw::readable (t[Role::accent], t.cardSeen);
    for (int i = 0; i < 5; ++i)
    {
        auto row = r.removeFromTop (rowH[i]);
        for (int k = 0; k < 2; ++k)
        {
            auto cell = row.withWidth (colW).translated ((float) k * (colW + colGap), 0.0f);
            suite::draw::label (g, tips[i * 2 + k].first, cell.removeFromTop (size * 1.45f), heading, size - 1.0f, juce::Justification::centredLeft);
            texts[(size_t) (i * 2 + k)].draw (g, cell);
        }
    }
    suite::draw::label (g, "Shortcuts", r.removeFromTop (size * 1.5f), heading, size - 1.0f);
    keys.draw (g, r.removeFromTop (keys.getHeight() + 6.0f));
    suite::draw::label (g, "click anywhere to close", r.removeFromBottom (14.0f), t[Role::labelDim], 10.0f, juce::Justification::centredRight, false);
}

} // namespace visualhzr
