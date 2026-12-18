#include "Views.h"
#include "Workspace.h"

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

    inline Geo geometry (juce::Rectangle<float> face)
    {
        return { { face.getCentreX(), face.getBottom() + face.getHeight() * 0.12f }, face.getHeight() * 0.98f };
    }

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
    const float scale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));

    auto img = suite::draw::cacheImage (*this, juce::Image::ARGB, juce::roundToInt (area.getWidth() * scale),
                                        juce::roundToInt (area.getHeight() * scale), true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (scale));
    drawFace (g, area.withZeroOrigin(), label);
    return img;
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
    const float h = r.getHeight();
    const float fs = juce::jlimit (7.0f, 15.0f, h * 0.085f);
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
    for (const auto& mk : marks)
    {
        const auto a = vu::angleFor (vu::position (mk.vu));
        const bool hot = mk.vu > 0.0f;
        g.setColour (hot ? pal.red : pal.print);
        const float len = mk.major ? 0.075f : 0.04f;
        g.drawLine ({ geo.at (a, R * 0.80f), geo.at (a, R * (0.80f + len)) }, mk.major ? juce::jmax (1.0f, h * 0.009f) : juce::jmax (0.8f, h * 0.006f));
        if (*mk.text != 0)
        {
            const auto p = geo.at (a, R * 0.95f);
            g.setFont (sans (fs, true));
            g.drawText (mk.text, juce::Rectangle<float> (fs * 2.2f, fs * 1.2f).withCentre (p), juce::Justification::centred, false);
        }
    }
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
        g.setFont (sans (fs * 0.62f, false));
        for (int pc = 0; pc <= 100; pc += 20)
        {
            const auto a = vu::angleFor (pc / 100.0f * vu::position (0.0f));
            g.drawLine ({ geo.at (a, R * 0.70f), geo.at (a, R * 0.73f) }, juce::jmax (0.7f, h * 0.005f));
            g.drawText (juce::String (pc), juce::Rectangle<float> (fs * 2.0f, fs).withCentre (geo.at (a, R * 0.655f)), juce::Justification::centred, false);
        }
    }

    // "VU" and the small print
    g.setColour (pal.print);
    g.setFont (sans (fs * 1.7f, true));
    g.drawText ("VU", juce::Rectangle<float> (r.getWidth(), fs * 2.0f).withCentre ({ r.getCentreX(), r.getY() + h * 0.70f }), juce::Justification::centred, false);
    g.setFont (sans (fs * 0.72f, false));
    g.setColour (pal.print.withAlpha (0.8f));
    g.drawText (label, r.reduced (h * 0.06f, h * 0.05f).removeFromBottom (fs), juce::Justification::bottomLeft, false);
    g.drawText ("0 VU = " + juce::String (settings.getFloat (id::vuRef), 0) + " dBFS",
                r.reduced (h * 0.06f, h * 0.05f).removeFromBottom (fs), juce::Justification::bottomRight, false);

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

    if (suite::draw::inTransparentWindow (*this))
    {
        juce::Graphics::ScopedSaveState ss (g);       // detached window: draw the face live
        g.setOrigin (face.getPosition().toInt());
        drawFace (g, face.withZeroOrigin(), label);
    }
    else
    {
        auto& img = faces[(size_t) idx];
        const float scale = juce::jlimit (1.0f, 2.0f, juce::Component::getApproximateScaleFactorForComponent (this));
        if (! img.isValid() || img.getWidth() != juce::roundToInt (face.getWidth() * scale) || img.getHeight() != juce::roundToInt (face.getHeight() * scale))
            img = renderFace (face, label);
        g.setOpacity (1.0f);
        g.drawImage (img, face);
    }

    // needle (ballistics already done by the audio engine; this only clamps to the stops)
    const auto ref = settings.getFloat (id::vuRef);
    const float target = juce::jlimit (-0.035f, 1.07f, vuDbfs <= -110.0f ? -0.035f : vu::position (vuDbfs - ref));
    needle = target;

    const auto geo = vu::geometry (face);
    const auto a = vu::angleFor (needle);
    const float h = face.getHeight();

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
    const float hoodR = h * 0.2f;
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
    const auto& m = an.meters;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const float dt = lastMs > 0.0 ? (float) juce::jlimit (0.0, 200.0, now - lastMs) : 16.0f;
    lastMs = now;

    for (int c = 0; c < 2; ++c)
    {
        auto& pt = peakTimer[(size_t) c];
        if (m.peakDb[(size_t) c] > -3.0f) pt = 600.0f;
        else pt = juce::jmax (0.0f, pt - dt);
    }

    auto area = r.reduced (12.0f).withTrimmedTop (14.0f);
    const bool mono = settings.getBool (id::vuMono);
    const float aspect = 1.62f;

    auto fit = [aspect] (juce::Rectangle<float> cell)
    {
        auto w = cell.getWidth(), h = w / aspect;
        if (h > cell.getHeight()) { h = cell.getHeight(); w = h * aspect; }
        return juce::Rectangle<float> (w, h).withCentre (cell.getCentre());
    };

    if (mono)
    {
        const auto sum = suite::gainToDb (0.5f * (juce::Decibels::decibelsToGain (m.vuDbfs[0], -120.0f) + juce::Decibels::decibelsToGain (m.vuDbfs[1], -120.0f)));
        paintMeter (g, fit (area), sum, needles[0], peakTimer[0] > 0.0f || peakTimer[1] > 0.0f, "L+R");
        return;
    }

    const bool sideBySide = area.getWidth() / juce::jmax (1.0f, area.getHeight()) > aspect * 1.15f;
    auto a = area, b = area;
    if (sideBySide) { a = area.withTrimmedRight (area.getWidth() * 0.5f + 5.0f); b = area.withTrimmedLeft (area.getWidth() * 0.5f + 5.0f); }
    else            { a = area.withTrimmedBottom (area.getHeight() * 0.5f + 5.0f); b = area.withTrimmedTop (area.getHeight() * 0.5f + 5.0f); }
    paintMeter (g, fit (a), m.vuDbfs[0], needles[0], peakTimer[0] > 0.0f, "L");
    paintMeter (g, fit (b), m.vuDbfs[1], needles[1], peakTimer[1] > 0.0f, "R");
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

    const auto& m = an.meters;
    const auto k = suite::Ballistics::coeffFor (120.0f, dt);
    corrShown  += (m.correlation - corrShown) * k;
    balShown   += (m.balanceDb - balShown) * k;
    widthShown += (m.width - widthShown) * k;
    repaint();
}

void StereometerDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const int mode = settings.getInt (id::stMode);
    auto area = r.reduced (8.0f).withTrimmedTop (12.0f);
    auto bars = area.removeFromBottom (juce::jlimit (34.0f, 48.0f, area.getHeight() * 0.17f));
    area.removeFromBottom (2.0f);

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
    g.setFont (suite::mono (8.0f));
    for (float db : { -6.0f, -12.0f, -24.0f, -36.0f, -48.0f })
    {
        juce::Path arc;
        const auto rr = radiusFor (db);
        arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, -hp, hp, true);
        g.setColour (t[Role::grid]);
        g.strokePath (arc, juce::PathStrokeType (db > -7.0f ? 1.0f : 0.6f));
        // its level, on the M axis (dBFS)
        g.setColour (t[Role::screenText].withAlpha (0.4f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (26.0f, 10.0f).withCentre ({ c.x + 14.0f, c.y - rr + 6.0f }), juce::Justification::centredLeft, false);
    }
    {
        juce::Path outer;
        outer.addCentredArc (c.x, c.y, radius, radius, 0.0f, -hp, hp, true);
        g.setColour (gridStrong);
        g.strokePath (outer, juce::PathStrokeType (1.0f));
    }
    struct Ray { float a; const char* name; bool centre; };
    for (const auto& ray : { Ray { hp, "-S", false }, Ray { q, "L", false }, Ray { 0.0f, "M", true }, Ray { -q, "R", false }, Ray { -hp, "+S", false } })
    {
        // the angle convention: + is left; pointAt mirrors so left is drawn on the left
        g.setColour (ray.centre ? gridStrong : t[Role::grid]);
        g.drawLine ({ c, pointAt (ray.a, radius) }, ray.centre ? 1.0f : 0.7f);
        suite::draw::label (g, ray.name, juce::Rectangle<float> (26.0f, 12.0f).withCentre (pointAt (ray.a, radius + 9.0f)),
                            std::abs (ray.a) > q + 0.01f ? t[Role::bad].withAlpha (0.8f) : t[Role::screenText].withAlpha (0.7f), 9.0f, juce::Justification::centred);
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
        g.setColour (t[Role::beam].withAlpha (mode == 2 ? 0.75f : 0.45f));
        for (const auto& d : dots)
        {
            const auto p = pointAt (d.x, radiusFor (d.y));
            g.fillRect (p.x - 0.8f, p.y - 0.8f, 1.6f, 1.6f);
        }
    }

    // ---- bars: correlation + balance --------------------------------------
    auto drawBar = [&] (juce::Rectangle<float> row, const juce::String& left, const juce::String& right, const juce::String& name,
                        float pos /* 0..1 */, juce::Colour col, const juce::String& value)
    {
        auto labelL = row.removeFromLeft (26.0f), labelR = row.removeFromRight (26.0f);
        suite::draw::label (g, left, labelL, t[Role::screenText].withAlpha (0.6f), 9.0f, juce::Justification::centred);
        suite::draw::label (g, right, labelR, t[Role::screenText].withAlpha (0.6f), 9.0f, juce::Justification::centred);
        auto track = row.withSizeKeepingCentre (row.getWidth(), 6.0f);
        g.setColour (t[Role::grid]);
        g.fillRoundedRectangle (track, 3.0f);
        g.setColour (gridStrong);
        g.fillRect (track.getCentreX() - 0.5f, track.getY() - 3.0f, 1.0f, track.getHeight() + 6.0f);
        const auto x = track.getX() + pos * track.getWidth();
        const auto from = juce::jmin (x, track.getCentreX()), to = juce::jmax (x, track.getCentreX());
        g.setColour (col.withAlpha (0.55f));
        g.fillRect (from, track.getY(), to - from, track.getHeight());
        g.setColour (col);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, 14.0f).withCentre ({ x, track.getCentreY() }), 1.5f);
        suite::draw::label (g, name + "  " + value, row.withTrimmedTop (row.getHeight() * 0.5f + 4.0f), t[Role::screenText].withAlpha (0.75f), 9.0f, juce::Justification::centredTop);
    };

    auto row1 = bars.removeFromTop (bars.getHeight() * 0.5f);
    const auto corrCol = corrShown < 0.0f ? t[Role::bad] : (corrShown < 0.3f ? t[Role::warn] : t[Role::good]);
    drawBar (row1, "-1", "+1", "CORRELATION", (corrShown + 1.0f) * 0.5f, corrCol, juce::String (corrShown, 2));
    const auto bal = juce::jlimit (-12.0f, 12.0f, balShown);
    drawBar (bars, "L", "R", "BALANCE", 0.5f + bal / 24.0f, std::abs (bal) > 3.0f ? t[Role::warn] : t[Role::beam],
             (std::abs (balShown) < 0.05f ? juce::String ("0.0") : juce::String (std::abs (balShown), 1) + (balShown < 0 ? " L" : " R")) + " dB");

    // width readout (top right of the disc area)
    suite::draw::label (g, "WIDTH " + juce::String (juce::roundToInt (widthShown * 100.0f)) + "%",
                        area.removeFromTop (14.0f), t[Role::screenText].withAlpha (0.8f), 9.5f, juce::Justification::centredRight);
}

