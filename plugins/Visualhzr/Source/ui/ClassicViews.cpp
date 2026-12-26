#include "Views.h"
#include "Workspace.h"
#include "GraphicsCard.h"

namespace visualhzr
{
using suite::Role;

//==============================================================================
//  VU METER
//==============================================================================
namespace vu
{
    constexpr float sweep = 0.82f;                 // half of the needle's arc, radians (~47 deg)
    constexpr float fullScale = 1.41254f;          // +3 VU as an amplitude ratio

    /** Needle position 0..1 for a reading in VU (a real VU scale is linear in voltage). */
    inline float position (float vuValue)   { return std::pow (10.0f, vuValue / 20.0f) / fullScale; }
    inline float angleFor (float pos)       { return -sweep + 2.0f * sweep * pos; }

    struct Geo
    {
        juce::Point<float> pivot;
        float radius;
        juce::Point<float> at (float angle, float r) const   { return { pivot.x + r * std::sin (angle), pivot.y - r * std::cos (angle) }; }
    };

    /** The height of the drawing inside a face: all of it, or what the scale's width allows in a narrow one. */
    inline float size (juce::Rectangle<float> face)   { return juce::jmin (face.getHeight(), face.getWidth() / 1.64f); }
    inline Geo geometry (juce::Rectangle<float> face)
    {
        const float s = size (face);
        return { { face.getCentreX(), face.getBottom() - (face.getHeight() - s) * 0.5f + s * 0.12f }, s * 0.98f };
    }
    /** The hood over the needle's pivot, at the bottom of the face: its height (it is 1.6 times that to each side). */
    inline float hood (juce::Rectangle<float> face)   { return size (face) * 0.2f + (face.getHeight() - size (face)) * 0.5f; }
    /** Below this only the scale's ends and its zero can be read: the rest is left out. */
    inline bool simple (juce::Rectangle<float> face)  { return size (face) < 96.0f; }

    struct Palette { juce::Colour face, faceEdge, print, red, needle, glow; };

    inline Palette palette (const suite::Theme& t, bool classic)
    {
        if (classic)
            return { juce::Colour (0xfff4e6bd), juce::Colour (0xffd9c28a), juce::Colour (0xff1b1712),
                     juce::Colour (0xffc8261e), juce::Colour (0xff15120e), juce::Colour (0xffffd98a) };
        if (t.isLightChassis())
            // light themes: the face is printed on the instrument's own surface
            return { t[Role::chassis].brighter (0.08f), t[Role::chassis].darker (0.14f), t[Role::label],
                     t[Role::bad], t[Role::label], t[Role::accent] };
        // dark themes: a backlit display in the theme's colours
        return { t[Role::screen].brighter (0.22f), t[Role::screen].darker (0.2f), t[Role::screenText],
                 t[Role::bad], t[Role::beam], t[Role::beam] };
    }
    inline bool classicFace (const Settings& s)   { return s.getInt (id::vuFace) == 1; }
}

void VUDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "0 VU =", id::vuRef, { "-24 dBFS", "-20 dBFS", "-18 dBFS (common)", "-14 dBFS", "-12 dBFS", "-8 dBFS (hot)" },
               { -24.0f, -20.0f, -18.0f, -14.0f, -12.0f, -8.0f });
    addChoice (m, "Meter face", id::vuFace, { "Follows the theme", "Classic (backlit ivory)" }, { 0, 1 });
    addToggle (m, "One needle (L+R)", id::vuMono);
}

juce::Image VUDisplay::renderFace (juce::Rectangle<float> area, const juce::String& label)
{
    const float scale = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));

    return suite::draw::painted (*this, juce::Image::ARGB, juce::roundToInt (area.getWidth() * scale), juce::roundToInt (area.getHeight() * scale), [&] (juce::Graphics& g)
    {
        g.addTransform (juce::AffineTransform::scale (scale));
        drawFace (g, area.withZeroOrigin(), label);
    });
}

void VUDisplay::drawFace (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& label)
{
    const auto& t = theme();
    const bool classic = vu::classicFace (settings);
    const auto pal = vu::palette (t, classic);

    const auto corner = juce::jmin (6.0f, r.getHeight() * 0.05f);

    // face: backlit card, brighter in the middle, darker at the edges
    {
        juce::ColourGradient bg (pal.face, r.getCentreX(), r.getBottom() * 0.85f, pal.faceEdge, r.getX(), r.getY(), true);
        g.setGradientFill (bg);
        g.fillRoundedRectangle (r, corner);
        juce::ColourGradient lamp (pal.glow.withAlpha (classic ? 0.35f : 0.12f), r.getCentreX(), r.getBottom(),
                                   pal.glow.withAlpha (0.0f), r.getCentreX(), r.getY() + r.getHeight() * 0.2f, true);
        g.setGradientFill (lamp);
        g.fillRoundedRectangle (r, corner);
        if (! classic)
        {
            // the theme's material on the face too: wood grain, comic dots, brushed metal...
            juce::Graphics::ScopedSaveState ss (g);
            juce::Path facePath;
            facePath.addRoundedRectangle (r, corner);
            g.reduceClipRegion (facePath);
            suite::draw::surface (g, r, t, true);
            suite::draw::grime (g, r, t, t.grit * 0.45f);
        }
        // paper fibre
        juce::Random rng (7);
        for (int i = 0; i < (int) (r.getWidth() * r.getHeight() / 90.0f); ++i)
        {
            g.setColour (pal.print.withAlpha (rng.nextFloat() * 0.035f));
            g.fillRect (rng.nextFloat() * r.getWidth(), rng.nextFloat() * r.getHeight(), 1.0f, 1.0f);
        }
    }

    const auto geo = vu::geometry (r);
    const float R = geo.radius;
    const float h = vu::size (r);
    const bool simple = vu::simple (r);
    const float fs = simple ? juce::jlimit (9.0f, 12.0f, h * 0.13f) : juce::jlimit (7.0f, 15.0f, h * 0.085f);
    auto sans = [] (float size, bool bold) { return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)); };

    // main arc + red zone
    {
        juce::Path arc;
        arc.addCentredArc (geo.pivot.x, geo.pivot.y, R * 0.80f, R * 0.80f, 0.0f, vu::angleFor (vu::position (-20.0f)), vu::angleFor (vu::position (0.0f)), true);
        g.setColour (pal.print);
        g.strokePath (arc, juce::PathStrokeType (juce::jmax (1.0f, h * 0.008f)));

        juce::Path red;
        red.addCentredArc (geo.pivot.x, geo.pivot.y, R * 0.80f, R * 0.80f, 0.0f, vu::angleFor (vu::position (0.0f)), vu::angleFor (1.0f), true);
        g.setColour (pal.red);
        g.strokePath (red, juce::PathStrokeType (juce::jmax (1.0f, h * 0.008f)));
        juce::Path band;
        band.addCentredArc (geo.pivot.x, geo.pivot.y, R * 0.825f, R * 0.825f, 0.0f, vu::angleFor (vu::position (0.0f)), vu::angleFor (1.0f), true);
        g.strokePath (band, juce::PathStrokeType (h * 0.035f));
    }

    // ticks and numbers
    struct Mark { float vu; const char* text; bool major; };
    const Mark marks[] = { { -20, "20", true }, { -15, "", false }, { -10, "10", true }, { -9, "", false }, { -8, "", false },
                           { -7, "7", true }, { -6, "", false }, { -5, "5", true }, { -4, "", false }, { -3, "3", true },
                           { -2, "2", true }, { -1, "1", true }, { -0.5f, "", false }, { 0, "0", true }, { 0.5f, "", false },
                           { 1, "1", true }, { 1.5f, "", false }, { 2, "2", true }, { 2.5f, "", false }, { 3, "3", true } };
    const auto zero = juce::Rectangle<float> (fs * 1.6f, fs * 1.2f).withCentre (geo.at (vu::angleFor (vu::position (0.0f)), R * 0.965f));
    for (const auto& mk : marks)
    {
        const bool end = mk.vu < -19.0f || mk.vu > 2.9f;
        if (simple && ! mk.major) continue;
        const auto a = vu::angleFor (vu::position (mk.vu));
        const bool hot = mk.vu > 0.0f;
        g.setColour (hot ? pal.red : pal.print);
        const float len = mk.major ? 0.075f : 0.04f;
        g.drawLine ({ geo.at (a, R * 0.80f), geo.at (a, R * (0.80f + len)) }, mk.major ? juce::jmax (1.0f, h * 0.009f) : juce::jmax (0.8f, h * 0.006f));
        if (*mk.text != 0 && (! simple || end || std::abs (mk.vu) < 0.1f))
        {
            const auto p = geo.at (a, R * (simple ? 0.965f : 0.95f));
            const auto font = sans (fs, true);
            const juce::String text = simple && end ? (mk.vu < 0.0f ? "-20" : "+3") : mk.text;
            g.setFont (font);
            // (at the ends of a small scale the face's edge is near: the number moves in, it is never cut)
            const auto wanted = juce::Rectangle<float> (juce::jmax (fs * 1.6f, suite::textWidth (font, text) + 2.0f), fs * 1.2f).withCentre (p);
            const auto box = wanted.constrainedWithin (r.reduced (1.0f));
            // a face too small for it: the scale's zero alone, never one number on another
            if (simple && end && (h < 44.0f || box.intersects (zero) || std::abs (box.getX() - wanted.getX()) > fs * 0.5f)) continue;
            g.drawText (text, box, juce::Justification::centred, false);
        }
    }
    if (! simple)
    {
    // sign marks at the ends of the scale
    g.setFont (sans (fs * 1.3f, true));
    g.setColour (pal.print);
    g.drawText ("-", juce::Rectangle<float> (fs * 2.0f, fs * 1.4f).withCentre (geo.at (vu::angleFor (vu::position (-20.0f)) - 0.09f, R * 0.95f)), juce::Justification::centred, false);
    g.setColour (pal.red);
    g.drawText ("+", juce::Rectangle<float> (fs * 2.0f, fs * 1.4f).withCentre (geo.at (vu::angleFor (1.0f) + 0.09f, R * 0.95f)), juce::Justification::centred, false);

    // percentage (modulation) scale under the arc
    {
        juce::Path arc;
        arc.addCentredArc (geo.pivot.x, geo.pivot.y, R * 0.70f, R * 0.70f, 0.0f, vu::angleFor (0.0f), vu::angleFor (vu::position (0.0f)), true);
        g.setColour (pal.print.withAlpha (0.75f));
        g.strokePath (arc, juce::PathStrokeType (juce::jmax (0.7f, h * 0.005f)));
        // small print only where it can be read: a small meter is cleaner without it
        const bool numbers = fs * 0.62f >= 6.5f;
        g.setFont (sans (fs * 0.62f, false));
        for (int pc = 0; pc <= 100; pc += 20)
        {
            const auto a = vu::angleFor (pc / 100.0f * vu::position (0.0f));
            g.drawLine ({ geo.at (a, R * 0.70f), geo.at (a, R * 0.73f) }, juce::jmax (0.7f, h * 0.005f));
            if (numbers) g.drawText (juce::String (pc), juce::Rectangle<float> (fs * 2.0f, fs).withCentre (geo.at (a, R * 0.655f)), juce::Justification::centred, false);
        }
    }

    }

    // "VU" and the small print
    g.setColour (pal.print);
    g.setFont (sans (fs * 1.7f, true));
    if (! simple) g.drawText ("VU", juce::Rectangle<float> (r.getWidth(), fs * 2.0f).withCentre ({ r.getCentreX(), geo.pivot.y - h * 0.42f }), juce::Justification::centred, false);
    const float smallPrint = simple ? fs : juce::jmax (8.0f, fs * 0.72f);
    const auto printRow = r.reduced (h * 0.06f, h * 0.05f).removeFromBottom (smallPrint * 1.2f);
    g.setFont (sans (smallPrint, false));
    g.setColour (pal.print.withAlpha (0.9f));
    g.drawText (label, printRow, juce::Justification::bottomLeft, false);

    // edge shadow (the face sits behind a window)
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

