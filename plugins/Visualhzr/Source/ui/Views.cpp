#include "Views.h"
#include "../dsp/SpectrumMath.h"

namespace visualhzr
{
using suite::Role;

//==============================================================================
Display::Display (VisualhzrProcessor& p)
    : proc (p), an (p.analyzer), settings (p.settings)
{
    setTooltip ("Right-click for options of this display");
}

void Display::resized()
{
    inner = {};
    backdrop = {};
    layoutChanged();
}

void Display::rebuildBackdrop()
{
    const auto& t = theme();
    backdropScale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * backdropScale));
    const int h = juce::jmax (1, juce::roundToInt ((float) getHeight() * backdropScale));

    backdrop = suite::draw::cacheImage (*this, juce::Image::ARGB, w, h, true);
    {
        juce::Graphics g (backdrop);
        g.addTransform (juce::AffineTransform::scale (backdropScale));
        inner = suite::draw::screen (g, getLocalBounds().toFloat().reduced (1.0f), t);
    }
    overlay = suite::draw::cacheImage (*this, juce::Image::ARGB, w, h, true);
    {
        juce::Graphics g (overlay);
        g.addTransform (juce::AffineTransform::scale (backdropScale));
        g.reduceClipRegion (suite::draw::shape (inner, t));
        suite::draw::screenOverlay (g, inner, t);
    }
}

void Display::paint (juce::Graphics& g)
{
    hintVisible = false;              // set again by drawHint if a read-out is shown this frame
    const auto& t = theme();
    const auto bounds = getLocalBounds().toFloat();
    // detached (transparent) windows draw the bezel live: cached images went missing there on Windows
    const bool live = suite::draw::inTransparentWindow (*this);
    if (live)
        inner = suite::draw::screen (g, bounds.reduced (1.0f), t);
    else
    {
        if (! backdrop.isValid()) rebuildBackdrop();
        g.drawImage (backdrop, bounds);   // bezel, vignette, grime, HUD: one blit per frame
    }

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (suite::draw::shape (inner, t));
        // every display starts opaque: images are drawn with the alpha of the current colour
        g.setColour (juce::Colours::black);

        paintScreen (g, inner);

        const bool standby = an.isStandby() && dimsInStandby();
        const auto nowMs = juce::Time::getMillisecondCounterHiRes();
        const auto mascotArea = inner.reduced (8.0f, 18.0f).withTrimmedBottom (14.0f);    // water line just above the label
        if (standby)
        {
            g.setColour (t[Role::screen].withAlpha (0.35f));
            g.fillRect (inner);
            if (t.mascot == 1)
                mascotPose = suite::draw::dolphin (g, mascotArea, nowMs / 1000.0, t[Role::beam], t);
            suite::draw::label (g, an.meters.hostIdle ? "standby // no audio" : "standby // waiting for signal",
                                inner.withTrimmedBottom (8.0f).removeFromBottom (16.0f), t[Role::screenText].withAlpha (0.55f), 9.5f,
                                juce::Justification::centred, false);
        }
        if (standby != wasStandby)
        {
            // sound is back: the dolphin's dots fly into the waveform instead of vanishing
            if (! standby && hadMascot) dissolveStartMs = nowMs;
            wasStandby = standby;
        }
        hadMascot = standby && t.mascot == 1;
        if (! standby && dissolveStartMs > 0.0)
        {
            const auto k = (float) ((nowMs - dissolveStartMs) / 1100.0);
            if (k >= 1.0f) dissolveStartMs = -1.0;
            else
            {
                g.setColour (t[Role::screen].withAlpha (0.35f * (1.0f - k)));
                g.fillRect (inner);
                const int n = juce::jmin (VisualAnalyzer::latestSize, (int) (an.getSampleRate() * 0.025));
                suite::draw::dolphinDissolve (g, mascotArea, mascotPose, k, an.latestL.data() + VisualAnalyzer::latestSize - n, n, t[Role::beam], t);
            }
        }
    }
    if (live)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (suite::draw::shape (inner, t));
        suite::draw::screenOverlay (g, inner, t);
    }
    else
        g.drawImage (overlay, bounds);    // glass + scanlines

    // title chip: "03 // SPECTRUM"
    const auto title = juce::String ((int) type() + 1).paddedLeft ('0', 2) + " // " + viewNames()[(int) type()];
    auto titleArea = inner.reduced (12.0f, 8.0f).removeFromTop (12.0f);
    suite::draw::label (g, title, titleArea, t[Role::screenText].withAlpha (0.6f), 9.0f);

    if (an.frozen)
        suite::draw::label (g, "frozen", titleArea, t[Role::accent], 9.0f, juce::Justification::centredRight);
}

void Display::drawHint (juce::Graphics& g, juce::Rectangle<float> area, const juce::StringArray& lines)
{
    juce::ignoreUnused (area);
    const auto& t = theme();
    // as much of the display as this paint may draw on (the screen glass, if it is clipped to it)
    const auto bounds = getLocalBounds().toFloat().getIntersection (g.getClipBounds().toFloat()).reduced (3.0f);
    const auto oneLine = lines.joinIntoString ("  ");

    // one line if it fits, else one per line; then the font shrinks if it still must
    float size = 11.0f;
    juce::StringArray rows { oneLine };
    auto widest = [&] (const juce::StringArray& rs, float sz)
    {
        float w = 0.0f;
        for (auto& r : rs) w = juce::jmax (w, suite::textWidth (suite::mono (sz), r));
        return w + 14.0f;
    };
    if (widest (rows, size) > bounds.getWidth() && lines.size() > 1) rows = lines;
    while (size > 7.5f && widest (rows, size) > bounds.getWidth()) size -= 0.5f;

    const auto f = suite::mono (size);
    const float w = juce::jmin (bounds.getWidth(), widest (rows, size));
    const float lineH = size + 5.0f;
    const float h = lineH * (float) rows.size() + 4.0f;
    auto r = juce::Rectangle<float> (w, h);
    const auto pos = mousePos.value_or (bounds.getCentre());
    r.setPosition (pos.x + 12.0f, pos.y - h - 8.0f);                       // above right of the cursor
    if (r.getRight() > bounds.getRight()) r.setX (pos.x - w - 12.0f);     // or above left
    if (r.getY() < bounds.getY()) r.setY (pos.y + 14.0f);                 // or below
    r = r.constrainedWithin (bounds);                                       // and never cut

    g.setColour (t[Role::screen].withAlpha (0.94f));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (t[Role::accent].withAlpha (0.6f));
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.setColour (t[Role::screenText]);
    g.setFont (f);
    auto row = r.reduced (0.0f, 2.0f);
    for (auto& text : rows)
        g.drawText (text, row.removeFromTop (lineH), juce::Justification::centred, false);
    hintVisible = true;
}

