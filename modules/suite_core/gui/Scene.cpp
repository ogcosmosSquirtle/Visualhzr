#include "Render3D.h"

namespace suite::scene
{
namespace
{
    using juce::Colour;
    using juce::Path;
    using juce::Point;
    using juce::Rectangle;
    using r3d::V3;

    constexpr float pi = juce::MathConstants<float>::pi;

    float smooth (float current, float target, float dt, float ms)   { return current + (target - current) * juce::jlimit (0.0f, 1.0f, dt * 1000.0f / ms); }
    float easeOutBack (float x)   { const float c1 = 1.70158f, c3 = c1 + 1.0f; x -= 1.0f; return 1.0f + c3 * x * x * x + c1 * x * x; }
    float hash (int i)            { auto x = (uint32_t) i * 2654435761u; x ^= x >> 13; x *= 0x5bd1e995u; x ^= x >> 15; return (float) (x & 0xffffu) / 65535.0f; }

    juce::Font sans (float size, bool bold = true)   { return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)); }

    /** Text with a 3D extrusion (stacked offset copies), comic style. */
    void extrudedText (juce::Graphics& g, const juce::String& text, Rectangle<float> r, const juce::Font& f,
                       Colour face, Colour side, Colour outline, float depth, Point<float> dir)
    {
        juce::GlyphArrangement ga;
        ga.addFittedText (f, text, r.getX(), r.getY(), r.getWidth(), r.getHeight(), juce::Justification::centred, 1);
        Path p;
        ga.createPath (p);
        const int steps = juce::jmax (1, (int) depth);
        for (int i = steps; i > 0; --i)
        {
            g.setColour (side);
            g.fillPath (p, juce::AffineTransform::translation (dir.x * (float) i, dir.y * (float) i));
        }
        g.setColour (outline);
        g.strokePath (p, juce::PathStrokeType (juce::jmax (1.5f, f.getHeight() * 0.07f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (face);
        g.fillPath (p);
    }

    void speechBubble (juce::Graphics& g, Rectangle<float> box, Point<float> tip, const juce::String& text, Colour fill, Colour ink, float alpha)
    {
        Path b;
        b.addRoundedRectangle (box, box.getHeight() * 0.45f);
        Path tail;
        const auto base = Point<float> (juce::jlimit (box.getX() + 10.0f, box.getRight() - 10.0f, tip.x), box.getCentreY());
        tail.addTriangle (base.translated (-7.0f, 0.0f), base.translated (7.0f, 0.0f), tip);
        b.addPath (tail);
        g.setColour (fill.withMultipliedAlpha (alpha));
        g.fillPath (b);
        g.setColour (ink.withMultipliedAlpha (alpha));
        g.strokePath (b, juce::PathStrokeType (2.0f));
        g.setColour (fill.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (box.reduced (2.0f), box.getHeight() * 0.4f);
        g.setColour (ink.withMultipliedAlpha (alpha));
        g.setFont (sans (box.getHeight() * 0.55f));
        g.drawText (text, box, juce::Justification::centred, false);
    }

    /** A vertical gradient rendered once per size (blitting is ~8x cheaper than filling a gradient). */
    juce::Image newImage (const State& st, juce::Image::PixelFormat f, Rectangle<int> size, bool clear)
    {
        const int w = juce::jmax (1, size.getWidth()), h = juce::jmax (1, size.getHeight());
        return st.softwareImages ? juce::Image (f, w, h, clear, juce::SoftwareImageType()) : juce::Image (f, w, h, clear);
    }

    juce::Image gradientImage (const State& st, Rectangle<int> size, Colour top, Colour bottom, float bottomAt)
    {
        auto img = newImage (st, juce::Image::RGB, size, false);
        juce::Graphics g (img);
        g.setGradientFill (juce::ColourGradient (top, 0.0f, 0.0f, bottom, 0.0f, (float) size.getHeight() * bottomAt, false));
        g.fillAll();
        return img;
    }

    bool skyNeedsUpdate (State& st, Rectangle<float> r)
    {
        const auto key = r.toNearestInt();
        if (st.sky.isValid() && st.skyFor.getWidth() == key.getWidth() && st.skyFor.getHeight() == key.getHeight()) return false;
        st.skyFor = key;
        return true;
    }

    //==========================================================================
    //  TERRAIN: the music as a 3D landscape flying towards the viewer
    //  (Hyperdrive and the Fighter Jet POV).  Low frequencies rise next to the
    //  road, highs on the far sides; past the music rows a grid plain runs on
    //  to the horizon under a haze, so the land never ends.
    //==========================================================================
    struct TerrainLook
    {
        Colour line, hot, ground, pulse, haze;
        float camH = 2.4f;              // camera height (world units)
        float horizon = 0.5f;           // horizon position, 0..1 of the area height
        float halfWidth = 18.0f;        // half width of the music terrain
        float heightScale = 1.0f;       // mountains
        float speed = 1.0f;
        float valley = 0.12f;           // flat road / canyon in the middle (0..1 of the half width)
        int numRows = 40;
        float extend = 0.0f;            // draw this far beyond the area (when the view is rolled)
    };

    void drawTerrain (juce::Graphics& g, Rectangle<float> r, const Input& in, State& st, const TerrainLook& L, bool bg)
    {
        constexpr int cols = 27;
        const float spacing = 1.0f, z0 = 1.2f;
        const int numRows = L.numRows;
        const float horizonY = r.getY() + r.getHeight() * L.horizon;
        const float f = r.getWidth() * 0.55f;
        const float fillBottom = r.getBottom() + 4.0f + L.extend;
        auto project = [&] (float x, float y, float z) { return Point<float> (r.getCentreX() + x / z * f, horizonY + (L.camH - y) / z * f); };

        if ((int) st.rows.size() != numRows)
        {
            st.rows.assign ((size_t) numRows, {});
            for (auto& row : st.rows) row.fill (0.0f);
        }
        const float speed = L.speed * ((bg ? 3.5f : 5.0f) + 12.0f * in.level + 8.0f * in.beat);
        st.scroll += st.dt * speed;
        const bool haveBands = std::any_of (in.bands.begin(), in.bands.end(), [] (float b) { return b > 0.001f; });
        while (st.scroll >= spacing)
        {
            st.scroll -= spacing;
            std::array<float, 33> row {};
            for (int c = 0; c < cols; ++c)
            {
                const float side = std::abs ((float) c - (float) (cols / 2)) / (float) (cols / 2);    // 0 centre .. 1 edge
                const float n = st.rng.nextFloat();
                if (side < L.valley)
                {
                    const int k = juce::jlimit (0, 63, (int) ((float) c / (float) (cols - 1) * 63.0f));
                    row[(size_t) c] = 0.25f * std::abs (in.wave[(size_t) k]) * (0.4f + in.level);
                    continue;
                }
                const float m = juce::jlimit (0.0f, 1.0f, (side - L.valley) / (1.0f - L.valley));
                float band;
                if (haveBands)
                {
                    const float pos = m * 23.0f;
                    const int i0 = (int) pos;
                    const float fr = pos - (float) i0;
                    band = in.bands[(size_t) i0] * (1.0f - fr) + in.bands[(size_t) juce::jmin (23, i0 + 1)] * fr;
                }
                else
                    band = m < 0.33f ? in.low : (m < 0.66f ? in.mid : in.high);
                const float ramp = juce::jlimit (0.0f, 1.0f, (side - L.valley) / 0.18f);
                row[(size_t) c] = L.heightScale * ramp * (0.2f + 5.2f * std::pow (band, 1.35f) * (0.8f + 0.2f * n) + 0.5f * n * m);
            }
            st.rows.erase (st.rows.begin());
            st.rows.push_back (row);
        }

        // every beat sends a wave of light from the horizon towards you
        if (in.beat > 0.95f && st.lastBeat <= 0.95f)
            for (auto& p : st.pulses)
                if (p < 0.0f) { p = z0 + (float) numRows * spacing; break; }
        st.lastBeat = in.beat;
        for (auto& p : st.pulses)
            if (p >= 0.0f) { p -= st.dt * (18.0f + speed); if (p < 0.4f) p = -1.0f; }

        // the plain beyond the music rows: a perspective grid running to the horizon
        const float zFar = z0 + (float) (numRows - 1) * spacing - st.scroll;
        {
            g.setColour (L.ground);
            g.fillRect (Rectangle<float> (r.getX() - L.extend, horizonY, r.getWidth() + 2.0f * L.extend, fillBottom - horizonY));
            Path grid;
            const float colStep = 2.0f * L.halfWidth / (float) (cols - 1);
            for (int k = -60; k <= 60; ++k)
            {
                grid.startNewSubPath (project ((float) k * colStep, 0.0f, zFar));
                grid.lineTo (project ((float) k * colStep, 0.0f, 900.0f));
            }
            const float frac = st.scroll / spacing;
            for (int k = 1; k < 18; ++k)
            {
                const float z = zFar * std::pow (1.2f, (float) k - frac);
                grid.startNewSubPath (project (-2000.0f, 0.0f, z));
                grid.lineTo (project (2000.0f, 0.0f, z));
            }
            g.setColour (L.line.withAlpha (0.2f));
            g.strokePath (grid, juce::PathStrokeType (0.7f));
            g.setColour (L.line.withAlpha (0.6f));
            g.fillRect (r.getX() - L.extend, horizonY - 0.5f, r.getWidth() + 2.0f * L.extend, 1.0f);     // horizon line
        }

        const float hotLevel = 1.7f * L.heightScale;
        std::array<Point<float>, 33> prev {};
        std::array<float, 33> prevH {};
        bool havePrev = false;
        for (int i = numRows - 1; i >= 0; --i)       // far -> near
        {
            const float z = 1.2f + (float) i * spacing - st.scroll;
            if (z < 0.3f) continue;
            const auto& hs = st.rows[(size_t) i];
            std::array<Point<float>, 33> pts {};
            float maxH = 0.0f;
            for (int c = 0; c < cols; ++c)
            {
                const float x = -L.halfWidth + 2.0f * L.halfWidth * (float) c / (float) (cols - 1);
                pts[(size_t) c] = project (x, hs[(size_t) c], z);
                maxH = juce::jmax (maxH, hs[(size_t) c]);
            }
            // how close is a beat wave to this row
            float pulse = 0.0f;
            for (auto p : st.pulses)
                if (p >= 0.0f) pulse = juce::jmax (pulse, 1.0f - std::abs (p - z) / 1.3f);
            pulse = juce::jlimit (0.0f, 1.0f, pulse);

            // surface between this row and the farther one (strip fill: ~1x overdraw)
            const auto stripCol = L.ground.interpolatedWith (L.hot, juce::jlimit (0.0f, 0.22f, maxH * 0.035f))
                                        .interpolatedWith (L.pulse, 0.35f * pulse);
            if (havePrev)
            {
                Path strip;
                strip.startNewSubPath (pts[0]);
                for (int c = 1; c < cols; ++c) strip.lineTo (pts[(size_t) c]);
                for (int c = cols - 1; c >= 0; --c) strip.lineTo (prev[(size_t) c]);
                strip.closeSubPath();
                g.setColour (stripCol);
                g.fillPath (strip);
            }
            if (i == 0 || z - spacing < 0.3f)
            {
                Path below;
                below.startNewSubPath (pts[0].x, fillBottom);
                for (int c = 0; c < cols; ++c) below.lineTo (pts[(size_t) c]);
                below.lineTo (pts[cols - 1].x, fillBottom);
                below.closeSubPath();
                g.setColour (L.ground);
                g.fillPath (below);
            }

            // lines: cool where it is low, hot (alt colour) on the crests
            const float fade = 1.0f - (float) i / (float) numRows;
            Path cool, hot;
            for (int c = 1; c < cols; ++c)
            {
                auto& path = (hs[(size_t) c] + hs[(size_t) c - 1]) * 0.5f > hotLevel ? hot : cool;
                path.startNewSubPath (pts[(size_t) c - 1]);
                path.lineTo (pts[(size_t) c]);
            }
            if (havePrev)
                for (int c = 0; c < cols; ++c)
                {
                    auto& path = (hs[(size_t) c] + prevH[(size_t) c]) * 0.5f > hotLevel ? hot : cool;
                    path.startNewSubPath (pts[(size_t) c]);
                    path.lineTo (prev[(size_t) c]);
                }
            const auto coolCol = L.line.interpolatedWith (L.pulse, pulse);
            const auto hotCol  = L.hot.interpolatedWith (juce::Colours::white, 0.25f * pulse);
            const float w = 0.7f + 0.8f * fade + 1.6f * pulse;
            if (i < 8 || pulse > 0.05f)       // glow on the nearest rows and on the beat wave
            {
                g.setColour (coolCol.withAlpha ((0.10f + 0.25f * pulse) * juce::jmax (fade, pulse)));
                g.strokePath (cool, juce::PathStrokeType (w * 3.0f));
                g.setColour (hotCol.withAlpha (0.25f * juce::jmax (fade, 0.4f)));
                g.strokePath (hot, juce::PathStrokeType (w * 3.5f));
            }
            g.setColour (coolCol.withAlpha (juce::jmin (1.0f, 0.25f + 0.65f * fade + 0.5f * pulse)));
            g.strokePath (cool, juce::PathStrokeType (w));
            g.setColour (hotCol.withAlpha (juce::jmin (1.0f, 0.45f + 0.55f * fade)));
            g.strokePath (hot, juce::PathStrokeType (w * 1.15f));

            // sparks on the highest peaks of the nearest rows
            if (i < 12)
                for (int c = 0; c < cols; ++c)
                    if (hs[(size_t) c] > 3.2f * L.heightScale)
                    {
                        const float rr = 1.5f + fade * 2.5f;
                        g.setColour (hotCol.withAlpha (0.3f * fade));
                        g.fillEllipse (Rectangle<float> (rr * 4.0f, rr * 4.0f).withCentre (pts[(size_t) c]));
                        g.setColour (juce::Colours::white.withAlpha (0.8f * fade));
                        g.fillEllipse (Rectangle<float> (rr, rr).withCentre (pts[(size_t) c]));
                    }

            prev = pts;
            prevH = hs;
            havePrev = true;
        }


        // haze: the land melts into the horizon, new rows come out of it
        {
            const auto farY = project (0.0f, 0.0f, zFar).y;
            const float bandH = juce::jmax (6.0f, (farY - horizonY) * 1.3f + 4.0f);
            g.setGradientFill (juce::ColourGradient (L.haze.withAlpha (0.42f), 0.0f, horizonY - 2.0f, L.haze.withAlpha (0.0f), 0.0f, horizonY + bandH, false));
            g.fillRect (Rectangle<float> (r.getX() - L.extend, horizonY - 2.0f, r.getWidth() + 2.0f * L.extend, bandH + 2.0f));
        }
    }

    //==========================================================================
    //  1  HYPERDRIVE
    //==========================================================================
    void paintHyperdrive (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto beam = t[Role::beam], alt = t[Role::beamAlt], accent = t[Role::accent];
        const float horizonY = r.getY() + r.getHeight() * 0.5f;
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), t[Role::screen].darker (0.6f), accent.withMultipliedBrightness (0.45f).withMultipliedSaturation (0.8f), 0.5f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        for (int i = 0; i < 90; ++i)
        {
            const auto x = r.getX() + hash (i * 3) * r.getWidth();
            const auto y = r.getY() + hash (i * 3 + 1) * (horizonY - r.getY()) * 0.92f;
            const auto tw = 0.35f + 0.65f * (0.5f + 0.5f * std::sin ((float) in.seconds * (1.0f + hash (i) * 3.0f) + (float) i));
            g.setColour (t[Role::screenText].withAlpha (0.55f * tw));
            g.fillRect (x, y, 1.4f, 1.4f);
        }
        // sun with cut stripes
        {
            const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.2f * (1.0f + 0.06f * in.beat);
            const Point<float> c { r.getCentreX(), horizonY - R * 0.35f };
            juce::ColourGradient sun (beam.interpolatedWith (juce::Colours::white, 0.3f * in.beat), c.x, c.y - R, accent, c.x, c.y + R, false);
            g.setGradientFill (sun);
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c));
            g.setColour (accent.withMultipliedBrightness (0.45f));
            const float drift = std::fmod ((float) in.seconds * 0.12f, 0.14f);
            for (int i = 0; i < 7; ++i)
            {
                const float y = c.y + R * (0.05f + drift + 0.14f * (float) i);
                if (y < c.y + R) g.fillRect (c.x - R, y, R * 2.0f, 1.5f + (float) i * 0.9f);
            }
            g.setColour (beam.withAlpha (0.12f + 0.15f * in.level));
            g.fillEllipse (Rectangle<float> (R * 2.8f, R * 2.8f).withCentre (c));
        }


        TerrainLook L;
        L.line = beam; L.hot = alt; L.pulse = accent;
        L.ground = t[Role::screen].darker (0.4f);
        L.haze = accent.withMultipliedBrightness (0.55f);
        drawTerrain (g, r, in, st, L, bg);

        // a wireframe icosahedron floating in the sky, pulsing with the beat
        if (characters)
        {
            const auto& verts = r3d::icosahedron();
            static const auto edges = r3d::edgesOf (verts, 1.2f);
            const float a = (float) in.seconds * 0.4f;
            const float size = juce::jmin (r.getWidth(), r.getHeight()) * (bg ? 0.08f : 0.12f) * (1.0f + 0.35f * in.beat);
            const Point<float> c { r.getX() + r.getWidth() * (bg ? 0.82f : 0.78f), r.getY() + r.getHeight() * 0.2f };
            std::vector<Point<float>> pts;
            for (auto v : verts)
            {
                v = v.rotatedY (a).rotatedX (a * 0.7f + 0.4f);
                const float persp = 1.0f / (2.6f - v.z * 0.6f);
                pts.push_back ({ c.x + v.x * size * persp * 2.2f, c.y - v.y * size * persp * 2.2f });
            }
            Path p;
            for (auto [i, j] : edges) { p.startNewSubPath (pts[(size_t) i]); p.lineTo (pts[(size_t) j]); }
            g.setColour (alt.withAlpha (0.18f));
            g.strokePath (p, juce::PathStrokeType (4.0f));
            g.setColour (alt.withAlpha (0.9f));
            g.strokePath (p, juce::PathStrokeType (1.2f));
        }
    }

    //==========================================================================
    //  4  FIGHTER JET: the same music terrain, seen from a cockpit
    //==========================================================================
    void hudText (juce::Graphics& g, const juce::String& text, Rectangle<float> r, Colour c, float size, juce::Justification j)
    {
        g.setFont (mono (size, true));
        g.setColour (c);
        g.drawText (text, r, j, false);
    }

    void paintFighter (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto hud = t[Role::beam], amber = t[Role::beamAlt], warn = t[Role::bad];
        const auto scr = t[Role::screen];

        // flight: bank with the stereo balance (and a slow weave), the nose pulls up on the beats
        const float t0 = (float) in.seconds;
        const float rollTarget = juce::jlimit (-0.6f, 0.6f, in.balance * 0.9f + std::sin (t0 * 0.23f) * 0.14f + std::sin (t0 * 0.71f) * 0.05f);
        st.roll = smooth (st.roll, rollTarget, st.dt, 500.0f);
        st.pitch = smooth (st.pitch, in.beat * 0.06f + in.level * 0.02f, st.dt, in.beat > st.pitch ? 60.0f : 260.0f);
        const float horizon = 0.46f + st.pitch;
        const Point<float> centre { r.getCentreX(), r.getY() + r.getHeight() * horizon };
        const float ext = juce::jmax (r.getWidth(), r.getHeight()) * 0.6f;

        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (r.toNearestInt());
            g.addTransform (juce::AffineTransform::rotation (st.roll, centre.x, centre.y));
            // night-vision sky
            g.setColour (scr.darker (0.3f));
            g.fillRect (r.expanded (ext));
            g.setGradientFill (juce::ColourGradient (hud.withAlpha (0.0f), 0.0f, centre.y - r.getHeight() * 0.35f, hud.withAlpha (0.16f), 0.0f, centre.y, false));
            g.fillRect (Rectangle<float> (r.getX() - ext, centre.y - r.getHeight() * 0.35f, r.getWidth() + 2.0f * ext, r.getHeight() * 0.35f));

            TerrainLook L;
            L.line = hud; L.hot = amber; L.pulse = juce::Colours::white.interpolatedWith (hud, 0.3f);
            L.ground = scr.interpolatedWith (hud, 0.06f);
            L.haze = hud.withMultipliedBrightness (0.5f);
            L.camH = 5.0f; L.horizon = horizon; L.halfWidth = 24.0f; L.heightScale = 1.7f; L.speed = 1.7f; L.valley = 0.16f;
            L.extend = ext;
            drawTerrain (g, r, in, st, L, bg);

            // pitch ladder (rolls with the world)
            const float step = r.getHeight() * 0.12f;
            for (int k = -3; k <= 3; ++k)
            {
                if (k == 0) continue;
                const float y = centre.y - (float) k * step + st.pitch * r.getHeight();
                const float w = r.getWidth() * 0.12f;
                const auto col = hud.withAlpha (0.75f);
                g.setColour (col);
                if (k > 0)
                {
                    g.fillRect (centre.x - w * 1.6f, y, w, 1.2f);
                    g.fillRect (centre.x + w * 0.6f, y, w, 1.2f);
                }
                else
                    for (int d = 0; d < 4; ++d)
                    {
                        g.fillRect (centre.x - w * 1.6f + (float) d * w * 0.27f, y, w * 0.15f, 1.2f);
                        g.fillRect (centre.x + w * 0.6f + (float) d * w * 0.27f, y, w * 0.15f, 1.2f);
                    }
                hudText (g, juce::String (std::abs (k) * 5), Rectangle<float> (26.0f, 12.0f).withCentre ({ centre.x - w * 1.85f, y }), col, 9.0f, juce::Justification::centred);
                hudText (g, juce::String (std::abs (k) * 5), Rectangle<float> (26.0f, 12.0f).withCentre ({ centre.x + w * 1.85f, y }), col, 9.0f, juce::Justification::centred);
            }
        }

        if (! characters) return;      // behind the panels: only the flight, no instruments

        // fixed HUD: boresight, flight path marker, tapes, G, warnings
        const auto hudCol = hud.withAlpha (0.9f);
        const float u = juce::jmin (r.getWidth(), r.getHeight()) / 100.0f;
        g.setColour (hudCol);
        const Point<float> bore { r.getCentreX(), r.getY() + r.getHeight() * 0.46f };
        {
            Path wSym;
            wSym.startNewSubPath (bore.x - 7.0f * u, bore.y); wSym.lineTo (bore.x - 3.5f * u, bore.y);
            wSym.lineTo (bore.x - 1.75f * u, bore.y + 2.0f * u); wSym.lineTo (bore.x, bore.y);
            wSym.lineTo (bore.x + 1.75f * u, bore.y + 2.0f * u); wSym.lineTo (bore.x + 3.5f * u, bore.y); wSym.lineTo (bore.x + 7.0f * u, bore.y);
            g.strokePath (wSym, juce::PathStrokeType (1.4f));
        }
        {
            // flight path marker drifts with the bank and the pull-ups
            const Point<float> fpm { bore.x - st.roll * 18.0f * u, bore.y + 6.0f * u - st.pitch * r.getHeight() * 0.8f };
            g.drawEllipse (Rectangle<float> (3.4f * u, 3.4f * u).withCentre (fpm), 1.4f);
            g.drawLine (fpm.x - 5.0f * u, fpm.y, fpm.x - 1.7f * u, fpm.y, 1.4f);
            g.drawLine (fpm.x + 1.7f * u, fpm.y, fpm.x + 5.0f * u, fpm.y, 1.4f);
            g.drawLine (fpm.x, fpm.y - 1.7f * u, fpm.x, fpm.y - 3.6f * u, 1.4f);
        }
        // heading tape
        {
            const float heading = std::fmod (360.0f + t0 * 3.0f + st.roll * 40.0f, 360.0f);
            auto tape = Rectangle<float> (r.getWidth() * 0.4f, 6.0f * u).withCentre ({ r.getCentreX(), r.getY() + 6.0f * u });
            for (int d = -30; d <= 30; d += 5)
            {
                const float hd = std::floor (heading / 5.0f) * 5.0f + (float) d;
                const float x = tape.getCentreX() + (hd - heading) / 30.0f * tape.getWidth() * 0.5f;
                if (x < tape.getX() || x > tape.getRight()) continue;
                const bool major = std::fmod (hd + 360.0f, 10.0f) < 0.5f;
                g.fillRect (x, tape.getBottom() - (major ? 2.4f : 1.4f) * u, 1.0f, (major ? 2.4f : 1.4f) * u);
                if (major) hudText (g, juce::String (((int) hd + 360) % 360 / 10).paddedLeft ('0', 2), Rectangle<float> (20.0f, 10.0f).withCentre ({ x, tape.getY() + 1.2f * u }), hudCol, 8.5f, juce::Justification::centred);
            }
            g.drawRect (Rectangle<float> (7.0f * u, 3.6f * u).withCentre ({ tape.getCentreX(), tape.getBottom() + 3.0f * u }), 1.0f);
            hudText (g, juce::String ((int) heading).paddedLeft ('0', 3), Rectangle<float> (7.0f * u, 3.6f * u).withCentre ({ tape.getCentreX(), tape.getBottom() + 3.0f * u }), hudCol, 9.0f, juce::Justification::centred);
        }
        // speed (level) and altitude (bass) boxes
        {
            const int kts = 320 + (int) (in.level * 560.0f);
            const int alt = 1200 + (int) (in.low * 9000.0f);
            auto box = [&] (const juce::String& label, const juce::String& value, float x)
            {
                const auto b = Rectangle<float> (13.0f * u, 4.4f * u).withCentre ({ x, bore.y });
                g.setColour (hudCol);
                g.drawRect (b, 1.0f);
                hudText (g, value, b, hudCol, 10.0f, juce::Justification::centred);
                hudText (g, label, b.translated (0.0f, -4.6f * u), hud.withAlpha (0.7f), 8.0f, juce::Justification::centred);
            };
            box ("SPD", juce::String (kts), r.getX() + r.getWidth() * 0.16f);
            box ("ALT", juce::String (alt), r.getRight() - r.getWidth() * 0.16f);
            hudText (g, "G " + juce::String (1.0f + 6.5f * in.beat, 1), Rectangle<float> (14.0f * u, 4.0f * u).withPosition (r.getX() + r.getWidth() * 0.09f, r.getBottom() - 12.0f * u), hudCol, 10.0f, juce::Justification::centredLeft);
            hudText (g, in.silent ? juce::String ("AUTOPILOT") : juce::String ("MASTER ARM"), Rectangle<float> (24.0f * u, 4.0f * u).withPosition (r.getRight() - r.getWidth() * 0.09f - 24.0f * u, r.getBottom() - 12.0f * u), hudCol, 9.0f, juce::Justification::centredRight);
        }
        // clipping: PULL UP
        if (in.clip || in.seconds - st.lastClip < 0.9)
        {
            if (in.clip) st.lastClip = in.seconds;
            if (std::fmod (in.seconds * 6.0, 1.0) < 0.6)
            {
                const auto b = Rectangle<float> (30.0f * u, 7.0f * u).withCentre ({ bore.x, bore.y + 16.0f * u });
                g.setColour (warn.withAlpha (0.25f));
                g.fillRect (b);
                g.setColour (warn);
                g.drawRect (b, 2.0f);
                hudText (g, "PULL UP", b, warn, 14.0f, juce::Justification::centred);
            }
        }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  5  DOLPHIN: car-stereo dot display, a dolphin riding the sound waves
    //==========================================================================
    void lcdDot (juce::Graphics& g, Point<float> p, float d, Colour c)   { g.setColour (c); g.fillRect (p.x - d * 0.5f, p.y - d * 0.5f, d, d); }

    void paintDolphinSea (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto c = t[Role::beam], alt = t[Role::beamAlt], scr = t[Role::screen];
        g.setColour (scr);
        g.fillRect (r);
        const float d = juce::jlimit (2.0f, 4.0f, r.getHeight() / 110.0f);     // dot size
        const float pitch = d * 1.6f;

        // unlit LCD matrix
        g.setColour (c.withAlpha (0.045f));
        for (float y = r.getY() + pitch * 0.5f; y < r.getBottom(); y += pitch * 2.0f)
            for (float x = r.getX() + pitch * 0.5f; x < r.getRight(); x += pitch * 2.0f)
                g.fillRect (x, y, d, d);

        // car-stereo spectrum: 16 dot bars along the top, with falling peak dots
        {
            const int bars = 16;
            const auto top = r.withHeight (r.getHeight() * 0.28f).reduced (r.getWidth() * 0.06f, pitch * 2.0f);
            const float bw = top.getWidth() / (float) bars;
            const int rowsN = juce::jmax (4, (int) (top.getHeight() / pitch));
            for (int b = 0; b < bars; ++b)
            {
                const float v = in.bands[(size_t) juce::jmin (23, b * 3 / 2)];
                auto& pk = st.lcdPeaks[(size_t) b];
                pk = juce::jmax (v, pk - st.dt * 0.6f);
                const int lit = (int) (v * (float) rowsN), peakRow = (int) (pk * (float) rowsN);
                for (int k = 0; k < rowsN; ++k)
                {
                    const bool on = k < lit, peak = k == peakRow && peakRow > 0;
                    if (! on && ! peak) continue;
                    for (float x = top.getX() + (float) b * bw + pitch * 0.5f; x < top.getX() + (float) (b + 1) * bw - pitch * 0.6f; x += pitch)
                        lcdDot (g, { x, top.getBottom() - (float) k * pitch }, d, (k > rowsN * 3 / 4 || peak) ? alt : c.withAlpha (0.85f));
                }
            }
        }

        // the sea: dotted waves made of the sound, rolling to the left
        const float water = r.getY() + r.getHeight() * 0.7f;
        st.seaPhase += st.dt * (0.6f + 2.0f * in.level);
        for (int layer = 0; layer < 3; ++layer)
        {
            const float y0 = water + (float) layer * pitch * 3.0f;
            const float amp = r.getHeight() * (0.035f + 0.06f * in.level) * (1.0f - 0.25f * (float) layer);
            for (float x = r.getX() + pitch * 0.5f; x < r.getRight(); x += pitch)
            {
                const float u = (x - r.getX()) / r.getWidth();
                const int k = juce::jlimit (0, 63, (int) (std::fmod (u + st.seaPhase * 0.1f * (float) (layer + 1), 1.0f) * 63.0f));
                const float y = y0 + in.wave[(size_t) k] * amp + std::sin (u * 9.0f + st.seaPhase * 2.0f + (float) layer) * amp * 0.4f;
                lcdDot (g, { x, y }, d, c.withAlpha (0.75f - 0.2f * (float) layer));
            }
        }

        if (! characters) return;

        // the dolphin swims along and leaps on the beats
        st.dolphinX += st.dt * (0.05f + 0.08f * in.level);
        if (st.dolphinX > 1.25f) st.dolphinX = -0.25f;
        if (st.jump < 0.0f && ! in.silent && in.beat > 0.9f && st.dolphinX > 0.05f && st.dolphinX < 0.8f)
        {
            st.jump = 0.0f;
            st.jumpHeight = 0.25f + 0.4f * in.level;
        }
        const float size = juce::jlimit (14.0f, 70.0f, juce::jmin (r.getHeight() * 0.16f, r.getWidth() * 0.1f));
        float y = water + size * 0.12f + std::sin ((float) in.seconds * 3.0f) * size * 0.06f;
        float angle = std::sin ((float) in.seconds * 3.0f + 1.0f) * 0.08f;
        if (st.jump >= 0.0f)
        {
            st.jump += st.dt / 1.1f;
            const float j = juce::jlimit (0.0f, 1.0f, st.jump);
            y -= std::sin (j * pi) * r.getHeight() * st.jumpHeight;
            angle = -std::cos (j * pi) * 0.8f;
            if (st.jump >= 1.0f) { st.jump = -1.0f; st.splash = (float) in.seconds; }
        }
        const float x = r.getX() + r.getWidth() * st.dolphinX;
        const auto pose = juce::AffineTransform::scale (size, size).rotated (angle).translated (x, y);
        for (const auto& p0 : draw::dolphinDotPoints())
        {
            const auto p = p0.transformedBy (pose);
            const bool under = p.y > water + 2.0f;
            lcdDot (g, p, d * 0.85f, under ? c.withAlpha (0.15f) : c);
        }
        // splash when it dives back in
        const float sp = 1.0f - (float) (in.seconds - st.splash) / 0.6f;
        if (sp > 0.0f)
            for (int i = 0; i < 9; ++i)
            {
                const float a = pi * (0.1f + 0.8f * (float) i / 8.0f);
                const float rr = size * (0.4f + 0.6f * (1.0f - sp));
                lcdDot (g, { x + size * 0.3f - std::cos (a) * rr, water - std::sin (a) * rr * sp }, d, alt.withAlpha (sp));
            }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  2  COMIC: masked villain on the mic
    //==========================================================================
    const char* const comicWords[] = { "BOOM!", "BAM!", "POW!", "WHAM!", "THUD!", "BLAM!" };

    void makeHalftone (State& st, Rectangle<int> size, const Theme& t)
    {
        st.halftone = newImage (st, juce::Image::ARGB, size, true);
        juce::Graphics g (st.halftone);
        const auto dot = t[Role::beamAlt].withAlpha (0.55f);
        const auto dot2 = t[Role::accent].withAlpha (0.45f);
        const float step = 9.0f;
        const float w = (float) size.getWidth(), h = (float) size.getHeight();
        for (float y = 0; y < h + step; y += step)
            for (float x = 0; x < w + step; x += step)
            {
                const float ox = (std::fmod (y / step, 2.0f) < 1.0f) ? 0.0f : step * 0.5f;
                // Ben-Day dots: big in the corners, vanishing towards the middle
                const float u = (x + ox) / w, v = y / h;
                const float d1 = juce::jlimit (0.0f, 1.0f, 1.0f - std::hypot (u, v - 1.0f) * 1.25f);
                const float d2 = juce::jlimit (0.0f, 1.0f, 1.0f - std::hypot (1.0f - u, v) * 1.25f);
                if (d1 > 0.02f) { g.setColour (dot);  const auto rr = step * 0.48f * d1; g.fillEllipse (x + ox - rr, y - rr, rr * 2.0f, rr * 2.0f); }
                if (d2 > 0.02f) { g.setColour (dot2); const auto rr = step * 0.48f * d2; g.fillEllipse (x + ox - rr, y - rr, rr * 2.0f, rr * 2.0f); }
            }
    }

    /** The villain: hood, riveted metal mask with a talking jaw plate, and a mic. Original design.
        Drawn like a printed comic: flat colours, solid black shadows (spot blacks), rim light,
        hatching on the metal, heavy ink outlines.  Light comes from the upper left. */
    void villain (juce::Graphics& g, Point<float> base, float H, float jaw, float beat, const Theme& t, double seconds, float rage = 0.0f)
    {
        const auto ink = Colour (0xff0b0b0b);
        const auto cloth = t[Role::chassisEdge].darker (0.55f).withSaturation (0.3f).withBrightness (0.28f);
        const auto rim = t[Role::beamAlt];
        const auto metal = Colour (0xffc9ced4), metalShade = Colour (0xff7b838c), white = Colour (0xfffbfbf6);
        const float s = H / 100.0f;
        const float bob = std::sin ((float) seconds * 2.2f) * 0.6f + beat * 1.6f;     // head nods with the beat
        auto P = [&] (float x, float y) { return Point<float> (base.x + x * s, base.y + (y + bob * (y < -40 ? 1.0f : 0.0f)) * s); };
        const float ow = juce::jmax (2.2f, 2.0f * s);
        auto outline = [&] (const Path& p, float w) { g.setColour (ink); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::mitered, juce::PathStrokeType::butt)); };
        auto spotBlack = [&] (const Path& clip, const Path& shadow)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (clip);
            g.setColour (ink);
            g.fillPath (shadow);
        };

        // shoulders / cloak
        Path cloak;
        cloak.startNewSubPath (P (-48, 0));
        cloak.cubicTo (P (-46, -22), P (-30, -34), P (-16, -38));
        cloak.lineTo (P (16, -38));
        cloak.cubicTo (P (30, -34), P (46, -22), P (48, 0));
        cloak.closeSubPath();
        g.setColour (cloth);
        g.fillPath (cloak);
        {
            Path sh;   // the right side falls into black, with a jagged terminator
            sh.startNewSubPath (P (6, -40)); sh.lineTo (P (14, -26)); sh.lineTo (P (9, -18)); sh.lineTo (P (17, -8)); sh.lineTo (P (12, 2));
            sh.lineTo (P (60, 2)); sh.lineTo (P (60, -40)); sh.closeSubPath();
            spotBlack (cloak, sh);
            Path fold; fold.startNewSubPath (P (-31, -31)); fold.lineTo (P (-27, -17)); fold.lineTo (P (-33, -6)); fold.lineTo (P (-30, 2)); fold.lineTo (P (-25, 2));
            fold.lineTo (P (-27, -7)); fold.lineTo (P (-22, -17)); fold.closeSubPath();
            spotBlack (cloak, fold);
        }
        {
            Path rimLine; rimLine.startNewSubPath (P (-44, -2)); rimLine.cubicTo (P (-43, -20), P (-29, -31), P (-17, -35));
            g.setColour (rim); g.strokePath (rimLine, juce::PathStrokeType (juce::jmax (1.2f, 0.9f * s)));
        }
        outline (cloak, ow);

        // hood
        Path hood;
        hood.startNewSubPath (P (-25, -36));
        hood.cubicTo (P (-30, -66), P (-20, -92), P (0, -94));
        hood.cubicTo (P (20, -92), P (30, -66), P (25, -36));
        hood.closeSubPath();
        g.setColour (cloth.brighter (0.15f));
        g.fillPath (hood);
        {
            Path sh; sh.startNewSubPath (P (4, -96)); sh.cubicTo (P (12, -80), P (8, -60), P (16, -36)); sh.lineTo (P (40, -36)); sh.lineTo (P (40, -96)); sh.closeSubPath();
            spotBlack (hood, sh);
            Path rimLine; rimLine.startNewSubPath (P (-23, -40)); rimLine.cubicTo (P (-27, -64), P (-18, -86), P (-3, -91));
            g.setColour (rim); g.strokePath (rimLine, juce::PathStrokeType (juce::jmax (1.2f, 0.9f * s)));
        }
        outline (hood, ow);

        // the face is lost in the hood's shadow
        Path face;
        face.addEllipse (Rectangle<float> (P (-17, -86), P (17, -38)));
        g.setColour (ink);
        g.fillPath (face);

        // mask
        Path mask;
        mask.startNewSubPath (P (-15, -80));
        mask.cubicTo (P (-6, -86), P (6, -86), P (15, -80));
        mask.lineTo (P (16, -60));
        mask.lineTo (P (12, -55));
        mask.lineTo (P (-12, -55));
        mask.lineTo (P (-16, -60));
        mask.closeSubPath();
        g.setColour (metal);
        g.fillPath (mask);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (mask);
            Path shade; shade.startNewSubPath (P (3, -88)); shade.lineTo (P (6, -74)); shade.lineTo (P (2, -66)); shade.lineTo (P (6, -54));
            shade.lineTo (P (20, -54)); shade.lineTo (P (20, -88)); shade.closeSubPath();
            g.setColour (metalShade);
            g.fillPath (shade);
            // cross-hatching in the shadow
            g.setColour (ink.withAlpha (0.75f));
            for (int i = 0; i < 10; ++i)
            {
                g.drawLine ({ P (4.0f + (float) i * 1.5f, -88), P (-4.0f + (float) i * 1.5f, -52) }, juce::jmax (0.6f, 0.32f * s));
                if (i % 2 == 0) g.drawLine ({ P (6.0f + (float) i * 1.4f, -52), P (16.0f + (float) i * 1.4f, -88) }, juce::jmax (0.5f, 0.25f * s));
            }
            // a hard white specular streak, top left
            Path spec; spec.startNewSubPath (P (-12, -79)); spec.quadraticTo (P (-7, -83), P (-1, -83)); spec.lineTo (P (-2, -81)); spec.quadraticTo (P (-7, -81), P (-11, -77)); spec.closeSubPath();
            g.setColour (white); g.fillPath (spec);
        }
        outline (mask, ow * 1.1f);
        // eye slots + glints
        Path eyes;
        eyes.startNewSubPath (P (-12, -71)); eyes.lineTo (P (-3, -69)); eyes.lineTo (P (-3, -66)); eyes.lineTo (P (-12, -67)); eyes.closeSubPath();
        eyes.startNewSubPath (P (12, -71));  eyes.lineTo (P (3, -69));  eyes.lineTo (P (3, -66));  eyes.lineTo (P (12, -67));  eyes.closeSubPath();
        g.setColour (ink); g.fillPath (eyes);
        if (rage > 0.01f)
        {
            // clipping makes him furious: the eyes burn red
            g.setColour (Colour (0xffff2a1a).withAlpha (rage));
            g.fillPath (eyes);
            g.setColour (Colour (0xffff2a1a).withAlpha (0.35f * rage));
            g.strokePath (eyes, juce::PathStrokeType (3.0f * s));
        }
        g.setColour (white);
        g.fillEllipse (Rectangle<float> (1.5f * s, 1.5f * s).withCentre (P (-9, -68.5f)));
        g.fillEllipse (Rectangle<float> (1.5f * s, 1.5f * s).withCentre (P (6, -68.5f)));
        g.setColour (ink);
        for (auto pt : { P (-13, -77), P (13, -77), P (-14, -61), P (14, -61) })
            g.fillEllipse (Rectangle<float> (1.8f * s, 1.8f * s).withCentre (pt));

        // jaw plate: opens with the music, vents
        const float open = jaw * 7.0f;
        g.setColour (ink);
        g.fillRect (Rectangle<float> (P (-10, -56), P (10, -55 + open)));
        Path jawP;
        jawP.startNewSubPath (P (-11, -56 + open));
        jawP.lineTo (P (11, -56 + open));
        jawP.lineTo (P (8, -45 + open));
        jawP.quadraticTo (P (0, -42 + open), P (-8, -45 + open));
        jawP.closeSubPath();
        g.setColour (metal);
        g.fillPath (jawP);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (jawP);
            g.setColour (metalShade);
            g.fillRect (Rectangle<float> (P (3, -58 + open), P (14, -40 + open)));
        }
        outline (jawP, ow);
        g.setColour (ink);
        for (int i = 0; i < 4; ++i)
            g.fillRect (Rectangle<float> (P (-7, -53.0f + (float) i * 2.4f + open), P (7, -52.0f + (float) i * 2.4f + open)));

        // microphone on a stand
        Path stand;
        stand.startNewSubPath (P (30, 0)); stand.lineTo (P (24, -40));
        g.setColour (ink);
        g.strokePath (stand, juce::PathStrokeType (ow * 1.4f));
        const auto mic = Rectangle<float> (P (14, -52), P (24, -38));
        g.fillRoundedRectangle (mic, 3.0f * s);
        g.setColour (white);
        g.fillRect (Rectangle<float> (mic.getX() + 1.8f * s, mic.getY() + 2.0f * s, 1.4f * s, mic.getHeight() - 5.0f * s));
        g.setColour (metalShade);
        for (int i = 0; i < 3; ++i)
            g.fillRect (mic.getX() + 4.0f * s, mic.getY() + (2.5f + (float) i * 3.0f) * s, mic.getWidth() - 5.5f * s, juce::jmax (0.8f, 0.5f * s));
    }

    /** A comic explosion: flash, jagged fireball in layers, flying debris, then smoke puffs. */
    void comicBoom (juce::Graphics& g, Point<float> c, float size, float age, int seed, const Theme& t)
    {
        const auto ink = Colour (0xff0b0b0b);
        const auto red = t[Role::accent], yellow = t[Role::warn], paper = t[Role::chassis];
        const auto orange = red.interpolatedWith (yellow, 0.5f);
        juce::Random rng (seed);

        auto jagged = [&] (float radius, int points, float jitter)
        {
            Path p;
            for (int i = 0; i < points * 2; ++i)
            {
                const float a = (float) i / (float) (points * 2) * 2.0f * pi + (float) seed * 0.37f;
                const float rr = radius * ((i % 2 == 0) ? 1.0f - jitter * rng.nextFloat() : 0.55f + 0.1f * rng.nextFloat());
                const Point<float> q { c.x + std::cos (a) * rr, c.y + std::sin (a) * rr };
                if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
            }
            p.closeSubPath();
            return p;
        };

        // smoke (second half): grey puffs drifting up, outlined in ink
        if (age > 0.3f)
        {
            const float k = juce::jlimit (0.0f, 1.0f, (age - 0.3f) / 0.9f);
            const float alpha = 1.0f - k;
            for (int i = 0; i < 7; ++i)
            {
                const float a = (float) i / 7.0f * 2.0f * pi + (float) seed;
                const float d = size * (0.4f + 0.7f * k);
                const float pr = size * (0.25f + 0.2f * hash (seed + i)) * (0.7f + 0.6f * k);
                const auto pc = Point<float> (c.x + std::cos (a) * d * 0.8f, c.y + std::sin (a) * d * 0.5f - size * 0.6f * k);
                g.setColour (paper.darker (0.25f).withAlpha (alpha));
                g.fillEllipse (Rectangle<float> (pr * 2.0f, pr * 2.0f).withCentre (pc));
                g.setColour (ink.withAlpha (alpha));
                g.drawEllipse (Rectangle<float> (pr * 2.0f, pr * 2.0f).withCentre (pc), 1.6f);
            }
        }
        if (age > 0.9f) return;

        const float grow = easeOutBack (juce::jlimit (0.0f, 1.0f, age / 0.18f));
        const float fade = age > 0.6f ? 1.0f - (age - 0.6f) / 0.3f : 1.0f;
        juce::Graphics::ScopedSaveState ss (g);
        g.setOpacity (juce::jlimit (0.0f, 1.0f, fade));

        const auto outer = jagged (size * grow, 11, 0.35f);
        g.setColour (ink);
        g.fillPath (outer, juce::AffineTransform::translation (size * 0.07f, size * 0.07f));     // print shadow
        g.setColour (red);       g.fillPath (outer);
        g.setColour (orange);    g.fillPath (jagged (size * 0.72f * grow, 9, 0.3f));
        g.setColour (yellow);    g.fillPath (jagged (size * 0.48f * grow, 8, 0.25f));
        if (age < 0.25f)
        {
            g.setColour (juce::Colours::white.withAlpha (1.0f - age / 0.25f));
            g.fillPath (jagged (size * 0.3f * grow, 7, 0.2f));
        }
        g.setColour (ink);
        g.strokePath (outer, juce::PathStrokeType (2.6f, juce::PathStrokeType::mitered));

        // debris flying out
        for (int i = 0; i < 9; ++i)
        {
            const float a = (float) i / 9.0f * 2.0f * pi + hash (seed + i * 3) * 0.6f;
            const float d = size * (0.9f + 1.4f * age / 0.9f) * (0.7f + 0.5f * hash (seed + i));
            const auto pc = Point<float> (c.x + std::cos (a) * d, c.y + std::sin (a) * d + size * 1.2f * age * age);
            Path chunk;
            const float cs = size * (0.06f + 0.05f * hash (seed + i * 7));
            chunk.addTriangle (-cs, -cs * 0.6f, cs, -cs * 0.2f, -cs * 0.2f, cs);
            chunk.applyTransform (juce::AffineTransform::rotation (age * 9.0f + (float) i).translated (pc));
            g.setColour (ink);
            g.fillPath (chunk);
        }
    }

    /** Zig-zag lightning bolt from `a` to `b`, yellow with an ink outline. */
    void comicBolt (juce::Graphics& g, Point<float> a, Point<float> b, float width, int seed, Colour fill)
    {
        juce::Random rng (seed);
        const auto d = b - a;
        const auto len = d.getDistanceFromOrigin();
        const Point<float> n { -d.y / len, d.x / len };
        Path left, right;
        std::vector<Point<float>> spine;
        for (int i = 0; i <= 6; ++i)
        {
            const float u = (float) i / 6.0f;
            const float off = (i == 0 || i == 6) ? 0.0f : (rng.nextFloat() - 0.5f) * len * 0.25f;
            spine.push_back (a + d * u + n * off);
        }
        Path bolt;
        for (size_t i = 0; i < spine.size(); ++i)
        {
            const float w = width * (1.0f - (float) i / (float) spine.size());
            const auto p = spine[i] + n * w;
            if (i == 0) bolt.startNewSubPath (p); else bolt.lineTo (p);
        }
        for (size_t i = spine.size(); i-- > 0;)
            bolt.lineTo (spine[i] - n * (width * (1.0f - (float) i / (float) spine.size()) * 0.4f));
        bolt.closeSubPath();
        g.setColour (Colour (0xff0b0b0b));
        g.fillPath (bolt, juce::AffineTransform::translation (3.0f, 3.0f));
        g.setColour (fill);
        g.fillPath (bolt);
        g.setColour (Colour (0xff0b0b0b));
        g.strokePath (bolt, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered));
    }

    /** An eighth note (head + stem + flag) in ink. */
    void musicNote (juce::Graphics& g, Point<float> p, float size, int kind, Colour ink, float alpha)
    {
        g.setColour (ink.withAlpha (alpha));
        const float hw = size * 0.55f, hh = size * 0.4f;
        Path head;
        head.addEllipse (-hw * 0.5f, -hh * 0.5f, hw, hh);
        head.applyTransform (juce::AffineTransform::rotation (-0.4f).translated (p));
        g.fillPath (head);
        const Point<float> top { p.x + hw * 0.42f, p.y - size * 1.2f };
        g.drawLine (p.x + hw * 0.42f, p.y - hh * 0.1f, top.x, top.y, juce::jmax (1.2f, size * 0.1f));
        if (kind == 1)
        {
            // two beamed notes
            const Point<float> p2 { p.x + size * 0.9f, p.y - size * 0.15f };
            Path h2 = head; h2.applyTransform (juce::AffineTransform::translation (p2 - p));
            g.fillPath (h2);
            g.drawLine (p2.x + hw * 0.42f, p2.y - hh * 0.1f, p2.x + hw * 0.42f, top.y - size * 0.15f, juce::jmax (1.2f, size * 0.1f));
            g.drawLine (top.x, top.y, p2.x + hw * 0.42f, top.y - size * 0.15f, juce::jmax (2.0f, size * 0.22f));
        }
        else
        {
            Path flag;
            flag.startNewSubPath (top);
            flag.quadraticTo (top.x + size * 0.45f, top.y + size * 0.25f, top.x + size * 0.3f, top.y + size * 0.65f);
            g.strokePath (flag, juce::PathStrokeType (juce::jmax (1.2f, size * 0.12f)));
        }
    }

    /** Close-up inset panel: the speaker cone pumping with the bass. */
    void speakerInset (juce::Graphics& g, Rectangle<float> box, const Input& in, const Theme& t, float pump)
    {
        const auto ink = Colour (0xff0b0b0b);
        g.setColour (ink);
        g.fillRect (box.translated (5.0f, 5.0f));
        g.setColour (t[Role::chassis].brighter (0.04f));
        g.fillRect (box);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (box.toNearestInt());
            // dot screen in the inset
            g.setColour (t[Role::accent].withAlpha (0.35f));
            for (float y = box.getY() + 4.0f; y < box.getBottom(); y += 7.0f)
                for (float x = box.getX() + 4.0f + (std::fmod (y, 14.0f) < 7.0f ? 0.0f : 3.5f); x < box.getRight(); x += 7.0f)
                    g.fillEllipse (x - 1.3f, y - 1.3f, 2.6f, 2.6f);
            const auto c = box.getCentre().translated (-box.getWidth() * 0.1f, box.getHeight() * 0.05f);
            const float R = juce::jmin (box.getWidth(), box.getHeight()) * 0.36f;
            // motion rings when it pumps
            g.setColour (ink.withAlpha (0.6f * pump));
            for (int i = 1; i <= 3; ++i)
            {
                Path arc;
                const float rr = R * (1.12f + 0.12f * (float) i + 0.15f * pump);
                arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, 0.5f, 2.3f, true);
                arc.addCentredArc (c.x, c.y, rr, rr, 0.0f, 3.6f, 5.4f, true);
                g.strokePath (arc, juce::PathStrokeType (2.0f));
            }
            const float cone = R * (0.95f + 0.12f * pump);
            g.setColour (Colour (0xff2b2b2b));
            g.fillEllipse (Rectangle<float> (cone * 2.0f, cone * 2.0f).withCentre (c));
            g.setColour (Colour (0xff555555));
            g.fillEllipse (Rectangle<float> (cone * 1.4f, cone * 1.4f).withCentre (c));
            g.setColour (Colour (0xff1a1a1a));
            g.fillEllipse (Rectangle<float> (cone * 0.55f, cone * 0.55f).withCentre (c));
            g.setColour (juce::Colours::white.withAlpha (0.8f));
            g.fillEllipse (Rectangle<float> (cone * 0.16f, cone * 0.12f).withCentre (c.translated (-cone * 0.12f, -cone * 0.12f)));
            g.setColour (ink);
            g.drawEllipse (Rectangle<float> (cone * 2.0f, cone * 2.0f).withCentre (c), 2.4f);
            g.drawEllipse (Rectangle<float> (cone * 1.4f, cone * 1.4f).withCentre (c), 1.6f);
            if (pump > 0.45f)
            {
                const auto f = sans (juce::jmax (10.0f, box.getHeight() * 0.22f));
                extrudedText (g, "WUB!", Rectangle<float> (box.getWidth() * 0.5f, f.getHeight() * 1.2f).withPosition (box.getRight() - box.getWidth() * 0.5f, box.getY() + 4.0f),
                              f, t[Role::warn], ink, ink, 2.0f, { 1.0f, 1.0f });
            }
        }
        g.setColour (ink);
        g.drawRect (box, 2.5f);
        juce::ignoreUnused (in);
    }

    void paintComic (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto paper = t[Role::chassis];
        const auto ink = Colour (0xff111111);
        const auto yellow = t[Role::warn], red = t[Role::accent];

        g.setColour (paper);
        g.fillRect (r);
        const auto key = r.toNearestInt();
        if (! st.halftone.isValid() || st.cachedFor.getWidth() != key.getWidth() || st.cachedFor.getHeight() != key.getHeight())
        {
            st.cachedFor = key;
            makeHalftone (st, key, t);
        }
        g.drawImageAt (st.halftone, key.getX(), key.getY());

        // speed lines radiating from the villain
        const Point<float> focus { bg ? r.getRight() - r.getWidth() * 0.2f : r.getCentreX(), r.getY() + r.getHeight() * 0.42f };
        {
            Path lines;
            const float R = std::hypot (r.getWidth(), r.getHeight());
            const float inner = juce::jmin (r.getWidth(), r.getHeight()) * (0.32f - 0.06f * in.beat);
            const float rot = (float) in.seconds * 0.05f;
            for (int i = 0; i < 64; ++i)
            {
                const float a = rot + (float) i / 64.0f * 2.0f * pi;
                const float w = 0.012f + 0.02f * hash (i) + 0.02f * in.level;
                const float start = inner * (1.0f + 0.5f * hash (i + 99));
                lines.startNewSubPath (focus.x + std::cos (a - w) * R, focus.y + std::sin (a - w) * R);
                lines.lineTo (focus.x + std::cos (a) * start, focus.y + std::sin (a) * start);
                lines.lineTo (focus.x + std::cos (a + w) * R, focus.y + std::sin (a + w) * R);
                lines.closeSubPath();
            }
            g.setColour (ink.withAlpha (bg ? 0.18f : 0.32f + 0.3f * in.beat));
            g.fillPath (lines);
        }

        // explosions on the big hits, away from the villain
        const bool hit = in.beat > 0.95f && st.comicBeat <= 0.95f;
        st.comicBeat = in.beat;
        // on the big hits, and at least every couple of seconds while there is music
        const bool due = ! in.silent && in.level > 0.12f && in.seconds - st.lastBoom > 2.2;
        if (((hit && ! in.silent && in.level > 0.25f && in.seconds - st.lastBoom > 0.45) || due) && st.booms.size() < 3)
        {
            State::Boom b;
            const bool leftSide = bg ? true : st.rng.nextBool();
            b.x = leftSide ? 0.06f + 0.26f * st.rng.nextFloat() : 0.68f + 0.26f * st.rng.nextFloat();
            if (bg) b.x = 0.05f + 0.55f * st.rng.nextFloat();
            b.y = 0.2f + 0.5f * st.rng.nextFloat();
            b.size = juce::jmin (r.getWidth(), r.getHeight()) * (0.1f + 0.08f * st.rng.nextFloat()) * (0.7f + 0.6f * in.level);
            b.start = in.seconds;
            b.seed = st.rng.nextInt (100000);
            st.booms.push_back (b);
            st.lastBoom = in.seconds;
        }
        st.booms.erase (std::remove_if (st.booms.begin(), st.booms.end(), [&] (const State::Boom& b) { return in.seconds - b.start > 1.3; }), st.booms.end());
        for (auto& b : st.booms)
            comicBoom (g, { r.getX() + b.x * r.getWidth(), r.getY() + b.y * r.getHeight() }, b.size, (float) (in.seconds - b.start), b.seed, t);

        // villain (furious when it clips)
        st.jaw = smooth (st.jaw, in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.mid * 1.4f + in.level * 0.4f), st.dt, 45.0f);
        const float H = juce::jmin (r.getHeight() * 0.9f, r.getWidth() * (bg ? 0.4f : 0.9f));
        if (in.clip) st.lastBolt = in.seconds;
        const float rage = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (in.seconds - st.lastBolt) / 1.2f);
        if (characters)
            villain (g, { focus.x, r.getBottom() + 2.0f }, H, st.jaw, in.beat, t, in.seconds, rage);

        // lightning strikes on clipping
        if (rage > 0.55f && std::fmod (in.seconds * 14.0, 1.0) < 0.65)
        {
            const auto head = Point<float> (focus.x, r.getBottom() - H * 0.75f);
            comicBolt (g, { r.getX() + r.getWidth() * 0.08f, r.getY() }, head.translated (-H * 0.2f, -H * 0.05f), juce::jmax (6.0f, H * 0.06f),
                       (int) (in.seconds * 10.0), t[Role::warn]);
            comicBolt (g, { r.getRight() - r.getWidth() * 0.06f, r.getY() }, head.translated (H * 0.2f, -H * 0.08f), juce::jmax (6.0f, H * 0.06f),
                       (int) (in.seconds * 10.0) + 7, t[Role::warn]);
        }

        // music notes rising from the mic while he raps
        if (characters)
        {
            if (! in.silent)
            {
                st.noteAcc += st.dt * (1.5f + 6.0f * in.mid);
                while (st.noteAcc >= 1.0f && st.notes.size() < 14)
                {
                    st.noteAcc -= 1.0f;
                    State::Note n;
                    n.x = (focus.x - r.getX()) / r.getWidth() + 0.18f * H / r.getWidth();
                    n.y = (r.getBottom() - H * 0.48f - r.getY()) / r.getHeight();
                    n.drift = (st.rng.nextFloat() - 0.3f) * 0.12f;
                    n.start = in.seconds;
                    n.kind = st.rng.nextInt (2);
                    st.notes.push_back (n);
                }
            }
            st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [&] (const State::Note& n) { return in.seconds - n.start > 1.8; }), st.notes.end());
            for (auto& n : st.notes)
            {
                const float age = (float) (in.seconds - n.start);
                const auto p = Point<float> (r.getX() + (n.x + n.drift * age + std::sin (age * 5.0f + (float) n.kind) * 0.015f) * r.getWidth(),
                                             r.getY() + (n.y - 0.22f * age) * r.getHeight());
                musicNote (g, p, juce::jmax (8.0f, H * 0.06f), n.kind, Colour (0xff0b0b0b), juce::jlimit (0.0f, 1.0f, 1.6f - age));
            }
        }

        // close-up inset: the speaker pumping with the bass
        if (characters && ! bg && r.getWidth() > 260.0f)
        {
            const auto box = Rectangle<float> (r.getWidth() * 0.24f, r.getHeight() * 0.3f)
                                 .withPosition (r.getX() + 12.0f, r.getBottom() - r.getHeight() * 0.3f - 14.0f);
            speakerInset (g, box, in, t, juce::jlimit (0.0f, 1.0f, in.low * 0.7f + in.beat * 0.6f));
        }

        // the music comes back: POW!
        if (st.comicWasSilent && ! in.silent)
        {
            st.word = 2; st.wordStart = in.seconds; st.lastWord = in.seconds;
            st.wordPos = { r.getX() + r.getWidth() * (bg ? 0.3f : 0.25f), r.getY() + r.getHeight() * 0.3f };
            st.wordAngle = -0.12f;
        }
        st.comicWasSilent = in.silent;

        // silence: he waits, thinking, and dozes off
        if (characters && in.silent)
        {
            const auto head = Point<float> (focus.x + H * 0.17f, r.getBottom() - H * 0.74f);
            const float bob = std::sin ((float) in.seconds * 1.5f) * 3.0f;
            for (int i = 0; i < 3; ++i)            // the little thought circles
            {
                const float k = (float) (i + 1);
                const auto c = head.translated (H * 0.06f * k, -H * 0.04f * k + bob * 0.3f);
                const float rr = H * 0.012f * k;
                g.setColour (paper.brighter (0.05f)); g.fillEllipse (Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c));
                g.setColour (ink); g.drawEllipse (Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (c), 2.0f);
            }
            auto cloudC = head.translated (H * 0.38f, -H * 0.16f + bob);
            cloudC.x = juce::jmin (cloudC.x, r.getRight() - H * 0.24f);
            cloudC.y = juce::jmax (cloudC.y, r.getY() + H * 0.2f);
            Path cloud;
            for (int i = 0; i < 8; ++i)
            {
                const float a = (float) i / 8.0f * 2.0f * pi;
                const float pr = H * (0.07f + 0.015f * hash (i + 3));
                cloud.addEllipse (Rectangle<float> (pr * 2.0f, pr * 1.6f).withCentre (cloudC.translated (std::cos (a) * H * 0.12f, std::sin (a) * H * 0.07f)));
            }
            cloud.addEllipse (Rectangle<float> (H * 0.26f, H * 0.16f).withCentre (cloudC));
            g.setColour (ink);
            g.strokePath (cloud, juce::PathStrokeType (4.0f));
            g.setColour (paper.brighter (0.05f));
            g.fillPath (cloud);
            g.setFont (sans (H * 0.08f));
            g.setColour (ink);
            g.drawText ("...", Rectangle<float> (H * 0.3f, H * 0.12f).withCentre (cloudC.translated (0.0f, -H * 0.02f)), juce::Justification::centred, false);
            for (int i = 0; i < 3; ++i)            // Z z z drifting up
            {
                const float ph = std::fmod ((float) in.seconds * 0.35f + (float) i / 3.0f, 1.0f);
                g.setColour (ink.withAlpha (1.0f - ph));
                g.setFont (sans (H * (0.05f + 0.05f * ph)));
                g.drawText ("Z", Rectangle<float> (H * 0.15f, H * 0.12f).withCentre (cloudC.translated (H * (0.2f + 0.12f * ph), -H * (0.08f + 0.25f * ph))),
                            juce::Justification::centred, false);
            }
        }

        // onomatopoeia bursts on the hits; KRAK on clipping
        if (in.clip && in.seconds - st.lastWord > 0.5)
        {
            st.word = 99; st.wordStart = in.seconds; st.lastWord = in.seconds;
        }
        else if (! in.silent && in.beat > 0.85f && in.seconds - st.lastWord > 1.1)
        {
            st.word = st.rng.nextInt (6); st.wordStart = in.seconds; st.lastWord = in.seconds;
            st.wordPos = { r.getX() + r.getWidth() * (0.18f + 0.3f * st.rng.nextFloat()), r.getY() + r.getHeight() * (0.2f + 0.25f * st.rng.nextFloat()) };
            st.wordAngle = (st.rng.nextFloat() - 0.5f) * 0.5f;
        }
        const float age = (float) (in.seconds - st.wordStart);
        if (st.word >= 0 && age < 1.2f)
        {
            const bool krak = st.word == 99;
            const auto text = krak ? juce::String ("KRAK!") : juce::String (comicWords[st.word]);
            const float pop = easeOutBack (juce::jlimit (0.0f, 1.0f, age / 0.16f));
            const float alpha = age > 0.9f ? 1.0f - (age - 0.9f) / 0.3f : 1.0f;
            const float size = juce::jmin (r.getWidth(), r.getHeight()) * (krak ? 0.2f : 0.15f) * pop;
            const auto pos = krak ? Point<float> (r.getX() + r.getWidth() * 0.3f, r.getY() + r.getHeight() * 0.3f) : st.wordPos;

            juce::Graphics::ScopedSaveState ss (g);
            g.addTransform (juce::AffineTransform::rotation (krak ? -0.15f : st.wordAngle, pos.x, pos.y));
            g.setOpacity (juce::jlimit (0.0f, 1.0f, alpha));
            Path burst;
            burst.addStar (pos, 14, size * 0.75f, size * 1.25f, 0.2f);
            g.setColour (ink);
            g.fillPath (burst, juce::AffineTransform::translation (size * 0.08f, size * 0.08f));      // hard print shadow
            g.setColour (krak ? red : yellow);
            g.fillPath (burst);
            g.setColour (ink);
            g.strokePath (burst, juce::PathStrokeType (3.0f, juce::PathStrokeType::mitered));
            extrudedText (g, text, Rectangle<float> (size * 2.6f, size * 1.1f).withCentre (pos), sans (size * 0.62f),
                          krak ? yellow : red, ink, ink, juce::jmax (2.0f, size * 0.08f), { 1.0f, 1.0f });
        }

        // caption box
        if (! bg)
        {
            const auto caption = in.silent ? juce::String ("LATER THAT NIGHT...") : juce::String ("MEANWHILE, IN THE MIX...");
            const auto f = sans (juce::jlimit (9.0f, 15.0f, r.getHeight() * 0.06f));
            const auto w = juce::jmin (r.getWidth() * 0.6f, suite::textWidth (f, caption) + 16.0f);
            auto box = Rectangle<float> (w, f.getHeight() + 10.0f).withPosition (r.getX() + 8.0f, r.getY() + 22.0f);
            g.setColour (yellow);
            g.fillRect (box);
            g.setColour (ink);
            g.drawRect (box, 2.0f);
            g.setFont (f);
            g.drawText (caption, box.reduced (6.0f, 0.0f), juce::Justification::centredLeft, true);
            // panel border
            g.drawRect (r.reduced (2.0f), 3.0f);
        }
    }

    //==========================================================================
    //  3  BOI BURRO: an ox and a donkey in a low-poly countryside
    //==========================================================================
    struct OxPose { float nod = 0, tail = 0; bool sleeping = false; };
    struct DonkeyPose { float ear = 0, jaw = 0, tail = 0; bool sleeping = false; };

    void fillStroke (juce::Graphics& g, const Path& p, Colour fill, Colour line, float w)
    {
        g.setColour (fill);
        g.fillPath (p);
        if (w > 0.0f) { g.setColour (line); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    }

    /** Ox facing right, feet at the origin, ~150 units tall.  Wide lyre horns and a painted yoke. */
    void drawOx (juce::Graphics& g, juce::AffineTransform xf, const OxPose& pose)
    {
        const auto line = Colour (0xff2b1a10);
        const auto hide = Colour (0xff9a6234), hideDark = Colour (0xff7a4a26), belly = Colour (0xffc28a55);
        const auto horn = Colour (0xfff1e4c8), muzzle = Colour (0xffe8b89a);
        const float lw = 2.2f;
        auto T = [&] (Path p) { p.applyTransform (xf); return p; };

        // far legs
        for (float x : { -50.0f, 36.0f })
        {
            Path leg; leg.addRoundedRectangle (x, -52.0f, 12.0f, 48.0f, 4.0f);
            fillStroke (g, T (leg), hideDark, line, lw);
            Path hoof; hoof.addRectangle (x, -6.0f, 12.0f, 6.0f);
            fillStroke (g, T (hoof), Colour (0xff2a211c), line, lw);
        }
        // tail
        {
            Path tail;
            tail.startNewSubPath (-70.0f, -88.0f);
            const float sw = pose.tail * 14.0f;
            tail.cubicTo (-82.0f, -80.0f, -80.0f + sw, -60.0f, -78.0f + sw, -42.0f);
            g.setColour (line);
            g.strokePath (T (tail), juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            Path tuft; tuft.addEllipse (-84.0f + sw, -46.0f, 11.0f, 15.0f);
            fillStroke (g, T (tuft), Colour (0xff3a2416), line, lw);
        }
        // body + hump
        Path body;
        body.addRoundedRectangle (-74.0f, -100.0f, 130.0f, 56.0f, 26.0f);
        body.addEllipse (16.0f, -112.0f, 44.0f, 30.0f);
        fillStroke (g, T (body), hide, line, lw);
        Path bellyP; bellyP.addEllipse (-50.0f, -60.0f, 80.0f, 16.0f);
        g.setColour (belly.withAlpha (0.8f)); g.fillPath (T (bellyP));
        // near legs
        for (float x : { -64.0f, 22.0f })
        {
            Path leg; leg.addRoundedRectangle (x, -54.0f, 14.0f, 50.0f, 4.0f);
            fillStroke (g, T (leg), hide, line, lw);
            Path hoof; hoof.addRectangle (x, -6.0f, 14.0f, 6.0f);
            fillStroke (g, T (hoof), Colour (0xff2a211c), line, lw);
        }

        // head group: nods around the neck
        const auto headXf = juce::AffineTransform::rotation (0.05f + pose.nod * 0.32f, 52.0f, -88.0f).followedBy (xf);
        auto H = [&] (Path p) { p.applyTransform (headXf); return p; };

        Path neck;
        neck.startNewSubPath (40.0f, -104.0f); neck.lineTo (78.0f, -96.0f); neck.lineTo (82.0f, -66.0f); neck.lineTo (46.0f, -60.0f); neck.closeSubPath();
        fillStroke (g, H (neck), hide, line, lw);

        // far horn
        {
            Path hn;
            hn.startNewSubPath (80.0f, -100.0f);
            hn.cubicTo (70.0f, -126.0f, 52.0f, -140.0f, 70.0f, -156.0f);
            g.setColour (horn.darker (0.25f));
            g.strokePath (H (hn), juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        Path head;
        head.addRoundedRectangle (70.0f, -104.0f, 40.0f, 38.0f, 14.0f);
        fillStroke (g, H (head), hide, line, lw);
        Path muz; muz.addRoundedRectangle (96.0f, -86.0f, 26.0f, 24.0f, 10.0f);
        fillStroke (g, H (muz), muzzle, line, lw);
        Path nostril; nostril.addEllipse (112.0f, -80.0f, 4.0f, 3.0f);
        g.setColour (line); g.fillPath (H (nostril));
        // ear
        Path earP; earP.addEllipse (60.0f, -102.0f, 20.0f, 9.0f);
        fillStroke (g, H (earP), hideDark, line, lw);
        // eye
        if (pose.sleeping)
        {
            Path lid; lid.startNewSubPath (84.0f, -90.0f); lid.quadraticTo (89.0f, -86.0f, 94.0f, -90.0f);
            g.setColour (line); g.strokePath (H (lid), juce::PathStrokeType (2.0f));
        }
        else
        {
            Path eye; eye.addEllipse (84.0f, -95.0f, 10.0f, 9.0f);
            fillStroke (g, H (eye), juce::Colours::white, line, 1.4f);
            Path pupil; pupil.addEllipse (89.0f, -92.0f, 4.0f, 5.0f);
            g.setColour (line); g.fillPath (H (pupil));
        }
        // near horn: wide lyre shape (like the long-horned cattle of the north of Portugal)
        {
            Path hn;
            hn.startNewSubPath (88.0f, -102.0f);
            hn.cubicTo (104.0f, -128.0f, 128.0f, -132.0f, 112.0f, -160.0f);
            g.setColour (line);
            g.strokePath (H (hn), juce::PathStrokeType (8.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (horn);
            g.strokePath (H (hn), juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            Path tip; tip.startNewSubPath (116.0f, -150.0f); tip.quadraticTo (118.0f, -156.0f, 112.0f, -160.0f);
            g.setColour (Colour (0xff4a3b2a));
            g.strokePath (H (tip), juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        // carved, painted yoke on the neck
        {
            Path yoke;
            yoke.addRoundedRectangle (38.0f, -132.0f, 34.0f, 30.0f, 6.0f);
            fillStroke (g, H (yoke), Colour (0xffc9a066), line, lw);
            const Colour paint[] = { Colour (0xffc8261e), Colour (0xff2b6cb0), Colour (0xff3f8f3a), Colour (0xffe7b416) };
            for (int i = 0; i < 4; ++i)
            {
                Path dot; dot.addEllipse (42.0f + (float) i * 7.2f, -122.0f, 5.0f, 5.0f);
                g.setColour (paint[i]); g.fillPath (H (dot));
            }
            Path heart;
            heart.startNewSubPath (55.0f, -108.0f);
            heart.cubicTo (46.0f, -114.0f, 50.0f, -120.0f, 55.0f, -116.0f);
            heart.cubicTo (60.0f, -120.0f, 64.0f, -114.0f, 55.0f, -108.0f);
            g.setColour (paint[0]); g.fillPath (H (heart));
        }
    }

    /** Donkey facing right (mirrored by the caller), long ears, white muzzle and eye rings. */
    void drawDonkey (juce::Graphics& g, juce::AffineTransform xf, const DonkeyPose& pose)
    {
        const auto line = Colour (0xff22180f);
        const auto coat = Colour (0xff5b4636), coatDark = Colour (0xff47362a), light = Colour (0xffeae4d8);
        const float lw = 2.0f;
        auto T = [&] (Path p) { p.applyTransform (xf); return p; };

        for (float x : { -40.0f, 26.0f })
        {
            Path leg; leg.addRoundedRectangle (x, -46.0f, 9.0f, 42.0f, 3.0f);
            fillStroke (g, T (leg), coatDark, line, lw);
            Path hoof; hoof.addRectangle (x, -5.0f, 9.0f, 5.0f);
            fillStroke (g, T (hoof), Colour (0xff1e1814), line, lw);
        }
        {
            Path tail;
            tail.startNewSubPath (-54.0f, -76.0f);
            const float sw = pose.tail * 10.0f;
            tail.cubicTo (-64.0f, -70.0f, -62.0f + sw, -54.0f, -60.0f + sw, -40.0f);
            g.setColour (line);
            g.strokePath (T (tail), juce::PathStrokeType (2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            Path tuft; tuft.addEllipse (-65.0f + sw, -44.0f, 9.0f, 13.0f);
            fillStroke (g, T (tuft), Colour (0xff2c2119), line, lw);
        }
        // shaggy body
        Path body;
        body.addRoundedRectangle (-56.0f, -84.0f, 98.0f, 42.0f, 20.0f);
        fillStroke (g, T (body), coat, line, lw);
        Path fur;
        for (int i = 0; i < 9; ++i)
        {
            const float x = -44.0f + (float) i * 9.5f;
            fur.addTriangle (x, -44.0f, x + 7.0f, -44.0f, x + 3.5f, -37.0f - (float) (i % 3));
        }
        g.setColour (coat); g.fillPath (T (fur));
        Path bellyP; bellyP.addEllipse (-36.0f, -52.0f, 62.0f, 10.0f);
        g.setColour (light.withAlpha (0.55f)); g.fillPath (T (bellyP));
        for (float x : { -50.0f, 14.0f })
        {
            Path leg; leg.addRoundedRectangle (x, -48.0f, 10.0f, 44.0f, 3.0f);
            fillStroke (g, T (leg), coat, line, lw);
            Path hoof; hoof.addRectangle (x, -5.0f, 10.0f, 5.0f);
            fillStroke (g, T (hoof), Colour (0xff1e1814), line, lw);
        }

        // neck, head, ears
        Path neck;
        neck.startNewSubPath (22.0f, -86.0f); neck.lineTo (46.0f, -118.0f); neck.lineTo (62.0f, -106.0f); neck.lineTo (40.0f, -66.0f); neck.closeSubPath();
        fillStroke (g, T (neck), coat, line, lw);
        Path mane;
        for (int i = 0; i < 6; ++i)
        {
            const float tt = (float) i / 6.0f;
            const Point<float> a { 24.0f + 22.0f * tt, -88.0f - 30.0f * tt };
            mane.addTriangle (a.x, a.y, a.x + 5.0f, a.y - 5.0f, a.x - 4.0f, a.y - 8.0f);
        }
        g.setColour (Colour (0xff2c2119)); g.fillPath (T (mane));

        const float earA = -0.25f + pose.ear * 0.55f + (pose.sleeping ? 0.9f : 0.0f);
        for (int side = 0; side < 2; ++side)
        {
            Path ear;
            ear.addEllipse (-5.0f, -40.0f, 10.0f, 40.0f);
            Path inner; inner.addEllipse (-2.5f, -34.0f, 5.0f, 28.0f);
            const auto exf = juce::AffineTransform::rotation (earA + (side == 0 ? -0.18f : 0.12f)).translated (side == 0 ? 50.0f : 56.0f, -118.0f).followedBy (xf);
            ear.applyTransform (exf); inner.applyTransform (exf);
            fillStroke (g, ear, side == 0 ? coatDark : coat, line, lw);
            g.setColour (Colour (0xffb89a86)); g.fillPath (inner);
        }

        Path head;
        head.addRoundedRectangle (42.0f, -124.0f, 34.0f, 26.0f, 11.0f);
        head.applyTransform (juce::AffineTransform::rotation (0.55f, 58.0f, -110.0f));
        fillStroke (g, T (head), coat, line, lw);
        // jaw opens when it brays
        const float jawA = pose.jaw * 0.55f;
        Path mouthIn; mouthIn.addEllipse (64.0f, -96.0f, 16.0f, 12.0f * pose.jaw + 1.0f);
        g.setColour (Colour (0xff3a1212)); g.fillPath (T (mouthIn));
        Path jaw; jaw.addRoundedRectangle (60.0f, -96.0f, 22.0f, 9.0f, 4.0f);
        jaw.applyTransform (juce::AffineTransform::rotation (jawA, 62.0f, -96.0f));
        fillStroke (g, T (jaw), light, line, lw);
        Path muzzle; muzzle.addRoundedRectangle (62.0f, -108.0f, 22.0f, 14.0f, 6.0f);
        fillStroke (g, T (muzzle), light, line, lw);
        Path nost; nost.addEllipse (77.0f, -104.0f, 3.5f, 3.0f);
        g.setColour (line); g.fillPath (T (nost));
        if (pose.jaw > 0.4f)
        {
            Path teeth; teeth.addRectangle (68.0f, -95.0f, 10.0f, 3.0f);
            g.setColour (Colour (0xfff7f2df)); g.fillPath (T (teeth));
        }
        // eye with the pale ring
        Path ring; ring.addEllipse (52.0f, -121.0f, 13.0f, 12.0f);
        g.setColour (light); g.fillPath (T (ring));
        if (pose.sleeping)
        {
            Path lid; lid.startNewSubPath (54.0f, -115.0f); lid.quadraticTo (58.5f, -112.0f, 63.0f, -115.0f);
            g.setColour (line); g.strokePath (T (lid), juce::PathStrokeType (1.8f));
        }
        else
        {
            Path eye; eye.addEllipse (55.0f, -118.0f, 7.0f, 7.0f);
            g.setColour (line); g.fillPath (T (eye));
            Path glint; glint.addEllipse (58.5f, -117.0f, 2.0f, 2.0f);
            g.setColour (juce::Colours::white); g.fillPath (T (glint));
        }
    }

    void makeHills (State& st, Rectangle<int> size)
    {
        st.hills = newImage (st, juce::Image::ARGB, size, true);
        juce::Graphics g (st.hills);
        r3d::Camera cam;
        cam.view = size.withZeroOrigin().toFloat();
        cam.eye = { 0.0f, 3.2f, 0.0f };
        cam.pitch = -0.1f;
        cam.focal = 1.25f;
        cam.horizon = 0.5f;

        // a low-poly heightfield: plains in front, rolling hills behind
        constexpr int nx = 22, nz = 9;
        const Colour palette[] = { Colour (0xff8f9a4a), Colour (0xffb59a52), Colour (0xff6f8a3e), Colour (0xffc9ae63), Colour (0xff7d8f45) };
        juce::Random rng (77);
        std::vector<std::vector<V3>> pts ((size_t) nz, std::vector<V3> ((size_t) nx));
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x)
            {
                const float wx = -26.0f + 52.0f * (float) x / (float) (nx - 1);
                const float wz = 4.0f + std::pow ((float) z / (float) (nz - 1), 1.4f) * 46.0f;
                const float hills = (float) z / (float) (nz - 1);
                const float h = hills * (2.0f + 5.0f * (0.5f + 0.5f * std::sin (wx * 0.21f + 1.3f))) * (0.6f + 0.8f * rng.nextFloat());
                pts[(size_t) z][(size_t) x] = { wx + (rng.nextFloat() - 0.5f) * 1.2f, h, wz };
            }
        std::vector<r3d::Tri> tris;
        for (int z = 0; z < nz - 1; ++z)
            for (int x = 0; x < nx - 1; ++x)
            {
                const auto& a = pts[(size_t) z][(size_t) x];
                const auto& b = pts[(size_t) z][(size_t) x + 1];
                const auto& c = pts[(size_t) z + 1][(size_t) x];
                const auto& d = pts[(size_t) z + 1][(size_t) x + 1];
                const auto c1 = palette[rng.nextInt (5)], c2 = palette[rng.nextInt (5)];
                tris.push_back ({ a, c, b, c1 });
                tris.push_back ({ b, c, d, c2 });
            }
        r3d::Light light;
        light.direction = { 0.5f, 0.9f, -0.4f };
        light.ambient = 0.55f;
        light.fog = Colour (0xffd8d3b8);
        light.fogNear = 18.0f;
        light.fogFar = 60.0f;
        r3d::drawTriangles (g, cam, tris, light);
    }

    void corkOak (juce::Graphics& g, Point<float> base, float s, float sway)
    {
        // trunk: the lower part freshly stripped of cork (red-orange), the rest grey bark
        Path trunk;
        trunk.startNewSubPath (base.x - 7 * s, base.y);
        trunk.cubicTo (base.x - 6 * s, base.y - 30 * s, base.x - 12 * s, base.y - 50 * s, base.x - 20 * s, base.y - 66 * s);
        trunk.lineTo (base.x - 12 * s, base.y - 70 * s);
        trunk.cubicTo (base.x - 2 * s, base.y - 58 * s, base.x + 4 * s, base.y - 58 * s, base.x + 16 * s, base.y - 72 * s);
        trunk.lineTo (base.x + 22 * s, base.y - 66 * s);
        trunk.cubicTo (base.x + 10 * s, base.y - 50 * s, base.x + 7 * s, base.y - 30 * s, base.x + 8 * s, base.y);
        trunk.closeSubPath();
        g.setColour (Colour (0xff4d4339));
        g.fillPath (trunk);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (Rectangle<float> (base.x - 30 * s, base.y - 34 * s, 60 * s, 34 * s).toNearestInt());
            g.setColour (Colour (0xffb5532f));
            g.fillPath (trunk);
        }
        // canopy: a wide umbrella of dark leaves, gently swaying
        const Colour leaves[] = { Colour (0xff35502a), Colour (0xff42613a), Colour (0xff2c4423) };
        for (int i = 0; i < 9; ++i)
        {
            const float a = (float) i / 8.0f;
            const float x = base.x + (-48.0f + 96.0f * a) * s + sway * s * (1.0f - std::abs (a - 0.5f));
            const float y = base.y - (72.0f + 14.0f * std::sin (a * pi)) * s;
            const float w = (34.0f + 10.0f * hash (i)) * s, h = (24.0f + 8.0f * hash (i + 5)) * s;
            g.setColour (leaves[i % 3]);
            g.fillEllipse (x - w * 0.5f, y - h * 0.5f, w, h);
        }
    }

    void tilePlaque (juce::Graphics& g, Rectangle<float> r, const juce::String& text)
    {
        // a white-and-blue painted tile sign
        const auto blue = Colour (0xff1f4e9c);
        g.setColour (Colour (0xff6b4a2b));
        g.fillRect (r.getX() + r.getWidth() * 0.15f, r.getBottom(), 4.0f, r.getHeight() * 0.9f);
        g.fillRect (r.getRight() - r.getWidth() * 0.15f - 4.0f, r.getBottom(), 4.0f, r.getHeight() * 0.9f);
        g.setColour (Colour (0xfff6f3ea));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (blue);
        g.drawRoundedRectangle (r.reduced (2.0f), 3.0f, 1.5f);
        g.drawRoundedRectangle (r.reduced (4.5f), 2.0f, 0.8f);
        // corner flourishes
        for (auto c : { r.getTopLeft(), r.getTopRight(), r.getBottomLeft(), r.getBottomRight() })
        {
            const auto cc = c + (r.getCentre() - c) * (7.0f / juce::jmax (1.0f, r.getCentre().getDistanceFrom (c)));
            g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (cc));
        }
        // tile joints
        g.setColour (blue.withAlpha (0.18f));
        g.drawVerticalLine ((int) r.getCentreX(), r.getY() + 2.0f, r.getBottom() - 2.0f);
        g.setFont (sans (r.getHeight() * 0.42f));
        g.setColour (blue);
        g.drawText (text, r, juce::Justification::centred, false);
    }

    /** A Portuguese windmill: white tower, dark conical cap, four triangular cloth sails. */
    void windmill (juce::Graphics& g, Point<float> base, float s, float angle)
    {
        const float h = 58.0f * s, w = 22.0f * s;
        Path tower;
        tower.startNewSubPath (base.x - w * 0.5f, base.y);
        tower.lineTo (base.x - w * 0.38f, base.y - h);
        tower.lineTo (base.x + w * 0.38f, base.y - h);
        tower.lineTo (base.x + w * 0.5f, base.y);
        tower.closeSubPath();
        g.setColour (Colour (0xfff4f0e6)); g.fillPath (tower);
        g.setColour (Colour (0x22000000));
        g.fillRect (Rectangle<float> (base.x + w * 0.1f, base.y - h, w * 0.32f, h));             // shaded side
        g.setColour (Colour (0xff4a3a2a));
        g.fillRect (Rectangle<float> (w * 0.22f, h * 0.24f).withCentre ({ base.x - w * 0.06f, base.y - h * 0.12f }));   // door
        Path cap;
        cap.addTriangle (base.x - w * 0.46f, base.y - h, base.x + w * 0.46f, base.y - h, base.x, base.y - h - 16.0f * s);
        g.setColour (Colour (0xff6d4a32)); g.fillPath (cap);
        const Point<float> hub { base.x - w * 0.05f, base.y - h - 3.0f * s };
        for (int i = 0; i < 4; ++i)
        {
            const float a = angle + (float) i * pi * 0.5f;
            const Point<float> tip { hub.x + std::cos (a) * 40.0f * s, hub.y + std::sin (a) * 40.0f * s };
            g.setColour (Colour (0xff5a4634));
            g.drawLine ({ hub, tip }, juce::jmax (1.0f, 1.4f * s));
            // triangular sail along the pole
            const Point<float> mid { hub.x + std::cos (a) * 36.0f * s, hub.y + std::sin (a) * 36.0f * s };
            const Point<float> side { mid.x + std::cos (a + pi * 0.5f) * 13.0f * s, mid.y + std::sin (a + pi * 0.5f) * 13.0f * s };
            const Point<float> root { hub.x + std::cos (a) * 6.0f * s, hub.y + std::sin (a) * 6.0f * s };
            Path sail; sail.addTriangle (root, mid, side);
            g.setColour (Colour (0xffece2c8)); g.fillPath (sail);
            g.setColour (Colour (0x55000000)); g.strokePath (sail, juce::PathStrokeType (0.8f));
        }
        g.setColour (Colour (0xff3a2a1c));
        g.fillEllipse (Rectangle<float> (4.0f * s, 4.0f * s).withCentre (hub));
    }

    void bird (juce::Graphics& g, Point<float> p, float s, float flap, bool flying, float dir)
    {
        const auto col = Colour (0xff2b2420);
        if (! flying)
        {
            g.setColour (col);
            g.fillEllipse (Rectangle<float> (7.0f * s, 5.0f * s).withCentre (p));
            g.fillEllipse (Rectangle<float> (3.6f * s, 3.6f * s).withCentre (p.translated (3.2f * s * dir, -2.4f * s)));
            Path beak; beak.addTriangle (p.x + 5.0f * s * dir, p.y - 2.6f * s, p.x + 7.0f * s * dir, p.y - 2.0f * s, p.x + 5.0f * s * dir, p.y - 1.6f * s);
            g.setColour (Colour (0xffd9a23a)); g.fillPath (beak);
            return;
        }
        const float wy = std::sin (flap) * 5.0f * s;
        Path wings;
        wings.startNewSubPath (p.x - 8.0f * s, p.y - wy);
        wings.quadraticTo (p.x - 4.0f * s, p.y - 3.0f * s - wy * 0.3f, p.x, p.y);
        wings.quadraticTo (p.x + 4.0f * s, p.y - 3.0f * s - wy * 0.3f, p.x + 8.0f * s, p.y - wy);
        g.setColour (col);
        g.strokePath (wings, juce::PathStrokeType (juce::jmax (1.2f, 1.6f * s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.fillEllipse (Rectangle<float> (3.0f * s, 2.6f * s).withCentre (p));
    }

    void paintFarm (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        // day / night: falls asleep after a few seconds of silence
        st.silentFor = in.silent ? st.silentFor + st.dt : 0.0f;
        st.night = smooth (st.night, st.silentFor > 2.5f ? 1.0f : 0.0f, st.dt, 1800.0f);
        const float night = st.night;
        const bool sleeping = night > 0.6f;

        // sky
        const auto dayTop = Colour (0xff7fb7d8), dayLow = Colour (0xfff3dfb0);
        const auto nightTop = Colour (0xff0d1530), nightLow = Colour (0xff3a2f55);
        const float horizonY = r.getY() + r.getHeight() * 0.56f;
        if (skyNeedsUpdate (st, r))
        {
            st.sky = gradientImage (st, r.toNearestInt(), dayTop, dayLow, 0.56f);
            st.skyNight = gradientImage (st, r.toNearestInt(), nightTop, nightLow, 0.56f);
        }
        if (night < 0.99f) g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        if (night > 0.01f)
        {
            g.setOpacity (night);
            g.drawImageAt (st.skyNight, (int) r.getX(), (int) r.getY());
            g.setOpacity (1.0f);
        }

        // sun / moon + stars
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.07f;
        const Point<float> orb { r.getX() + r.getWidth() * 0.78f, r.getY() + r.getHeight() * (0.2f + 0.08f * night) };
        if (night < 0.98f)
        {
            g.setColour (Colour (0xffffe08a).withAlpha (1.0f - night));
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (orb));
            g.setColour (Colour (0x40ffe08a).withMultipliedAlpha (1.0f - night));
            g.fillEllipse (Rectangle<float> (R * 3.4f, R * 3.4f).withCentre (orb));
        }
        if (night > 0.02f)
        {
            for (int i = 0; i < 70; ++i)
            {
                const auto x = r.getX() + hash (i * 7) * r.getWidth();
                const auto y = r.getY() + hash (i * 7 + 3) * (horizonY - r.getY()) * 0.9f;
                g.setColour (juce::Colours::white.withAlpha (night * (0.3f + 0.5f * hash (i + 40)) * (0.6f + 0.4f * std::sin ((float) in.seconds * 2.0f + (float) i))));
                g.fillRect (x, y, 1.5f, 1.5f);
            }
            Path moon;
            moon.addEllipse (Rectangle<float> (R * 1.6f, R * 1.6f).withCentre (orb));
            Path cut;
            cut.addEllipse (Rectangle<float> (R * 1.6f, R * 1.6f).withCentre (orb.translated (R * 0.55f, -R * 0.2f)));
            {
                // crescent: the moon, then the sky colour over its shadowed part
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (moon);
                g.setColour (Colour (0xfff3ecd2).withAlpha (night));
                g.fillPath (moon);
                const float k = juce::jlimit (0.0f, 1.0f, (orb.y - r.getY()) / juce::jmax (1.0f, horizonY - r.getY()));
                const auto skyAt = dayTop.interpolatedWith (dayLow, k).interpolatedWith (nightTop.interpolatedWith (nightLow, k), night);
                g.setColour (skyAt);
                g.fillPath (cut);
            }
        }

        // low-poly hills (3D, cached)
        const auto key = r.toNearestInt();
        if (! st.hills.isValid() || st.cachedFor.getWidth() != key.getWidth() || st.cachedFor.getHeight() != key.getHeight())
        {
            st.cachedFor = key;
            makeHills (st, key);
        }
        g.drawImageAt (st.hills, key.getX(), key.getY());

        // windmill on a far hill: its sails turn faster the louder it gets
        {
            const float ms = juce::jmin (r.getHeight() / 270.0f, r.getWidth() / (bg ? 900.0f : 520.0f)) * 0.55f;
            st.millAngle += st.dt * (in.silent ? 0.15f : 0.4f + 5.0f * in.level + 3.0f * in.beat);
            windmill (g, { r.getX() + r.getWidth() * 0.9f, r.getY() + r.getHeight() * 0.6f }, ms, st.millAngle);
        }

        // meadow in front, grass swaying with the music
        const float groundY = r.getY() + r.getHeight() * 0.88f;
        g.setColour (Colour (0xff7b8c3c));
        g.fillRect (r.withTop (groundY - 4.0f));
        {
            Path grass;
            const float sway = std::sin ((float) in.seconds * 2.5f) * 2.0f + in.level * 6.0f;
            for (int i = 0; i < (int) (r.getWidth() / 9.0f); ++i)
            {
                const float x = r.getX() + (float) i * 9.0f + hash (i) * 6.0f;
                const float h = 6.0f + 8.0f * hash (i + 17);
                grass.startNewSubPath (x, groundY + 2.0f);
                grass.quadraticTo (x + sway * 0.4f, groundY - h * 0.5f, x + sway, groundY - h);
            }
            g.setColour (Colour (0xff5f7030));
            g.strokePath (grass, juce::PathStrokeType (1.4f));
        }

        // animals and props scale with the scene
        const float s = juce::jmin (r.getHeight() / 270.0f, r.getWidth() / (bg ? 900.0f : 520.0f));
        const float treeX = r.getX() + r.getWidth() * 0.12f;
        corkOak (g, { treeX, groundY }, s * 1.5f, std::sin ((float) in.seconds * 0.8f) * 3.0f + in.level * 4.0f);
        // the name, on a tile plaque nailed to the cork oak
        tilePlaque (g, Rectangle<float> (96.0f * s, 27.0f * s).withCentre ({ treeX, groundY - 34.0f * s }), "BOI BURRO");

        // the tree's life: birds take off on the big hits, acorns fall on the bass
        {
            const float ts = s * 1.5f;            // the tree's scale (units of the corkOak drawing)
            auto toPx = [&] (float ux, float uy) { return Point<float> (treeX + ux * ts, groundY + uy * ts); };
            if (st.birds.empty())
                for (int i = 0; i < 6; ++i)
                {
                    State::Bird b;
                    b.homeX = -40.0f + 16.0f * (float) i + 6.0f * hash (i + 3);
                    b.homeY = -86.0f - 8.0f * std::sin ((float) i / 5.0f * pi) - 4.0f * hash (i + 9);
                    b.x = b.homeX; b.y = b.homeY; b.phase = hash (i) * 6.0f;
                    st.birds.push_back (b);
                }
            const bool hit = in.beat > 0.95f && st.farmBeat <= 0.95f;
            st.farmBeat = in.beat;
            if (hit && ! in.silent && in.level > 0.45f && in.seconds - st.lastFlight > 6.0)
            {
                st.lastFlight = in.seconds;
                for (auto& b : st.birds)
                    if (b.mode == 0)
                    {
                        b.mode = 1; b.since = in.seconds;
                        b.vx = (st.rng.nextBool() ? 1.0f : -1.0f) * (40.0f + 40.0f * st.rng.nextFloat());
                        b.vy = -(30.0f + 30.0f * st.rng.nextFloat());
                    }
            }
            if (hit && ! in.silent && in.low > 0.55f && st.acorns.size() < 14 && st.rng.nextFloat() < 0.7f)
            {
                State::Acorn a;
                a.x = -40.0f + 80.0f * st.rng.nextFloat();
                a.y = -66.0f;
                st.acorns.push_back (a);
            }
            for (auto& b : st.birds)
            {
                b.phase += st.dt * (b.mode == 0 ? 0.0f : 22.0f);
                if (b.mode == 1)             // flying away
                {
                    b.x += b.vx * st.dt; b.y += b.vy * st.dt;
                    b.vy -= 4.0f * st.dt;
                    if (in.seconds - b.since > 4.5) { b.mode = 2; b.since = in.seconds; }
                }
                else if (b.mode == 2)        // coming back home
                {
                    const float k = juce::jlimit (0.0f, 1.0f, st.dt * 1.4f);
                    b.x += (b.homeX - b.x) * k; b.y += (b.homeY - b.y) * k;
                    if (std::abs (b.x - b.homeX) < 1.0f && std::abs (b.y - b.homeY) < 1.0f) { b.mode = 0; b.x = b.homeX; b.y = b.homeY; }
                }
                const bool flying = b.mode != 0;
                const float dir = flying ? (b.mode == 1 ? (b.vx > 0 ? 1.0f : -1.0f) : (b.homeX > b.x ? 1.0f : -1.0f))
                                         : (std::sin ((float) in.seconds * 0.5f + b.phase) > 0.0f ? 1.0f : -1.0f);
                const float hop = flying ? 0.0f : -std::max (0.0f, std::sin ((float) in.seconds * 9.0f + b.phase)) * 1.5f * in.high;
                bird (g, toPx (b.x, b.y + hop), ts * 0.9f, b.phase, flying, dir);
            }
            for (auto& a : st.acorns)
            {
                if (a.landed < 0.0)
                {
                    a.vy += 260.0f * st.dt;
                    a.y += a.vy * st.dt;
                    if (a.y >= -2.0f)
                    {
                        a.y = -2.0f;
                        if (a.bounces < 1 && a.vy > 40.0f) { a.vy *= -0.35f; ++a.bounces; }
                        else a.landed = in.seconds;
                    }
                }
                const float alpha = a.landed < 0.0 ? 1.0f : juce::jlimit (0.0f, 1.0f, 1.0f - (float) (in.seconds - a.landed - 3.0) / 1.5f);
                const auto p = toPx (a.x, a.y);
                g.setColour (Colour (0xff8a5a2b).withAlpha (alpha));
                g.fillEllipse (Rectangle<float> (3.2f * ts, 4.2f * ts).withCentre (p));
                g.setColour (Colour (0xff4e3a22).withAlpha (alpha));
                g.fillEllipse (Rectangle<float> (3.6f * ts, 1.8f * ts).withCentre (p.translated (0.0f, -1.8f * ts)));
            }
            st.acorns.erase (std::remove_if (st.acorns.begin(), st.acorns.end(),
                                             [&] (const State::Acorn& a) { return a.landed >= 0.0 && in.seconds - a.landed > 4.5; }), st.acorns.end());
        }

        // fence
        {
            g.setColour (Colour (0xff6b4a2b));
            const float fy = groundY - 30.0f * s;
            for (float x = r.getX() + r.getWidth() * 0.25f; x < r.getRight(); x += 46.0f * s)
                g.fillRect (x, fy, 4.0f * s, 30.0f * s);
            g.fillRect (r.getX() + r.getWidth() * 0.25f, fy + 6.0f * s, r.getWidth(), 3.0f * s);
            g.fillRect (r.getX() + r.getWidth() * 0.25f, fy + 17.0f * s, r.getWidth(), 3.0f * s);
        }

        // reactions
        st.nod = smooth (st.nod, sleeping ? 0.9f : in.beat, st.dt, in.beat > st.nod ? 25.0f : 160.0f);
        st.ear = smooth (st.ear, sleeping ? 0.0f : juce::jlimit (0.0f, 1.0f, in.high * 1.6f), st.dt, 40.0f);
        st.tail = std::sin ((float) in.seconds * (2.0f + 6.0f * in.mid));
        if (in.clip && in.seconds - st.brayStart > 1.2) st.brayStart = in.seconds;
        const bool braying = in.seconds - st.brayStart < 1.1;
        st.donkeyJaw = smooth (st.donkeyJaw, braying ? (0.6f + 0.4f * std::abs (std::sin ((float) (in.seconds - st.brayStart) * 18.0f))) : in.mid * 0.25f, st.dt, 30.0f);
        if (! in.silent && in.low > 0.85f && in.beat > 0.9f && in.seconds - st.lastMoo > 6.0) { st.mooStart = in.seconds; st.lastMoo = in.seconds; }
        const bool mooing = in.seconds - st.mooStart < 1.2;

        // donkey (left, facing right) and ox (right, facing left towards the donkey)
        const Point<float> donkeyAt { r.getX() + r.getWidth() * (bg ? 0.36f : 0.32f), groundY + 2.0f };
        const Point<float> oxAt     { r.getX() + r.getWidth() * (bg ? 0.66f : 0.72f), groundY + 4.0f };
        if (characters)
        {
            DonkeyPose dp; dp.ear = st.ear; dp.jaw = st.donkeyJaw; dp.tail = st.tail; dp.sleeping = sleeping;
            drawDonkey (g, juce::AffineTransform::scale (s * 0.92f).translated (donkeyAt), dp);
            OxPose op; op.nod = st.nod; op.tail = std::sin ((float) in.seconds * 1.6f) * 0.7f; op.sleeping = sleeping;
            drawOx (g, juce::AffineTransform::scale (-s, s).translated (oxAt), op);
        }


        // night: blue tint, sleep and fireflies
        if (night > 0.01f)
        {
            g.setColour (Colour (0xff0a1030).withAlpha (0.45f * night));
            g.fillRect (r.withTop (horizonY - r.getHeight() * 0.25f));
            for (int i = 0; i < 18; ++i)
            {
                const float x = r.getX() + r.getWidth() * hash (i * 11) + std::sin ((float) in.seconds * 0.7f + (float) i) * 12.0f;
                const float y = horizonY + (groundY - horizonY) * hash (i * 11 + 2) + std::cos ((float) in.seconds * 0.9f + (float) i) * 8.0f;
                const float glow = night * (0.4f + 0.6f * (0.5f + 0.5f * std::sin ((float) in.seconds * 3.0f + (float) i * 1.7f)));
                g.setColour (Colour (0xfffff39a).withAlpha (0.25f * glow));
                g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
                g.setColour (Colour (0xfffff39a).withAlpha (glow));
                g.fillEllipse (x - 1.5f, y - 1.5f, 3.0f, 3.0f);
            }
            if (sleeping && characters)
                for (int i = 0; i < 3; ++i)
                {
                    const float ph = std::fmod ((float) in.seconds * 0.5f + (float) i / 3.0f, 1.0f);
                    for (auto head : { donkeyAt.translated (60.0f * s, -130.0f * s), oxAt.translated (-100.0f * s, -120.0f * s) })
                    {
                        g.setColour (juce::Colours::white.withAlpha ((1.0f - ph) * night));
                        g.setFont (sans ((10.0f + 10.0f * ph) * s * 1.4f));
                        g.drawText ("z", Rectangle<float> (30.0f * s, 30.0f * s).withCentre (head.translated (ph * 24.0f * s, -ph * 50.0f * s)), juce::Justification::centred, false);
                    }
                }
        }

        // speech bubbles: on clipping the donkey brays and the ox tells it off
        const auto ink = Colour (0xff22180f), paper = Colour (0xfffffbf0);
        auto bubbleFor = [&] (const juce::String& text, Point<float> anchor, Point<float> mouth, double start, double length)
        {
            const float age = (float) (in.seconds - start);
            if (age < 0.0f || age > (float) length) return;
            const float a = juce::jlimit (0.0f, 1.0f, juce::jmin (age / 0.12f, ((float) length - age) / 0.3f));
            const auto f = sans (30.0f * s * 0.55f);
            const float w = suite::textWidth (f, text) + 22.0f * s;
            auto box = Rectangle<float> (w, 30.0f * s).withCentre (anchor);
            box = box.withX (juce::jlimit (r.getX() + 4.0f, juce::jmax (r.getX() + 4.0f, r.getRight() - w - 4.0f), box.getX()));
            speechBubble (g, box, mouth, text, paper, ink, a);
        };
        if (characters)
        {
            const auto io      = juce::String (juce::CharPointer_UTF8 ("I-\xc3\x93! I-\xc3\x93!"));
            const auto inchado = juce::String (juce::CharPointer_UTF8 ("T\xc3\x81S TODO INCHADO!"));
            bubbleFor (io, donkeyAt.translated (30.0f * s, -175.0f * s), donkeyAt.translated (64.0f * s, -112.0f * s), st.brayStart, 1.1);
            bubbleFor (inchado, oxAt.translated (-90.0f * s, -205.0f * s), oxAt.translated (-100.0f * s, -100.0f * s), st.brayStart + 0.45, 2.0);
            if (mooing && ! (in.seconds - st.brayStart < 2.5))
                bubbleFor ("MUUU!", oxAt.translated (-110.0f * s, -195.0f * s), oxAt.translated (-100.0f * s, -100.0f * s), st.mooStart, 1.2);
        }
        juce::ignoreUnused (t);
    }
} // namespace

//==============================================================================
void paint (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t, const Input& in, State& st, int kind, bool asBackground, bool characters)
{
    st.dt = st.lastSeconds > 0.0 ? (float) juce::jlimit (0.0, 0.2, in.seconds - st.lastSeconds) : 0.016f;
    st.lastSeconds = in.seconds;

    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (area.toNearestInt());
    switch (kind)
    {
        case comic:      paintComic (g, area, t, in, st, asBackground, characters); break;
        case fighter:    paintFighter (g, area, t, in, st, asBackground, characters); break;
        case dolphin:    paintDolphinSea (g, area, t, in, st, asBackground, characters); break;
        case farm:       paintFarm (g, area, t, in, st, asBackground, characters); break;
        case hyperdrive:
        default:         paintHyperdrive (g, area, t, in, st, asBackground, characters); break;
    }
}

} // namespace suite::scene