void VUDisplay::paintMeter (juce::Graphics& g, juce::Rectangle<float> face, float vuDbfs, float& needle, bool peakLed, const juce::String& label)
{
    const auto& t = theme();
    const bool classic = vu::classicFace (settings);
    const auto pal = vu::palette (t, classic);
    const int idx = label == "R" ? 1 : 0;

    {
        auto& img = faces[(size_t) idx];
        const float scale = juce::jlimit (1.0f, 2.0f, suite::draw::pixelScale (*this));
        if (! img.isValid() || img.getWidth() != juce::roundToInt (face.getWidth() * scale) || img.getHeight() != juce::roundToInt (face.getHeight() * scale))
            img = renderFace (face, label);
        suite::draw::blit (g, img, face, *this);
    }

    // needle (ballistics already done by the audio engine; this only clamps to the stops)
    const auto ref = settings.getFloat (id::vuRef);
    const float target = juce::jlimit (-0.035f, 1.07f, vuDbfs <= -110.0f ? -0.035f : vu::position (vuDbfs - ref));
    needle = target;

    const auto geo = vu::geometry (face);
    const auto a = vu::angleFor (needle);
    const float h = vu::size (face);

    juce::Graphics::ScopedSaveState s (g);
    g.reduceClipRegion (face.toNearestInt());
    const auto tip = geo.at (a, geo.radius * 0.93f);
    const auto base = geo.at (a, geo.radius * 0.18f);
    // shadow on the backlit face
    g.setColour (juce::Colours::black.withAlpha (classic ? 0.22f : 0.3f));
    g.drawLine ({ base.translated (h * 0.02f, h * 0.025f), tip.translated (h * 0.02f, h * 0.025f) }, juce::jmax (1.0f, h * 0.012f));
    g.setColour (pal.needle);
    g.drawLine ({ base, tip }, juce::jmax (1.0f, h * 0.011f));
    if (! classic)
    {
        g.setColour (pal.needle.withAlpha (0.25f));
        g.drawLine ({ base, tip }, juce::jmax (3.0f, h * 0.035f));
    }

    // pivot hood
    const float hoodR = vu::hood (face);
    juce::Path hood;
    hood.addCentredArc (geo.pivot.x, face.getBottom(), hoodR * 1.6f, hoodR, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    hood.closeSubPath();
    g.setColour (classic ? juce::Colour (0xff1c1a17) : t[Role::chassis]);
    g.fillPath (hood);
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.strokePath (hood, juce::PathStrokeType (1.0f));

    // peak LED
    const auto led = juce::Rectangle<float> (h * 0.07f, h * 0.07f).withCentre ({ face.getRight() - h * 0.1f, face.getY() + h * 0.1f });
    g.setColour (peakLed ? juce::Colour (0xffff3b2e) : juce::Colour (0xff4a1612));
    g.fillEllipse (led);
    if (peakLed)
    {
        g.setColour (juce::Colour (0x55ff3b2e));
        g.fillEllipse (led.expanded (h * 0.035f));
    }
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (led, 0.8f);

    // window glass
    juce::ColourGradient glass (juce::Colours::white.withAlpha (0.16f), face.getX(), face.getY(),
                                juce::Colours::white.withAlpha (0.0f), face.getX() + face.getWidth() * 0.45f, face.getY() + h * 0.6f, false);
    g.setGradientFill (glass);
    g.fillRoundedRectangle (face, juce::jmin (6.0f, h * 0.05f));
}

void VUDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& m = an.shown;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const float dt = lastMs > 0.0 ? (float) juce::jlimit (0.0, 200.0, now - lastMs) : 16.0f;
    lastMs = now;

    for (int c = 0; c < 2; ++c)
    {
        auto& pt = peakTimer[(size_t) c];
        if (m.peakDb[(size_t) c] > -3.0f) pt = 600.0f;
        else if (! an.frozen) pt = juce::jmax (0.0f, pt - dt);
    }

    // what the scale means, on the title's row: there it can be read at every size (the word FROZEN takes its place);
    // in a window too narrow for it, the mouse tells
    const auto ref = juce::String (settings.getFloat (id::vuRef), 0) + " dBFS";
    const auto row = r.reduced (12.0f, 7.0f).removeFromTop (14.0f).withLeft (titleRight() + 10.0f);
    const auto written = an.frozen ? juce::String() : suite::draw::fitting (suite::mono (smallText()), { "0 VU = " + ref, "0 = " + ref }, row.getWidth());
    g.setFont (suite::mono (smallText()));
    g.setColour (theme().axis());
    g.drawText (written, row, juce::Justification::centredRight, false);
    auto explain = [&] { if (written.isEmpty() && hovering && mousePos.has_value()) drawHint (g, r, "0 VU = " + ref); };

    auto area = compact() ? r.reduced (6.0f).withTrimmedTop (15.0f) : r.reduced (12.0f).withTrimmedTop (14.0f);
    const bool mono = settings.getBool (id::vuMono);
    const float aspect = 1.62f;

    // a face takes its cell, within the shapes a meter can have
    auto fit = [] (juce::Rectangle<float> cell)
    {
        return juce::Rectangle<float> (juce::jmin (cell.getWidth(), cell.getHeight() * 2.0f), juce::jmin (cell.getHeight(), cell.getWidth() / 1.15f)).withCentre (cell.getCentre());
    };

    if (mono)
    {
        const auto sum = suite::gainToDb (0.5f * (juce::Decibels::decibelsToGain (m.vuDbfs[0], -120.0f) + juce::Decibels::decibelsToGain (m.vuDbfs[1], -120.0f)));
        paintMeter (g, fit (area), sum, needles[0], peakTimer[0] > 0.0f || peakTimer[1] > 0.0f, "L+R");
        explain();
        return;
    }

    const bool sideBySide = area.getWidth() / juce::jmax (1.0f, area.getHeight()) > aspect * 1.15f;
    auto a = area, b = area;
    if (sideBySide) { a = area.withTrimmedRight (area.getWidth() * 0.5f + 5.0f); b = area.withTrimmedLeft (area.getWidth() * 0.5f + 5.0f); }
    else            { a = area.withTrimmedBottom (area.getHeight() * 0.5f + 5.0f); b = area.withTrimmedTop (area.getHeight() * 0.5f + 5.0f); }
    paintMeter (g, fit (a), m.vuDbfs[0], needles[0], peakTimer[0] > 0.0f, "L");
    paintMeter (g, fit (b), m.vuDbfs[1], needles[1], peakTimer[1] > 0.0f, "R");
    explain();
}