void Display::addToggle (juce::PopupMenu& m, const juce::String& name, const juce::Identifier& key)
{
    m.addItem (name, true, settings.getBool (key), [this, key] { settings.set (key, ! settings.getBool (key)); layoutChanged(); repaint(); });
}

void Display::addChoice (juce::PopupMenu& m, const juce::String& name, const juce::Identifier& key,
                         const juce::StringArray& labels, const juce::Array<juce::var>& values)
{
    juce::PopupMenu sub;
    for (int i = 0; i < labels.size(); ++i)
    {
        const auto v = values[i];
        sub.addItem (labels[i], true, settings.get (key) == v, [this, key, v] { settings.set (key, v); layoutChanged(); repaint(); });
    }
    m.addSubMenu (name, sub);
}

void Display::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu()) return;

    juce::PopupMenu m;
    m.addSectionHeader (viewNames()[(int) type()]);
    fillMenu (m);

    juce::PopupMenu show;
    for (int i = 0; i < (int) ViewType::count; ++i)
        show.addItem (viewNames()[i], true, i == (int) type(), [this, i] { if (onSwitch) onSwitch ((ViewType) i); });
    m.addSeparator();
    m.addSubMenu ("Show here", show);
    m.addItem (an.frozen ? "Unfreeze (F)" : "Freeze (F)", [this] { an.frozen = ! an.frozen; });
    if (extendMenu) extendMenu (m);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
}

//==============================================================================
static void drawHLine (juce::Graphics& g, float y, juce::Rectangle<float> r)   { g.fillRect (r.getX(), std::round (y), r.getWidth(), 1.0f); }
static void drawVLine (juce::Graphics& g, float x, juce::Rectangle<float> r)   { g.fillRect (std::round (x), r.getY(), 1.0f, r.getHeight()); }

//==============================================================================
//  SCOPE (amplitude / time) — triggered so periodic signals stand still
//==============================================================================
void ScopeDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Time window", id::scopeMs, { "5 ms", "10 ms", "20 ms", "50 ms", "100 ms", "200 ms" }, { 5.0f, 10.0f, 20.0f, 50.0f, 100.0f, 200.0f });
    addChoice (m, "Channels", id::scopeMode, { "Left + Right", "Mid (mono sum)" }, { 0, 1 });
    addToggle (m, "Auto gain", id::xyAutoGain);
}

void ScopeDisplay::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const auto ms = juce::jlimit (2.0f, 400.0f, settings.getFloat (id::scopeMs) * (w.deltaY > 0 ? 0.8f : 1.25f));
    settings.set (id::scopeMs, ms);
}

void ScopeDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const auto sr = (float) an.getSampleRate();
    const auto ms = settings.getFloat (id::scopeMs);
    const int span = juce::jlimit (32, VisualAnalyzer::latestSize / 2, (int) (sr * ms / 1000.0f));
    const auto mode = settings.getInt (id::scopeMode);

    // grid (a real 10 x 8 graticule on instrument-style themes: then the trace is drawn inside it,
    // so the divisions really are ms/div)
    if (t.graticule)
    {
        r = r.reduced (14.0f, 22.0f);
        suite::draw::graticule (g, r, t, 10, 8);
    }
    else
    {
        g.setColour (t[Role::grid]);
        for (int i = 1; i < 10; ++i) drawVLine (g, r.getX() + r.getWidth() * (float) i / 10.0f, r);
        for (int i = 1; i < 4; ++i)  drawHLine (g, r.getY() + r.getHeight() * (float) i / 4.0f, r);
        g.setColour (t[Role::grid].brighter (0.25f));
        drawHLine (g, r.getCentreY(), r);
    }

    g.setColour (t[Role::screenText].withAlpha (0.5f));
    g.setFont (suite::mono (9.5f));
    const auto shownMs = (float) span * 1000.0f / juce::jmax (1.0f, sr);
    g.drawText (juce::String (shownMs / 10.0f, shownMs < 20.0f ? 1 : 0) + " ms/div", r.reduced (10.0f, 6.0f), juce::Justification::bottomRight);

    // trigger: last rising zero-crossing (on mid) that leaves `span` samples after it
    const auto& L = an.latestL; const auto& R = an.latestR;
    const int N = VisualAnalyzer::latestSize;
    int start = N - span;
    const int searchFrom = N - span, searchTo = juce::jmax (1, N - span - (int) (sr * 0.05f));
    for (int i = searchFrom; i > searchTo; --i)
    {
        const auto a = L[(size_t) (i - 1)] + R[(size_t) (i - 1)], b = L[(size_t) i] + R[(size_t) i];
        if (a < 0.0f && b >= 0.0f) { start = i; break; }
    }

    // auto gain
    float peak = 1.0e-4f;
    for (int i = start; i < start + span; ++i) peak = juce::jmax (peak, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]));
    const float targetGain = settings.getBool (id::xyAutoGain) ? juce::jlimit (1.0f, 60.0f, 0.85f / peak) : 1.0f;
    gain += (targetGain - gain) * (targetGain < gain ? 0.5f : 0.08f);
    {
        // the amplitude scale: the top of the screen is this level (auto gain zooms in on quiet signals)
        g.setColour (t[Role::screenText].withAlpha (0.5f));
        g.drawText ((gain > 1.01f ? "x" + juce::String (gain, 1) + "  " : juce::String())
                        + "top " + juce::String (juce::Decibels::gainToDecibels (1.0f / gain), 1) + " dBFS",
                    r.reduced (10.0f, 6.0f), juce::Justification::bottomLeft);
    }

    auto buildPath = [&] (auto sampleAt)
    {
        juce::Path p;
        const auto w = r.getWidth();
        const auto pixels = (int) w;
        const auto spp = (float) span / (float) pixels;
        const auto halfH = r.getHeight() * 0.5f;
        if (spp <= 1.5f)
        {
            for (int i = 0; i < span; ++i)
            {
                const auto x = r.getX() + w * (float) i / (float) (span - 1);
                const auto y = r.getCentreY() - juce::jlimit (-1.05f, 1.05f, sampleAt (start + i) * gain) * halfH;
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
        }
        else
        {
            for (int px = 0; px < pixels; ++px)
            {
                const auto i0 = start + (int) ((float) px * spp), i1 = start + juce::jmax ((int) ((float) (px + 1) * spp), (int) ((float) px * spp) + 1);
                float lo = 1.0e9f, hi = -1.0e9f;
                for (int i = i0; i < i1 && i < N; ++i) { const auto v = sampleAt (i); lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
                const auto x = r.getX() + (float) px;
                const auto yHi = r.getCentreY() - juce::jlimit (-1.05f, 1.05f, hi * gain) * halfH;
                const auto yLo = r.getCentreY() - juce::jlimit (-1.05f, 1.05f, lo * gain) * halfH;
                if (px == 0) p.startNewSubPath (x, yHi); else p.lineTo (x, yHi);
                if (yLo - yHi > 1.0f) p.lineTo (x, yLo);
            }
        }
        return p;
    };

    if (mode == 1)
        suite::draw::beam (g, buildPath ([&] (int i) { return 0.5f * (L[(size_t) i] + R[(size_t) i]); }), t[Role::beam], t);
    else
    {
        suite::draw::beam (g, buildPath ([&] (int i) { return R[(size_t) i]; }), t[Role::beamAlt].withMultipliedAlpha (0.85f), t, 0.85f);
        suite::draw::beam (g, buildPath ([&] (int i) { return L[(size_t) i]; }), t[Role::beam], t);

        g.setFont (suite::labelFont (9.0f));
        g.setColour (t[Role::beam]);       g.drawText ("L", r.reduced (10.0f, 22.0f).removeFromTop (12.0f), juce::Justification::left);
        g.setColour (t[Role::beamAlt]);    g.drawText ("R", r.reduced (22.0f, 22.0f).removeFromTop (12.0f), juce::Justification::left);
    }
}

//==============================================================================
//  X-Y / GONIOMETER — phosphor afterglow
//==============================================================================
void XYDisplay::fillMenu (juce::PopupMenu& m)
{
    addToggle (m, "Auto gain", id::xyAutoGain);
    addToggle (m, "Dots instead of beam", id::xyDots);
    m.addItem ("Clear afterglow", [this] { phosphor = {}; repaint(); });
}

void XYDisplay::frame()
{
    if (an.frameCounter == lastFrame) { repaint(); return; }
    lastFrame = an.frameCounter;

    const auto& t = theme();
    auto area = getLocalBounds().toFloat().reduced (2.5f);
    // render at the physical pixel density (crisp on Retina / HiDPI), capped for CPU
    pixelScale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
    const int lw = juce::jmax (8, (int) area.getWidth()), lh = juce::jmax (8, (int) area.getHeight() - 22);
    const int w = juce::roundToInt ((float) lw * pixelScale), h = juce::roundToInt ((float) lh * pixelScale);
    if (! phosphor.isValid() || phosphor.getWidth() != w || phosphor.getHeight() != h)
    {
        // software image: we read/modify pixels every frame, never round-trip through the GPU
        phosphor = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    }

    // fade previous frames (afterglow), framerate-independent
    {
        const auto keep = std::pow (juce::jlimit (0.0f, 0.97f, t.persistence), an.frameMs / 16.7f);
        juce::Image::BitmapData bd (phosphor, juce::Image::BitmapData::readWrite);
        const auto k = (uint32_t) (keep * 256.0f);
        // premultiplied ARGB scaled two channels at a time (SWAR): ~4x faster than per-channel
        for (int y = 0; y < h; ++y)
        {
            auto* line = reinterpret_cast<uint32_t*> (bd.getLinePointer (y));
            for (int x = 0; x < w; ++x)
            {
                const auto px = line[x];
                if (px == 0) continue;
                const auto rb = ((px & 0x00ff00ffu) * k >> 8) & 0x00ff00ffu;
                const auto ag = (((px >> 8) & 0x00ff00ffu) * k) & 0xff00ff00u;
                line[x] = (ag | rb) < 0x01000000u ? 0u : (ag | rb);   // drop invisible residue
            }
        }
    }

    const auto sr = an.getSampleRate();
    const int n = juce::jlimit (256, 8192, (int) (sr * juce::jmax (an.frameMs, 16.7f) / 1000.0 * 1.2));
    const int start = VisualAnalyzer::latestSize - n;
    const auto& L = an.latestL; const auto& R = an.latestR;

    float peak = 1.0e-4f;
    for (int i = start; i < VisualAnalyzer::latestSize; ++i) peak = juce::jmax (peak, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]));
    const auto targetGain = settings.getBool (id::xyAutoGain) ? juce::jlimit (1.0f, 40.0f, 0.9f / peak) : 1.0f;
    gain += (targetGain - gain) * (targetGain < gain ? 0.5f : 0.05f);

    const auto cx = (float) lw * 0.5f, cy = (float) lh * 0.5f;
    const auto radius = juce::jmin ((float) lw, (float) lh) * 0.47f;
    // M = (L + R) / 2 up, S = (R - L) / 2 across: a full-scale mono signal reaches the circle's top,
    // full-scale anti-phase its sides, one channel alone 0.71 of the way out on the L / R diagonals (x gain)
    const auto k = gain * radius * 0.5f;
    const auto lim = radius * 1.12f;

    juce::Graphics pg (phosphor);
    pg.addTransform (juce::AffineTransform::scale (pixelScale));
    const bool dots = settings.getBool (id::xyDots);
    juce::Path p;
    for (int i = start; i < VisualAnalyzer::latestSize; ++i)
    {
        const auto l = L[(size_t) i], r = R[(size_t) i];
        const auto x = cx + juce::jlimit (-lim, lim, (r - l) * k);
        const auto y = cy - juce::jlimit (-lim, lim, (l + r) * k);
        if (dots) p.addRectangle (x - 0.6f, y - 0.6f, 1.2f, 1.2f);
        else if (i == start) p.startNewSubPath (x, y);
        else p.lineTo (x, y);
    }

    if (dots) { pg.setColour (t[Role::beam].withAlpha (0.8f)); pg.fillPath (p); }
    else
    {
        // the afterglow already blooms the trace: one soft halo + a thin core is enough
        // (wide multi-pass strokes into an offscreen image are the expensive part)
        const juce::PathStrokeType::JointStyle joint = juce::PathStrokeType::beveled;
        if (t.glow > 0.05f)
        {
            pg.setColour (t[Role::beam].withAlpha (0.22f * t.glow));
            pg.strokePath (p, juce::PathStrokeType (t.beamWidth * 2.4f, joint));
        }
        pg.setColour (t[Role::beam].withAlpha (0.8f));
        pg.strokePath (p, juce::PathStrokeType (juce::jmax (0.8f, t.beamWidth * 0.75f), joint));
    }

    repaint();
}

void XYDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    auto plot = r.withTrimmedBottom (22.0f);
    const auto c = plot.getCentre();
    const auto radius = juce::jmin (plot.getWidth(), plot.getHeight()) * 0.47f;

    if (t.graticule)
        suite::draw::graticule (g, juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c), t, 8, 8);

    // guides: M vertical, S horizontal, L/R diagonals, unit circle
    g.setColour (t[Role::grid]);
    g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c), 1.0f);
    g.drawLine (c.x, c.y - radius, c.x, c.y + radius, 1.0f);
    g.drawLine (c.x - radius, c.y, c.x + radius, c.y, 1.0f);
    const auto d = radius * 0.7071f;
    g.drawLine (c.x - d, c.y - d, c.x + d, c.y + d, 1.0f);
    g.drawLine (c.x + d, c.y - d, c.x - d, c.y + d, 1.0f);

    g.setFont (suite::labelFont (9.0f));
    g.setColour (t[Role::screenText].withAlpha (0.5f));
    g.drawText ("M", juce::Rectangle<float> (20, 12).withCentre ({ c.x, c.y - radius - 8.0f }), juce::Justification::centred);
    g.drawText ("L", juce::Rectangle<float> (20, 12).withCentre ({ c.x - d - 8.0f, c.y - d - 8.0f }), juce::Justification::centred);
    g.drawText ("R", juce::Rectangle<float> (20, 12).withCentre ({ c.x + d + 8.0f, c.y - d - 8.0f }), juce::Justification::centred);
    g.drawText ("S", juce::Rectangle<float> (20, 12).withCentre ({ c.x - radius - 10.0f, c.y }), juce::Justification::centred);

    if (phosphor.isValid())
    {
        const auto origin = getLocalBounds().toFloat().reduced (2.5f).getTopLeft();
        g.setOpacity (0.5f);         // the afterglow layer at half strength (images take the current alpha)
        g.drawImage (phosphor, juce::Rectangle<float> (origin.x, origin.y,
                                                       (float) phosphor.getWidth() / pixelScale, (float) phosphor.getHeight() / pixelScale));
    }

    // correlation bar
    auto bar = r.removeFromBottom (22.0f).reduced (14.0f, 7.0f);
    const auto corr = an.meters.correlation;
    g.setColour (t[Role::grid]);
    g.fillRoundedRectangle (bar, 3.0f);
    const auto zeroX = bar.getCentreX();
    const auto x = bar.getX() + (corr + 1.0f) * 0.5f * bar.getWidth();
    const auto col = corr < 0.0f ? t[Role::bad] : (corr < 0.3f ? t[Role::warn] : t[Role::good]);
    g.setColour (col.withAlpha (0.8f));
    g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (zeroX, x), bar.getY(), std::abs (x - zeroX), bar.getHeight()), 2.0f);
    g.setColour (t[Role::screenText].withAlpha (0.6f));
    g.fillRect (zeroX - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
    g.setFont (suite::mono (9.0f));
    g.drawText ("-1", bar.withTrimmedLeft (-12.0f).withWidth (12.0f).translated (-2.0f, 0), juce::Justification::centredRight);
    g.drawText ("+1", bar.withX (bar.getRight() + 3.0f).withWidth (14.0f), juce::Justification::centredLeft);

    // the amplitude scale: the circle is this level (auto gain zooms in on quiet signals)
    g.setColour (t[Role::screenText].withAlpha (0.5f));
    g.drawText ((gain > 1.01f ? "x" + juce::String (gain, 1) + "  " : juce::String())
                    + "circle " + juce::String (juce::Decibels::gainToDecibels (1.0f / gain), 1) + " dBFS",
                plot.reduced (10.0f, 6.0f), juce::Justification::bottomLeft);
    g.setColour (t[Role::screenText].withAlpha (0.6f));
    g.drawText ("width " + juce::String (juce::roundToInt (an.meters.width * 100.0f)) + "%", plot.reduced (10.0f, 6.0f), juce::Justification::bottomRight);
}

//==============================================================================
//  SPECTRUM
//==============================================================================
static constexpr float fMin = 20.0f, fMax = 20000.0f;

float SpectrumDisplay::xForFreq (float f, juce::Rectangle<float> r) const
{
    return r.getX() + r.getWidth() * std::log (f / fMin) / std::log (fMax / fMin);
}

float SpectrumDisplay::freqForX (float x, juce::Rectangle<float> r) const
{
    return fMin * std::pow (fMax / fMin, (x - r.getX()) / r.getWidth());
}

float SpectrumDisplay::yForDb (float db, juce::Rectangle<float> r) const
{
    const auto floor = settings.getFloat (id::specFloor);
    const auto top = 6.0f;
    return r.getY() + r.getHeight() * (top - db) / (top - floor);
}

juce::Path SpectrumDisplay::buildCurve (const std::vector<float>& spec, juce::Rectangle<float> r, bool closeForFill) const
{
    juce::Path p;
    if (an.binHz <= 0.0f || spec.empty()) return p;
    const int bins = (int) spec.size();

    auto valueAt = [&] (float x)
    {
        const auto f0 = freqForX (x - 0.5f, r), f1 = freqForX (x + 0.5f, r);
        const auto b0 = f0 / an.binHz, b1 = f1 / an.binHz;
        if (b1 - b0 >= 1.0f)
        {
            float m = -200.0f;
            for (int b = (int) b0; b <= (int) b1 && b < bins; ++b) m = juce::jmax (m, spec[(size_t) b]);
            return m;
        }
        // interpolate between bins (cosine) for smooth low end
        const auto fb = juce::jlimit (0.0f, (float) bins - 2.0f, (f0 + f1) * 0.5f / an.binHz);
        const auto i = (int) fb;
        const auto frac = fb - (float) i;
        const auto mu = (1.0f - std::cos (frac * juce::MathConstants<float>::pi)) * 0.5f;
        return spec[(size_t) i] * (1.0f - mu) + spec[(size_t) i + 1] * mu;
    };

    const auto step = 1.5f;
    bool first = true;
    for (float x = r.getX(); x <= r.getRight(); x += step)
    {
        const auto y = juce::jlimit (r.getY() - 2.0f, r.getBottom() + 2.0f, yForDb (valueAt (x), r));
        if (first) { p.startNewSubPath (x, closeForFill ? r.getBottom() + 2.0f : y); if (closeForFill) p.lineTo (x, y); first = false; }
        else p.lineTo (x, y);
    }
    if (closeForFill)
    {
        p.lineTo (r.getRight(), r.getBottom() + 2.0f);
        p.closeSubPath();
    }
    return p;
}

void SpectrumDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Channels", id::specMode, { "Mid (mono sum)", "Left / Right", "Mid / Side" }, { 0, 1, 2 });
    addChoice (m, "Slope", id::slope, { "0 dB/oct (flat)", "3 dB/oct", "4.5 dB/oct (pink-ish)", "6 dB/oct" }, { 0.0f, 3.0f, 4.5f, 6.0f });
    addChoice (m, "Resolution", id::fftOrder, { "Fast (2048)", "Normal (4096)", "High (8192)", "Ultra (16384)" }, { 11, 12, 13, 14 });
    addChoice (m, "Smoothing", id::specSmoothing, { "Fast", "Medium", "Slow" }, { 0, 1, 2 });
    addChoice (m, "Range", id::specFloor, { "60 dB", "90 dB", "120 dB" }, { -60.0f, -90.0f, -120.0f });
    addToggle (m, "Peak hold", id::peakHold);
    m.addItem ("Reset peak hold", [this] { an.resetPeakHolds(); });
}

void SpectrumDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    auto plot = r.withTrimmedBottom (16.0f).withTrimmedRight (28.0f).withTrimmedTop (18.0f);

    // grid: cached, or drawn live in detached (transparent) windows
    auto drawGrid = [&] (juce::Graphics& gg)
    {
    gg.setFont (suite::mono (9.0f));
    const float freqs[] = { 20.f, 30.f, 40.f, 50.f, 60.f, 70.f, 80.f, 90.f, 100.f, 200.f, 300.f, 400.f, 500.f, 600.f, 700.f, 800.f, 900.f, 1000.f,
                            2000.f, 3000.f, 4000.f, 5000.f, 6000.f, 7000.f, 8000.f, 9000.f, 10000.f, 20000.f };
    const bool majors[]  = { 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1 };
    for (size_t fi = 0; fi < std::size (freqs); ++fi)
    {
        const auto f = freqs[fi];
        const bool major = majors[fi];
        gg.setColour (major ? t[Role::grid].brighter (0.15f) : t[Role::grid].withAlpha (0.5f));
        const auto x = xForFreq (f, plot);
        drawVLine (gg, x, plot);
        if (major)
        {
            gg.setColour (t[Role::screenText].withAlpha (0.5f));
            const auto txt = f >= 1000.f ? juce::String ((int) (f / 1000.f)) + "k" : juce::String ((int) f);
            auto lr = juce::Rectangle<float> (32, 14).withCentre ({ x, plot.getBottom() + 8.0f });
            if (lr.getX() < plot.getX()) lr.setX (plot.getX() + 2.0f);
            if (lr.getRight() > plot.getRight()) lr.setX (plot.getRight() - lr.getWidth());
            gg.drawText (txt, lr, juce::Justification::centred);
        }
    }
    const auto floor = settings.getFloat (id::specFloor);
    for (float db = 0.0f; db >= floor; db -= (floor < -100.0f ? 24.0f : 12.0f))
    {
        const auto y = yForDb (db, plot);
        gg.setColour (t[Role::grid].withAlpha (db > -0.5f ? 1.0f : 0.7f));
        drawHLine (gg, y, plot);
        gg.setColour (t[Role::screenText].withAlpha (0.45f));
        gg.drawText (juce::String ((int) db), juce::Rectangle<float> (plot.getRight() + 2.0f, y - 7.0f, 24.0f, 14.0f), juce::Justification::centredLeft);
    }
    };
    if (suite::draw::inTransparentWindow (*this))
        drawGrid (g);
    else
    {
        const auto key = juce::String (getWidth()) + "x" + juce::String (getHeight()) + settings.get (id::specFloor).toString();
        if (! grid.isValid() || key != gridKey)
        {
            gridKey = key;
            grid = suite::draw::cacheImage (*this, juce::Image::ARGB, getWidth(), getHeight(), true);
            juce::Graphics gg (grid);
            drawGrid (gg);
        }
        g.drawImageAt (grid, 0, 0);
    }

    const auto peakPath = settings.getBool (id::peakHold) ? buildCurve (an.specPeak, plot, false) : juce::Path();
    const auto fill = buildCurve (an.specA, plot, true);
    const auto line = buildCurve (an.specA, plot, false);

    juce::ColourGradient grad (t[Role::beam].withAlpha (0.32f), 0, plot.getY(), t[Role::beam].withAlpha (0.02f), 0, plot.getBottom(), false);
    g.setGradientFill (grad);
    g.fillPath (fill);

    if (an.hasSecondTrace)
        suite::draw::beam (g, buildCurve (an.specB, plot, false), t[Role::beamAlt].withMultipliedAlpha (0.9f), t, 0.9f);

    suite::draw::beam (g, line, t[Role::beam], t);

    if (! peakPath.isEmpty())
    {
        g.setColour (t[Role::screenText].withAlpha (0.35f));
        g.strokePath (peakPath, juce::PathStrokeType (1.0f));
    }

    // legend
    if (an.hasSecondTrace)
    {
        const bool lr = settings.getInt (id::specMode) == 1;
        g.setFont (suite::labelFont (9.0f));
        auto lg = r.reduced (10.0f, 7.0f).removeFromTop (12.0f).withTrimmedLeft (90.0f);
        g.setColour (t[Role::beam]);    g.drawText (lr ? "L" : "MID",  lg.removeFromLeft (34.0f), juce::Justification::centredLeft);
        g.setColour (t[Role::beamAlt]); g.drawText (lr ? "R" : "SIDE", lg.removeFromLeft (40.0f), juce::Justification::centredLeft);
    }

    // the display slope: the curve is tilted around 1 kHz (so music reads flat); the axis is tilted with it,
    // the read-out below is not
    const auto slope = settings.getFloat (id::slope);
    if (std::abs (slope) > 0.01f)
    {
        g.setFont (suite::labelFont (8.5f));
        g.setColour (t[Role::screenText].withAlpha (0.55f));
        g.drawText ("SLOPE " + juce::String (slope > 0 ? "+" : "") + juce::String (slope, 1) + " dB/OCT @ 1K",
                    plot.reduced (6.0f, 3.0f).removeFromTop (12.0f), juce::Justification::centredRight);
    }

    // hover read-out: the tone under the cursor at its true frequency and level (dBFS, no slope):
    // the nearest peak, interpolated between the FFT bins and corrected for the window
    if (mousePos && plot.contains (*mousePos) && ! an.specA.empty() && an.binHz > 0.0f)
    {
        const auto fCursor = freqForX (mousePos->x, plot);
        const int numBins = (int) an.specA.size();
        auto untilted = [&] (int k) { return (double) an.specA[(size_t) juce::jlimit (0, numBins - 1, k)]
                                               - slope * std::log2 (juce::jmax (1.0, (double) k * an.binHz) / 1000.0); };
        const auto k = juce::jlimit (1, numBins - 2, (int) std::round (fCursor / an.binHz));
        // search a few pixels around the cursor (more bins where they are dense)
        const int range = juce::jlimit (2, 40, (int) std::ceil ((freqForX (mousePos->x + 6.0f, plot) - fCursor) / an.binHz));
        auto pk = spectrum::refinePeak (untilted, k, range, numBins);
        // the mouse is still: keep reading the same tone; move to another only if this one is gone
        // or the other is clearly louder (3 dB) - in music two neighbours trade places all the time
        const bool still = heldBin > 0.0 && mousePos->getDistanceFrom (heldMouse) < 3.0f;
        if (! still) heldMouse = *mousePos;
        if (still && std::abs (heldBin - (double) k) <= (double) range + 1.0)
        {
            const auto held = spectrum::refinePeak (untilted, (int) std::round (heldBin), 1, numBins);
            if (held.found && held.prominence > 3.0 && ! (pk.found && pk.db > held.db + 3.0))
                pk = held;
        }
        heldBin = (pk.found && pk.prominence > 3.0) ? pk.bin : -1.0;
        const bool onTone = pk.found && pk.prominence > 3.0;
        const float f = onTone ? (float) (pk.bin * an.binHz) : fCursor;
        const float db = onTone ? (float) pk.db : (float) untilted (k);
        const float shownDb = db + slope * std::log2 (juce::jmax (1.0f, f) / 1000.0f);     // where it sits on the curve

        const auto midi = 69.0f + 12.0f * std::log2 (f / 440.0f);
        const auto note = juce::roundToInt (midi);
        const auto cents = juce::roundToInt ((midi - (float) note) * 100.0f);
        const auto noteName = juce::MidiMessage::getMidiNoteName (note, true, true, 4);

        const auto x = xForFreq (f, plot);
        g.setColour (t[Role::accent].withAlpha (0.45f));
        drawVLine (g, x, plot);
        g.setColour (t[Role::accent]);
        g.fillEllipse (juce::Rectangle<float> (6, 6).withCentre ({ x, yForDb (shownDb, plot) }));

        const auto ftxt = f >= 1000.0f ? juce::String (f / 1000.0f, 3) + " kHz" : juce::String (f, f < 100.0f ? 1 : 0) + " Hz";
        // the musical note only where MIDI names one (C-1 .. G9, i.e. up to ~12.5 kHz)
        const auto noteText = (note >= 0 && note <= 127) ? "  " + noteName + (cents >= 0 ? " +" : " ") + juce::String (cents) + "c" : juce::String();
        drawHint (g, plot, juce::StringArray ((onTone ? "PEAK  " : "") + ftxt + noteText, juce::String (db, 1) + " dBFS"));
    }
}

