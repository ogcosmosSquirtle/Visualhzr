#include "MiniBar.h"

namespace visualhzr
{
using suite::Role;

MiniBar::MiniBar (VisualhzrProcessor& p)
    : proc (p), vblank (this, [this] (double seconds) { onFrame (1000.0 * seconds); })
{
    setLookAndFeel (&lnf);
    setOpaque (true);
    setSize (juce::jlimit (420, 1400, proc.settings.getInt (id::miniW)), 64);

    int styleFlags = juce::ComponentPeer::windowHasDropShadow;
   #if JUCE_WINDOWS
    styleFlags |= juce::ComponentPeer::windowIsTemporary;    // no taskbar button
   #endif
    addToDesktop (styleFlags);
    WindowGroupDrag::setFixedSize (*this);     // in a group it slides along, it is never stretched
    setAlwaysOnTop (true);

    const auto display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1280, 800);
    // where it was left, on whichever screen (left of or above the main one the numbers are negative);
    // the first time, at the top of the main screen, clear of the detached windows
    const juce::Point<int> left (proc.settings.getInt (id::miniX), proc.settings.getInt (id::miniY));
    auto b = getLocalBounds().withPosition (area.getCentreX() - getWidth() / 2, area.getY() + 8);
    if (left != juce::Point<int> (-1, -1)) b.setPosition (left);
    else                                   b = WindowGroupDrag::clearOf (b, proc.getFloatingWindows());
    setBounds (WindowGroupDrag::keepOnScreen (b, 0));
    setVisible (true);
    ghost.apply();
    placed = true;
}

MiniBar::~MiniBar()
{
    setLookAndFeel (nullptr);
}

void MiniBar::onFrame (double refreshMs)
{
    if ((++topCheck & 127) == 64 && isAlwaysOnTop()) ghost::keepOnTop (*this);   // every ~2 s
    proc.liquid.update (proc.getLiquidWindows());
    const bool liquidMoving = proc.liquid.isAnimating (this);
    const auto now = juce::Time::getMillisecondCounterHiRes();
    ++frameIndex;
    pacer.follow (*this);
    if (pacer.due (refreshMs, sight.rate (*this, proc.settings.getInt (id::fps) <= 30 ? 30.0 : 60.0)))
    {
        proc.analyzer.requestSpectrum();
        proc.analyzer.tick();
        if (liquidMoving || ! rest.skips (proc.analyzer, proc.settings, now)) repaint();
    }
}

juce::Rectangle<float> MiniBar::closeArea() const
{
    return getLocalBounds().toFloat().removeFromRight (26.0f).removeFromTop (22.0f);
}

void MiniBar::resized() {}

void MiniBar::moved()
{
    // whatever moved it: the mouse, its group, the arrange button, a screen that went away
    if (! placed) return;
    proc.settings.set (id::miniX, getX());
    proc.settings.set (id::miniY, getY());
}