//==============================================================================
//  STEREOMETER
//==============================================================================
void StereometerDisplay::fillMenu (juce::PopupMenu& m)
{
    addChoice (m, "Show", id::stMode, { "Polar level + dots", "Polar level only", "Dots only" }, { 0, 1, 2 });
}

void StereometerDisplay::frame()
{
    if (an.frameCounter == lastFrame) { repaint(); return; }
    lastFrame = an.frameCounter;

    const auto sr = an.getSampleRate();
    const int n = juce::jlimit (256, 8192, (int) (sr * juce::jmax (an.frameMs, 16.7f) / 1000.0 * 1.2));
    const int start = VisualAnalyzer::latestSize - n;
    const auto* L = an.latestL.data() + start;
    const auto* R = an.latestR.data() + start;

    std::array<double, bins> acc {};
    double total = 0.0;
    dots.clear();
    const int dotStep = juce::jmax (1, n / 700);
    constexpr float invSqrt2 = 0.70710678f;

    for (int i = 0; i < n; ++i)
    {
        auto mid = (L[i] + R[i]) * invSqrt2;
        auto side = (L[i] - R[i]) * invSqrt2;
        if (mid < 0.0f) { mid = -mid; side = -side; }               // fold: polarity does not matter, only position
        const auto e = (double) (mid * mid + side * side);
        if (e < 1.0e-10) continue;
        const auto angle = std::atan2 (side, mid);                  // + = left, - = right, |.| > 45 deg = out of phase
        const int b = juce::jlimit (0, bins - 1, (int) ((angle + juce::MathConstants<float>::halfPi) / juce::MathConstants<float>::pi * (float) bins));
        acc[(size_t) b] += e;
        total += e;
        if (i % dotStep == 0)
            dots.push_back ({ angle, 10.0f * std::log10 ((float) e * 0.5f + 1.0e-12f) });     // sample level, dBFS
    }

    const float dt = juce::jmax (1.0f, an.frameMs);
    const float fall = 0.045f * dt;           // dB per frame-ms: ~45 dB/s release
    const float fallPeak = 0.012f * dt;
    for (int b = 0; b < bins; ++b)
    {
        // level of the sound arriving from this direction, dBFS (AES17: a full-scale sine reads 0)
        const float lvl = acc[(size_t) b] > 0.0 ? (float) (10.0 * std::log10 (acc[(size_t) b] / (double) n)) : -120.0f;
        energy[(size_t) b] = lvl >= energy[(size_t) b] ? lvl : juce::jmax (lvl, energy[(size_t) b] - fall);
        peak[(size_t) b]   = lvl >= peak[(size_t) b]   ? lvl : juce::jmax (lvl, peak[(size_t) b] - fallPeak);
    }
    juce::ignoreUnused (total);

    const auto& m = an.shown;
    const auto k = suite::Ballistics::coeffFor (120.0f, dt);
    corrShown  += (m.correlation - corrShown) * k;
    balShown   += (m.balanceDb - balShown) * k;
    repaint();
}

void StereometerDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const int mode = settings.getInt (id::stMode);
    const float fs = smallText();
    const bool sound = ! an.shownStandby();           // silence has no correlation, balance or width
    auto area = r.reduced (8.0f).withTrimmedTop (12.0f);
    juce::Rectangle<float> bars, widthText;
    // a wide, low window (a strip along the top of the screen): the bars go beside the half-disc, which gets
    // the whole height
    const bool says = ! correlationElsewhere;                    // (the correlation and the width; the balance is only here)
    const bool beside = area.getHeight() < 170.0f && area.getWidth() > (area.getHeight() - 14.0f) * 2.0f + 34.0f + 112.0f;
    const bool slim = ! beside && compact();                     // one thin row under the half-disc, which needs the rest
    const float barsH = slim ? 16.0f : juce::jlimit (42.0f, 52.0f, area.getHeight() * 0.17f) * (says ? 1.0f : 0.5f) + 2.0f;
    if (! beside)       // (in a tall window the half-disc, as large as the width allows, stands in the middle)
        area = area.withSizeKeepingCentre (area.getWidth(), juce::jmin (area.getHeight(), area.getWidth() * 0.5f - 16.0f + 14.0f + barsH));
    if (slim)
    {
        bars = area.removeFromBottom (12.0f);
        area.removeFromBottom (4.0f);
    }
    else if (beside)
    {
        const float discW = juce::jmin (area.getWidth() - 112.0f, (area.getHeight() - 14.0f) * 2.0f + 34.0f);
        const float barsW = juce::jlimit (100.0f, 240.0f, area.getWidth() - discW - 12.0f);
        area = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), discW + 12.0f + barsW), area.getHeight());
        const auto column = area.removeFromRight (barsW);
        area = area.withWidth (discW);
        bars = column.withSizeKeepingCentre (barsW, juce::jmin (column.getHeight(), 66.0f));
        widthText = bars.removeFromTop (juce::jmin (18.0f, bars.getHeight() * 0.27f)).withHeight (14.0f);
    }
    else
    {
        bars = area.removeFromBottom (barsH - 2.0f);
        area.removeFromBottom (2.0f);
        widthText = area.withHeight (14.0f);
    }

    // ---- polar half-disc: as big as the area allows (the labels sit just outside it) -------------
    const float radius = juce::jmax (10.0f, juce::jmin (area.getWidth() * 0.5f - 16.0f, area.getHeight() - 14.0f));
    const juce::Point<float> c { area.getCentreX(), area.getBottom() };
    const float floorDb = -54.0f;
    auto radiusFor = [&] (float db) { return radius * juce::jlimit (0.0f, 1.0f, (db - floorDb) / -floorDb); };
    auto pointAt = [&] (float angle, float rr) { return juce::Point<float> (c.x - rr * std::sin (angle), c.y - rr * std::cos (angle)); };
    const float q = juce::MathConstants<float>::pi * 0.25f;
    const float hp = juce::MathConstants<float>::halfPi;
    const auto gridStrong = t[Role::screenText].withAlpha (0.35f);

    // out-of-phase zones (beyond hard left / right)
    for (int side = -1; side <= 1; side += 2)
    {
        juce::Path zone;
        zone.startNewSubPath (c);
        zone.addCentredArc (c.x, c.y, radius, radius, 0.0f, side < 0 ? -hp : q, side < 0 ? -q : hp, false);
        zone.closeSubPath();
        g.setColour (t[Role::bad].withAlpha (0.07f));
        g.fillPath (zone);
    }
    // grid: level arcs + direction rays
    float labelledAt = -1000.0f;
    for (float db : { -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
    {
        juce::Path arc;
        const auto rr = radiusFor (db);
        arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, -hp, hp, true);
        g.setColour (t[Role::grid]);
        g.strokePath (arc, juce::PathStrokeType (db > -7.0f ? 1.0f : 0.6f));
        // its level, on the M axis (dBFS), where the arcs are far enough apart
        const float y = c.y - rr + 6.0f;
        if (y - labelledAt < fs + 1.0f || y > c.y - 6.0f) continue;
        labelledAt = y;
        g.setFont (suite::mono (fs - 1.0f));
        g.setColour (t.axis());
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (26.0f, 12.0f).withCentre ({ c.x + 16.0f, y }), juce::Justification::centredLeft, false);
    }
    {
        juce::Path outer;
        outer.addCentredArc (c.x, c.y, radius, radius, 0.0f, -hp, hp, true);
        g.setColour (gridStrong);
        g.strokePath (outer, juce::PathStrokeType (1.0f));
    }
    auto letterBox = [&] (float angle) { return juce::Rectangle<float> (12.0f, 12.0f).withCentre (pointAt (angle, radius + 9.0f)); };
    struct Ray { float a; const char* name; bool centre; };
    for (const auto& ray : { Ray { hp, "-S", false }, Ray { q, "L", false }, Ray { 0.0f, "M", true }, Ray { -q, "R", false }, Ray { -hp, "+S", false } })
    {
        // the angle convention: + is left; pointAt mirrors so left is drawn on the left
        g.setColour (ray.centre ? gridStrong : t[Role::grid]);
        g.drawLine ({ c, pointAt (ray.a, radius) }, ray.centre ? 1.0f : 0.7f);
        suite::draw::label (g, ray.name, juce::Rectangle<float> (26.0f, 14.0f).withCentre (pointAt (ray.a, radius + 9.0f)),
                            std::abs (ray.a) > q + 0.01f ? suite::draw::readable (t[Role::bad], t[Role::screen]) : t.caption(), fs, juce::Justification::centred);
    }

    // polar level envelope
    if (mode != 2)
    {
        juce::Path env, pk;
        bool first = true, firstPk = true;
        for (int b = 0; b < bins; ++b)
        {
            const float angle = -hp + ((float) b + 0.5f) / (float) bins * juce::MathConstants<float>::pi;
            const auto p  = pointAt (angle, radiusFor (energy[(size_t) b]));
            const auto pp = pointAt (angle, radiusFor (peak[(size_t) b]));
            if (first) { env.startNewSubPath (c); env.lineTo (p); first = false; } else env.lineTo (p);
            if (firstPk) { pk.startNewSubPath (pp); firstPk = false; } else pk.lineTo (pp);
        }
        env.lineTo (c);
        env.closeSubPath();
        g.setColour (t[Role::beam].withAlpha (0.22f));
        g.fillPath (env);
        g.setColour (t[Role::beam]);
        g.strokePath (env, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved));
        g.setColour (t[Role::beamAlt].withAlpha (0.6f));
        g.strokePath (pk, juce::PathStrokeType (0.8f));
    }
    if (mode != 1)
    {
        suite::draw::DotBatch cloud;             // (a thousand of them: one order)
        for (const auto& d : dots) cloud.add (pointAt (d.x, radiusFor (d.y)), 1.6f, t[Role::beam].withAlpha (mode == 2 ? 0.75f : 0.45f));
        cloud.flushAdding (g, suite::draw::paintedByCard (*this));
    }

    // ---- bars: correlation + balance --------------------------------------
    auto drawBar = [&] (juce::Rectangle<float> row, const juce::String& left, const juce::String& right, const juce::String& name, const juce::String& shortName,
                        float pos /* 0..1 */, juce::Colour col, const juce::String& value)
    {
        // the name and value above the track, never on it
        auto text = row.removeFromTop (juce::jmin (13.0f, row.getHeight() * 0.55f));
        if (row.getWidth() > 90.0f)
        {
            auto labelL = row.removeFromLeft (26.0f), labelR = row.removeFromRight (26.0f);
            suite::draw::label (g, left, labelL, t.axis(), fs, juce::Justification::centred);
            suite::draw::label (g, right, labelR, t.axis(), fs, juce::Justification::centred);
        }
        auto track = row.withSizeKeepingCentre (row.getWidth(), 6.0f);
        g.setColour (t[Role::grid]);
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (gridStrong);
        g.fillRect (track.getCentreX() - 0.5f, track.getY() - 2.0f, 1.0f, track.getHeight() + 4.0f);
        if (sound)
        {
            const auto x = track.getX() + pos * track.getWidth();
            const auto from = juce::jmin (x, track.getCentreX()), to = juce::jmax (x, track.getCentreX());
            g.setColour (col.withAlpha (0.55f));
            g.fillRect (from, track.getY(), to - from, track.getHeight());
            g.setColour (col);
            g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, juce::jmin (12.0f, row.getHeight())).withCentre ({ x, track.getCentreY() }), 1.5f);
        }
        // the value is always whole: where there is no room, the name gives way
        const auto now = sound ? value : juce::String ("--");
        suite::draw::label (g, suite::draw::fitting (suite::labelFont (fs), { name + "  " + now, shortName + "  " + now, now }, text.getWidth()),
                            text, t.caption(), fs, juce::Justification::centred);
    };

    auto row1 = slim ? bars : (says ? bars.removeFromTop (bars.getHeight() * 0.5f) : juce::Rectangle<float>());
    // the bars glide, the numbers are the measured ones: the same as in the blocks, the X-Y and the mini bar
    const auto& m = an.shown;
    const auto corrCol = m.correlation < 0.0f ? t[Role::bad] : (m.correlation < 0.3f ? t[Role::warn] : t[Role::good]);
    const auto corrText = (m.correlation >= 0.0f ? "+" : "") + juce::String (m.correlation, 2);
    const auto balText = (std::abs (m.balanceDb) < 0.05f ? juce::String ("0.0") : (m.balanceDb < 0 ? "L " : "R ") + juce::String (std::abs (m.balanceDb), 1)) + " dB";
    const auto percent = juce::String (juce::roundToInt (m.width * 100.0f)) + "%";
    const auto bal = juce::jlimit (-12.0f, 12.0f, balShown);
    const float balPos = 0.5f + bal / 24.0f;
    const auto balCol = std::abs (bal) > 3.0f ? t[Role::warn] : t[Role::beam];
    if (slim)
    {
        // one bar and its value on one row; the rest is told by the mouse
        const auto font = suite::labelFont (fs);
        const auto text = says ? suite::draw::fitting (font, { "CORR " + (sound ? corrText : juce::String ("--")), sound ? corrText : juce::String ("--") }, row1.getWidth() * 0.45f)
                               : suite::draw::fitting (font, { "BAL " + (sound ? balText : juce::String ("--")), sound ? balText : juce::String ("--") }, row1.getWidth() * 0.45f);
        // (room for the widest value, so that the bar does not change its length with the number)
        const float textW = suite::textWidth (font, text.startsWith (says ? "CORR" : "BAL") ? (says ? "CORR +0.00" : "BAL L 00.0 dB") : (says ? "+0.00" : "L 00.0 dB")) + 2.0f;
        suite::draw::label (g, text, row1.removeFromRight (textW), t.caption(), fs, juce::Justification::centredRight);
        row1.removeFromRight (6.0f);
        const auto track = row1.withSizeKeepingCentre (row1.getWidth(), 4.0f);
        g.setColour (t[Role::grid]);
        g.fillRoundedRectangle (track, 2.0f);
        if (sound)
        {
            const auto x = track.getX() + (says ? (corrShown + 1.0f) * 0.5f : balPos) * track.getWidth();
            g.setColour (says ? corrCol : balCol);
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (x, track.getCentreX()), track.getY(), juce::jmax (x, track.getCentreX()), track.getBottom()));
        }
        g.setColour (gridStrong);
        g.fillRect (track.getCentreX() - 0.5f, track.getY() - 2.0f, 1.0f, track.getHeight() + 4.0f);
        if (sound && hovering && mousePos.has_value())
            drawHint (g, r, juce::StringArray { "correlation " + corrText, "balance " + balText, "width " + percent });
        return;
    }
    if (says) drawBar (row1, "-1", "+1", "CORRELATION", "CORR", (corrShown + 1.0f) * 0.5f, corrCol, corrText);
    drawBar (bars, "L", "R", "BALANCE", "BAL", balPos, balCol, balText);

    // width readout (top right of the disc area, or over the bars beside it)
    if (sound && says)
    {
        const auto text = suite::draw::fitting (suite::labelFont (fs), { "WIDTH " + percent }, widthText.getWidth());
        const juce::Justification place = beside ? juce::Justification::centred : juce::Justification::centredRight;
        const auto box = place.appliedToRectangle (juce::Rectangle<float> (suite::textWidth (suite::labelFont (fs), text), fs), widthText);
        // in a small window the half-disc's letters may be on the same row
        const bool free = beside || ! (box.intersects (letterBox (0.0f)) || box.intersects (letterBox (-q)));
        if (free) suite::draw::label (g, text, widthText, t.caption(), fs, place);
    }
}

