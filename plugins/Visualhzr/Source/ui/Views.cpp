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

/** The numbers of a scale, none over another: draw the most useful ones first, a number that has no room
    left is skipped. */
struct ScaleText
{
    ScaleText (juce::Graphics& gr, juce::Font f, float gapX = 5.0f, float gapY = 1.0f)
        : g (gr), font (std::move (f)), dx (gapX), dy (gapY) {}

    /** `over`: a plate in this theme's colours behind it, for a text that sits on a trace.
        A number is there whole or not at all: cut, "-1.0" would read "0". */
    bool draw (const juce::String& text, juce::Rectangle<float> area, juce::Justification j, const suite::Theme* over = nullptr)
    {
        const auto box = j.appliedToRectangle (juce::Rectangle<float> (suite::textWidth (font, text), font.getHeight() * 0.8f), area);
        if (box.getWidth() > area.getWidth() + 1.0f) return false;
        for (auto& t : taken) if (t.intersects (box)) return false;
        taken.push_back (box.expanded (dx, dy));
        if (over != nullptr)
        {
            juce::Graphics::ScopedSaveState state (g);
            suite::draw::plate (g, box.expanded (3.0f, 2.5f), *over, 0.65f);
        }
        g.setFont (font);
        g.drawText (text, area, j, false);
        return true;
    }

    juce::Graphics& g;
    juce::Font font;
    float dx, dy;
    std::vector<juce::Rectangle<float>> taken;
};

/** Names of the traces in their own colours, on one row: in full if they fit, else their letters. */
struct LegendItem { juce::String name, letter; juce::Colour colour; };
static void legend (juce::Graphics& g, juce::Rectangle<float> row, float size, const std::vector<LegendItem>& items)
{
    const auto font = suite::labelFont (size);
    auto widthOf = [&] (bool full)
    {
        float w = 0.0f;
        for (auto& i : items) w += suite::textWidth (font, full ? i.name : i.letter) + 12.0f;
        return w;
    };
    const bool full = widthOf (true) <= row.getWidth() + 12.0f;
    g.setFont (font);
    for (auto& i : items)
    {
        const auto& text = full ? i.name : i.letter;
        const float w = suite::textWidth (font, text) + 12.0f;
        g.setColour (i.colour);
        g.drawText (text, row.removeFromLeft (w), juce::Justification::centredLeft, false);
    }
}

static juce::String hzText (float f)   { return f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f); }

//==============================================================================
juce::Rectangle<float> Display::glass() const
{
    return suite::draw::screenInner (getLocalBounds().toFloat().reduced (1.0f), theme());
}

juce::String Display::title() const
{
    const auto name = suite::draw::capitals (viewNames()[(int) type()]);
    return suite::draw::fitting (suite::labelFont (smallText()), { "// " + name, name }, glass().getWidth() - 24.0f);
}

float Display::titleRight() const
{
    return glass().getX() + 12.0f + suite::textWidth (suite::labelFont (smallText()), title());
}

float Display::frozenTag() const
{
    return an.frozen ? suite::textWidth (suite::labelFont (smallText()), "FROZEN") + 12.0f : 0.0f;
}

void Display::nextFrame()
{
    const bool still = dimsInStandby() && ! hovering && theme().mascot == 0;
    if (still && rest.skips (an, settings, juce::Time::getMillisecondCounterHiRes())) return;
    frame();
}

juce::String Display::standbyText() const
{
    using Source = VisualhzrProcessor::Source;
    const auto source = proc.getSource();
    if (source == Source::daw) return an.shown.hostIdle ? "press play in the DAW" : "waiting for sound";
    if (! proc.getSourceStatus().startsWith ("Listening")) return "no sound: check the source";
    return source == Source::system ? "nothing is playing" : "no sound on the input";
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
    backdropScale = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * backdropScale));
    const int h = juce::jmax (1, juce::roundToInt ((float) getHeight() * backdropScale));

    backdrop = suite::draw::painted (*this, juce::Image::ARGB, w, h, [&] (juce::Graphics& g)
    {
        g.addTransform (juce::AffineTransform::scale (backdropScale));
        inner = suite::draw::screen (g, getLocalBounds().toFloat().reduced (1.0f), t);
    });
    auto drawOverlay = [&] (juce::Graphics& g)
    {
        g.addTransform (juce::AffineTransform::scale (backdropScale));
        g.reduceClipRegion (suite::draw::shape (inner, t));
        suite::draw::screenOverlay (g, inner, t);
    };
    if (overlayInPicture())             // the scene's own thread lays it over the picture: ordinary memory
    {
        overlay = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        suite::draw::FastRenderer renderer (overlay, false);
        juce::Graphics g (renderer);
        drawOverlay (g);
    }
    else
        overlay = suite::draw::painted (*this, juce::Image::ARGB, w, h, drawOverlay);
}