//==============================================================================
//  ART: the theme's scene
//==============================================================================
void ArtDisplay::fillMenu (juce::PopupMenu& m)
{
    addToggle (m, "Animate the background behind the panels too", id::sceneAnim);
    m.addItem ("Showing: " + suite::scene::names()[theme().artKind()] + "  (change it in the theme editor, T)", false, false, [] {});
}

ArtDisplay::~ArtDisplay()
{
    endRoam (false);   // the other windows may be going away too: they clear themselves on their next frame
}

void ArtDisplay::layoutChanged()
{
    endRoam();
    state = {};
    quality = 0; costMs = 0.0f; calmFrames = 0;     // a new size: measure again from full quality
    recentCount = 0; warmup = 0;
    probing = false; probeEveryMs = 20000.0; lastQualityChangeMs = juce::Time::getMillisecondCounterHiRes();
}

void ArtDisplay::frame()
{
    const auto kind = theme().artKind();
    if (suite::scene::needsSpectrum (kind)) an.requestSpectrum();
    // 30 fps is plenty for the artwork (10 in standby): half the CPU of the meters' 60 fps
    const auto now = juce::Time::getMillisecondCounterHiRes();
    // paced on the screen's frames: every frame for fast scenes, every 2nd (~30 fps) otherwise, ~10 fps in standby
    // (thresholds between frame lengths, so the rhythm stays even: no 33/50 ms judder)
    double minGap = an.isStandby() ? 90.0 : (suite::scene::wantsFullRate (kind) ? 8.0 : 25.0);
    if (quality >= 3) minGap = juce::jmax (minGap, 40.0);          // overloaded: ~20 fps
    if (now - lastPaintMs < minGap) return;
    lastPaintMs = now;
    updateRoam();
    repaint();
}