//==============================================================================
//  ART: the theme's scene
//==============================================================================
void ArtDisplay::fillMenu (juce::PopupMenu& m)
{
    addToggle (m, "Animate the background behind the panels too", id::sceneAnim);
    if (const auto world = suite::scene::worldOf (theme().artKind()))
    {
        const int w = (int) *world;
        const bool on = Art3D::enabled() && Art3D::chosen (w);
        m.addItem ("Draw this scene in 3D (graphics card)", true, on, [w, on]
        {
            if (! on && ! Art3D::enabled()) Art3D::enable (true);
            Art3D::choose (w, ! on);
        });
        if (on && Art3D::isTooSlowAt (inner.getWidth() * inner.getHeight()))
            m.addItem ("(not at this size: the graphics card is too slow for it)", false, false, [] {});
        else if (on && card != nullptr && card->status().state == suite::gpu::SceneRenderer::Status::State::unavailable)
            m.addItem ("(not possible here: " + card->status().why + ")", false, false, [] {});
        if (on && GraphicsCard::list().size() > 1)
        {
            juce::PopupMenu which;
            const auto now = GraphicsCard::chosen();
            const auto pick = [w] (const juce::String& name) { return [w, name] { GraphicsCard::choose (name); Art3D::choose (w, true); }; };     // (another card: tried again at every size)
            which.addItem (GraphicsCard::automatic(), true, ! GraphicsCard::list().contains (now), pick ({}));
            for (auto& name : GraphicsCard::list()) which.addItem (name, true, name == now, pick (name));
            m.addSubMenu ("Graphics card", which);
        }
    }
    m.addItem ("Showing: " + suite::scene::names()[theme().artKind()] + "  (change it in the theme editor, T)", false, false, [] {});
}

ArtDisplay::~ArtDisplay()      { leave(); }

void ArtDisplay::leave()
{
    if (gone) return;
    gone = true;
    endRoam();         // (the other windows clear themselves with their next frame)
    if (stage == nullptr || ! proc.editorOpen) return;
    auto handed = std::make_shared<Handed>();
    handed->stage = std::move (stage);
    handed->card = std::move (card);
    handed->cardStarting = std::move (cardStarting);
    handed->cardWanted = cardWanted;
    handed->cardKind = cardKind;
    handed->size = { getWidth(), getHeight() };
    handed->since = juce::Time::getMillisecondCounterHiRes();
    proc.artsInWaiting.push_back (std::move (handed));
    if (proc.artsInWaiting.size() > 4) proc.artsInWaiting.erase (proc.artsInWaiting.begin());
}

void ArtDisplay::rest (VisualhzrProcessor& p)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    auto old = [now] (const std::shared_ptr<void>& w) { return now - static_cast<Handed*> (w.get())->since > 180000.0; };
    if (p.artsInWaiting.size() > 2 && old (p.artsInWaiting.front())) p.artsInWaiting.erase (p.artsInWaiting.begin());
    for (auto& w : p.artsInWaiting)
        if (auto& h = *static_cast<Handed*> (w.get()); h.card != nullptr && now - h.since > 180000.0) { h.card.reset(); h.cardStarting.reset(); }
}

void ArtDisplay::layoutChanged()
{
    suite::crashlog::note ("art " + juce::String (getWidth()) + " x " + juce::String (getHeight()) + (suite::draw::inTransparentWindow (*this) ? ", detached, " : ", in the window, ") + theme().name + (card != nullptr ? ", by the card" : ""));
    endRoam();
    quality = 0; costMs = 0.0f; calmFrames = 0;     // a new size: measure again from full quality
    recentCount = 0; warmup = 0;
    probing = false; probeEveryMs = 20000.0; lastQualityChangeMs = juce::Time::getMillisecondCounterHiRes();
}

suite::scene::Stage::Job ArtDisplay::makeJob()
{
    const auto& t = theme();
    suite::scene::Stage::Job j;
    j.theme = t;
    j.in = an.scene;
    j.kind = t.artKind();
    // the glass, out to whole pixels of the screen: the picture is then copied onto them, not resampled
    const float scale = juce::jlimit (1.0f, 3.0f, suite::draw::pixelScale (*this));
    const auto* top = getTopLevelComponent();
    const auto at = top != nullptr ? top->getLocalPoint (this, juce::Point<float>()) : juce::Point<float>();
    const auto pixels = ((inner + at) * scale).getSmallestIntegerContainer();
    j.area = pixels.toFloat() / scale - at;
    const bool byWindowsCard = suite::draw::paintedByCard (*this);
    const auto world = suite::scene::worldOf (j.kind);
    const float across = (float) pixels.getWidth(), down = (float) pixels.getHeight();
    const bool drawnByCard = byCardNow = card != nullptr && world && card->latest (*world).isValid();
    float k = quality == 0 ? 1.0f : (quality == 1 ? 0.75f : 0.5f);
    if (drawnByCard)
        // at any size: as it is shown (the card chooses for itself how finely).  A window that a card paints as well
        // stretches it for nothing, and is not sent more than a million points with every picture
        k = byWindowsCard ? juce::jmin (1.0f, std::sqrt (1.0e6f / juce::jmax (1.0f, across * down))) : 1.0f;
    else if (! roaming)
        k /= suite::scene::enlargement (across, down);
    j.width  = juce::jlimit (1, drawnByCard ? 3840 : 2560, juce::roundToInt (across * k));
    j.height = juce::jlimit (1, drawnByCard ? 2400 : 1600, juce::roundToInt (down * k));
    pictureArea = j.area;
    // four bytes a pixel: what a window's card takes as it is, and what a see-through window is made of (only copied there;
    // the processor's own drawing has three, and turning it over is worth it only if it is stretched anyway: measured, it
    // takes the scene's thread 1 ms more and the interface's not a hundredth less)
    j.argb = byWindowsCard || (suite::draw::inTransparentWindow (*this) && (drawnByCard || k < 1.0f));
    if (! byWindowsCard)
    {
        j.shownWidth = pixels.getWidth(); j.shownHeight = pixels.getHeight();        // painting only copies it
        if (backdrop.isValid() && juce::approximatelyEqual (backdropScale, scale))
        {
            j.overlay = overlay;
            const auto corner = at * scale;
            j.overlayAt = { pixels.getX() - juce::roundToInt (corner.x), pixels.getY() - juce::roundToInt (corner.y) };
        }
    }
    using S = suite::gpu::SceneRenderer::Status::State;
    if (card != nullptr)
    {
        const auto now = card->status();
        if (now.state == S::unavailable && now.tooSlow) Art3D::tooSlowAt (across * down);
        if (now.state == S::unavailable || now.pictures > 60) cardStarting.reset();
    }
    const bool byCard = world.has_value() && Art3D::on (*world, across * down);
    const auto wanted = byCard ? GraphicsCard::chosen() : juce::String();
    if (byCard != (card != nullptr) || wanted != cardWanted || j.kind != cardKind)
    {
        // (one that gave up on another scene - out of memory, a driver that was reset - is asked again)
        const bool gaveUp = card != nullptr && card->status().state == S::unavailable;
        if (byCard != (card != nullptr) || wanted != cardWanted || gaveUp)
        {
            cardStarting.reset();
            if (byCard) cardStarting = std::make_unique<Art3D::Starting>();
            card = byCard ? std::make_shared<suite::gpu::SceneRenderer> (wanted) : nullptr;
        }
        cardWanted = wanted; cardKind = j.kind;
    }
    j.card = card;
    // (while the animals walk to the windows next to this one, a point of the scene is a point of the screen)
    if (const float e = suite::scene::enlargement (j.area.getWidth(), j.area.getHeight()); e > 1.0f && ! roaming)
    {
        j.area = { 0.0f, 0.0f, j.area.getWidth() / e, j.area.getHeight() / e };
        // point by point if it is that anyway: skies, walls and dashboards are then copied, not stretched
        if (! drawnByCard && std::abs ((float) j.width - j.area.getWidth()) < 2.0f && std::abs ((float) j.height - j.area.getHeight()) < 2.0f)
            j.area = { 0.0f, 0.0f, (float) j.width, (float) j.height };
    }
    return j;
}