void Display::paint (juce::Graphics& g)
{
    hintVisible = false;              // set again by drawHint if a read-out is shown this frame
    const auto& t = theme();
    const auto bounds = getLocalBounds().toFloat();
    if (! backdrop.isValid()) rebuildBackdrop();
    {
        // bezel, vignette, grime, HUD: one copy per frame (only the bezel where a picture will cover the glass)
        juce::Graphics::ScopedSaveState s (g);
        if (coversGlass()) g.excludeClipRegion (inner.reduced (juce::jmax (t.cornerRadius, t.chamfer) + 2.0f).toNearestInt());
        suite::draw::blit (g, backdrop, bounds, *this);
    }

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (suite::draw::shape (inner, t));
        // every display starts opaque: images are drawn with the alpha of the current colour
        g.setColour (juce::Colours::black);

        paintScreen (g, inner);

        const bool standby = an.shownStandby() && dimsInStandby();
        const auto nowMs = juce::Time::getMillisecondCounterHiRes();
        const auto mascotArea = inner.reduced (8.0f, 18.0f).withTrimmedBottom (14.0f);    // water line just above the label
        if (standby)
        {
            g.setColour (t[Role::screen].withAlpha (0.35f));
            g.fillRect (inner);
            if (t.mascot == 1)
                mascotPose = suite::draw::dolphin (g, mascotArea, nowMs / 1000.0, t[Role::beam], t);
            // why nothing moves, on a plate of its own so that it reads over any scale or trace: in the
            // middle of the glass (at the bottom where a mascot has the stage)
            const auto font = suite::labelFont (smallText() + 1.0f);
            auto text = suite::draw::capitals (standbyText());
            if (suite::textWidth (font, text) + 24.0f > inner.getWidth()) text = "STANDBY";
            auto box = juce::Rectangle<float> (juce::jmin (inner.getWidth(), suite::textWidth (font, text) + 24.0f), 22.0f);
            box = t.mascot == 1 ? box.withCentre ({ inner.getCentreX(), inner.getBottom() - 17.0f }) : box.withCentre (inner.getCentre());
            suite::draw::plate (g, box, t, 0.92f);
            g.setColour (t.axis().withAlpha (0.5f));
            g.drawRoundedRectangle (box.reduced (0.5f), juce::jmin (4.0f, t.cornerRadius), 1.0f);
            g.setColour (t.caption());
            g.setFont (font);
            g.drawText (text, box, juce::Justification::centred, false);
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
    if (! (overlayInPicture() && coversGlass()))
        suite::draw::blit (g, overlay, bounds, *this);    // glass + scanlines

    // title: "// SPECTRUM"
    const auto titleArea = inner.reduced (12.0f, 7.0f).removeFromTop (14.0f);
    if (showsTitle())
    {
        if (traceCanCoverTitle() && title().isNotEmpty())
            suite::draw::plate (g, titleArea.withRight (titleRight()).expanded (4.0f, 1.0f), t, 0.72f);
        suite::draw::label (g, title(), titleArea, t.caption(), smallText());
    }

    if (an.frozen)
    {
        const float w = frozenTag();
        const auto tag = titleArea.withLeft (titleArea.getRight() - w).translated (4.0f, 0.0f);
        suite::draw::plate (g, tag, t);
        suite::draw::label (g, "frozen", tag, suite::draw::readable (t[Role::accent], t[Role::screen]), smallText(), juce::Justification::centred);
    }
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
    suite::showMenu (m, *this, juce::PopupMenu::Options().withTargetComponent (this).withMousePosition());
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
    if (! an.frozen) gain += (targetGain - gain) * (targetGain < gain ? 0.5f : 0.08f);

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

        const auto names = r.reduced (12.0f, 22.0f).removeFromTop (14.0f);
        suite::draw::plate (g, names.withWidth (22.0f).expanded (4.0f, 1.0f), t, 0.72f);
        g.setFont (suite::labelFont (smallText()));
        g.setColour (t[Role::beam]);       g.drawText ("L", names, juce::Justification::left);
        g.setColour (t[Role::beamAlt]);    g.drawText ("R", names.withTrimmedLeft (14.0f), juce::Justification::left);
    }

    // the read-outs go on top of the trace, on plates: a loud hit runs through every corner of the screen
    ScaleText readouts (g, suite::mono (smallText()), 8.0f);
    g.setColour (t.axis());
    const auto shownMs = (float) span * 1000.0f / juce::jmax (1.0f, sr);
    readouts.draw (juce::String (shownMs / 10.0f, shownMs < 20.0f ? 1 : 0) + " ms/div", r.reduced (10.0f, 6.0f), juce::Justification::bottomRight, &t);
    {
        // the amplitude scale: the top of the screen is this level (auto gain zooms in on quiet signals);
        // in a narrow window without the zoom factor, which the level already tells
        g.setColour (t.axis());
        const auto level = "top " + juce::String (juce::Decibels::gainToDecibels (1.0f / gain), 1) + " dBFS";
        const auto zoom = gain > 1.01f ? "x" + juce::String (gain, 1) + "  " : juce::String();
        if (! readouts.draw (zoom + level, r.reduced (10.0f, 6.0f), juce::Justification::bottomLeft, &t))
            readouts.draw (level, r.reduced (10.0f, 6.0f), juce::Justification::bottomLeft, &t);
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

XYDisplay::Geometry XYDisplay::geometry() const
{
    Geometry geo;
    geo.plot = glass().withTrimmedBottom (correlationElsewhere ? 0.0f : (compact() ? 11.0f : 22.0f));
    geo.c = geo.plot.getCentre();
    if (compact())
    {
        // (no letters around it)
        geo.radius = juce::jmax (8.0f, juce::jmin (geo.plot.getWidth(), geo.plot.getHeight()) * 0.5f - 4.0f);
        return geo;
    }
    // room around the circle for its letters (M on top, S at the side)
    geo.radius = juce::jmax (8.0f, juce::jmin (geo.plot.getWidth() * 0.5f - 18.0f, geo.plot.getHeight() * 0.5f - 15.0f,
                                               juce::jmin (geo.plot.getWidth(), geo.plot.getHeight()) * 0.47f));
    return geo;
}

void XYDisplay::frame()
{
    if (an.frameCounter == lastFrame) { repaint(); return; }
    lastFrame = an.frameCounter;

    const auto& t = theme();
    const auto geo = geometry();
    // render at the physical pixel density (crisp on Retina / HiDPI), capped for CPU
    pixelScale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
    const int lw = juce::jmax (8, (int) std::ceil (geo.plot.getWidth())), lh = juce::jmax (8, (int) std::ceil (geo.plot.getHeight()));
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

    const auto cx = geo.c.x - geo.plot.getX(), cy = geo.c.y - geo.plot.getY();
    const auto radius = geo.radius;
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
    const auto [plot, c, radius] = geometry();
    const bool sound = ! an.shownStandby();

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

    if (phosphor.isValid())
    {
        g.setOpacity (0.5f);         // the afterglow layer at half strength (images take the current alpha)
        g.drawImage (phosphor, juce::Rectangle<float> (plot.getX(), plot.getY(),
                                                       (float) phosphor.getWidth() / pixelScale, (float) phosphor.getHeight() / pixelScale));
    }

    const float fs = smallText();
    const bool small = compact();
    if (! small)
    {
        // the directions, over the trace (a mono signal runs straight through the M)
        ScaleText letters (g, suite::labelFont (fs));
        auto letter = [&] (const char* name, juce::Point<float> at)
        {
            g.setColour (t.caption());
            letters.draw (name, juce::Rectangle<float> (20, 14).withCentre (at), juce::Justification::centred, &t);
        };
        letter ("M", { c.x, c.y - radius - 8.0f });
        // (in a small window the L would sit on the display's title: then just under it, on the same diagonal)
        const float titleBottom = r.getY() + 21.0f;
        juce::Point<float> atL { c.x - d - 8.0f, c.y - d - 8.0f };
        if (atL.y - 7.0f < titleBottom && atL.x - 6.0f < titleRight()) atL = atL.translated (titleBottom + 7.0f - atL.y, titleBottom + 7.0f - atL.y);
        letter ("L", atL);
        letter ("R", { c.x + d + 8.0f, c.y - d - 8.0f });
        letter ("S", { c.x - radius - 9.0f, c.y });
    }

    const auto corr = an.shown.correlation;
    const auto corrText = "correlation " + juce::String (corr >= 0.0f ? "+" : "") + juce::String (corr, 2);
    const auto widthText = "width " + juce::String (juce::roundToInt (an.shown.width * 100.0f)) + "%";
    const auto level = juce::Decibels::gainToDecibels (1.0f / gain);
    const auto levelText = "circle " + juce::String (std::abs (level) < 0.05f ? 0.0f : level, 1) + " dBFS";      // (never "-0.0")
    // a strip has room beside the circle: the channels' letters, and the read-outs where they fit whole
    const float beside = c.x - radius - r.getX() - 14.0f;
    if (small && beside > 14.0f)
    {
        g.setColour (t.caption());
        g.setFont (suite::labelFont (fs));
        for (int side = -1; side < 2; side += 2)
            g.drawText (side < 0 ? "L" : "R", juce::Rectangle<float> (14.0f, 12.0f).withCentre ({ c.x + (float) side * (d + 11.0f), juce::jmax (c.y - d, r.getY() + 28.0f) }), juce::Justification::centred, false);
    }

    // correlation bar (empty while nothing sounds: silence has no correlation)
    if (! correlationElsewhere)
    {
    auto bar = small ? r.removeFromBottom (11.0f).reduced (8.0f, 3.5f) : r.removeFromBottom (22.0f).reduced (18.0f, 7.0f);
    g.setColour (t[Role::grid]);
    g.fillRoundedRectangle (bar, 3.0f);
    const auto zeroX = bar.getCentreX();
    if (sound)
    {
        const auto x = bar.getX() + (corr + 1.0f) * 0.5f * bar.getWidth();
        const auto col = corr < 0.0f ? t[Role::bad] : (corr < 0.3f ? t[Role::warn] : t[Role::good]);
        g.setColour (col.withAlpha (0.8f));
        g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (zeroX, x), bar.getY(), std::abs (x - zeroX), bar.getHeight()), 2.0f);
    }
    g.setColour (t.axis());
    g.fillRect (zeroX - 0.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
    if (! small)
    {
    g.setFont (suite::mono (fs));
    g.drawText ("-1", bar.withX (bar.getX() - 17.0f).withWidth (14.0f).expanded (0.0f, 3.0f), juce::Justification::centredRight);
    g.drawText ("+1", bar.withX (bar.getRight() + 3.0f).withWidth (14.0f).expanded (0.0f, 3.0f), juce::Justification::centredLeft);
    }
    }

    // the amplitude scale: the circle is this level (auto gain zooms in on quiet signals)
    if (sound && small)
    {
        const auto font = suite::mono (fs);
        const auto row = [&] (int up) { return r.reduced (9.0f, 1.0f).removeFromBottom (12.0f).translated (0.0f, -13.0f * (float) up); };
        // a column has its room under the circle: there the read-outs have the whole width
        const bool under = r.getBottom() - (c.y + radius) > 44.0f && beside < 60.0f;
        // (beside the circle: the lower the row, the more room its curve leaves)
        auto room = [&] (int up)
        {
            if (under) return r.getWidth() - 18.0f;
            const float dy = juce::jmin (radius, juce::jmax (0.0f, row (up).getY() - c.y));
            return r.getRight() - 9.0f - (c.x + std::sqrt (juce::jmax (0.0f, radius * radius - dy * dy)) + 6.0f);
        };
        auto put = [&] (std::initializer_list<juce::String> texts, int up, juce::Justification j)
        {
            const auto text = suite::draw::fitting (font, texts, room (up));
            g.setFont (font);
            g.setColour (t.axis());
            g.drawText (text, row (up), j, false);
            return text.isNotEmpty();
        };
        const auto left = juce::Justification::centredLeft, right = under ? left : juce::Justification::centredRight;
        put ({ levelText }, under ? 2 : 0, left);
        // the bar's own name and value over it, or nothing: another number there would pass for its value
        if (! correlationElsewhere && put ({ corrText, "corr. " + corrText.fromLastOccurrenceOf (" ", false, false) }, 0, right))
            put ({ widthText }, 1, right);
    }
    bool allSaid = ! small;
    if (sound && ! small)
    {
        // the bar's name and value over it, the width over them, the scale of the picture at the left where it fits
        ScaleText readouts (g, suite::mono (fs), 8.0f, 0.0f);
        const auto area = plot.reduced (10.0f, 3.0f);
        g.setColour (t.axis());
        if (! correlationElsewhere)
        {
            allSaid = readouts.draw (corrText, area, juce::Justification::bottomRight, &t)
                   && readouts.draw (widthText, area.withTrimmedBottom (14.0f), juce::Justification::bottomRight, &t);
        }
        const auto zoom = gain > 1.01f ? "x" + juce::String (gain, 1) + "  " : juce::String();
        if (! readouts.draw (zoom + levelText, area, juce::Justification::bottomLeft, &t))
            allSaid = readouts.draw (levelText, area, juce::Justification::bottomLeft, &t) && allSaid;
    }
    // what a small window leaves out, the mouse tells
    if (sound && ! allSaid && hovering && mousePos.has_value())
        drawHint (g, r, juce::StringArray { levelText, corrText, widthText });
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
    const float fs = smallText();
    auto plot = r.withTrimmedBottom (18.0f).withTrimmedRight (30.0f).withTrimmedTop (20.0f);

    // the grid and its numbers, kept as a picture
    auto drawGrid = [&] (juce::Graphics& gg)
    {
        const float freqs[] = { 20.f, 30.f, 40.f, 50.f, 60.f, 70.f, 80.f, 90.f, 100.f, 200.f, 300.f, 400.f, 500.f, 600.f, 700.f, 800.f, 900.f, 1000.f,
                                2000.f, 3000.f, 4000.f, 5000.f, 6000.f, 7000.f, 8000.f, 9000.f, 10000.f, 20000.f };
        const bool majors[]  = { 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 1, 1 };
        for (size_t fi = 0; fi < std::size (freqs); ++fi)
        {
            gg.setColour (majors[fi] ? t[Role::grid].brighter (0.15f) : t[Role::grid].withAlpha (0.5f));
            drawVLine (gg, xForFreq (freqs[fi], plot), plot);
        }
        const auto floor = settings.getFloat (id::specFloor);
        const float step = floor < -100.0f ? 24.0f : 12.0f;
        for (float db = 0.0f; db >= floor; db -= step)
        {
            gg.setColour (t[Role::grid].withAlpha (db > -0.5f ? 1.0f : 0.7f));
            drawHLine (gg, yForDb (db, plot), plot);
        }

        // the numbers, the round ones first: in a narrow display the others are left out, never overprinted
        gg.setColour (t.axis());
        ScaleText hz (gg, suite::mono (fs), 5.0f);
        for (float f : { 100.f, 1000.f, 10000.f, 20.f, 20000.f, 500.f, 5000.f, 50.f, 200.f, 2000.f })
        {
            const auto w = suite::textWidth (hz.font, hzText (f));
            if (w + 3.0f > plot.getWidth()) continue;
            auto lr = juce::Rectangle<float> (w, 15.0f).withCentre ({ xForFreq (f, plot), plot.getBottom() + 9.0f });
            lr.setX (juce::jlimit (plot.getX() + 3.0f, juce::jmax (plot.getX() + 3.0f, plot.getRight() - w), lr.getX()));
            hz.draw (hzText (f), lr, juce::Justification::centred);
        }
        gg.setFont (hz.font);
        float labelStep = step;
        while (plot.getHeight() * labelStep / (6.0f - floor) < fs + 2.0f && labelStep < 60.0f) labelStep *= 2.0f;
        for (float db = 0.0f; db >= floor; db -= labelStep)
            gg.drawText (juce::String ((int) db), juce::Rectangle<float> (plot.getRight() + 3.0f, yForDb (db, plot) - 7.0f, 27.0f, 14.0f), juce::Justification::centredLeft);
    };
    if (const auto floor = settings.getFloat (id::specFloor); ! juce::exactlyEqual (floor, gridFloor)) { gridFloor = floor; grid.invalidate(); }
    grid.draw (g, getLocalBounds().toFloat(), *this, drawGrid);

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

    // legend, on the title's row: words, or the letters where there is no room for them
    if (an.hasSecondTrace)
    {
        const bool lr = settings.getInt (id::specMode) == 1;
        legend (g, r.reduced (10.0f, 7.0f).removeFromTop (14.0f).withLeft (titleRight() + 14.0f).withTrimmedRight (frozenTag()), fs,
                { { lr ? "L" : "MID", lr ? "L" : "M", t[Role::beam] }, { lr ? "R" : "SIDE", lr ? "R" : "S", t[Role::beamAlt] } });
    }

    // the display slope: the curve is tilted around 1 kHz (so music reads flat); the axis is tilted with it,
    // the read-out below is not
    const auto slope = settings.getFloat (id::slope);
    if (std::abs (slope) > 0.01f)
    {
        const auto font = suite::labelFont (fs);
        const auto tilt = juce::String (slope > 0 ? "+" : "") + juce::String (slope, 1);
        const auto row = plot.reduced (6.0f, 3.0f).removeFromTop (14.0f);
        auto text = "SLOPE " + tilt + " dB/oct @ 1 kHz";
        if (suite::textWidth (font, text) > row.getWidth() * 0.8f) text = suite::draw::fitting (font, { tilt + " dB/oct" }, row.getWidth());
        // on a plate: the grid's vertical lines ran through the letters
        if (text.isNotEmpty())
            suite::draw::plate (g, row.withLeft (row.getRight() - suite::textWidth (font, text)).expanded (3.0f, 0.0f), t, 0.8f);
        g.setFont (font);
        g.setColour (t.axis());
        g.drawText (text, row, juce::Justification::centredRight);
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
        // a peak is something that shows on the chart: the ripples of the noise far below it are not
        const auto tilted = [&] (double level, double bin) { return (float) (level + slope * std::log2 (juce::jmax (1.0, bin * an.binHz) / 1000.0)); };
        const bool onTone = pk.found && pk.prominence > 3.0 && yForDb (tilted (pk.db, pk.bin), plot) < plot.getBottom() - 1.0f;
        heldBin = onTone ? pk.bin : -1.0;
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

juce::Rectangle<float> SpectrogramDisplay::pictureArea() const
{
    return glass().withTrimmedLeft (34.0f).withTrimmedTop (22.0f).toNearestInt().toFloat();
}

void SpectrogramDisplay::frame()
{
    an.requestSpectrum();
    if (an.frameCounter == lastFrame) { repaint(); return; }
    lastFrame = an.frameCounter;

    const auto area = pictureArea();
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

    // one column for a picture; when they come seldom (nobody sees the window) as many as belong to the time that passed, so
    // that a second is as wide as ever
    // (by its own clock: another window may be asking for the sound far more often.  After a real pause it just goes on)
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto since = now - lastColumnAt;
    lastColumnAt = now;
    int columns = 1;
    if (since < 45.0)       { usualMs += ((float) since - usualMs) * 0.05f; owed = 0.0; }
    else if (since < 600.0) { owed += since / (double) usualMs; columns = juce::jlimit (1, w - 1, (int) owed); owed -= columns; }
    written += columns;
    for (int more = 0; more < columns; ++more, writeX = (writeX + 1) % w)
    {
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
    }
    repaint();
}

void SpectrogramDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const auto area = pictureArea();

    if (image.isValid())
    {
        const int w = image.getWidth(), h = image.getHeight();
        const int x0 = (int) area.getX(), y0 = (int) area.getY();
        // oldest part (from writeX to end) on the left, newest on the right
        g.drawImage (image, x0, y0, w - writeX, h, writeX, 0, w - writeX, h);
        if (writeX > 0) g.drawImage (image, x0 + (w - writeX), y0, writeX, h, 0, 0, writeX, h);
    }

    ScaleText hz (g, suite::mono (smallText()), 0.0f, 2.0f);
    for (float f : { 100.f, 1000.f, 10000.f, 500.f, 5000.f, 50.f, 200.f, 2000.f })
    {
        const auto y = area.getBottom() - area.getHeight() * std::log (f / fMin) / std::log (fMax / fMin);
        g.setColour (t.axis().withAlpha (0.35f));
        g.fillRect (area.getX() - 4.0f, y, 4.0f, 1.0f);
        g.setColour (t.axis());
        hz.draw (hzText (f), juce::Rectangle<float> (r.getX() + 2.0f, y - 7.0f, area.getX() - r.getX() - 8.0f, 14.0f), juce::Justification::centredRight);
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
    const auto& m = an.shown;
    const float fs = smallText();
    auto plot = r.withTrimmedTop (22.0f).withTrimmedBottom (18.0f).withTrimmedRight (30.0f).withTrimmedLeft (8.0f);

    const auto target = settings.targetLufs();
    const auto top = target + 9.0f, bottom = target - 27.0f;
    auto yFor = [&] (float lufs) { return plot.getY() + plot.getHeight() * (top - juce::jlimit (bottom - 3.0f, top + 1.0f, lufs)) / (top - bottom); };

    // tolerance band ±1 LU around target
    g.setColour (t[Role::good].withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), yFor (target + 1.0f), plot.getRight(), yFor (target - 1.0f)));

    ScaleText lufs (g, suite::mono (fs), 0.0f, 2.0f), time (g, suite::mono (fs), 6.0f);
    for (float v = top; v >= bottom; v -= 6.0f)
    {
        g.setColour (t[Role::grid]);
        drawHLine (g, yFor (v), plot);
        if (an.frozen && v > top - 1.0f) continue;          // (the word FROZEN is there)
        g.setColour (t.axis());
        lufs.draw (juce::String ((int) std::round (v)), juce::Rectangle<float> (plot.getRight() + 3.0f, yFor (v) - 7.0f, 27.0f, 14.0f), juce::Justification::centredLeft);
    }

    const auto minutes = settings.getFloat (id::loudMinutes);
    const int n = juce::jlimit (20, 7800, (int) (minutes * 600.0f));
    if (! an.frozen || (int) points.size() != n)        // (frozen: what was there stays)
    {
        points.resize ((size_t) n);
        got = proc.engine.loudnessHistory.copyLatest (points.data(), n);
    }

    // time grid
    const auto secs = minutes * 60.0f;
    const auto stepS = secs <= 30.0f ? 5.0f : (secs <= 60.0f ? 10.0f : (secs <= 180.0f ? 30.0f : 60.0f));
    for (float s = stepS; s < secs; s += stepS)
    {
        const auto x = plot.getRight() - plot.getWidth() * s / secs;
        g.setColour (t[Role::grid].withAlpha (0.6f));
        drawVLine (g, x, plot);
        g.setColour (t.axis());
        time.draw ("-" + (s >= 60.0f ? juce::String (s / 60.0f, 0) + "m" : juce::String ((int) s) + "s"),
                   juce::Rectangle<float> (40, 15).withCentre ({ x, plot.getBottom() + 9.0f }), juce::Justification::centred);
    }

    // skip the leading part where loudness was not measured yet (no vertical jump from -inf)
    int first = 0;
    while (first < got && points[(size_t) first].shortTerm <= -70.0f && points[(size_t) first].momentary <= -70.0f) ++first;

    if (got - first > 1)
    {
        // (a value below the scale stays inside it: the line used to run over the time axis)
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (plot.expanded (3.0f, 2.0f).toNearestInt());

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
    auto targetArea = juce::Rectangle<float> (plot.getX() + 6.0f, ty - 16.0f, 120.0f, 14.0f);
    const auto targetText = suite::draw::fitting (suite::labelFont (fs), { "TARGET " + juce::String (target, 0), juce::String (target, 0) }, plot.getRight() - targetArea.getX());

    // integrated: its tag sits over its line, like the target's; in a narrow display they would share the same
    // place when the two are close, so the lower one goes under its line
    const auto iy = juce::jmax (plot.getY() + 0.5f, yFor (m.integrated));       // (over the scale: at its top, clear of the title's row)
    const auto font = suite::mono (fs, true);
    const auto text = "I " + juce::String (m.integrated, 1);
    const float w = suite::textWidth (font, text) + 8.0f;
    const bool hasIntegrated = m.integrated > -70.0f && w < plot.getRight() - r.getX();
    auto tag = juce::Rectangle<float> (plot.getRight() - w, iy - 16.0f, w, 14.0f);
    // (near the top there is no room over a line either: the title's row, with the names of the traces, is there)
    for (auto* a : { &tag, &targetArea })
        if (a->getY() < plot.getY() - 2.0f) a->translate (0.0f, 18.0f);
    if (hasIntegrated && tag.expanded (4.0f, 0.0f).intersects (targetArea.withWidth (suite::textWidth (suite::labelFont (fs), targetText))))
    {
        auto& lower = iy >= ty - 4.0f ? tag : targetArea;
        const auto& upper = &lower == &tag ? targetArea : tag;
        lower.translate (0.0f, 18.0f);
        if (lower.intersects (upper.withX (lower.getX()))) lower.setY (upper.getBottom() + 2.0f);
    }

    suite::draw::label (g, targetText, targetArea, suite::draw::readable (t[Role::accent], t[Role::screen]), fs);
    if (hasIntegrated)
    {
        g.setColour (t.caption());
        g.fillRect (plot.getRight() - w, iy - 0.5f, w, 1.5f);
        suite::draw::plate (g, tag, t, 0.7f);              // it sits on the traces
        g.setColour (t.caption());
        g.setFont (font);
        g.drawText (text, tag, juce::Justification::centred);
    }

    // legend, on the title's row (S and M are the standard's own letters for them)
    legend (g, r.reduced (10.0f, 7.0f).removeFromTop (14.0f).withLeft (titleRight() + 14.0f).withTrimmedRight (frozenTag()), fs,
            { { "SHORT-TERM", "S", t[Role::beam] }, { "MOMENTARY", "M", t[Role::beamAlt] } });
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
    const float fs = smallText();
    auto plot = r.withTrimmedTop (22.0f).withTrimmedBottom (10.0f).reduced (8.0f, 0.0f);
    const auto mid = plot.getCentreY();
    const auto halfH = plot.getHeight() * 0.5f;

    g.setColour (t[Role::grid]);
    drawHLine (g, mid, plot);
    for (float lvl : { 0.5f, 1.0f })
    {
        g.setColour (t[Role::grid]);
        drawHLine (g, mid - halfH * lvl, plot);
        drawHLine (g, mid + halfH * lvl, plot);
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
    if (! an.frozen || (int) points.size() != n)        // (frozen: what was there stays)
    {
        points.resize ((size_t) n);
        got = proc.engine.waveHistory.copyLatest (points.data(), n);
    }

    // the texts, over the waveform: each on its plate
    auto captions = [&]
    {
        g.setFont (suite::mono (fs));
        auto tag = [&] (const juce::String& text, juce::Point<float> topLeft, bool fromRight, juce::Colour c)
        {
            const float w = suite::textWidth (suite::mono (fs), text) + 6.0f;
            const auto box = juce::Rectangle<float> (fromRight ? topLeft.x - w : topLeft.x, topLeft.y, w, 13.0f);
            if (box.getX() < r.getX() || box.getRight() > r.getRight()) return;       // whole, or not there
            suite::draw::plate (g, box, t, 0.88f);          // (loud sound fills the display behind it)
            g.setColour (c);
            g.drawText (text, box, juce::Justification::centred, false);
        };
        for (float lvl : { 0.5f, 1.0f })                                    // linear amplitude: 1.0 = 0 dBFS, 0.5 = -6 dBFS
            tag (lvl > 0.9f ? "0" : "-6", { plot.getX() + 1.0f, mid - halfH * lvl + 1.0f }, false, t.axis());
        tag (juce::String (secs, secs < 10.0f ? 1 : 0) + " s", { r.getRight() - 8.0f, r.getBottom() - 18.0f }, true, t.axis());
        // the ceiling, above its line: next to the title in a wide display, shorter in a narrow one
        const auto ceil = juce::String (settings.ceiling(), 1) + " dBTP";
        const float free = plot.getRight() - 14.0f - titleRight();
        const bool roomy = suite::textWidth (suite::mono (fs), "ceiling " + ceil) < free, beside = suite::textWidth (suite::mono (fs), ceil) < free;
        tag ((roomy ? "ceiling " : "") + ceil, { plot.getRight(), mid - halfH * ceilLin + (beside ? -14.0f : 2.0f) }, true,
             suite::draw::readable (t[Role::bad], t[Role::screen]));
    };
    if (got < 2) { captions(); return; }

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
    captions();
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