static void repaintRoamArea (VisualhzrProcessor& proc, juce::Rectangle<float> screenArea)
{
    if (screenArea.isEmpty()) return;
    for (auto* w : proc.getFloatingWindows())
        if (auto* fp = dynamic_cast<FloatingPanel*> (w))
            fp->repaintRoam (screenArea);
}

void ArtDisplay::updateRoam()
{
    auto& roam = proc.roam;
    if (roam.owner != nullptr && roam.owner != this) return;     // another Art monitor is home
    if (getHeight() > getWidth() * 1.3f) { endRoam(); return; }  // a tall window shows the close-up: they stay home

    auto* fp = findParentComponentOfClass<FloatingPanel>();
    std::vector<suite::scene::Roam::Window> others;
    if (fp != nullptr && isShowing() && theme().artKind() == suite::scene::farm)
        for (auto* c : WindowGroupDrag::groupOf (*fp, proc.getFloatingWindows()))
            if (c != fp && c->isShowing() && dynamic_cast<FloatingPanel*> (c) != nullptr)
                others.push_back ({ WindowGroupDrag::bodyOf (*c).toFloat() });

    if (others.empty()) { endRoam(); return; }
    roam.owner = this;
    roam.update (localAreaToGlobal (inner), WindowGroupDrag::bodyOf (*fp).toFloat(), others, an.scene, state);
    repaintRoamArea (proc, roam.dirty());
}

void ArtDisplay::endRoam (bool repaintOthers)
{
    auto& roam = proc.roam;
    if (roam.owner != this) return;
    roam.stop (state);
    roam.owner = nullptr;
    if (repaintOthers) repaintRoamArea (proc, roam.dirty());
}