bool ArtDisplay::pictureReady() const
{
    int kind = -1;
    return stage != nullptr && stage->latest (&kind).isValid() && kind == theme().artKind();
}

void ArtDisplay::frame()
{
    if (gone) return;
    const auto kind = theme().artKind();
    if (suite::scene::needsSpectrum (kind)) an.requestSpectrum();
    if (stage == nullptr)
    {
        // (the one that had a window most like this one, of two equal ones the first)
        auto& waiting = proc.artsInWaiting;
        auto apart = [this] (const std::shared_ptr<void>& w) { const auto s = static_cast<Handed*> (w.get())->size; return std::abs (s.x - getWidth()) + std::abs (s.y - getHeight()); };
        if (const auto best = std::min_element (waiting.begin(), waiting.end(), [&] (const auto& a, const auto& b) { return apart (a) < apart (b); }); best != waiting.end())
        {
            const auto handed = std::static_pointer_cast<Handed> (*best);
            waiting.erase (best);
            stage = std::move (handed->stage);
            card = std::move (handed->card);
            cardStarting = std::move (handed->cardStarting);
            cardWanted = handed->cardWanted;
            cardKind = handed->cardKind;
        }
        else stage = std::make_unique<suite::scene::Stage> ("Visualhzr art");
    }
    if (stage->takeNewPicture())
    {
        adapt (stage->lastMs(), stage->lastFixedMs());
        if (roaming) proc.showGuests (proc.roam.shown());
        repaint();
    }
    // the next one with every frame of the screen (every 2nd at the 30 fps setting, or when the machine cannot
    // keep up), with or without sound.  Thresholds between frame lengths, so the rhythm stays even
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const bool half = settings.getInt (id::fps) <= 30 || quality >= 3;
    if (now - lastPostMs < (half ? 25.0 : 8.0)) return;
    if (inner.isEmpty()) return;                         // not laid out yet
    lastPostMs = now;
    auto visit = nextVisit();
    auto job = makeJob();
    if (visit) { job.first = std::move (visit->first); job.then = std::move (visit->then); }
    stage->post (std::move (job));
}

/** Boi Burro in a group of windows: what the scene's thread does about the animals that go visiting, with each picture.
    (All of it used to be drawn on the interface's thread, the scene as well, and the other windows were painted twice.) */
std::optional<ArtDisplay::Visit> ArtDisplay::nextVisit()
{
    auto& roam = proc.roam;
    roaming = false;
    if (roam.owner != nullptr && roam.owner != this) return {};     // another Art monitor is home
    if (getHeight() > getWidth() * 1.3f) { endRoam(); return {}; }  // a tall window shows the close-up: they stay home

    auto* fp = findParentComponentOfClass<FloatingPanel>();
    std::vector<suite::scene::Roam::Window> others;
    if (fp != nullptr && isShowing() && theme().artKind() == suite::scene::farm)
        for (auto* c : WindowGroupDrag::groupOf (*fp, proc.getFloatingWindows()))
            if (c != fp && c->isShowing() && dynamic_cast<FloatingPanel*> (c) != nullptr)
                others.push_back ({ WindowGroupDrag::bodyOf (*c).toFloat(), juce::jlimit (1.0f, 3.0f, suite::draw::pixelScale (*c)) });

    if (others.empty()) { endRoam(); return {}; }
    roam.owner = this;
    roaming = true;
    const float scale = juce::jlimit (1.0f, 3.0f, suite::draw::pixelScale (*this));
    return Visit {
        [&roam, me = (const void*) this, scene = localAreaToGlobal (inner), home = WindowGroupDrag::bodyOf (*fp).toFloat(), others, in = an.scene] (suite::scene::State& state)
        {
            const juce::ScopedLock sl (roam.lock);
            if (roam.owner == me) roam.update (scene, home, others, in, state);      // (else: they were called home since)
        },
        [&roam, me = (const void*) this, scale]
        {
            const juce::ScopedLock sl (roam.lock);
            if (roam.owner == me) roam.show (me, roam.guests (scale));
        } };
}

void ArtDisplay::endRoam()
{
    auto& roam = proc.roam;
    if (roam.owner != this) return;
    auto callHome = [&] (suite::scene::State& state)
    {
        const juce::ScopedLock sl (roam.lock);
        roam.stop (state);
        roam.show (this, {});
        roam.owner = nullptr;
    };
    if (stage != nullptr) stage->withState (callHome);
    else { suite::scene::State none; callHome (none); }
    roaming = false;
    proc.showGuests ({});
}

void ArtDisplay::adapt (float ms, float fixed)
{
    // budget per picture: one for every frame of a 60 Hz screen, with some to spare
    const float budget = 12.0f;
    if (byCardNow)
    {
        // the card chooses its own detail; here only the instruments are laid over its picture.  Every picture of the screen,
        // unless that alone takes longer than two of them (a very large window on a slow computer)
        costMs += (ms - costMs) * 0.1f;
        if (quality != 0 && quality != 3) quality = 0;
        if (quality == 0 && costMs > 26.0f) quality = 3;
        else if (quality == 3 && costMs < 18.0f) quality = 0;
        return;
    }
    // the first frames after a start or a resize carry one-off costs (fonts, caches): ignore them
    if (warmup < 20) { ++warmup; fixedMs = fixed; return; }
    fixedMs += (fixed - fixedMs) * 0.1f;
    recentMs[(size_t) (recentCount++ % (int) recentMs.size())] = ms;
    if (recentCount < 9) return;
    std::array<float, 31> sorted = recentMs;
    const int n = juce::jmin (recentCount, (int) recentMs.size());
    std::nth_element (sorted.begin(), sorted.begin() + n / 2, sorted.begin() + n);
    costMs = sorted[(size_t) (n / 2)];                  // the typical cost, not a spike

    auto pixels = [] (int q) { const float k = q == 0 ? 1.0f : (q == 1 ? 0.75f : 0.5f); return k * k; };
    const auto now = juce::Time::getMillisecondCounterHiRes();
    auto setQuality = [&] (int q) { quality = q; recentCount = 0; calmFrames = 0; lastQualityChangeMs = now; };
    if (costMs > budget && quality < 3)
    {
        // too slow: fewer pixels (then fewer frames); a failed try of a better quality waits longer next time
        probeEveryMs = probing ? juce::jmin (probeEveryMs * 2.0, 320000.0) : probeEveryMs;
        probing = false;
        setQuality (quality + 1);
    }
    else if (quality > 0)
    {
        // what the next better quality would cost (all but the fixed part follows the number of pixels)
        const int better = quality == 3 ? 2 : quality - 1;
        const float predicted = quality == 3 ? costMs : fixedMs + juce::jmax (0.0f, costMs - fixedMs) * pixels (better) / pixels (quality);
        if (predicted < budget * 0.75f)
        {
            if (++calmFrames > 45) { probing = false; setQuality (better); }
        }
        else
        {
            calmFrames = 0;
            if (now - lastQualityChangeMs > probeEveryMs) { probing = true; setQuality (better); }    // try it anyway
        }
    }
    else if (probing && recentCount >= 30)
    {
        probing = false;                                // the try held up: back to the short wait
        probeEveryMs = 20000.0;
    }
}

