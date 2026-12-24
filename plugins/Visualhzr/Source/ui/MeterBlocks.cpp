#include "MeterBlocks.h"

namespace visualhzr
{
using suite::Role;

static const char* blockTitle (MeterBlock::Kind k)
{
    switch (k)
    {
        case MeterBlock::Kind::momentary:   return "Momentary";
        case MeterBlock::Kind::shortTerm:   return "Short-term";
        case MeterBlock::Kind::integrated:  return "Integrated";
        case MeterBlock::Kind::truePeak:    return "True peak";
        case MeterBlock::Kind::dynamics:    return "Dynamics";
        case MeterBlock::Kind::correlation: return "Correlation";
    }
    return "";
}

/** The name on the card: whole, or a known short form in a narrow card. */
static juce::String blockTitle (MeterBlock::Kind k, const juce::Font& f, float width)
{
    using Kind = MeterBlock::Kind;
    const auto full = juce::String (blockTitle (k)).toUpperCase();
    switch (k)
    {
        case Kind::momentary:   return suite::draw::fitting (f, { full, "MOMENT.", "MOM", "M" }, width);
        case Kind::shortTerm:   return suite::draw::fitting (f, { full, "SHORT", "S-T", "S" }, width);
        case Kind::integrated:  return suite::draw::fitting (f, { full, "INTEG.", "INT", "I" }, width);
        case Kind::truePeak:    return suite::draw::fitting (f, { full, "PEAK", "TP" }, width);
        case Kind::dynamics:    return suite::draw::fitting (f, { full, "DYNAM.", "DYN" }, width);
        case Kind::correlation: return suite::draw::fitting (f, { full, "CORR.", "COR" }, width);
    }
    return full;
}

static const char* blockHelp (MeterBlock::Kind k)
{
    switch (k)
    {
        case MeterBlock::Kind::momentary:   return "Loudness of the last 400 ms (LUFS). Reacts fast: good for single hits and phrases.\nClick: loudness history. Right-click: hide / layout.";
        case MeterBlock::Kind::shortTerm:   return "Loudness of the last 3 s (LUFS). The number to watch while mixing.\nClick: loudness history.";
        case MeterBlock::Kind::integrated:  return "Gated loudness of everything since the last reset (EBU R128). Resets automatically when you press play.\nClick: history. Double-click: reset.";
        case MeterBlock::Kind::truePeak:    return "Highest inter-sample peak since reset (dBTP), compared to your ceiling.\nClick: waveform. Double-click: reset.";
        case MeterBlock::Kind::dynamics:    return "PLR: true-peak max minus integrated loudness. Low values = heavily limited. LRA = loudness range.\nClick: waveform. Double-click: reset.";
        case MeterBlock::Kind::correlation: return "Phase correlation: +1 mono, 0 wide, negative = cancels in mono.\nClick: X-Y display.";
    }
    return "";
}

MeterBlock::MeterBlock (VisualhzrProcessor& p, Kind k) : proc (p), kind (k)
{
    setTooltip (blockHelp (k));
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

juce::Colour MeterBlock::statusColour (float& bar, juce::String& value, juce::String& unit, juce::String& foot) const
{
    const auto& t = theme();
    const auto& m = proc.analyzer.meters;
    const auto target = proc.settings.targetLufs();
    const auto ceiling = proc.settings.ceiling();

    auto loudColour = [&] (float v)
    {
        if (v <= -70.0f) return t[Role::labelDim];
        const auto d = v - target;
        if (d > 3.0f) return t[Role::bad];
        if (d > 1.0f) return t[Role::warn];
        if (d >= -1.0f) return t[Role::good];
        return t[Role::labelDim];
    };
    // the numbers of the whole programme are shown from the start, but not judged (no colour) in its first seconds
    const bool tooEarly = ! proc.analyzer.hasVerdict();
    auto lufsText = [] (float v) { return v <= -70.0f ? juce::String ("--.-") : juce::String (v, 1); };
    auto barFor = [&] (float v) { return juce::jlimit (0.0f, 1.0f, (v - (target - 24.0f)) / 30.0f); };

    switch (kind)
    {
        case Kind::momentary:
            value = lufsText (m.momentary); unit = "LUFS"; bar = barFor (m.momentary);
            foot = "max " + lufsText (m.momentaryMax);
            return loudColour (m.momentary);

        case Kind::shortTerm:
            value = lufsText (m.shortTerm); unit = "LUFS"; bar = barFor (m.shortTerm);
            foot = "max " + lufsText (m.shortTermMax);
            return loudColour (m.shortTerm);

        case Kind::integrated:
        {
            value = lufsText (m.integrated); unit = "LUFS"; bar = barFor (m.integrated);
            const auto secs = (int) m.seconds;
            foot = juce::String::formatted ("%02d:%02d", secs / 60, secs % 60);
            if (m.integrated > -70.0f)
                foot << "  " << (m.integrated - target >= 0 ? "+" : "") << juce::String (m.integrated - target, 1) << " LU";
            return tooEarly ? t[Role::labelDim] : loudColour (m.integrated);
        }

        case Kind::truePeak:
        {
            const auto v = m.truePeakMaxDb;
            value = suite::draw::db (v, 1, -100.0f);
            unit = "dBTP";
            bar = juce::jlimit (0.0f, 1.0f, (juce::jmax (m.truePeakDb[0], m.truePeakDb[1]) + 30.0f) / 33.0f);
            foot = "ceil " + juce::String (ceiling, 1);
            if (m.clipCount > 0) foot << "  clips " << juce::String ((int) m.clipCount);
            if (v > ceiling) return t[Role::bad];
            if (v > ceiling - 1.0f) return t[Role::warn];
            return v <= -100.0f ? t[Role::labelDim] : t[Role::good];
        }

        case Kind::dynamics:
        {
            const bool valid = m.hasPlr;
            value = valid ? juce::String (std::abs (m.plr) < 0.05f ? 0.0f : m.plr, 1) : juce::String ("--.-");      // (never "-0.0")
            unit = "PLR";
            bar = valid ? juce::jlimit (0.0f, 1.0f, m.plr / 20.0f) : 0.0f;
            // the range between the quiet and the loud parts: means nothing before there are a few seconds of sound
            foot = "LRA " + (m.soundSeconds >= 4.0 ? juce::String (m.lra, 1) : juce::String ("--")) + " LU";
            if (! valid || tooEarly) return t[Role::labelDim];
            if (m.plr < 6.0f) return t[Role::bad];
            if (m.plr < 8.0f) return t[Role::warn];
            return t[Role::good];
        }

        case Kind::correlation:
        {
            unit = "";
            if (m.silent || m.hostIdle)
            {
                // silence has no correlation and no width: dashes, like the loudness blocks
                value = "-.--"; bar = 0.5f; foot = "width --";
                return t[Role::labelDim];
            }
            const auto c = m.correlation;
            value = (c >= 0 ? "+" : "") + juce::String (c, 2);
            bar = (c + 1.0f) * 0.5f;
            foot = "width " + juce::String (juce::roundToInt (m.width * 100.0f)) + "%";
            if (c < 0.0f) return t[Role::bad];
            if (c < 0.3f) return t[Role::warn];
            return t[Role::good];
        }
    }
    return t[Role::labelDim];
}

void MeterBlock::paint (juce::Graphics& g)
{
    const auto& t = theme();
    auto r = getLocalBounds().toFloat().reduced (1.0f);

    float bar = 0; juce::String value, unit, foot;
    const auto status = statusColour (bar, value, unit, foot);

    int severity = 0;
    const bool alert = proc.analyzer.isAlertActiveForBlock ((int) kind, severity);
    const auto alertCol = severity >= 2 ? t[Role::bad] : (severity == 1 ? t[Role::warn] : t[Role::accent]);
    pulse = alert ? 0.5f + 0.5f * std::sin (suite::draw::animClock (juce::Time::getMillisecondCounterHiRes() / 1000.0) * 8.0f) : 0.0f;

    cardCache.draw (g, r, t, *this);
    if (alert || hover)
    {
        const auto hl = alert ? alertCol.withAlpha (0.55f + 0.45f * pulse) : t[Role::label].withAlpha (0.35f);
        g.setColour (hl);
        g.strokePath (suite::draw::shape (r, t, 0.5f), juce::PathStrokeType (1.6f));
    }
    if (alert)
    {
        g.setColour (alertCol.withAlpha (0.06f + 0.06f * pulse));
        g.fillPath (suite::draw::shape (r, t));
        // hazard stripe along the top edge: "look here"
        suite::draw::hazard (g, r.reduced (r.getWidth() * 0.25f, 0.0f).withHeight (3.0f).translated (0.0f, 1.0f), alertCol.withAlpha (0.7f), 4.0f);
    }

    const auto card = suite::draw::cardInner (r, t);
    auto content = card.reduced (juce::jlimit (3.0f, 10.0f, card.getWidth() * 0.09f), 7.0f);      // a narrow card keeps its room for the number
    const auto small = content.getHeight() < 60.0f;
    const float fs = small || content.getWidth() < 110.0f ? 9.5f : 10.5f;

    auto top = content.removeFromTop (12.0f);
    suite::draw::label (g, blockTitle (kind, suite::labelFont (fs), top.getWidth() - 10.0f), top, t[Role::labelDim], fs);
    suite::draw::led (g, { top.getRight() - 4.0f, top.getCentreY() }, 3.2f, status, status != t[Role::labelDim], t);

    auto footArea = content.removeFromBottom (small ? 10.0f : 12.0f);
    auto barArea = content.removeFromBottom (small ? 6.0f : 8.0f).reduced (0, small ? 1.0f : 2.0f);

    // big value
    const auto valueH = juce::jlimit (14.0f, 34.0f, content.getHeight() * 0.92f);
    auto valueFont = suite::mono (valueH, true);
    const auto unitFont = suite::labelFont (juce::jmax (9.5f, valueH * 0.34f), false);
    auto unitW = unit.isEmpty() ? 0.0f : suite::textWidth (unitFont, unit) + 6.0f;
    // the unit goes first when both do not fit, then the number shrinks: it is what the card is for
    if (suite::textWidth (suite::mono (14.0f, true), value) + unitW > content.getWidth()) { unit = {}; unitW = 0.0f; }
    while (suite::textWidth (valueFont, value) + unitW > content.getWidth() && valueFont.getHeight() > 8.5f)
        valueFont = suite::mono (valueFont.getHeight() - 0.5f, true);

    // below the target the number is a step quieter, but still a number to read
    const auto valueCol = status == t[Role::labelDim] ? suite::draw::readable (t[Role::label].withAlpha (0.55f), t.cardSeen) : t[Role::label];
    auto valueArea = content;
    auto numberArea = valueArea.removeFromLeft (content.getWidth() - unitW);
    if (t.segment && suite::draw::segmentCanShow (value))
    {
        // LCD / VFD digits: lit in the status colour family, like a car-stereo display
        const auto segH = juce::jmin (valueH * 0.9f, numberArea.getWidth() / juce::jmax (1.0f, (float) value.length() * 0.7f));
        const auto lcd = status == t[Role::labelDim] ? t[Role::screenText].withAlpha (0.6f) : t[Role::screenText];
        suite::draw::segmentText (g, value, numberArea.withSizeKeepingCentre (numberArea.getWidth(), segH), lcd,
                                  juce::Justification::centredLeft, 0.08f);
    }
    else
    {
        g.setColour (valueCol);
        g.setFont (valueFont);
        g.drawText (value, numberArea, juce::Justification::centredLeft, false);
    }
    g.setFont (unitFont);
    g.setColour (t[Role::labelDim]);
    g.drawText (unit, valueArea.withTrimmedBottom (valueH * 0.12f), juce::Justification::bottomLeft, false);

    // bar
    g.setColour (t[Role::chassisEdge].withAlpha (0.6f));
    g.fillRoundedRectangle (barArea, barArea.getHeight() * 0.5f);
    if (kind == Kind::correlation)
    {
        const auto zx = barArea.getCentreX(), x = barArea.getX() + bar * barArea.getWidth();
        g.setColour (status);
        if (std::abs (x - zx) > 0.5f)
            g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zx, x), barArea.getY(), juce::jmax (zx, x), barArea.getBottom()), barArea.getHeight() * 0.5f);
        g.setColour (t[Role::labelDim]);
        g.fillRect (zx - 0.5f, barArea.getY() - 1.5f, 1.0f, barArea.getHeight() + 3.0f);
    }
    else
    {
        g.setColour (status.withAlpha (0.9f));
        g.fillRoundedRectangle (barArea.withWidth (juce::jmax (barArea.getHeight(), barArea.getWidth() * bar)), barArea.getHeight() * 0.5f);

        if (kind == Kind::momentary || kind == Kind::shortTerm || kind == Kind::integrated)
        {
            // target tick (target sits at 24/30 of the bar)
            const auto tx = barArea.getX() + barArea.getWidth() * (24.0f / 30.0f);
            g.setColour (t[Role::label]);
            g.fillRect (tx - 0.75f, barArea.getY() - 2.0f, 1.5f, barArea.getHeight() + 4.0f);
        }
        else if (kind == Kind::truePeak)
        {
            const auto tx = barArea.getX() + barArea.getWidth() * juce::jlimit (0.0f, 1.0f, (proc.settings.ceiling() + 30.0f) / 33.0f);
            g.setColour (t[Role::bad]);
            g.fillRect (tx - 0.75f, barArea.getY() - 2.0f, 1.5f, barArea.getHeight() + 4.0f);
        }
    }

    // with the mouse over it the block says what a click does (in place of the small print, never over it)
    if (hover)
    {
        const float hs = small ? 8.5f : 9.5f;
        const bool resets = ! (kind == Kind::momentary || kind == Kind::shortTerm || kind == Kind::correlation);
        suite::draw::label (g, suite::draw::fitting (suite::labelFont (hs, false), { resets ? "CLICK: DETAILS / 2X: RESET" : "CLICK: DETAILS", "CLICK: DETAILS", "DETAILS" }, footArea.getWidth()),
                            footArea.expanded (0.0f, 1.0f), suite::draw::readable (t[Role::accent], t.cardSeen), hs, juce::Justification::centredLeft, false);
    }
    else
    {
        // whole, or its last part, or nothing: never cut in the middle of a number
        const auto font = suite::mono (small ? 9.5f : 10.5f);
        g.setFont (font);
        g.setColour (t.figures());
        g.drawText (suite::draw::fitting (font, { foot, foot.fromLastOccurrenceOf ("  ", false, false) }, footArea.getWidth()),
                    footArea.expanded (0.0f, 1.0f), juce::Justification::centredLeft, false);
    }
}