void MiniBar::paint (juce::Graphics& g)
{
    struct Stopwatch
    {
        suite::draw::FramePacer& pacer;
        double start = juce::Time::getMillisecondCounterHiRes();
        ~Stopwatch() { pacer.painted (juce::Time::getMillisecondCounterHiRes() - start); }
    } stopwatch { pacer };
    const auto& t = theme();
    const auto& an = proc.analyzer;
    const auto& m = an.meters;
    auto r = getLocalBounds().toFloat();

    body.draw (g, r, t, *this);
    g.setColour (t[Role::chassisEdge]);
    g.drawRect (r, 1.0f);
    r.reduce (8.0f, 7.0f);

    // grip + logo dot
    auto grip = r.removeFromLeft (14.0f);
    g.setColour (t[Role::labelDim].withAlpha (0.6f));
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 2; ++j)
            g.fillEllipse (grip.getX() + 3.0f + (float) j * 5.0f, grip.getCentreY() - 9.0f + (float) i * 6.0f, 2.0f, 2.0f);
    r.removeFromLeft (6.0f);

    // horizontal L/R level bars
    auto bars = r.removeFromLeft (juce::jmin (170.0f, r.getWidth() * 0.27f));
    auto drawBar = [&] (juce::Rectangle<float> b, float peakDb, float rmsDb, float holdDb, bool clip, const char* name)
    {
        suite::draw::label (g, name, b.removeFromLeft (12.0f), t[Role::labelDim], 10.0f);
        auto led = b.removeFromRight (10.0f);
        suite::draw::led (g, led.getCentre(), 2.6f, t[Role::bad], clip, t);
        b.removeFromRight (3.0f);
        g.setColour (t[Role::screen]);
        g.fillRoundedRectangle (b, 2.0f);
        auto xFor = [&] (float db) { return b.getX() + b.getWidth() * std::pow (juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 63.0f), 1.35f); };
        const auto grad = t.meterGradient ({ b.getX(), 0 }, { xFor (0.0f), 0 });
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (b.withRight (xFor (peakDb)).toNearestInt());
            g.setGradientFill (grad); g.setOpacity (0.45f); g.fillRect (b);
        }
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (b.withRight (xFor (rmsDb)).toNearestInt());
            g.setGradientFill (grad); g.fillRect (b);
        }
        if (holdDb > -60.0f) { g.setColour (suite::draw::readable (t[Role::label], t[Role::screen])); g.fillRect (xFor (holdDb) - 1.0f, b.getY(), 2.0f, b.getHeight()); }
    };
    auto barH = (bars.getHeight() - 6.0f) / 2.0f;
    drawBar (bars.removeFromTop (barH), m.peakDb[0], m.rmsDb[0], m.holdDb[0], m.clip[0], "L");
    bars.removeFromTop (6.0f);
    drawBar (bars.removeFromTop (barH), m.peakDb[1], m.rmsDb[1], m.holdDb[1], m.clip[1], "R");
    r.removeFromLeft (10.0f);

    // read-outs on the right: number and unit side by side, each as wide as it needs
    const auto target = proc.settings.targetLufs();
    const auto ceiling = proc.settings.ceiling();
    auto loudCol = [&] (float v) { return v <= -70.0f ? t[Role::labelDim] : (v > target + 3.0f ? t[Role::bad] : (v > target + 1.0f ? t[Role::warn] : (v >= target - 1.0f ? t[Role::good] : t[Role::labelDim]))); };
    auto lufs = [] (float v) { return v <= -70.0f ? juce::String ("--.-") : juce::String (v, 1); };
    const bool sound = ! (m.silent || m.hostIdle);
    struct Readout { const char* name; const char* brief; juce::String value; const char* unit; const char* widest; juce::Colour status; };
    const Readout readouts[] = {
        { "SHORT-TERM", "SHORT", lufs (m.shortTerm), "LUFS", "-00.0", loudCol (m.shortTerm) },
        { "INTEGRATED", "INTEG.", lufs (m.integrated), "LUFS", "-00.0", proc.analyzer.hasVerdict() ? loudCol (m.integrated) : t[Role::labelDim] },      // (too early to judge it: no colour)
        { "TRUE PEAK", "PEAK", suite::draw::db (m.truePeakMaxDb, 1, -99.0f), "dBTP", "-00.0",
          m.truePeakMaxDb > ceiling ? t[Role::bad] : (m.truePeakMaxDb > ceiling - 1.0f ? t[Role::warn] : t[Role::good]) },
        { "CORRELATION", "CORR.", ! sound ? juce::String ("-.--") : (m.correlation >= 0 ? "+" : "") + juce::String (m.correlation, 2), "", "+0.00",
          ! sound ? t[Role::labelDim] : (m.correlation < 0.0f ? t[Role::bad] : (m.correlation < 0.3f ? t[Role::warn] : t[Role::good])) } };

    r.removeFromRight (20.0f);   // close button
    // the largest size (with its units, then without them) that leaves the spectrum its room; the cells do not
    // change with the numbers, only with the bar
    const auto nameFont = suite::labelFont (9.5f);
    auto cellWidth = [&] (const Readout& o, float size, bool units, bool whole)
    {
        return juce::jmax (8.0f + suite::draw::figureWidth (o.widest, units ? o.unit : "", size, t), suite::textWidth (nameFont, whole ? o.name : o.brief)) + 10.0f;
    };
    auto total = [&] (float size, bool units, bool whole) { float w = 0.0f; for (auto& o : readouts) w += cellWidth (o, size, units, whole); return w; };
    const float room = r.getWidth() - 10.0f - juce::jmax (70.0f, r.getWidth() * 0.2f);
    float size = 22.0f;
    bool units = true;
    while (size > 15.0f && total (size, true, false) > room) size -= 1.0f;
    if (total (size, true, false) > room)
        for (units = false, size = 20.0f; size > 11.0f && total (size, false, false) > room;) size -= 1.0f;
    const bool whole = total (size, units, true) <= room;      // (the names all whole, or all short)
    auto right = r.removeFromRight (juce::jmin (r.getWidth(), total (size, units, whole)));
    for (auto& o : readouts)
    {
        auto b = right.removeFromLeft (cellWidth (o, size, units, whole));
        suite::draw::label (g, whole ? o.name : o.brief, b.removeFromTop (11.0f), t[Role::labelDim], 9.5f);
        g.setColour (o.status);
        g.fillRoundedRectangle (b.removeFromLeft (3.0f).reduced (0, 4.0f), 1.5f);
        b.removeFromLeft (5.0f);
        suite::draw::figure (g, o.value, units ? o.unit : "", b, size, t.segment && suite::draw::segmentCanShow (o.value) ? t[Role::screenText] : t[Role::label], t[Role::labelDim], t);
    }
    r.removeFromRight (10.0f);

    // mini spectrum in the middle
    glass.draw (g, r, *this, [&] (juce::Graphics& ig) { suite::draw::screen (ig, r, t); });
    const auto scr = suite::draw::screenInner (r, t);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (scr.toNearestInt());
        if (an.binHz > 0.0f && ! an.specA.empty())
        {
            const auto floor = -84.0f, top = 0.0f;
            juce::Path p;
            bool first = true;
            const auto bins = (int) an.specA.size();
            for (float x = scr.getX(); x <= scr.getRight(); x += 2.0f)
            {
                const auto f0 = 20.0f * std::pow (1000.0f, (x - scr.getX()) / scr.getWidth());
                const auto f1 = 20.0f * std::pow (1000.0f, (x + 2.0f - scr.getX()) / scr.getWidth());
                float v = -200.0f;
                for (int b = (int) (f0 / an.binHz); b <= (int) (f1 / an.binHz) && b < bins; ++b) v = juce::jmax (v, an.specA[(size_t) b]);
                if (v < -199.0f) v = an.specA[(size_t) juce::jlimit (0, bins - 1, (int) (f0 / an.binHz))];
                const auto y = scr.getY() + scr.getHeight() * juce::jlimit (0.0f, 1.0f, (top - v) / (top - floor));
                if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y);
            }
            auto fill = p;
            fill.lineTo (scr.getRight(), scr.getBottom()); fill.lineTo (scr.getX(), scr.getBottom()); fill.closeSubPath();
            g.setGradientFill (juce::ColourGradient (t[Role::beam].withAlpha (0.3f), 0, scr.getY(), t[Role::beam].withAlpha (0.0f), 0, scr.getBottom(), false));
            g.fillPath (fill);
            auto th = t; th.glow *= 0.7f; th.beamWidth = juce::jmin (1.4f, t.beamWidth);
            suite::draw::beam (g, p, t[Role::beam], th);
        }
        if (an.isStandby())
        {
            const auto box = juce::Rectangle<float> (juce::jmin (scr.getWidth(), 78.0f), 15.0f).withCentre (scr.getCentre());
            suite::draw::plate (g, box, t);
            suite::draw::label (g, "standby", box, t.caption(), 9.5f, juce::Justification::centred, false);
        }
        suite::draw::screenOverlay (g, scr, t);
    }

    // top alert as a thin coloured line on the screen edge
    if (auto* al = an.topAlert())
    {
        const auto c = al->severity >= 2 ? t[Role::bad] : (al->severity == 1 ? t[Role::warn] : t[Role::accent]);
        g.setColour (c);
        g.fillRect (getLocalBounds().toFloat().removeFromBottom (2.0f));
    }

    proc.liquid.paint (g, *this, t);

    // close
    auto ca = closeArea();
    suite::drawIcon (g, suite::Icon::close, ca.reduced (6.0f), overClose ? t[Role::label] : t[Role::labelDim], 1.4f);
}