/** With the performance overlay (D): which card draws the scene, how long a picture takes. */
void ArtDisplay::paintCardStatus (juce::Graphics& g, juce::Rectangle<float> r)
{
    using S = suite::gpu::SceneRenderer::Status::State;
    const auto s = card->status();
    const auto& t = theme();
    const auto f = suite::mono (smallText());
    const auto figures = juce::String (s.ms, 1) + " ms  detail " + juce::String (juce::roundToInt (s.detail * 100.0f)) + "%";
    const auto name = GraphicsCard::shortName (s.card);
    auto line = r.reduced (8.0f, 0.0f).withTrimmedTop (24.0f).withHeight (18.0f);
    const auto text = s.state == S::starting ? suite::draw::fitting (f, { "3D: starting the graphics card...", "3D: starting" }, line.getWidth() - 12.0f)
                    : s.state == S::running  ? suite::draw::fitting (f, { "3D  " + s.card + "  " + figures, "3D  " + name + "  " + figures, name + "  " + juce::String (s.ms, 1) + " ms", name, figures }, line.getWidth() - 12.0f)
                                             : suite::draw::fitting (f, { "3D not possible: " + s.why, "3D not possible here", "3D: no" }, line.getWidth() - 12.0f);
    if (text.isEmpty()) return;
    const auto plate = line.withWidth (juce::GlyphArrangement::getStringWidth (f, text) + 12.0f);
    suite::draw::plate (g, plate, t);
    g.setFont (f);
    g.setColour (s.state == S::unavailable ? t[Role::warn] : t[Role::screenText]);
    g.drawText (text, plate, juce::Justification::centred, false);
}

void ArtDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    if (pictureReady())                  // (else: the first one of this theme is on its way)
        suite::draw::blit (g, stage->latest(), pictureArea, *this);          // at another size: stretched until the next one
    if (card != nullptr && settings.getBool (id::diag)) paintCardStatus (g, r);
}

//==============================================================================
//  BPM & KEY
//==============================================================================
void TempoKeyDisplay::setOn (bool on)
{
    settings.set (id::tempoOn, on);
    if (! on) analyzer.reset();          // off: the thread stops, nothing runs in the background
    repaint();
}

TempoKeyDisplay::Tempo TempoKeyDisplay::tempo() const
{
    // in a DAW the project tempo is known exactly: when what is heard agrees with it (or with its half
    // or double), the DAW's own figure is shown; when it does not (a reference track at its own tempo),
    // what is heard is shown, and the project tempo beside it
    if (! isOn() || shown.bpm <= 0.0f) return {};
    Tempo r { shown.bpm, shown.altBpm, false };
    if (host > 0.0)
        for (double f : { 1.0, 0.5, 2.0 })
            if (std::abs (shown.bpm / (host * f) - 1.0) < 0.012)
            {
                r.bpm = host * f;
                if (r.alt > 0.0) r.alt = r.bpm * (r.alt > r.bpm ? 2.0 : 0.5);
                r.fromHost = true;
                break;
            }
    return r;
}

void TempoKeyDisplay::frame()
{
    // the analysis only exists while this panel is switched on
    if (isOn() && analyzer == nullptr) analyzer = std::make_unique<TempoKeyAnalyzer> (proc);
    if (! isOn() && analyzer != nullptr) analyzer.reset();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastPaintMs < 33.0) return;            // ~30 fps is plenty (the beat light)
    lastPaintMs = now;
    if (! an.frozen || shown.secondsHeard <= 0.0f)      // (frozen: the last reading stays)
    {
        if (analyzer != nullptr) shown = analyzer->latest();
        host = proc.hostBpm.load (std::memory_order_relaxed);
    }
    // other parts of the app that name the tempo (the terminal scene) say this one, or nothing
    const auto heard = tempo();
    proc.heardBpm.store (heard.bpm > 0.0 && (heard.fromHost || shown.confidence >= 0.25f) ? heard.bpm : 0.0, std::memory_order_relaxed);
    repaint();
}

void TempoKeyDisplay::fillMenu (juce::PopupMenu& m)
{
    m.addItem ("Analyse tempo and key (only while this panel is on)", true, isOn(), [this] { setOn (! isOn()); });
    m.addItem ("Start over (a new song)  - double-click", isOn(), false, [this] { if (analyzer) analyzer->restart(); shown = {}; });
}

void TempoKeyDisplay::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() && e.mouseWasClicked() && switchArea.contains (e.position))
        setOn (! isOn());
}

void TempoKeyDisplay::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! switchArea.contains (e.position) && analyzer != nullptr) { analyzer->restart(); shown = {}; }
}

void TempoKeyDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const auto text = t[Role::screenText], dim = t.axis();
    const auto beamC = t[Role::beam], accent = t[Role::accent];
    const float fs = smallText();
    auto area = r.reduced (10.0f, 8.0f);

    // the display's title on the first row; the on/off switch opens the second, before the status
    // (lower than the title: a detached window's header bar covers the top on hover, and its REC
    // button sits top right)
    area.removeFromTop (18.0f);
    auto top = area.removeFromTop (16.0f);
    switchArea = top.removeFromLeft (46.0f);
    top.removeFromLeft (8.0f);
    const auto pill = t[Role::screen].overlaidWith (isOn() ? accent.withAlpha (0.85f) : dim.withAlpha (0.25f));
    g.setColour (pill);
    g.fillRoundedRectangle (switchArea, 8.0f);
    g.setColour (suite::draw::readable (isOn() ? t[Role::screen] : text, pill));
    g.setFont (suite::labelFont (fs, true));
    g.drawText (isOn() ? "ON" : "OFF", switchArea, juce::Justification::centred);

    // every line here has shorter wordings for a small window: a sentence is never cut in the middle
    const auto res = shown;
    const auto lineFont = suite::labelFont (fs, true);
    auto line1 = [&] (std::initializer_list<juce::String> wordings) { return suite::draw::fitting (lineFont, wordings, top.getWidth()); };
    const auto secs = juce::String (juce::roundToInt (res.secondsHeard)) + " s";
    juce::String status;
    if (! isOn())                                  status = line1 ({ "ANALYSIS OFF  -  click the switch to start (it runs only while on)", "OFF  -  click the switch to start", "CLICK TO START" });
    else if (an.frozen)                            status = line1 ({ "HELD  -  freeze is on (F)", "HELD" });
    else if (res.secondsHeard < 4.0f)              status = line1 ({ "LISTENING...  " + secs + " of sound", "LISTENING  " + secs, secs });
    else if (an.isStandby())                       status = line1 ({ "PAUSED  -  silence (keeps the last reading)", "PAUSED  -  silence", "PAUSED" });
    else
    {
        // the music's tuning, when it is not the usual A = 440 Hz (432 Hz, an old recording, a detuned synth...)
        const auto tuned = res.key >= 0 && std::abs (res.tuningCents) >= 8.0f
                             ? "  -  tuned A = " + juce::String (440.0 * std::pow (2.0, res.tuningCents / 1200.0), 1) + " Hz" : juce::String();
        const auto live = "LIVE  -  " + secs + " analysed";
        status = line1 ({ live + tuned + "  -  double-click: new song", live + tuned, live, "LIVE  " + secs, "LIVE" });
    }
    g.setColour (dim);
    g.setFont (lineFont);
    g.drawText (status, top, juce::Justification::centredLeft, false);
    area.removeFromTop (6.0f);

    const bool wide = area.getWidth() > area.getHeight() * 1.3f;
    auto bpmArea = wide ? area.removeFromLeft (area.getWidth() * 0.45f) : area.removeFromTop (area.getHeight() * 0.45f);
    auto keyArea = area.reduced (wide ? 8.0f : 0.0f, wide ? 0.0f : 4.0f);
    if (! wide) keyArea.removeFromTop (4.0f);

    auto confBar = [&] (juce::Rectangle<float> b, float c, const juce::String& label)
    {
        const auto font = suite::labelFont (juce::jmin (fs, 9.5f), true);
        const auto name = suite::draw::fitting (font, { label, label.substring (0, 4) + "." }, b.getWidth() - 40.0f);      // the bar keeps its room
        const float nameW = name.isEmpty() ? 0.0f : suite::textWidth (font, name) + 8.0f;
        const auto bar = b.withTrimmedLeft (nameW);
        g.setColour (dim.withAlpha (0.2f));
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (c >= 0.5f ? t[Role::good] : (c >= 0.25f ? t[Role::warn] : t[Role::bad]));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, c)), 2.0f);
        g.setColour (dim);
        g.setFont (font);
        g.drawText (name, b.withWidth (nameW).expanded (0.0f, 3.0f), juce::Justification::centredLeft, false);
    };

    // ---- tempo
    {
        auto b = bpmArea;
        const bool has = res.bpm > 0.0f && isOn();
        const bool unsure = has && res.confidence < 0.25f;
        // the beat light, on the estimated beats
        auto light = b.removeFromLeft (juce::jmin (26.0f, b.getHeight() * 0.3f)).withSizeKeepingCentre (14.0f, 14.0f).translated (0.0f, -b.getHeight() * 0.12f);
        float glow = 0.0f;
        if (has && ! an.frozen && ! an.isStandby())
        {
            const double period = 60.0 / res.bpm;
            const double ph = std::fmod (juce::Time::getMillisecondCounterHiRes() / 1000.0 - res.lastBeatSeconds, period) / period;
            glow = (float) std::exp (-(ph < 0 ? ph + 1.0 : ph) * 7.0);
        }
        g.setColour (accent.withAlpha (0.15f + 0.85f * glow));
        g.fillEllipse (light);
        const auto [bpmShown, altShown, fromHost] = tempo();
        auto big = b.removeFromTop (b.getHeight() * 0.62f);
        const float size = juce::jlimit (16.0f, 64.0f, juce::jmin (big.getHeight() * 0.85f, big.getWidth() * 0.28f));
        const auto bpmText = has ? juce::String (bpmShown, 1) : juce::String ("---.-");
        suite::draw::figure (g, bpmText, "BPM", big, size, has ? (unsure && ! fromHost ? dim : beamC) : dim.withAlpha (0.4f), text, t);
        auto line = b.removeFromTop (14.0f);
        g.setFont (lineFont);
        g.setColour (text);
        const auto other = has && altShown > 0.0 ? "or " + juce::String (altShown, 1) : juce::String();
        const auto daw = host > 0.0 ? (fromHost ? juce::String ("= DAW tempo") : "DAW " + juce::String (host, 1)) : juce::String();
        const auto gap = other.isEmpty() || daw.isEmpty() ? juce::String() : juce::String ("   ");
        g.drawText (suite::draw::fitting (lineFont, { other + (other.isEmpty() ? "" : " (half/double)") + gap + daw, other + gap + daw, daw.isEmpty() ? other : daw }, line.getWidth()),
                    line, juce::Justification::centredLeft, false);
        b.removeFromTop (4.0f);
        if (has) confBar (b.removeFromTop (8.0f), res.confidence, unsure ? "UNSURE" : "CONFIDENCE");
    }

    // ---- key
    {
        auto b = keyArea;
        const bool has = res.key >= 0 && isOn();
        const bool unsure = has && res.keyConfidence < 0.25f;
        // without room for the notes below, the name takes it: as large as the tempo beside it
        const bool showNotes = b.getHeight() * 0.64f - 32.0f > 24.0f;
        auto big = b.removeFromTop (b.getHeight() * (showNotes || ! wide ? 0.36f : 0.62f));
        const float size = juce::jlimit (14.0f, 44.0f, juce::jmin (big.getHeight() * 0.8f, big.getWidth() * 0.16f));
        g.setFont (suite::mono (size, true));
        g.setColour (has ? (unsure ? dim : beamC) : dim.withAlpha (0.4f));
        g.drawFittedText (has ? TempoKeyCore::keyName (res.key, res.minor) : "--", big.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        auto line = b.removeFromTop (14.0f);
        g.setFont (lineFont);
        g.setColour (text);
        juce::String note = "KEY";
        if (has)
        {
            // the relative major/minor has the same notes: when it fits about as well, say so
            // and the same for the other mode on the same tonic (F# minor / F# major)
            const int rel = res.minor ? (res.key + 3) % 12 : (res.key + 9) % 12;
            const auto wheel = TempoKeyCore::camelot (res.key, res.minor);
            const auto relative = TempoKeyCore::keyName (rel, ! res.minor), parallel = TempoKeyCore::keyName (res.key, ! res.minor);
            const auto also = res.relativeAsLikely ? "   or " + relative : (res.parallelAsLikely ? "   or " + parallel : juce::String());
            const auto more = also.isNotEmpty() ? also : "   relative " + relative;
            note = suite::draw::fitting (lineFont, { "KEY   CAMELOT " + wheel + "   relative " + relative + (res.relativeAsLikely ? "  (as likely)" : "")
                                                         + (res.parallelAsLikely ? "   or " + parallel + " (as likely)" : juce::String()),
                                                     "KEY   CAMELOT " + wheel + more, "CAMELOT " + wheel + more, wheel + more, "KEY   CAMELOT " + wheel, "CAMELOT " + wheel, wheel }, line.getWidth());
        }
        g.drawText (note, line, juce::Justification::centredLeft, false);
        b.removeFromTop (4.0f);
        if (has) confBar (b.removeFromTop (8.0f), res.keyConfidence, unsure ? "UNSURE" : "CONFIDENCE");
        b.removeFromTop (6.0f);

        // the 12 pitch classes heard, the notes of the key's scale lit
        if (showNotes && b.getHeight() > 24.0f)
        {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 }, minorScale[] = { 0, 2, 3, 5, 7, 8, 10 };
            std::array<bool, 12> inScale {};
            if (has) for (int d : (res.minor ? minorScale : majorScale)) inScale[(size_t) ((res.key + d) % 12)] = true;
            auto labels = b.removeFromBottom (12.0f);
            const float bw = b.getWidth() / 12.0f;
            const auto noteFont = suite::labelFont (juce::jlimit (8.5f, juce::jmax (8.5f, fs), bw * 0.62f), true);
            const bool sharpsFit = suite::textWidth (noteFont, "C#") < bw;      // narrow: only C D E F G A B (and the key's own note)
            for (int i = 0; i < 12; ++i)
            {
                const auto col = b.withX (b.getX() + (float) i * bw).withWidth (bw).reduced (1.5f, 0.0f);
                const float v = res.chroma[(size_t) i];
                g.setColour (dim.withAlpha (0.12f));
                g.fillRect (col);
                g.setColour ((inScale[(size_t) i] ? beamC : dim).withAlpha (isOn() ? 0.9f : 0.3f));
                g.fillRect (col.withTop (col.getBottom() - col.getHeight() * v));
                g.setColour (i == res.key && has ? suite::draw::readable (accent, t[Role::screen]) : (inScale[(size_t) i] ? text : dim));
                g.setFont (noteFont);
                if (sharpsFit || names[i][1] == 0)
                    g.drawText (names[i], labels.withX (labels.getX() + (float) i * bw).withWidth (bw).expanded (2.0f, 0.0f), juce::Justification::centred, false);
            }
        }
    }
}

} // namespace visualhzr