void MeterBlock::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onContextMenu) onContextMenu(); return; }
    if (! e.mouseWasClicked() || e.getNumberOfClicks() > 1 || onInspect == nullptr) return;
    switch (kind)
    {
        case Kind::momentary:
        case Kind::shortTerm:
        case Kind::integrated:  onInspect (ViewType::loudness); break;
        case Kind::truePeak:
        case Kind::dynamics:    onInspect (ViewType::waveform); break;
        case Kind::correlation: onInspect (ViewType::xy); break;
    }
}

void MeterBlock::mouseDoubleClick (const juce::MouseEvent&)
{
    switch (kind)
    {
        case Kind::integrated:
        case Kind::dynamics:   proc.engine.requestReset(); break;
        case Kind::truePeak:   proc.engine.requestTruePeakReset(); proc.analyzer.clearClips(); break;
        case Kind::momentary:
        case Kind::shortTerm:
        case Kind::correlation: break;
    }
}

//==============================================================================
LevelsPanel::LevelsPanel (VisualhzrProcessor& p) : proc (p)
{
    setTooltip ("Peak (bright) and RMS (solid) levels in dBFS, with peak hold.\nThe third bar is momentary loudness with your target marked.\nClick to clear holds and clip lights.");
}

float LevelsPanel::yFor (float db, juce::Rectangle<float> r) const
{
    // slightly expanded top: more resolution where it matters
    const auto n = juce::jlimit (0.0f, 1.0f, (db - minDb) / (maxDb - minDb));
    return r.getBottom() - r.getHeight() * std::pow (n, 1.35f);
}