//==============================================================================
//  SPECTROGRAM — scrolling, coloured with the theme
//==============================================================================
void SpectrogramDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Resolution", id::fftOrder, { "Fast (2048)", "Normal (4096)", "High (8192)", "Ultra (16384)" }, { 11, 12, 13, 14 });
    addChoice (m, "Range", id::specFloor, { "60 dB", "90 dB", "120 dB" }, { -60.0f, -90.0f, -120.0f });
    m.addItem ("Clear", [this] { image = {}; repaint(); });
}

void SpectrogramDisplay::buildLut()
{
    const auto& t = theme();
    juce::ColourGradient grad (t[Role::screen], 0, 0, juce::Colours::white, 255, 0, false);
    grad.addColour (0.25, t[Role::beamAlt].withMultipliedBrightness (0.45f).interpolatedWith (t[Role::screen], 0.35f));
    grad.addColour (0.55, t[Role::beam].withMultipliedBrightness (0.85f));
    grad.addColour (0.80, t[Role::meterMid]);
    grad.addColour (0.93, t[Role::meterHigh]);
    lut.resize (256);
    for (int i = 0; i < 256; ++i)
        lut[(size_t) i] = grad.getColourAtPosition ((double) i / 255.0).getPixelARGB();
}

void SpectrogramDisplay::frame()
{
    an.requestSpectrum();
    if (an.frameCounter == lastFrame) { repaint(); return; }
    lastFrame = an.frameCounter;

    auto area = getLocalBounds().toFloat().reduced (2.5f).withTrimmedLeft (30.0f);
    const int w = juce::jmax (8, (int) area.getWidth()), h = juce::jmax (8, (int) area.getHeight());
    if (! image.isValid() || image.getWidth() != w || image.getHeight() != h)
    {
        // new size: resample what we have (oldest column on the left) instead of starting over
        std::vector<uint8_t> resized ((size_t) (w * h), 0);
        if (! history.empty() && histW > 0 && histH > 0)
            for (int x = 0; x < w; ++x)
            {
                const int src = (writeX + x * histW / w) % histW;
                for (int y = 0; y < h; ++y)
                    resized[(size_t) (y * w + x)] = history[(size_t) ((y * histH / h) * histW + src)];
            }
        history = std::move (resized);
        histW = w; histH = h;
        writeX = 0;
        image = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        recolour = true;
    }
    if (lut.empty()) buildLut();
    if (recolour)
    {
        // theme changed (or new size): paint the whole history again with the new colours
        juce::Image::BitmapData all (image, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                all.setPixelColour (x, y, juce::Colour (lut[history[(size_t) (y * w + x)]]));
        recolour = false;
    }

    const auto floor = settings.getFloat (id::specFloor);
    const auto& spec = an.specRaw;
    const int bins = (int) spec.size();
    if (bins < 4 || an.binHz <= 0.0f) return;

    juce::Image::BitmapData bd (image, writeX, 0, 1, h, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
    {
        const auto norm0 = 1.0f - ((float) y + 1.0f) / (float) h, norm1 = 1.0f - (float) y / (float) h;
        const auto f0 = fMin * std::pow (fMax / fMin, norm0), f1 = fMin * std::pow (fMax / fMin, norm1);
        const auto b0 = (int) (f0 / an.binHz), b1 = juce::jmax (b0, (int) (f1 / an.binHz));
        float v = -200.0f;
        for (int b = b0; b <= b1 && b < bins; ++b) v = juce::jmax (v, spec[(size_t) b]);
        const auto n = juce::jlimit (0.0f, 1.0f, (v - floor) / (0.0f - floor));
        const auto level = (uint8_t) (n * 255.0f);
        history[(size_t) (y * w + writeX)] = level;
        bd.setPixelColour (0, y, juce::Colour (lut[level]));
    }
    writeX = (writeX + 1) % w;
    repaint();
}

void SpectrogramDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    auto area = getLocalBounds().toFloat().reduced (2.5f).withTrimmedLeft (30.0f);

    if (image.isValid())
    {
        const int w = image.getWidth(), h = image.getHeight();
        const int x0 = (int) area.getX(), y0 = (int) area.getY();
        // oldest part (from writeX to end) on the left, newest on the right
        g.drawImage (image, x0, y0, w - writeX, h, writeX, 0, w - writeX, h);
        if (writeX > 0) g.drawImage (image, x0 + (w - writeX), y0, writeX, h, 0, 0, writeX, h);
    }

    g.setFont (suite::mono (9.0f));
    for (float f : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f })
    {
        const auto y = area.getBottom() - area.getHeight() * std::log (f / fMin) / std::log (fMax / fMin);
        g.setColour (t[Role::screenText].withAlpha (0.18f));
        g.fillRect (area.getX(), y, 6.0f, 1.0f);
        g.setColour (t[Role::screenText].withAlpha (0.5f));
        g.drawText (f >= 1000.f ? juce::String ((int) (f / 1000.f)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (r.getX() + 2.0f, y - 7.0f, 26.0f, 14.0f), juce::Justification::centredRight);
    }
}

//==============================================================================
//  LOUDNESS HISTORY
//==============================================================================
void LoudnessDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Time span", id::loudMinutes, { "15 s", "30 s", "1 min", "3 min", "10 min" }, { 0.25f, 0.5f, 1.0f, 3.0f, 10.0f });
    m.addItem ("Reset integrated (R)", [this] { proc.engine.requestReset(); });
}