void MiniBar::mouseMove (const juce::MouseEvent& e)
{
    const bool over = closeArea().contains (e.position);
    if (over != overClose) { overClose = over; repaint(); }
    setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
}

void MiniBar::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { showMenu(); return; }
    if (! closeArea().contains (e.position))
        groupDrag.begin (*this, proc.getFloatingWindows(), e.getScreenPosition(), e.mods.isShiftDown(), e.mods.isAltDown());
}

void MiniBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && groupDrag.isActive())
        groupDrag.drag (e.getScreenPosition());   // snaps to floating monitors and screen edges, moves its group
}

void MiniBar::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;
    const bool wasDragging = groupDrag.isActive();
    const bool slid = groupDrag.isInserting();
    groupDrag.end();
    if (wasDragging)                                  // nothing ever out of reach (after any slot-in glide)
    {
        juce::Component::SafePointer<MiniBar> sp (this);
        juce::Timer::callAfterDelay (slid ? 220 : 0, [sp] { if (sp != nullptr) WindowGroupDrag::keepGroupsOnScreen (sp->proc.getFloatingWindows()); });
    }
    if (closeArea().contains (e.position) && e.mouseWasClicked())
    {
        juce::MessageManager::callAsync ([wp = juce::WeakReference<VisualhzrProcessor> (&proc)] { if (auto* p = wp.get()) p->setMiniBarVisible (false); });
        return;
    }
    if (wasDragging) proc.saveFloating();
}