void LevelsPanel::drawBar (juce::Graphics& g, juce::Rectangle<float> r, float peakDb, float rmsDb, float holdDb, bool clip)
{
    const auto& t = theme();
    g.setColour (t[Role::screen]);
    g.fillRoundedRectangle (r, 2.0f);

    const auto grad = t.meterGradient ({ 0, yFor (minDb, r) }, { 0, yFor (0.0f, r) });

    // peak (translucent) then RMS (solid) on top
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.withTop (yFor (peakDb, r)).toNearestInt());
        g.setGradientFill (grad);
        g.setOpacity (0.45f);
        g.fillRect (r);
    }
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.withTop (yFor (rmsDb, r)).toNearestInt());
        g.setGradientFill (grad);
        g.fillRect (r);
    }

    // segment gaps for an instrument look
    g.setColour (t[Role::screen].withAlpha (0.55f));
    for (float y = r.getBottom() - 3.0f; y > r.getY(); y -= 3.0f)
        g.fillRect (r.getX(), y, r.getWidth(), 1.0f);

    if (holdDb > minDb)
    {
        g.setColour (holdDb >= 0.0f ? t[Role::bad] : t[Role::label]);
        g.fillRect (r.getX(), yFor (holdDb, r) - 1.0f, r.getWidth(), 2.0f);
    }

    suite::draw::led (g, { r.getCentreX(), r.getY() - 8.0f }, 3.0f, t[Role::bad], clip, t);
}