void LoudnessDisplay::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    settings.set (id::loudMinutes, juce::jlimit (0.25f, 13.0f, settings.getFloat (id::loudMinutes) * (w.deltaY > 0 ? 0.8f : 1.25f)));
}

void LoudnessDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const auto& m = an.meters;
    auto plot = r.withTrimmedTop (20.0f).withTrimmedBottom (16.0f).withTrimmedRight (40.0f).withTrimmedLeft (8.0f);

    const auto target = settings.targetLufs();
    const auto top = target + 9.0f, bottom = target - 27.0f;
    auto yFor = [&] (float lufs) { return plot.getY() + plot.getHeight() * (top - juce::jlimit (bottom - 3.0f, top + 1.0f, lufs)) / (top - bottom); };

    // tolerance band ±1 LU around target
    g.setColour (t[Role::good].withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), yFor (target + 1.0f), plot.getRight(), yFor (target - 1.0f)));

    g.setFont (suite::mono (9.0f));
    for (float v = top; v >= bottom; v -= 6.0f)
    {
        g.setColour (t[Role::grid]);
        drawHLine (g, yFor (v), plot);
        g.setColour (t[Role::screenText].withAlpha (0.45f));
        g.drawText (juce::String ((int) std::round (v)), juce::Rectangle<float> (plot.getRight() + 4.0f, yFor (v) - 7.0f, 34.0f, 14.0f), juce::Justification::centredLeft);
    }

    const auto minutes = settings.getFloat (id::loudMinutes);
    const int n = juce::jlimit (20, 7800, (int) (minutes * 600.0f));
    points.resize ((size_t) n);
    const int got = proc.engine.loudnessHistory.copyLatest (points.data(), n);

    // time grid
    const auto secs = minutes * 60.0f;
    const auto stepS = secs <= 30.0f ? 5.0f : (secs <= 60.0f ? 10.0f : (secs <= 180.0f ? 30.0f : 60.0f));
    for (float s = stepS; s < secs; s += stepS)
    {
        const auto x = plot.getRight() - plot.getWidth() * s / secs;
        g.setColour (t[Role::grid].withAlpha (0.6f));
        drawVLine (g, x, plot);
        g.setColour (t[Role::screenText].withAlpha (0.4f));
        g.drawText ("-" + (s >= 60.0f ? juce::String (s / 60.0f, 0) + "m" : juce::String ((int) s) + "s"),
                    juce::Rectangle<float> (40, 14).withCentre ({ x, plot.getBottom() + 8.0f }), juce::Justification::centred);
    }

    // skip the leading part where loudness was not measured yet (no vertical jump from -inf)
    int first = 0;
    while (first < got && points[(size_t) first].shortTerm <= -70.0f && points[(size_t) first].momentary <= -70.0f) ++first;

    if (got - first > 1)
    {
        juce::Path st, mo, stLine;
        const auto dx = plot.getWidth() / (float) n;
        const auto x0 = plot.getRight() - dx * (float) got;
        auto xAt = [&] (int i) { return x0 + dx * (float) i; };

        st.startNewSubPath (xAt (first), plot.getBottom());
        for (int i = first; i < got; ++i)
        {
            const auto x = xAt (i);
            const auto ys = yFor (points[(size_t) i].shortTerm), ym = yFor (points[(size_t) i].momentary);
            st.lineTo (x, ys);
            if (i == first) { mo.startNewSubPath (x, ym); stLine.startNewSubPath (x, ys); }
            else            { mo.lineTo (x, ym); stLine.lineTo (x, ys); }
        }
        st.lineTo (xAt (got - 1), plot.getBottom());
        st.closeSubPath();

        g.setGradientFill (juce::ColourGradient (t[Role::beam].withAlpha (0.35f), 0, plot.getY(), t[Role::beam].withAlpha (0.03f), 0, plot.getBottom(), false));
        g.fillPath (st);
        g.setColour (t[Role::beamAlt].withAlpha (0.55f));
        g.strokePath (mo, juce::PathStrokeType (1.0f));
        auto th = t; th.glow *= 0.6f;
        suite::draw::beam (g, stLine, t[Role::beam], th);
    }

    // target line
    const auto ty = yFor (target);
    g.setColour (t[Role::accent]);
    const float dash[] = { 5.0f, 4.0f };
    g.drawDashedLine (juce::Line<float> (plot.getX(), ty, plot.getRight(), ty), dash, 2, 1.2f);
    suite::draw::label (g, "target " + juce::String (target, 0), juce::Rectangle<float> (plot.getX() + 6.0f, ty - 15.0f, 120.0f, 12.0f), t[Role::accent], 8.5f);

    // integrated
    if (m.integrated > -70.0f)
    {
        const auto iy = yFor (m.integrated);
        g.setColour (t[Role::screenText].withAlpha (0.7f));
        g.fillRect (plot.getRight() - 46.0f, iy - 0.5f, 46.0f, 1.5f);
        g.setFont (suite::mono (9.5f, true));
        g.drawText ("I " + juce::String (m.integrated, 1), juce::Rectangle<float> (plot.getRight() - 80.0f, iy - 14.0f, 76.0f, 12.0f), juce::Justification::centredRight);
    }

    // legend
    g.setFont (suite::labelFont (9.0f));
    auto lg = r.reduced (10.0f, 7.0f).removeFromTop (12.0f).withTrimmedLeft (90.0f);
    g.setColour (t[Role::beam]);    g.drawText ("SHORT-TERM", lg.removeFromLeft (86.0f), juce::Justification::centredLeft);
    g.setColour (t[Role::beamAlt]); g.drawText ("MOMENTARY", lg.removeFromLeft (80.0f), juce::Justification::centredLeft);
}