void MiniBar::snapToEdges()
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
    if (display == nullptr) return;
    const auto area = display->userBounds.toNearestInt();
    auto b = getScreenBounds();
    const int snap = 28;

    if (std::abs (b.getY() - area.getY()) < snap) b.setY (area.getY());
    if (std::abs (b.getBottom() - area.getBottom()) < snap) b.setY (area.getBottom() - b.getHeight());
    if (std::abs (b.getX() - area.getX()) < snap) b.setX (area.getX());
    if (std::abs (b.getRight() - area.getRight()) < snap) b.setX (area.getRight() - b.getWidth());
    if (std::abs (b.getCentreX() - area.getCentreX()) < snap) b.setX (area.getCentreX() - b.getWidth() / 2);

    setBounds (b.constrainedWithin (area));
}

void MiniBar::showMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Visualhzr mini bar");

    juce::PopupMenu size;
    for (int w : { 480, 620, 820, 1100 })
        size.addItem (juce::String (w) + " px", true, getWidth() == w, [this, w]
        {
            setSize (w, getHeight());
            proc.settings.set (id::miniW, w);
            snapToEdges();
        });
    m.addSubMenu ("Width", size);

    m.addItem ("Dock to top", [this]
    {
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
            setTopLeftPosition (d->userBounds.toNearestInt().getCentreX() - getWidth() / 2, d->userBounds.toNearestInt().getY());
        snapToEdges();
    });
    m.addItem ("Dock to bottom", [this]
    {
        if (auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
            setTopLeftPosition (d->userBounds.toNearestInt().getCentreX() - getWidth() / 2, d->userBounds.toNearestInt().getBottom() - getHeight());
        snapToEdges();
    });
    m.addItem ("Always on top", true, isAlwaysOnTop(), [this] { setAlwaysOnTop (! isAlwaysOnTop()); });
    m.addItem ("Unstick from the group", [this]
    {
        const auto target = WindowGroupDrag::unstuckBounds (*this, proc.getFloatingWindows());
        if (target != getBounds())
            juce::Desktop::getInstance().getAnimator().animateComponent (this, target, 1.0f, 260, false, 1.6, 0.2);
    });
    m.addSeparator();
    m.addItem ("Reset loudness", [this] { proc.engine.requestReset(); });
    m.addItem ("Close", [this] { juce::MessageManager::callAsync ([wp = juce::WeakReference<VisualhzrProcessor> (&proc)] { if (auto* p = wp.get()) p->setMiniBarVisible (false); }); });
    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

} // namespace visualhzr