void LevelsPanel::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto& m = proc.analyzer.meters;
    auto r = getLocalBounds().toFloat();

    cardCache.draw (g, r.reduced (1.0f), t, *this);
    const auto card = suite::draw::cardInner (r.reduced (1.0f), t);
    auto content = card.reduced (juce::jlimit (3.0f, 9.0f, card.getWidth() * 0.1f), 7.0f);
    suite::draw::label (g, suite::draw::fitting (suite::labelFont (10.5f), { "LEVELS", "LVL" }, content.getWidth()), content.removeFromTop (12.0f), t[Role::labelDim], 10.5f);

    auto numbers = content.removeFromBottom (39.0f);        // L R M, then peak and RMS
    content.removeFromTop (16.0f);   // room for clip LEDs

    // the bars come first: in a very narrow column the numbers of the scale give them their room
    const bool numbered = content.getWidth() >= 52.0f;
    const auto scaleW = numbered ? 22.0f : 3.0f;
    const auto barW = juce::jlimit (3.0f, 16.0f, (content.getWidth() - scaleW - (numbered ? 12.0f : 11.0f)) / 3.0f);
    auto lBar = content.removeFromLeft (barW);
    content.removeFromLeft (3.0f);
    auto rBar = content.removeFromLeft (barW);
    auto scale = content.removeFromLeft (scaleW);
    content.removeFromLeft (2.0f);
    auto mBar = content.removeFromLeft (barW);

    drawBar (g, lBar, m.peakDb[0], m.rmsDb[0], m.holdDb[0], m.clip[0]);
    drawBar (g, rBar, m.peakDb[1], m.rmsDb[1], m.holdDb[1], m.clip[1]);

    // scale (a number that would touch the one above it is left out)
    g.setFont (suite::mono (10.0f));
    g.setColour (t.figures());
    float lastY = -1000.0f;
    for (float db : { 0.0f, -3.0f, -6.0f, -10.0f, -15.0f, -20.0f, -30.0f, -40.0f, -60.0f })
    {
        const auto y = yFor (db, lBar);
        if (! numbered || y - lastY < 10.0f) continue;
        lastY = y;
        g.drawText (juce::String ((int) std::abs (db)), juce::Rectangle<float> (scale.getX(), y - 6.0f, scale.getWidth(), 12.0f), juce::Justification::centred);
    }

    // momentary loudness bar (LUFS on the same axis) + target marker
    {
        const auto target = proc.settings.targetLufs();
        g.setColour (t[Role::screen]);
        g.fillRoundedRectangle (mBar, 2.0f);
        const auto mv = m.momentary;
        const auto col = mv > target + 3.0f ? t[Role::bad] : (mv > target + 1.0f ? t[Role::warn] : (mv >= target - 1.0f ? t[Role::good] : t[Role::beam].withAlpha (0.8f)));
        g.setColour (col);
        g.fillRect (mBar.withTop (yFor (mv, mBar)));
        g.setColour (t[Role::screen].withAlpha (0.55f));
        for (float y = mBar.getBottom() - 3.0f; y > mBar.getY(); y -= 3.0f)
            g.fillRect (mBar.getX(), y, mBar.getWidth(), 1.0f);
        g.setColour (t[Role::accent]);
        const auto ty = yFor (target, mBar);
        juce::Path tri;
        tri.addTriangle (mBar.getRight() + 1.0f, ty, mBar.getRight() + 6.0f, ty - 4.0f, mBar.getRight() + 6.0f, ty + 4.0f);
        g.fillPath (tri);
        g.fillRect (mBar.getX(), ty - 0.75f, mBar.getWidth(), 1.5f);
    }

    g.setFont (suite::labelFont (10.0f));
    g.setColour (t[Role::labelDim]);
    auto under = [] (juce::Rectangle<float> bar) { return bar.withY (bar.getBottom() + 2.0f).withHeight (12.0f).expanded (2.0f, 0.0f); };
    g.drawText ("L", under (lBar), juce::Justification::centred);
    g.drawText ("R", under (rBar), juce::Justification::centred);
    g.drawText ("M", under (mBar), juce::Justification::centred);

    numbers.removeFromTop (14.0f);
    const auto bold = suite::mono (10.5f, true), plain = suite::mono (10.5f);
    g.setFont (bold);
    g.setColour (t[Role::label]);
    const auto hold = suite::draw::db (juce::jmax (m.holdDb[0], m.holdDb[1]), 1, -90.0f);
    g.drawText (suite::draw::fitting (bold, { "pk " + hold, "pk" + hold }, numbers.getWidth() + 2.0f), numbers.removeFromTop (12.5f), juce::Justification::centredLeft, false);
    g.setColour (t.figures());
    g.setFont (plain);
    g.drawText (suite::draw::fitting (plain, { "rms " + suite::draw::db (juce::jmax (m.rmsDb[0], m.rmsDb[1]), 1, -90.0f) }, numbers.getWidth() + 2.0f),
                numbers, juce::Justification::centredLeft, false);
}

void LevelsPanel::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { if (onContextMenu) onContextMenu(); return; }
    if (! e.mouseWasClicked()) return;
    proc.analyzer.resetPeakHolds();
    proc.analyzer.clearClips();
}

} // namespace visualhzr