//==============================================================================
//  WAVEFORM HISTORY
//==============================================================================
void WaveformDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Time span", id::waveSeconds, { "2 s", "4 s", "8 s", "15 s", "30 s" }, { 2.0f, 4.0f, 8.0f, 15.0f, 30.0f });
    m.addItem ("Reset true-peak max", [this] { proc.engine.requestTruePeakReset(); an.clearClips(); });
}

void WaveformDisplay::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    settings.set (id::waveSeconds, juce::jlimit (1.0f, 40.0f, settings.getFloat (id::waveSeconds) * (w.deltaY > 0 ? 0.8f : 1.25f)));
}

void WaveformDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    auto plot = r.withTrimmedTop (20.0f).withTrimmedBottom (10.0f).reduced (8.0f, 0.0f);
    const auto mid = plot.getCentreY();
    const auto halfH = plot.getHeight() * 0.5f;

    g.setColour (t[Role::grid]);
    drawHLine (g, mid, plot);
    g.setFont (suite::mono (8.5f));
    for (float lvl : { 0.5f, 1.0f })
    {
        g.setColour (t[Role::grid]);
        drawHLine (g, mid - halfH * lvl, plot);
        drawHLine (g, mid + halfH * lvl, plot);
        g.setColour (t[Role::screenText].withAlpha (0.4f));        // linear amplitude: 1.0 = 0 dBFS, 0.5 = -6 dBFS
        g.drawText (lvl > 0.9f ? "0" : "-6", juce::Rectangle<float> (plot.getX() + 2.0f, mid - halfH * lvl, 22.0f, 11.0f), juce::Justification::centredLeft);
    }

    // ceiling lines
    const auto ceilLin = juce::Decibels::decibelsToGain (settings.ceiling());
    g.setColour (t[Role::bad].withAlpha (0.55f));
    const float dash[] = { 4.0f, 4.0f };
    g.drawDashedLine ({ plot.getX(), mid - halfH * ceilLin, plot.getRight(), mid - halfH * ceilLin }, dash, 2, 1.0f);
    g.drawDashedLine ({ plot.getX(), mid + halfH * ceilLin, plot.getRight(), mid + halfH * ceilLin }, dash, 2, 1.0f);

    const auto sr = an.getSampleRate();
    const auto secs = settings.getFloat (id::waveSeconds);
    const int n = juce::jlimit (16, 8000, (int) (secs * sr / 256.0));
    points.resize ((size_t) n);
    const int got = proc.engine.waveHistory.copyLatest (points.data(), n);
    if (got < 2) return;

    const auto pixels = juce::jmax (1, (int) plot.getWidth());
    const auto perPx = (float) n / (float) pixels;
    juce::Path env, rms;
    juce::RectangleList<float> clips;
    std::vector<juce::Point<float>> lower;
    lower.reserve ((size_t) pixels);

    for (int px = 0; px < pixels; ++px)
    {
        const auto i0 = (int) ((float) px * perPx) - (n - got);
        const auto i1 = juce::jmax (i0 + 1, (int) ((float) (px + 1) * perPx) - (n - got));
        if (i1 <= 0) continue;
        float lo = 0, hi = 0, rm = 0, tp = 0;
        for (int i = juce::jmax (0, i0); i < i1 && i < got; ++i)
        {
            const auto& p = points[(size_t) i];
            lo = juce::jmin (lo, p.minL, p.minR);
            hi = juce::jmax (hi, p.maxL, p.maxR);
            rm = juce::jmax (rm, p.rms);
            tp = juce::jmax (tp, p.truePeak);
        }
        const auto x = plot.getX() + (float) px;
        const auto yHi = mid - juce::jmin (1.05f, hi) * halfH;
        const auto yLo = mid - juce::jmax (-1.05f, lo) * halfH;
        if (lower.empty()) env.startNewSubPath (x, yHi); else env.lineTo (x, yHi);
        lower.push_back ({ x, yLo });
        rms.addRectangle (x, mid - rm * halfH, 1.0f, juce::jmax (1.0f, rm * 2.0f * halfH));
        if (tp > ceilLin || hi >= ceilLin || -lo >= ceilLin) clips.add (x, plot.getY(), 1.0f, plot.getHeight());   // over the dBTP ceiling: true peaks
    }
    for (auto it = lower.rbegin(); it != lower.rend(); ++it) env.lineTo (*it);
    env.closeSubPath();

    g.setColour (t[Role::bad].withAlpha (0.14f));
    g.fillRectList (clips);
    g.setColour (t[Role::beam].withAlpha (0.42f));
    g.fillPath (env);
    g.setColour (t[Role::beam]);
    g.fillPath (rms);
    g.setColour (t[Role::beam].withAlpha (0.8f));
    g.strokePath (env, juce::PathStrokeType (0.8f));

    g.setFont (suite::mono (9.0f));
    g.setColour (t[Role::screenText].withAlpha (0.5f));
    g.drawText (juce::String (secs, secs < 10.0f ? 1 : 0) + " s", r.reduced (10.0f, 6.0f), juce::Justification::bottomRight);
    g.setColour (t[Role::bad].withAlpha (0.8f));
    g.drawText ("ceiling " + juce::String (settings.ceiling(), 1) + " dBTP", plot.withHeight (14.0f).translated (0, halfH * (1.0f - ceilLin) - 16.0f), juce::Justification::centredRight);
}

//==============================================================================
std::unique_ptr<Display> createDisplay (ViewType v, VisualhzrProcessor& p)
{
    switch (v)
    {
        case ViewType::scope:       return std::make_unique<ScopeDisplay> (p);
        case ViewType::xy:          return std::make_unique<XYDisplay> (p);
        case ViewType::spectrum:    return std::make_unique<SpectrumDisplay> (p);
        case ViewType::spectrogram: return std::make_unique<SpectrogramDisplay> (p);
        case ViewType::loudness:    return std::make_unique<LoudnessDisplay> (p);
        case ViewType::waveform:    return std::make_unique<WaveformDisplay> (p);
        case ViewType::vu:          return std::make_unique<VUDisplay> (p);
        case ViewType::stereometer: return std::make_unique<StereometerDisplay> (p);
        case ViewType::art:         return std::make_unique<ArtDisplay> (p);
        case ViewType::tempo:       return std::make_unique<TempoKeyDisplay> (p);
        case ViewType::count:       break;
    }
    return std::make_unique<SpectrumDisplay> (p);
}

} // namespace visualhzr