void ArtDisplay::adapt (float ms, bool fast)
{
    // budget per frame: the scene must leave time for the meters and the host
    const float budget = fast ? 6.0f : 9.0f;
    // the first frames after a start or a resize carry one-off costs (fonts, caches): ignore them
    if (warmup < 20) { ++warmup; return; }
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
        // what the next better quality would cost (the cost follows the number of pixels)
        const int better = quality == 3 ? 2 : quality - 1;
        const float predicted = quality == 3 ? costMs : costMs * pixels (better) / pixels (quality);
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

void ArtDisplay::paintScreen (juce::Graphics& g, juce::Rectangle<float> r)
{
    const auto& t = theme();
    const int kind = t.artKind();
    // The scene is always drawn by the CPU into an ordinary image, then shown in one go.  Drawing it
    // straight into a GPU (Direct2D) window only records commands: the real cost then lands later,
    // unmeasured, and GPU images re-used in the same frame can stall.  This way the cost is the one
    // measured below, the same on every system, and the quality guard can act on it.
    state.softwareImages = true;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const float physical = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const float k = physical * (quality == 0 ? 1.0f : (quality == 1 ? 0.75f : 0.5f));
    const int iw = juce::jlimit (1, 2560, juce::roundToInt (r.getWidth() * k));
    const int ih = juce::jlimit (1, 1600, juce::roundToInt (r.getHeight() * k));
    if (! buffer.isValid() || buffer.getWidth() != iw || buffer.getHeight() != ih)
        buffer = juce::Image (juce::Image::RGB, iw, ih, false, juce::SoftwareImageType());
    {
        juce::Graphics bg (buffer);
        const auto xf = juce::AffineTransform::translation (-r.getX(), -r.getY()).scaled ((float) iw / r.getWidth(), (float) ih / r.getHeight());
        bg.addTransform (xf);
        state.target = &buffer;
        state.targetXf = xf;
        suite::scene::paint (bg, r, t, an.scene, state, kind, false);
        state.target = nullptr;
    }
    g.setOpacity (1.0f);             // images take the alpha of the current colour: never a faint one
    g.drawImage (buffer, r);
    if (! an.isStandby())
        adapt ((float) (juce::Time::getMillisecondCounterHiRes() - t0), suite::scene::wantsFullRate (kind));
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

void TempoKeyDisplay::frame()
{
    // the analysis only exists while this panel is switched on
    if (isOn() && analyzer == nullptr) analyzer = std::make_unique<TempoKeyAnalyzer> (proc);
    if (! isOn() && analyzer != nullptr) analyzer.reset();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastPaintMs < 33.0) return;            // ~30 fps is plenty (the beat light)
    lastPaintMs = now;
    if (analyzer != nullptr) shown = analyzer->latest();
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
    const auto text = t[Role::screenText], dim = t[Role::screenText].withAlpha (0.5f);
    const auto beamC = t[Role::beam], accent = t[Role::accent];
    auto area = r.reduced (10.0f, 8.0f);

    // the display's title on the first row; the on/off switch opens the second, before the status
    // (lower than the title: a detached window's header bar covers the top on hover, and its REC
    // button sits top right)
    area.removeFromTop (18.0f);
    auto top = area.removeFromTop (16.0f);
    switchArea = top.removeFromLeft (46.0f);
    top.removeFromLeft (8.0f);
    g.setColour (isOn() ? accent.withAlpha (0.85f) : dim.withAlpha (0.25f));
    g.fillRoundedRectangle (switchArea, 8.0f);
    g.setColour (isOn() ? t[Role::screen] : text);
    g.setFont (suite::labelFont (9.0f, true));
    g.drawText (isOn() ? "ON" : "OFF", switchArea, juce::Justification::centred);

    const auto res = shown;
    juce::String status;
    if (! isOn())                                  status = "ANALYSIS OFF  -  click the switch to start (it runs only while on)";
    else if (res.secondsHeard < 4.0f)              status = "LISTENING...  " + juce::String (juce::roundToInt (res.secondsHeard)) + " s of sound";
    else if (an.isStandby())                       status = "PAUSED  -  silence (keeps the last reading)";
    else
    {
        status = "LIVE  -  " + juce::String (juce::roundToInt (res.secondsHeard)) + " s analysed";
        // the music's tuning, when it is not the usual A = 440 Hz (432 Hz, an old recording, a detuned synth...)
        if (res.key >= 0 && std::abs (res.tuningCents) >= 8.0f)
            status << "  -  tuned A = " << juce::String (440.0 * std::pow (2.0, res.tuningCents / 1200.0), 1) << " Hz";
        status << "  -  double-click: new song";
    }
    g.setColour (dim);
    g.setFont (suite::labelFont (8.5f, true));
    g.drawFittedText (status, top.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
    area.removeFromTop (6.0f);

    const bool wide = area.getWidth() > area.getHeight() * 1.3f;
    auto bpmArea = wide ? area.removeFromLeft (area.getWidth() * 0.45f) : area.removeFromTop (area.getHeight() * 0.45f);
    auto keyArea = area.reduced (wide ? 8.0f : 0.0f, wide ? 0.0f : 4.0f);
    if (! wide) keyArea.removeFromTop (4.0f);

    auto confBar = [&] (juce::Rectangle<float> b, float c, const juce::String& label)
    {
        g.setColour (dim.withAlpha (0.2f));
        g.fillRoundedRectangle (b.withTrimmedLeft (64.0f), 2.0f);
        g.setColour (c >= 0.5f ? t[Role::good] : (c >= 0.25f ? t[Role::warn] : t[Role::bad]));
        g.fillRoundedRectangle (b.withTrimmedLeft (64.0f).withWidth ((b.getWidth() - 64.0f) * juce::jlimit (0.0f, 1.0f, c)), 2.0f);
        g.setColour (dim);
        g.setFont (suite::labelFont (8.0f, true));
        g.drawText (label, b.withWidth (62.0f), juce::Justification::centredLeft);
    };

    // ---- tempo
    {
        auto b = bpmArea;
        const bool has = res.bpm > 0.0f && isOn();
        const bool unsure = has && res.confidence < 0.25f;
        // the beat light, on the estimated beats
        auto light = b.removeFromLeft (juce::jmin (26.0f, b.getHeight() * 0.3f)).withSizeKeepingCentre (14.0f, 14.0f).translated (0.0f, -b.getHeight() * 0.12f);
        float glow = 0.0f;
        if (has && ! an.isStandby())
        {
            const double period = 60.0 / res.bpm;
            const double ph = std::fmod (juce::Time::getMillisecondCounterHiRes() / 1000.0 - res.lastBeatSeconds, period) / period;
            glow = (float) std::exp (-(ph < 0 ? ph + 1.0 : ph) * 7.0);
        }
        g.setColour (accent.withAlpha (0.15f + 0.85f * glow));
        g.fillEllipse (light);
        // in a DAW the project tempo is known exactly: when what is heard agrees with it (or with its half
        // or double), the DAW's own figure is shown; when it does not (a reference track at its own tempo),
        // what is heard is shown, and the project tempo beside it
        const double host = proc.hostBpm.load (std::memory_order_relaxed);
        double bpmShown = res.bpm, altShown = res.altBpm;
        bool fromHost = false;
        if (has && host > 0.0)
            for (double f : { 1.0, 0.5, 2.0 })
                if (std::abs (res.bpm / (host * f) - 1.0) < 0.012)
                {
                    bpmShown = host * f;
                    if (altShown > 0.0) altShown = bpmShown * (altShown > bpmShown ? 2.0 : 0.5);
                    fromHost = true;
                    break;
                }
        auto big = b.removeFromTop (b.getHeight() * 0.62f);
        const float size = juce::jlimit (16.0f, 64.0f, juce::jmin (big.getHeight() * 0.85f, big.getWidth() * 0.28f));
        g.setFont (suite::mono (size, true));
        g.setColour (has ? (unsure && ! fromHost ? dim : beamC) : dim.withAlpha (0.4f));
        g.drawFittedText (has ? juce::String (bpmShown, 1) : "---.-", big.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        auto line = b.removeFromTop (14.0f);
        g.setFont (suite::labelFont (9.0f, true));
        g.setColour (text);
        juce::String note = has && altShown > 0.0 ? "   or " + juce::String (altShown, 1) + " (half/double)" : juce::String();
        if (host > 0.0) note << (fromHost ? "   = DAW tempo" : "   DAW " + juce::String (host, 1));
        g.drawFittedText ("BPM" + note, line.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        b.removeFromTop (4.0f);
        if (has) confBar (b.removeFromTop (8.0f), res.confidence, unsure ? "UNSURE" : "CONFIDENCE");
    }

    // ---- key
    {
        auto b = keyArea;
        const bool has = res.key >= 0 && isOn();
        const bool unsure = has && res.keyConfidence < 0.25f;
        auto big = b.removeFromTop (b.getHeight() * 0.36f);
        const float size = juce::jlimit (14.0f, 44.0f, juce::jmin (big.getHeight() * 0.8f, big.getWidth() * 0.16f));
        g.setFont (suite::mono (size, true));
        g.setColour (has ? (unsure ? dim : beamC) : dim.withAlpha (0.4f));
        g.drawFittedText (has ? TempoKeyCore::keyName (res.key, res.minor) : "--", big.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        auto line = b.removeFromTop (14.0f);
        g.setFont (suite::labelFont (9.0f, true));
        g.setColour (text);
        const int rel = has ? (res.minor ? (res.key + 3) % 12 : (res.key + 9) % 12) : -1;
        // the relative major/minor has the same notes: when it fits about as well, say so
        // and the same for the other mode on the same tonic (F# minor / F# major)
        g.drawFittedText (has ? "KEY   CAMELOT " + TempoKeyCore::camelot (res.key, res.minor) + "   relative " + TempoKeyCore::keyName (rel, ! res.minor)
                                    + (res.relativeAsLikely ? juce::String ("  (as likely)") : juce::String())
                                    + (res.parallelAsLikely ? "   or " + TempoKeyCore::keyName (res.key, ! res.minor) + " (as likely)" : juce::String())
                              : juce::String ("KEY"),
                          line.toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);
        b.removeFromTop (4.0f);
        if (has) confBar (b.removeFromTop (8.0f), res.keyConfidence, unsure ? "UNSURE" : "CONFIDENCE");
        b.removeFromTop (6.0f);

        // the 12 pitch classes heard, the notes of the key's scale lit
        if (b.getHeight() > 24.0f)
        {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            static const int majorScale[] = { 0, 2, 4, 5, 7, 9, 11 }, minorScale[] = { 0, 2, 3, 5, 7, 8, 10 };
            std::array<bool, 12> inScale {};
            if (has) for (int d : (res.minor ? minorScale : majorScale)) inScale[(size_t) ((res.key + d) % 12)] = true;
            auto labels = b.removeFromBottom (11.0f);
            const float bw = b.getWidth() / 12.0f;
            for (int i = 0; i < 12; ++i)
            {
                const auto col = b.withX (b.getX() + (float) i * bw).withWidth (bw).reduced (1.5f, 0.0f);
                const float v = res.chroma[(size_t) i];
                g.setColour (dim.withAlpha (0.12f));
                g.fillRect (col);
                g.setColour ((inScale[(size_t) i] ? beamC : dim).withAlpha (isOn() ? 0.9f : 0.3f));
                g.fillRect (col.withTop (col.getBottom() - col.getHeight() * v));
                g.setColour (i == res.key && has ? accent : (inScale[(size_t) i] ? text : dim));
                g.setFont (suite::labelFont (7.5f, true));
                g.drawText (names[i], labels.withX (labels.getX() + (float) i * bw).withWidth (bw), juce::Justification::centred);
            }
        }
    }
}

} // namespace visualhzr
