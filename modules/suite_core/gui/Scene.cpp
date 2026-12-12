#include <complex>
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
        g.setFont (comicFont (box.getHeight() * 0.62f));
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
        int glowRows = 8;               // nearest rows that get a glow (strokes are the expensive part)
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
            for (int k = -30; k <= 30; ++k)
            {
                grid.startNewSubPath (project ((float) k * colStep, 0.0f, zFar));
                grid.lineTo (project ((float) k * colStep, 0.0f, 400.0f));
            }
            const float frac = st.scroll / spacing;
            for (int k = 1; k < 13; ++k)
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
            if (i < L.glowRows || pulse > 0.05f)       // glow on the nearest rows and on the beat wave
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

    /** The fighter's world, upright (sky, music terrain, pitch ladder); the caller rotates it. */
    void renderFighterWorld (juce::Graphics& g, Rectangle<float> r, const Input& in, State& st, const Theme& t,
                             float horizon, Point<float> centre, float ext, bool bg)
    {
        const auto hud = t[Role::beam], amber = t[Role::beamAlt];
        const auto scr = t[Role::screen];

            // night-vision sky
            g.setColour (scr.darker (0.3f));
            g.fillRect (r.expanded (ext));
            g.setGradientFill (juce::ColourGradient (hud.withAlpha (0.0f), 0.0f, centre.y - r.getHeight() * 0.35f, hud.withAlpha (0.16f), 0.0f, centre.y, false));
            g.fillRect (Rectangle<float> (r.getX() - ext, centre.y - r.getHeight() * 0.35f, r.getWidth() + 2.0f * ext, r.getHeight() * 0.35f));

            TerrainLook L;
            L.line = hud; L.hot = amber; L.pulse = juce::Colours::white.interpolatedWith (hud, 0.3f);
            L.ground = scr.interpolatedWith (hud, 0.06f);
            L.haze = hud.withMultipliedBrightness (0.5f);
            L.camH = 5.0f; L.horizon = horizon; L.halfWidth = 24.0f; L.heightScale = 1.6f; L.speed = 1.7f; L.valley = 0.16f;
            L.numRows = 30; L.glowRows = 4;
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
                if (std::abs (k) <= 2)        // numbers on the inner rungs only (text is costly in the scaled layer)
                    hudText (g, juce::String (std::abs (k) * 5), Rectangle<float> (26.0f, 12.0f).withCentre ({ centre.x - w * 1.85f, y }), col, 9.0f, juce::Justification::centred);
            }
            }

    void paintFighter (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto hud = t[Role::beam], amber = t[Role::beamAlt], warn = t[Role::bad];
        const auto scr = t[Role::screen];

        // flight: bank with the stereo balance (and a slow weave), the nose pulls up on the beats
        const float t0 = (float) in.seconds;
        const float rollTarget = juce::jlimit (-0.4f, 0.4f, in.balance * 0.9f + std::sin (t0 * 0.23f) * 0.14f + std::sin (t0 * 0.71f) * 0.05f);
        st.roll = smooth (st.roll, rollTarget, st.dt, 500.0f);
        st.pitch = smooth (st.pitch, in.beat * 0.06f + in.level * 0.02f, st.dt, in.beat > st.pitch ? 60.0f : 260.0f);
        const float horizon = 0.46f + st.pitch;
        const Point<float> centre { r.getCentreX(), r.getY() + r.getHeight() * horizon };
        const float ext = juce::jmax (r.getWidth(), r.getHeight()) * 0.22f;

        {
            // the world is drawn upright into a layer, then the layer is rotated once:
            // much cheaper than rotating every shape
            // (at 2/3 resolution: the night-vision picture is soft anyway, the HUD on top stays sharp)
            constexpr float k = 0.66f;
            const auto layerArea = r.expanded (ext).toNearestInt();
            const int lw = juce::jmax (1, juce::roundToInt ((float) layerArea.getWidth() * k)), lh = juce::jmax (1, juce::roundToInt ((float) layerArea.getHeight() * k));
            if (st.layer.getWidth() != lw || st.layer.getHeight() != lh)
                st.layer = juce::Image (juce::Image::RGB, lw, lh, false, juce::SoftwareImageType());
            {
                juce::Graphics lg (st.layer);
                lg.addTransform (juce::AffineTransform::translation (-layerArea.getPosition().toFloat()).scaled (k));
                renderFighterWorld (lg, r, in, st, t, horizon, centre, ext, bg);
            }

            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (r.toNearestInt());
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImageTransformed (st.layer, juce::AffineTransform::scale (1.0f / k)
                                                  .translated (layerArea.getPosition().toFloat())
                                                  .rotated (st.roll, centre.x, centre.y));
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
                const auto f = comicFont (juce::jmax (12.0f, box.getHeight() * 0.28f));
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
            g.setFont (comicFont (H * 0.1f));
            g.setColour (ink);
            g.drawText ("...", Rectangle<float> (H * 0.3f, H * 0.12f).withCentre (cloudC.translated (0.0f, -H * 0.02f)), juce::Justification::centred, false);
            for (int i = 0; i < 3; ++i)            // Z z z drifting up
            {
                const float ph = std::fmod ((float) in.seconds * 0.35f + (float) i / 3.0f, 1.0f);
                g.setColour (ink.withAlpha (1.0f - ph));
                g.setFont (comicFont (H * (0.06f + 0.06f * ph)));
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
            extrudedText (g, text, Rectangle<float> (size * 2.6f, size * 1.1f).withCentre (pos), comicFont (size * 0.78f),
                          krak ? yellow : red, ink, ink, juce::jmax (2.0f, size * 0.08f), { 1.0f, 1.0f });
        }

        // caption box
        if (! bg)
        {
            const auto caption = in.silent ? juce::String ("LATER THAT NIGHT...") : juce::String ("MEANWHILE, IN THE MIX...");
            const auto f = comicFont (juce::jlimit (12.0f, 22.0f, r.getHeight() * 0.075f));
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
    struct OxPose { float nod = 0, tail = 0, walk = 0, stride = 0; bool sleeping = false; };
    struct DonkeyPose { float ear = 0, jaw = 0, tail = 0, walk = 0, stride = 0; bool sleeping = false; };

    void fillStroke (juce::Graphics& g, const Path& p, Colour fill, Colour line, float w)
    {
        g.setColour (fill);
        g.fillPath (p);
        if (w > 0.0f) { g.setColour (line); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
    }

    /** One leg (and its hoof) swinging around the hip: `stride` 0 = standing still. */
    void drawLeg (juce::Graphics& g, juce::AffineTransform xf, float x, float top, float w, float h, float hoofH,
                  float angle, Colour fill, Colour line, float lw)
    {
        const auto swing = juce::AffineTransform::rotation (angle, x + w * 0.5f, top).followedBy (xf);
        Path leg; leg.addRoundedRectangle (x, top, w, h, w * 0.3f);
        leg.applyTransform (swing);
        fillStroke (g, leg, fill, line, lw);
        Path hoof; hoof.addRectangle (x, top + h + 4.0f - hoofH, w, hoofH);
        hoof.applyTransform (swing);
        fillStroke (g, hoof, Colour (0xff2a211c), line, lw);
    }

    /** Ox facing right, feet at the origin, ~150 units tall.  Wide lyre horns and a painted yoke. */
    void drawOx (juce::Graphics& g, juce::AffineTransform xf, const OxPose& pose)
    {
        const auto line = Colour (0xff2b1a10);
        const auto hide = Colour (0xff9a6234), hideDark = Colour (0xff7a4a26), belly = Colour (0xffc28a55);
        const auto horn = Colour (0xfff1e4c8), muzzle = Colour (0xffe8b89a);
        const float lw = 2.2f;
        auto T = [&] (Path p) { p.applyTransform (xf); return p; };

        // far legs (walking: diagonal pairs swing together)
        const float swingA = pose.stride * std::sin (pose.walk), swingB = -swingA;
        drawLeg (g, xf, -50.0f, -52.0f, 12.0f, 48.0f, 6.0f, swingB, hideDark, line, lw);
        drawLeg (g, xf,  36.0f, -52.0f, 12.0f, 48.0f, 6.0f, swingA, hideDark, line, lw);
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
        drawLeg (g, xf, -64.0f, -54.0f, 14.0f, 50.0f, 6.0f, swingA, hide, line, lw);
        drawLeg (g, xf,  22.0f, -54.0f, 14.0f, 50.0f, 6.0f, swingB, hide, line, lw);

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

        const float swingA = pose.stride * std::sin (pose.walk), swingB = -swingA;
        drawLeg (g, xf, -40.0f, -46.0f, 9.0f, 42.0f, 5.0f, swingB, coatDark, line, lw);
        drawLeg (g, xf,  26.0f, -46.0f, 9.0f, 42.0f, 5.0f, swingA, coatDark, line, lw);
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
        drawLeg (g, xf, -50.0f, -48.0f, 10.0f, 44.0f, 5.0f, swingA, coat, line, lw);
        drawLeg (g, xf,  14.0f, -48.0f, 10.0f, 44.0f, 5.0f, swingB, coat, line, lw);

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

    void bird (juce::Graphics& g, Point<float> p, float s, float flap, bool flying, float dir, Colour col = Colour (0xff2b2420))
    {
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

    /** Where things stand in the farm scene (shared with Roam, so animals leave and come back exactly). */
    struct FarmLayout
    {
        float s = 1, groundY = 0, treeX = 0;
        Point<float> donkeyAt, oxAt;
        Point<float> tree (float ux, float uy) const   { return { treeX + ux * s * 1.5f, groundY + uy * s * 1.5f }; }
    };

    FarmLayout farmLayout (Rectangle<float> r, bool bg)
    {
        FarmLayout L;
        L.groundY = r.getY() + r.getHeight() * 0.88f;
        L.s = juce::jmin (r.getHeight() / 270.0f, r.getWidth() / (bg ? 900.0f : 520.0f));
        L.treeX = r.getX() + r.getWidth() * 0.12f;
        L.donkeyAt = { r.getX() + r.getWidth() * (bg ? 0.36f : 0.32f), L.groundY + 2.0f };
        L.oxAt     = { r.getX() + r.getWidth() * (bg ? 0.66f : 0.72f), L.groundY + 4.0f };
        return L;
    }

    juce::String utf8 (const char* s)   { return juce::String (juce::CharPointer_UTF8 (s)); }

    /** The things they say to each other now and then: (speaker is the ox, text) pairs. */
    const std::vector<std::vector<std::pair<bool, juce::String>>>& farmDialogues()
    {
        static const std::vector<std::vector<std::pair<bool, juce::String>>> d {
            { { false, utf8 ("OLHA A\xc3\x8d OH BOI!") },  { true,  "OH BURRO!" } },
            { { true,  utf8 ("OLHA A\xc3\x8d OH BURRO!") }, { false, "OH BOI!" } },
            { { false, utf8 ("D\xc3\x81 PA TODOS?") },      { true,  "OH BOI BURRO..." } },
            { { true,  "OH BOI BURRO!" },                    { false, "OH BURRO BOI!" } },
            { { true,  utf8 ("D\xc3\x81 PA TODOS?") },      { false, utf8 ("OLHA A\xc3\x8d OH BOI!") } },
            { { false, "OH BURRO BOI!" },                    { true,  "OH BURRO!" } },
            { { true,  "OH BOI!" },                          { false, "OH BURRO!" } },
        };
        return d;
    }

    /** Everything being said at `now`: the chat, the bray + scolding on clips, the moo. */
    std::vector<Roam::Line> farmLines (const State& st, double now)
    {
        std::vector<Roam::Line> out;
        auto add = [&] (bool ox, const juce::String& text, double start, double length)
        {
            if (now >= start && now <= start + length) out.push_back ({ ox, text, start, length });
        };
        // clipping: the donkey brays, the ox tells it off
        add (false, utf8 ("I-\xc3\x93! I-\xc3\x93!"), st.brayStart, 1.1);
        add (true, st.scold % 2 == 0 ? utf8 ("T\xc3\x81S TODO INCHADO!") : utf8 ("OLHA A\xc3\x8d O BARULHO OH EST\xc3\x9aPIDO!"),
             st.brayStart + 0.45, 2.2);
        const bool clipTalk = now - st.brayStart < 2.8;
        if (! clipTalk && now - st.mooStart < 1.2) add (true, "MUUU!", st.mooStart, 1.2);
        const auto& d = farmDialogues();
        if (! clipTalk && st.chatDialog >= 0 && st.chatDialog < (int) d.size())
            for (size_t k = 0; k < d[(size_t) st.chatDialog].size(); ++k)
                add (d[(size_t) st.chatDialog][k].first, d[(size_t) st.chatDialog][k].second, st.chatStart + 1.6 * (double) k, 2.0);
        return out;
    }

    void paintFarm (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto L = farmLayout (r, bg);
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
        const float groundY = L.groundY;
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
        const float s = L.s;
        const float treeX = L.treeX;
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
                if (b.mode == 3) continue;   // out flying over the other windows (Roam)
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
        if (in.clip && in.seconds - st.brayStart > 1.2)
        {
            if (in.seconds - st.brayStart > 2.8) ++st.scold;     // a new fit of clipping: the other telling-off
            st.brayStart = in.seconds;
        }
        const bool braying = in.seconds - st.brayStart < 1.1;
        st.donkeyJaw = smooth (st.donkeyJaw, braying ? (0.6f + 0.4f * std::abs (std::sin ((float) (in.seconds - st.brayStart) * 18.0f))) : in.mid * 0.25f, st.dt, 30.0f);
        if (! in.silent && in.low > 0.85f && in.beat > 0.9f && in.seconds - st.lastMoo > 6.0) { st.mooStart = in.seconds; st.lastMoo = in.seconds; }
        // now and then they talk to each other
        if (st.nextChat <= 0.0) st.nextChat = in.seconds + 3.0 + 3.0 * st.rng.nextFloat();
        if (! in.silent && ! sleeping && in.seconds >= st.nextChat && in.seconds - st.brayStart > 3.0 && in.seconds - st.mooStart > 1.5)
        {
            const int n = (int) farmDialogues().size();
            int next = st.rng.nextInt (n);
            if (next == st.chatDialog) next = (next + 1) % n;
            st.chatDialog = next;
            st.chatStart = in.seconds;
            st.nextChat = in.seconds + 8.0 + 7.0 * st.rng.nextFloat();
        }

        // donkey (left, facing right) and ox (right, facing left towards the donkey)
        const Point<float> donkeyAt = L.donkeyAt, oxAt = L.oxAt;
        const bool donkeyHere = characters && ! st.donkeyAway, oxHere = characters && ! st.oxAway;
        if (donkeyHere)
        {
            DonkeyPose dp; dp.ear = st.ear; dp.jaw = st.donkeyJaw; dp.tail = st.tail; dp.sleeping = sleeping;
            drawDonkey (g, juce::AffineTransform::scale (s * 0.92f).translated (donkeyAt), dp);
        }
        if (oxHere)
        {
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
                    std::vector<Point<float>> heads;
                    if (donkeyHere) heads.push_back (donkeyAt.translated (60.0f * s, -130.0f * s));
                    if (oxHere)     heads.push_back (oxAt.translated (-100.0f * s, -120.0f * s));
                    for (auto head : heads)
                    {
                        g.setColour (juce::Colours::white.withAlpha ((1.0f - ph) * night));
                        g.setFont (sans ((10.0f + 10.0f * ph) * s * 1.4f));
                        g.drawText ("z", Rectangle<float> (30.0f * s, 30.0f * s).withCentre (head.translated (ph * 24.0f * s, -ph * 50.0f * s)), juce::Justification::centred, false);
                    }
                }
        }

        // speech bubbles: the chat, the bray + telling-off on clips, the moo
        const auto ink = Colour (0xff22180f), paper = Colour (0xfffffbf0);
        if (characters)
            for (auto& line : farmLines (st, in.seconds))
            {
                if (line.ox ? ! oxHere : ! donkeyHere) continue;        // out visiting: Roam draws it
                const float age = (float) (in.seconds - line.start);
                const float a = juce::jlimit (0.0f, 1.0f, juce::jmin (age / 0.12f, ((float) line.length - age) / 0.3f));
                // never smaller than readable, even in a small Art window; long lines shrink to fit the width
                const float pad = juce::jmax (10.0f, 22.0f * s);
                auto f = comicFont (juce::jmax (13.0f, 30.0f * s * 0.62f));
                float w = suite::textWidth (f, line.text) + pad;
                if (w > r.getWidth() - 8.0f)
                {
                    f = f.withHeight (juce::jmax (10.0f, f.getHeight() * (r.getWidth() - 8.0f - pad) / (w - pad)));
                    w = juce::jmin (r.getWidth() - 8.0f, suite::textWidth (f, line.text) + pad);
                }
                const auto anchor = line.ox ? oxAt.translated (-90.0f * s, -205.0f * s) : donkeyAt.translated (30.0f * s, -175.0f * s);
                const auto mouth  = line.ox ? oxAt.translated (-100.0f * s, -100.0f * s) : donkeyAt.translated (64.0f * s, -112.0f * s);
                auto box = Rectangle<float> (w, juce::jmax (f.getHeight() + 8.0f, 22.0f * s)).withCentre (anchor);
                box = box.withX (juce::jlimit (r.getX() + 4.0f, juce::jmax (r.getX() + 4.0f, r.getRight() - w - 4.0f), box.getX()))
                         .withY (juce::jmax (r.getY() + 4.0f, box.getY()));
                speechBubble (g, box, mouth, line.text, paper, ink, a);
            }
        juce::ignoreUnused (t);
    }
    //==========================================================================
    //  6  LIGHT TOWERS: translucent blue towers in a dark void (a late-90s console boot)
    //==========================================================================
    void paintTowers (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto deep = t[Role::screen].interpolatedWith (Colour (0xff020617), 0.5f);
        const auto glowC = t[Role::beam], alt = t[Role::beamAlt];
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), deep, deep.interpolatedWith (glowC, 0.18f), 1.0f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());

        st.spin += st.dt * (0.07f + 0.15f * in.level);
        const float R = 12.5f, a = st.spin;
        r3d::Camera cam;
        cam.view = r;
        cam.eye = { R * std::sin (a), 5.5f, -R * std::cos (a) };
        cam.yaw = std::atan2 (-cam.eye.x, -cam.eye.z);
        cam.pitch = 0.3f;                    // looking down at the towers
        cam.focal = 1.35f;
        cam.horizon = 0.56f;

        // 6 x 6 towers; the middle ones follow the bass, the outer ones the highs
        constexpr int n = 6;
        std::vector<r3d::Tri> tris;
        tris.reserve (n * n * 10);
        auto colFor = [&] (float k, float alpha) { return glowC.interpolatedWith (alt, k).withAlpha (alpha); };
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
            {
                const float cx = ((float) i - (n - 1) * 0.5f) * 2.2f, cz = ((float) j - (n - 1) * 0.5f) * 2.2f;
                const float dist = std::hypot (cx, cz) / 8.0f;
                const int b = juce::jlimit (0, 23, (int) (dist * 23.0f));
                auto& h = st.towerH[(size_t) ((i * n + j) % 24)];
                const float target = 1.0f + 2.2f * hash (i * 7 + j) + 7.0f * in.bands[(size_t) b] * (1.0f - 0.3f * dist);
                h = smooth (h, (i * n + j) < 24 ? target : target, st.dt, target > h ? 60.0f : 300.0f);
                const float height = (i * n + j) < 24 ? h : target;
                const float w = 0.55f;
                const r3d::V3 p0 { cx - w, 0, cz - w }, p1 { cx + w, 0, cz - w }, p2 { cx + w, 0, cz + w }, p3 { cx - w, 0, cz + w };
                const r3d::V3 q0 { cx - w, height, cz - w }, q1 { cx + w, height, cz - w }, q2 { cx + w, height, cz + w }, q3 { cx - w, height, cz + w };
                const auto side = colFor (dist, 0.38f), top = juce::Colours::white.interpolatedWith (glowC, 0.35f).withAlpha (0.85f);
                // only the sides that face the camera (half the triangles)
                const auto toEye = cam.eye - r3d::V3 { cx, height * 0.5f, cz };
                if (toEye.z < 0.0f) { tris.push_back ({ p0, p1, q1, side }); tris.push_back ({ p0, q1, q0, side }); }   // -z face
                if (toEye.x > 0.0f) { tris.push_back ({ p1, p2, q2, side }); tris.push_back ({ p1, q2, q1, side }); }   // +x face
                if (toEye.z > 0.0f) { tris.push_back ({ p2, p3, q3, side }); tris.push_back ({ p2, q3, q2, side }); }   // +z face
                if (toEye.x < 0.0f) { tris.push_back ({ p3, p0, q0, side }); tris.push_back ({ p3, q0, q3, side }); }   // -x face
                tris.push_back ({ q0, q1, q2, top });  tris.push_back ({ q0, q2, q3, top });
            }
        // floor glow
        g.setGradientFill (juce::ColourGradient (glowC.withAlpha (0.18f), r.getCentreX(), r.getY() + r.getHeight() * 0.62f,
                                                 glowC.withAlpha (0.0f), r.getX(), r.getBottom(), true));
        g.fillRect (r);
        r3d::Light light;
        light.direction = { 0.3f, 1.0f, -0.5f };
        light.ambient = 0.7f;
        r3d::drawTriangles (g, cam, tris, light, glowC.withAlpha (0.25f), 0.6f);

        // motes of light drifting up
        for (int i = 0; i < 50; ++i)
        {
            const float ph = std::fmod ((float) in.seconds * (0.04f + 0.05f * hash (i)) + hash (i + 9), 1.0f);
            const float x = r.getX() + r.getWidth() * hash (i * 3);
            const float y = r.getBottom() - ph * r.getHeight();
            const float sz = 1.2f + 2.0f * hash (i * 5) + 2.0f * in.high;
            g.setColour (juce::Colours::white.withAlpha (0.6f * std::sin (ph * pi)));
            g.fillEllipse (x - sz * 0.5f, y - sz * 0.5f, sz, sz);
        }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  7  AURORA: northern lights over icy peaks
    //==========================================================================
    void paintAurora (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), Colour (0xff030814), Colour (0xff0d2240), 1.0f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        for (int i = 0; i < 110; ++i)
        {
            const auto x = r.getX() + hash (i * 5) * r.getWidth(), y = r.getY() + hash (i * 5 + 1) * r.getHeight() * 0.7f;
            g.setColour (juce::Colours::white.withAlpha (0.25f + 0.5f * hash (i) * (0.7f + 0.3f * std::sin ((float) in.seconds * 2.0f + (float) i))));
            g.fillRect (x, y, 1.3f, 1.3f);
        }
        // three curtains: low / mid / high bands, waving
        const Colour cols[] = { Colour (0xff3dff9a), Colour (0xff35d6e8), Colour (0xffb06cff) };
        const float energy[] = { in.low, in.mid, in.high };
        st.spin += st.dt * (0.2f + 0.6f * in.level);
        for (int k = 0; k < 3; ++k)
        {
            const float e = 0.25f + 0.75f * energy[k];
            const float baseY = r.getY() + r.getHeight() * (0.22f + 0.1f * (float) k);
            Path top, curtain;
            const int steps = 48;
            std::vector<Point<float>> upper;
            for (int i = 0; i <= steps; ++i)
            {
                const float u = (float) i / (float) steps;
                const float x = r.getX() + u * r.getWidth();
                const int b = juce::jlimit (0, 23, (int) (u * 23.0f));
                const float y = baseY + std::sin (u * 6.0f + st.spin * (1.0f + 0.3f * (float) k) + (float) k) * r.getHeight() * 0.06f
                                      + std::sin (u * 17.0f - st.spin * 1.7f) * r.getHeight() * 0.02f
                                      - in.bands[(size_t) b] * r.getHeight() * 0.08f;
                upper.push_back ({ x, y });
            }
            const float len = r.getHeight() * (0.18f + 0.2f * e);
            curtain.startNewSubPath (upper.front());
            for (auto& p : upper) curtain.lineTo (p);
            for (auto it = upper.rbegin(); it != upper.rend(); ++it) curtain.lineTo (it->translated (0.0f, len));
            curtain.closeSubPath();
            g.setGradientFill (juce::ColourGradient (cols[k].withAlpha (0.55f * e), 0.0f, baseY - r.getHeight() * 0.05f,
                                                     cols[k].withAlpha (0.0f), 0.0f, baseY + len, false));
            g.fillPath (curtain);
            // vertical rays
            for (size_t i = 0; i < upper.size(); i += 2)
            {
                const float flick = 0.5f + 0.5f * std::sin ((float) in.seconds * 3.0f + (float) i * 1.3f + (float) k);
                g.setColour (cols[k].withAlpha (0.12f * e * flick));
                g.fillRect (upper[i].x, upper[i].y, 2.0f, len * (0.6f + 0.4f * flick));
            }
        }
        // icy mountains: far (blue) and near (white)
        for (int layer = 0; layer < 2; ++layer)
        {
            Path m;
            const float base = r.getY() + r.getHeight() * (layer == 0 ? 0.72f : 0.82f);
            m.startNewSubPath (r.getX(), r.getBottom());
            for (int i = 0; i <= 12; ++i)
            {
                const float x = r.getX() + r.getWidth() * (float) i / 12.0f;
                const float peak = (i % 2 == 0 ? 0.16f : 0.04f) * (0.6f + 0.8f * hash (i * 3 + layer * 17));
                m.lineTo (x, base - r.getHeight() * peak);
            }
            m.lineTo (r.getRight(), r.getBottom());
            m.closeSubPath();
            g.setColour (layer == 0 ? Colour (0xff1d3557) : Colour (0xffdbe9f6));
            g.fillPath (m);
            if (layer == 1)
            {
                g.setColour (Colour (0xff9fb8d4));
                g.strokePath (m, juce::PathStrokeType (1.0f));
            }
        }
        juce::ignoreUnused (t, bg);
    }

    //==========================================================================
    //  8  LISSAJOUS: the stereo signal drawn on a phosphor CRT
    //==========================================================================
    void paintLissajous (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto scr = t[Role::screen], beam = t[Role::beam], grid = t[Role::grid];
        g.setColour (scr.darker (0.3f));
        g.fillRect (r);
        const auto c = r.getCentre();
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.42f;
        // graticule
        g.setColour (grid);
        for (int i = -4; i <= 4; ++i)
        {
            g.fillRect (c.x + (float) i * R / 4.0f, c.y - R, 1.0f, R * 2.0f);
            g.fillRect (c.x - R, c.y + (float) i * R / 4.0f, R * 2.0f, 1.0f);
        }
        g.setColour (grid.brighter (0.4f));
        g.drawRect (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c), 1.0f);

        Path figure;
        const bool haveSignal = ! in.silent && std::any_of (in.left.begin(), in.left.end(), [] (float v) { return std::abs (v) > 0.01f; });
        st.spin += st.dt * 0.6f;
        for (int i = 0; i < 128; ++i)
        {
            Point<float> p;
            if (haveSignal)
                p = { c.x + in.left[(size_t) i] * R * 0.95f, c.y - in.right[(size_t) i] * R * 0.95f };
            else
            {
                // no sound: a slowly turning 3:2 figure, like a test generator
                const float u = (float) i / 127.0f * 2.0f * pi;
                p = { c.x + std::sin (3.0f * u + st.spin) * R * 0.7f, c.y - std::sin (2.0f * u) * R * 0.7f };
            }
            if (i == 0) figure.startNewSubPath (p); else figure.lineTo (p);
        }
        if (! haveSignal) figure.closeSubPath();
        st.trails.push_back (figure);
        while (st.trails.size() > 7) st.trails.erase (st.trails.begin());
        for (size_t i = 0; i < st.trails.size(); ++i)
        {
            const float age = (float) (st.trails.size() - 1 - i) / 7.0f;
            g.setColour (beam.withAlpha (0.08f * (1.0f - age)));
            g.strokePath (st.trails[i], juce::PathStrokeType (4.0f, juce::PathStrokeType::curved));
            g.setColour (beam.withAlpha (0.65f * (1.0f - age) * (1.0f - age)));
            g.strokePath (st.trails[i], juce::PathStrokeType (1.3f, juce::PathStrokeType::curved));
        }
        // phosphor bloom and the instrument legend
        g.setGradientFill (juce::ColourGradient (beam.withAlpha (0.06f + 0.08f * in.level), c.x, c.y, beam.withAlpha (0.0f), c.x + R * 1.2f, c.y, true));
        g.fillEllipse (Rectangle<float> (R * 2.4f, R * 2.4f).withCentre (c));
        g.setFont (mono (9.5f));
        g.setColour (t[Role::screenText].withAlpha (0.7f));
        g.drawText (haveSignal ? "CH1 L   CH2 R   X-Y" : "CAL 3:2   X-Y", r.reduced (10.0f).removeFromBottom (14.0f), juce::Justification::bottomLeft, false);
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  9  MACHINE ROOM: gears, a piston on the bass, a gauge, sparks
    //==========================================================================
    Path gearPath (Point<float> c, float radius, int teeth, float angle)
    {
        Path p;
        for (int i = 0; i < teeth * 4; ++i)
        {
            const float a = angle + (float) i / (float) (teeth * 4) * 2.0f * pi;
            const float rr = (i % 4 < 2) ? radius : radius * 0.82f;
            const Point<float> q { c.x + std::cos (a) * rr, c.y + std::sin (a) * rr };
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        p.closeSubPath();
        p.addEllipse (Rectangle<float> (radius * 0.5f, radius * 0.5f).withCentre (c));
        p.setUsingNonZeroWinding (false);
        return p;
    }

    void paintMachine (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto metal = t[Role::chassis].brighter (0.15f), dark = t[Role::chassis].darker (0.4f);
        const auto accent = t[Role::accent], beam = t[Role::beam];
        g.setColour (dark);
        g.fillRect (r);
        // riveted plates
        g.setColour (metal.withAlpha (0.35f));
        for (float y = r.getY(); y < r.getBottom(); y += 60.0f)
            g.fillRect (r.getX(), y, r.getWidth(), 1.5f);
        g.setColour (metal.withAlpha (0.6f));
        for (float y = r.getY() + 8.0f; y < r.getBottom(); y += 60.0f)
            for (float x = r.getX() + 10.0f; x < r.getRight(); x += 48.0f)
                g.fillEllipse (x, y, 3.5f, 3.5f);

        const float u = juce::jmin (r.getWidth(), r.getHeight());
        st.gear += st.dt * (0.4f + 4.0f * in.level + 3.0f * in.beat);
        const Point<float> g1 { r.getX() + r.getWidth() * 0.28f, r.getY() + r.getHeight() * 0.42f };
        const float r1 = u * 0.22f, r2 = u * 0.14f, r3 = u * 0.1f;
        const Point<float> g2 { g1.x + r1 + r2 * 0.75f, g1.y - r2 * 0.4f };
        const Point<float> g3 { g1.x - r1 * 0.3f, g1.y + r1 + r3 * 0.8f };
        auto drawGear = [&] (Point<float> c, float rr, int teeth, float ang, Colour col)
        {
            const auto p = gearPath (c, rr, teeth, ang);
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillPath (p, juce::AffineTransform::translation (4.0f, 5.0f));
            g.setColour (col);
            g.fillPath (p);
            g.setColour (col.brighter (0.4f));
            g.strokePath (p, juce::PathStrokeType (1.2f));
        };
        drawGear (g1, r1, 14, st.gear, metal);
        drawGear (g2, r2, 9, -st.gear * (r1 / r2) + 0.2f, metal.darker (0.1f));
        drawGear (g3, r3, 7, -st.gear * (r1 / r3), accent.withSaturation (0.5f).withBrightness (0.55f));

        // piston: pumps with the bass
        st.piston = smooth (st.piston, in.low, st.dt, in.low > st.piston ? 25.0f : 140.0f);
        const auto cyl = Rectangle<float> (u * 0.16f, r.getHeight() * 0.42f).withPosition (r.getX() + r.getWidth() * 0.66f, r.getY() + r.getHeight() * 0.18f);
        g.setColour (metal.darker (0.2f));
        g.fillRect (cyl);
        g.setColour (metal.brighter (0.3f));
        g.drawRect (cyl, 2.0f);
        const float stroke = cyl.getHeight() * (0.2f + 0.6f * st.piston);
        const auto head = Rectangle<float> (cyl.getWidth() * 0.9f, cyl.getHeight() * 0.18f).withCentre ({ cyl.getCentreX(), cyl.getY() + stroke });
        g.setColour (metal.brighter (0.2f));
        g.fillRect (cyl.getCentreX() - cyl.getWidth() * 0.12f, head.getCentreY(), cyl.getWidth() * 0.24f, r.getBottom() - head.getCentreY());
        g.setColour (accent.withBrightness (0.7f));
        g.fillRect (head);
        // sparks on the hits
        const bool hit = in.beat > 0.95f && st.lastBeat <= 0.95f;
        st.lastBeat = in.beat;
        if (hit && ! in.silent)
            for (int i = 0; i < 14; ++i)
                st.sparks.push_back ({ head.getRight(), head.getCentreY(), 60.0f + 160.0f * st.rng.nextFloat(), -80.0f - 160.0f * st.rng.nextFloat(), in.seconds });
        for (auto& sp : st.sparks)
        {
            const float age = (float) (in.seconds - sp.start);
            const float x = sp.x + sp.vx * age, y = sp.y + sp.vy * age + 300.0f * age * age;
            g.setColour (Colour (0xffffd27a).withAlpha (juce::jlimit (0.0f, 1.0f, 1.0f - age / 0.7f)));
            g.drawLine (x, y, x - sp.vx * 0.02f, y - (sp.vy + 600.0f * age) * 0.02f, 1.6f);
        }
        st.sparks.erase (std::remove_if (st.sparks.begin(), st.sparks.end(), [&] (const State::Spark& sp) { return in.seconds - sp.start > 0.7; }), st.sparks.end());

        // pressure gauge: the level
        st.gauge = smooth (st.gauge, in.level, st.dt, 120.0f);
        const Point<float> gc { r.getX() + r.getWidth() * 0.86f, r.getY() + r.getHeight() * 0.74f };
        const float gr = u * 0.12f;
        g.setColour (Colour (0xffe9e4d4)); g.fillEllipse (Rectangle<float> (gr * 2.0f, gr * 2.0f).withCentre (gc));
        g.setColour (metal.darker (0.3f)); g.drawEllipse (Rectangle<float> (gr * 2.0f, gr * 2.0f).withCentre (gc), 4.0f);
        Path redZone; redZone.addCentredArc (gc.x, gc.y, gr * 0.8f, gr * 0.8f, 0.0f, 1.3f, 2.2f, true);
        g.setColour (Colour (0xffd23a2a)); g.strokePath (redZone, juce::PathStrokeType (gr * 0.12f));
        const float na = -2.2f + 4.4f * st.gauge;
        g.setColour (Colour (0xff1a1a1a));
        g.drawLine (gc.x, gc.y, gc.x + std::sin (na) * gr * 0.85f, gc.y - std::cos (na) * gr * 0.85f, 2.2f);
        g.fillEllipse (Rectangle<float> (gr * 0.18f, gr * 0.18f).withCentre (gc));
        // warning lamp: clipping
        if (in.clip) st.lastClip = in.seconds;
        const bool lampOn = in.seconds - st.lastClip < 0.8 && std::fmod (in.seconds * 6.0, 1.0) < 0.6;
        const auto lamp = Rectangle<float> (u * 0.07f, u * 0.07f).withCentre ({ gc.x, r.getY() + r.getHeight() * 0.18f });
        if (lampOn) { g.setColour (Colour (0x66ff3020)); g.fillEllipse (lamp.expanded (u * 0.04f)); }
        g.setColour (lampOn ? Colour (0xffff3020) : Colour (0xff4a1610)); g.fillEllipse (lamp);
        g.setColour (beam.withAlpha (0.6f));
        g.setFont (mono (9.0f, true));
        g.drawText ("PSI", Rectangle<float> (gr * 2.0f, 12.0f).withCentre (gc.translated (0.0f, gr * 0.45f)), juce::Justification::centred, false);
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  10  SKYLINE: a night city whose buildings are the spectrum
    //==========================================================================
    void paintSkyline (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto sky0 = t[Role::screen].darker (0.4f), sky1 = t[Role::screen].interpolatedWith (t[Role::accent], 0.25f);
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), sky0, sky1, 1.0f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        const float moonR = juce::jmin (r.getWidth(), r.getHeight()) * 0.07f;
        g.setColour (t[Role::screenText].withAlpha (0.8f));
        g.fillEllipse (Rectangle<float> (moonR * 2.0f, moonR * 2.0f).withCentre ({ r.getRight() - r.getWidth() * 0.18f, r.getY() + r.getHeight() * 0.2f }));

        const float ground = r.getBottom() - r.getHeight() * 0.06f;
        for (int layer = 0; layer < 3; ++layer)
        {
            const int count = 10 + layer * 6;
            const float bw = r.getWidth() / (float) count;
            const auto body = t[Role::chassis].darker (0.5f - 0.15f * (float) layer).interpolatedWith (sky0, 0.5f - 0.2f * (float) layer);
            for (int i = 0; i < count; ++i)
            {
                const int b = juce::jlimit (0, 23, (int) ((float) i / (float) count * 24.0f));
                const float base = 0.15f + 0.35f * hash (i * 13 + layer * 7);
                const float music = layer == 2 ? in.bands[(size_t) b] * 0.45f : in.bands[(size_t) b] * 0.15f;
                const float h = r.getHeight() * (base * (0.5f + 0.25f * (float) layer) + music);
                const auto bld = Rectangle<float> (bw * (0.75f + 0.2f * hash (i + layer)), h).withPosition (r.getX() + (float) i * bw, ground - h);
                g.setColour (body);
                g.fillRect (bld);
                if (layer == 2)
                {
                    // lit windows; the top floors light up with the music
                    const int floors = (int) (h / 9.0f), colsN = juce::jmax (1, (int) (bld.getWidth() / 8.0f));
                    for (int f = 0; f < floors; ++f)
                        for (int c = 0; c < colsN; ++c)
                        {
                            const bool lit = hash (i * 131 + f * 17 + c) > 0.55f - 0.4f * in.bands[(size_t) b] * ((float) f / (float) juce::jmax (1, floors));
                            if (! lit) continue;
                            g.setColour (t[Role::beam].withAlpha (0.55f + 0.4f * hash (f + c * 3)));
                            g.fillRect (bld.getX() + 2.0f + (float) c * 8.0f, bld.getBottom() - 8.0f - (float) f * 9.0f, 4.0f, 5.0f);
                        }
                    g.setColour (t[Role::beamAlt].withAlpha (0.8f * in.bands[(size_t) b]));
                    g.fillRect (bld.getX(), bld.getY(), bld.getWidth(), 2.0f);       // a neon roof line
                }
            }
        }
        g.setColour (t[Role::chassis].darker (0.6f));
        g.fillRect (r.withTop (ground));
        juce::ignoreUnused (st, bg);
    }

    //==========================================================================
    //  11  TUNNEL: rings shaped by the spectrum rushing towards you
    //==========================================================================
    void paintTunnel (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        g.setColour (t[Role::screen].darker (0.5f));
        g.fillRect (r);
        const auto c = r.getCentre().translated (std::sin ((float) in.seconds * 0.5f) * r.getWidth() * 0.05f, std::cos ((float) in.seconds * 0.4f) * r.getHeight() * 0.05f);
        st.tunnelZ += st.dt * (0.6f + 2.5f * in.level + 2.0f * in.beat);
        st.spin += st.dt * (0.15f + 0.5f * in.mid);
        const Colour cols[] = { t[Role::beam], t[Role::beamAlt], t[Role::accent] };
        const int rings = 22;
        const float R = std::hypot (r.getWidth(), r.getHeight()) * 0.6f;
        for (int k = rings - 1; k >= 0; --k)
        {
            const float z = (float) k + 1.0f - std::fmod (st.tunnelZ, 1.0f);
            const float scale = 1.0f / (z * 0.35f + 0.15f);
            const int idx = (int) std::floor (st.tunnelZ) + k;
            Path ring;
            constexpr int sides = 24;
            for (int i = 0; i <= sides; ++i)
            {
                const float a = (float) i / (float) sides * 2.0f * pi + st.spin + (float) idx * 0.12f;
                const float bump = 1.0f + 0.35f * in.bands[(size_t) (i % 24)];
                const auto p = Point<float> (c.x + std::cos (a) * R * 0.08f * scale * bump, c.y + std::sin (a) * R * 0.08f * scale * bump);
                if (i == 0) ring.startNewSubPath (p); else ring.lineTo (p);
            }
            ring.closeSubPath();
            const float fade = juce::jlimit (0.0f, 1.0f, 1.2f - z / (float) rings);
            const auto col = cols[((idx % 3) + 3) % 3];
            g.setColour (col.withAlpha (0.15f * fade));
            g.strokePath (ring, juce::PathStrokeType (6.0f * fade + 1.0f));
            g.setColour (col.withAlpha (0.85f * fade));
            g.strokePath (ring, juce::PathStrokeType (1.2f + 1.5f * fade));
        }
        if (in.beat > 0.5f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.12f * in.beat));
            g.fillEllipse (Rectangle<float> (R * 0.4f, R * 0.4f).withCentre (c));
        }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  12  HIGHWAY: first person, at night.  With the music the traffic comes
    //  and we cut through it: lane changes on the beats, leaning into them,
    //  the wheel turning, the fuzzy dice swinging; the car radio shows the music.
    //==========================================================================
    constexpr float laneW = 3.6f;
    float laneX (int lane)   { return (-1.5f + (float) lane) * laneW; }      // 4 lanes: -5.4 -1.8 1.8 5.4

    Colour carColour (int seed)
    {
        static const juce::uint32 c[] = { 0xff1d2a44, 0xff5a5f66, 0xff8a1c1c, 0xffd8d8d2, 0xff23262b, 0xff2f4a3a, 0xff6b5a3c, 0xff3c2a5a };
        return Colour (c[(size_t) seed % 8]);
    }

    void stepTraffic (const Input& in, State& st)
    {
        const float dt = st.dt;
        const bool hit = in.beat > 0.9f && st.hwBeat <= 0.9f;
        st.hwBeat = in.beat;

        // traffic appears far ahead: none in silence, dense when it is loud
        const int maxCars = in.silent ? 0 : 2 + (int) (10.0f * in.level);
        st.spawnAcc += st.dt * (0.4f + 3.0f * in.level);
        if ((int) st.cars.size() < maxCars && (st.spawnAcc > 1.0f || hit))
        {
            st.spawnAcc = 0.0f;
            State::Car c;
            c.lane = st.rng.nextInt (4);
            c.x = laneX (c.lane) + (st.rng.nextFloat() - 0.5f) * 0.3f;
            c.z = 150.0f + 40.0f * st.rng.nextFloat();
            c.v = 13.0f + 10.0f * st.rng.nextFloat();
            c.seed = st.carSeed++;
            if (c.seed % 5 == 2) c.v -= 4.0f;          // trucks are slower
            bool free = true;
            for (auto& o : st.cars)
                if (o.lane == c.lane && std::abs (o.z - c.z) < 30.0f) free = false;
            if (free) st.cars.push_back (c);
        }

        auto gapIn = [&] (int lane, float from)
        {
            float gap = 1.0e9f;
            for (auto& c : st.cars) if (c.lane == lane && c.z > from) gap = juce::jmin (gap, c.z);
            return gap;
        };
        auto clearIn = [&] (int lane, float behind, float ahead)
        {
            for (auto& c : st.cars) if (c.lane == lane && c.z > -behind && c.z < ahead) return false;
            return true;
        };

        const float wantV = in.silent ? 19.0f : 25.0f + 38.0f * in.level + 8.0f * in.low;   // m/s: 70 .. 250 km/h
        const float gap = gapIn (st.myLane, 1.0f);
        const float safe = 14.0f + st.speed * 0.7f;
        // cutting up: out of the lane when someone is in the way, and on the beats just because
        if (in.seconds - st.lastLane > 0.6 && (gap < safe || (hit && ! st.cars.empty() && st.rng.nextFloat() < 0.45f)))
        {
            int best = -1;
            float bestGap = gap < safe ? gap + 2.0f : 0.0f;
            for (int l : { st.myLane - 1, st.myLane + 1 })
                if (l >= 0 && l < 4 && clearIn (l, 7.0f, 9.0f + st.speed * 0.45f))
                {
                    const float g2 = juce::jmin (400.0f, gapIn (l, -7.0f));
                    if (g2 > bestGap || (best >= 0 && std::abs (g2 - bestGap) < 0.01f && st.rng.nextBool())) { best = l; bestGap = g2; }
                }
            if (best >= 0) { st.myLane = best; st.lastLane = in.seconds; }
        }
        // boxed in: brake behind it
        float targetV = wantV;
        const State::Car* ahead = nullptr;
        for (auto& c : st.cars)
            if (c.lane == st.myLane && c.z > 0.5f && (ahead == nullptr || c.z < ahead->z)) ahead = &c;
        if (ahead != nullptr && ahead->z < safe)
            targetV = juce::jmin (targetV, ahead->v + (ahead->z - 9.0f) * 0.6f);
        st.speed = smooth (st.speed, juce::jmax (6.0f, targetV), dt, targetV < st.speed ? 300.0f : 1500.0f);
        st.travelled += st.speed * dt;

        for (auto& c : st.cars)
        {
            c.z -= (st.speed - c.v) * dt;
            // the ones we are closing in on light up their brakes
            c.brake = smooth (c.brake, (c.lane == st.myLane && c.z > 0.0f && c.z < 28.0f) ? 1.0f : 0.0f, dt, 150.0f);
        }
        st.cars.erase (std::remove_if (st.cars.begin(), st.cars.end(), [] (const State::Car& c) { return c.z < -8.0f; }), st.cars.end());

        // the camera glides into the lane, leans into the move; the wheel turns
        st.lastCamX = st.camX;
        st.camX = smooth (st.camX, laneX (st.myLane), dt, 220.0f);
        const float lateral = (st.camX - st.lastCamX) / juce::jmax (0.001f, dt);
        st.steer = smooth (st.steer, juce::jlimit (-1.0f, 1.0f, lateral / 9.0f), dt, 80.0f);
        st.lean  = smooth (st.lean, -st.steer * 0.035f, dt, 140.0f);

        // fuzzy dice: a pendulum pushed by the turns and the kicks of the beat
        const float push = st.steer * 14.0f + (hit ? 6.0f * (st.rng.nextFloat() - 0.5f) : 0.0f);
        st.diceV += (-26.0f * st.dice - 2.0f * st.diceV + push) * dt;
        st.dice = juce::jlimit (-0.9f, 0.9f, st.dice + st.diceV * dt);

        // engine: revs with the bass, shifts up as we speed up
        const float wantRpm = in.silent ? 1.0f : 2.4f + 3.4f * in.low + 1.4f * in.beat + (in.clip ? 1.6f : 0.0f);
        st.rpm = smooth (st.rpm, juce::jlimit (0.8f, 8.0f, wantRpm), dt, 110.0f);
        const int wantGear = juce::jlimit (1, 6, 1 + (int) (st.speed / 11.0f));
        if (wantGear != st.carGear)
        {
            if (wantGear > st.carGear) st.rpm = juce::jmax (1.2f, st.rpm - 1.6f);
            st.carGear = wantGear;
            st.shiftAt = in.seconds;
        }
    }

    juce::Image makeSkyline (const State& st, int w, int h, Colour body, Colour lit)
    {
        auto img = newImage (st, juce::Image::ARGB, { w, h }, true);
        juce::Graphics g (img);
        float x = 0.0f;
        for (int i = 0; x < (float) w; ++i)
        {
            const float bw = (float) h * (0.18f + 0.3f * hash (i * 3 + 1));
            const float bh = (float) h * (0.25f + 0.7f * hash (i * 7 + 2) * hash (i + 11));
            const auto b = Rectangle<float> (x, (float) h - bh, bw, bh);
            g.setColour (body.brighter (0.08f * hash (i)));
            g.fillRect (b);
            for (float wy = b.getY() + 3.0f; wy < b.getBottom() - 2.0f; wy += 4.0f)
                for (float wx = b.getX() + 2.0f; wx < b.getRight() - 2.0f; wx += 4.0f)
                    if (hash ((int) (wx * 7.0f + wy * 131.0f) + i) > 0.72f)
                    {
                        g.setColour (lit.withAlpha (0.35f + 0.5f * hash ((int) (wx + wy))));
                        g.fillRect (wx, wy, 1.5f, 1.5f);
                    }
            if (hash (i + 50) > 0.8f)       // aircraft warning light on the tall ones
            {
                g.setColour (Colour (0xffff3030));
                g.fillEllipse (b.getCentreX() - 1.2f, b.getY() - 2.5f, 2.4f, 2.4f);
            }
            x += bw + (float) h * 0.03f * hash (i + 5);
        }
        return img;
    }

    void paintHighway (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        stepTraffic (in, st);
        const float horizon = r.getY() + r.getHeight() * (bg ? 0.46f : 0.43f);
        const float f = r.getHeight() * (bg ? 0.8f : 0.95f);
        const float camH = 1.25f;
        const float cx = r.getCentreX() + (bg ? 0.0f : -r.getWidth() * 0.06f);     // we sit on the left (LHD)
        const float nearZ = 1.3f, farZ = 300.0f;
        auto P = [&] (float x, float y, float z) { return Point<float> (cx + (x - st.camX) * f / z, horizon + (camH - y) * f / z); };
        const auto fogC = Colour (0xff1a1424).interpolatedWith (t[Role::beam], 0.08f);
        auto fogged = [&] (Colour c, float z) { return c.interpolatedWith (fogC, juce::jlimit (0.0f, 1.0f, z / 240.0f)); };

        // night sky, the city glowing on the horizon
        if (skyNeedsUpdate (st, r))
        {
            st.sky = gradientImage (st, r.toNearestInt(), Colour (0xff03040a), Colour (0xff2b1d35).interpolatedWith (t[Role::beam], 0.1f),
                                    (horizon - r.getY()) / juce::jmax (1.0f, r.getHeight()));
            st.skyline = {};
        }
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        for (int i = 0; i < 40; ++i)
        {
            g.setColour (juce::Colours::white.withAlpha (0.15f + 0.4f * hash (i * 5)));
            g.fillRect (r.getX() + hash (i * 13) * r.getWidth(), r.getY() + hash (i * 17) * (horizon - r.getY()) * 0.8f, 1.3f, 1.3f);
        }

        juce::Graphics::ScopedSaveState world (g);
        g.reduceClipRegion (r.toNearestInt());
        g.addTransform (juce::AffineTransform::rotation (st.lean, cx, horizon + r.getHeight() * 0.3f));
        const auto wide = r.expanded (r.getWidth() * 0.2f, r.getHeight() * 0.2f);

        // the city: a silhouette band sliding a little as we change lanes
        {
            const int sh = juce::jmax (8, (int) (r.getHeight() * 0.15f));
            const int sw = (int) (r.getWidth() * 1.4f);
            if (! st.skyline.isValid() || st.skyline.getWidth() != sw || st.skyline.getHeight() != sh)
                st.skyline = makeSkyline (st, sw, sh, Colour (0xff0b0a12), t[Role::beam].interpolatedWith (Colour (0xffffd9a0), 0.5f));
            g.drawImageAt (st.skyline, (int) (r.getX() - r.getWidth() * 0.2f - st.camX * 2.0f), (int) horizon - sh + 1);
        }

        // ground and road
        g.setColour (Colour (0xff07080a));
        g.fillRect (wide.withTop (horizon));
        {
            Path road;
            road.startNewSubPath (P (-7.6f, 0, nearZ)); road.lineTo (P (7.9f, 0, nearZ));
            road.lineTo (P (7.9f, 0, farZ)); road.lineTo (P (-7.6f, 0, farZ)); road.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0xff17181c), 0.0f, P (0, 0, nearZ).y, fogged (Colour (0xff17181c), farZ), 0.0f, horizon, false));
            g.fillPath (road);
        }
        // our headlights on the road
        {
            Path beam;
            beam.startNewSubPath (P (st.camX - 1.6f, 0, 2.0f)); beam.lineTo (P (st.camX + 1.6f, 0, 2.0f));
            beam.lineTo (P (st.camX + 4.5f, 0, 42.0f)); beam.lineTo (P (st.camX - 4.5f, 0, 42.0f)); beam.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0x30fff3d6), 0.0f, P (0, 0, 2.0f).y, Colour (0x00fff3d6), 0.0f, P (0, 0, 42.0f).y, false));
            g.fillPath (beam);
        }
        // lane markings: dashes scroll by (stretched a little with the speed, as motion blur) and fade in
        // and out at both ends, so nothing pops under the camera; cat's eyes glint in our headlights
        {
            const float period = 12.0f, len = 3.0f + juce::jmin (3.0f, st.speed * 0.035f);
            const float offset = period - std::fmod (st.travelled, period);
            const auto paint = Colour (0xffd8d8cc);
            for (float lx : { -1.0f * laneW, 0.0f, laneW })
                for (float z0 = offset - period; z0 < 170.0f; z0 += period)
                {
                    const float a = juce::jmax (nearZ, z0), b = z0 + len;
                    if (b <= nearZ + 0.2f) continue;
                    const float alpha = juce::jlimit (0.0f, 1.0f, (b - nearZ) / 6.0f) * juce::jlimit (0.0f, 1.0f, (170.0f - z0) / 60.0f);
                    Path d;
                    d.startNewSubPath (P (lx - 0.08f, 0, a)); d.lineTo (P (lx + 0.08f, 0, a));
                    d.lineTo (P (lx + 0.08f, 0, b)); d.lineTo (P (lx - 0.08f, 0, b)); d.closeSubPath();
                    g.setColour (paint.withAlpha (0.9f * alpha));
                    g.fillPath (d);
                    // a stud in the gap: lit by the headlights when close and in front of us
                    const float zs = z0 + len + (period - len) * 0.5f;
                    if (zs > 4.0f && zs < 60.0f && std::abs (lx - st.camX) < 6.0f)
                    {
                        const float lit = juce::jlimit (0.0f, 1.0f, (60.0f - zs) / 40.0f) * juce::jlimit (0.0f, 1.0f, (zs - 4.0f) / 4.0f);
                        const float sz = juce::jmax (1.0f, 0.05f * f / zs);
                        g.setColour (Colour (0xfffff6dc).withAlpha (0.6f * lit));
                        g.fillEllipse (Rectangle<float> (sz * 1.6f, sz).withCentre (P (lx, 0.02f, zs)));
                    }
                }
            Path edges;
            for (float ex : { -7.2f, 7.4f })
            {
                edges.startNewSubPath (P (ex - 0.1f, 0, nearZ)); edges.lineTo (P (ex + 0.1f, 0, nearZ));
                edges.lineTo (P (ex + 0.1f, 0, farZ)); edges.lineTo (P (ex - 0.1f, 0, farZ)); edges.closeSubPath();
            }
            g.setGradientFill (juce::ColourGradient (paint, 0.0f, P (0, 0, nearZ).y, paint.withAlpha (0.2f), 0.0f, horizon, false));
            g.fillPath (edges);
        }
        // the median barrier (left) and the guard rail (right), reflectors flicking by
        {
            Path barrier, rail;
            for (float z : { nearZ, farZ }) juce::ignoreUnused (z);
            barrier.startNewSubPath (P (-7.9f, 0.0f, nearZ)); barrier.lineTo (P (-7.9f, 0.0f, farZ));
            barrier.lineTo (P (-7.9f, 0.85f, farZ)); barrier.lineTo (P (-7.9f, 0.85f, nearZ)); barrier.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0xff3a3b40), 0.0f, P (0, 0, nearZ).y, fogged (Colour (0xff3a3b40), farZ), 0.0f, horizon, false));
            g.fillPath (barrier);
            rail.startNewSubPath (P (8.3f, 0.55f, nearZ)); rail.lineTo (P (8.3f, 0.55f, farZ));
            rail.lineTo (P (8.3f, 0.8f, farZ)); rail.lineTo (P (8.3f, 0.8f, nearZ)); rail.closeSubPath();
            g.setColour (Colour (0xff55585e));
            g.fillPath (rail);
            const float period = 8.0f, offset = period - std::fmod (st.travelled, period);
            for (float z = offset; z < 120.0f; z += period)
            {
                if (z < nearZ) continue;
                const float k = juce::jlimit (0.0f, 1.0f, 1.0f - z / 120.0f);
                const float sz = juce::jmax (1.0f, 0.12f * f / z);
                g.setColour (Colour (0xffffb020).withAlpha (0.9f * k));
                g.fillEllipse (Rectangle<float> (sz, sz).withCentre (P (-7.85f, 0.7f, z)));
                g.setColour (Colour (0xffff3020).withAlpha (0.9f * k));
                g.fillEllipse (Rectangle<float> (sz, sz).withCentre (P (8.25f, 0.68f, z)));
                // rail posts
                const auto p0 = P (8.4f, 0.0f, z), p1 = P (8.4f, 0.8f, z);
                g.setColour (Colour (0xff3a3c40).withAlpha (k));
                g.fillRect (Rectangle<float> (p0.x - sz * 0.5f, p1.y, sz, p0.y - p1.y));
            }
        }
        // street lights on the median: orange pools passing over us
        {
            const float period = 42.0f, offset = period - std::fmod (st.travelled + 20.0f, period);
            for (float z = offset + period * 5.0f; z >= offset; z -= period)
            {
                if (z < nearZ) continue;
                const float k = 1.0f - juce::jlimit (0.0f, 1.0f, z / 230.0f);
                const auto base = P (-8.6f, 0.0f, z), top = P (-8.6f, 9.0f, z), head = P (-6.4f, 8.8f, z);
                g.setColour (Colour (0xff2a2b30).withAlpha (0.4f + 0.6f * k));
                g.drawLine ({ base, top }, juce::jmax (1.0f, 0.22f * f / z));
                g.drawLine ({ top, head }, juce::jmax (0.8f, 0.15f * f / z));
                const float glowR = juce::jmax (2.0f, 1.6f * f / z);
                g.setGradientFill (juce::ColourGradient (Colour (0xffffb35a).withAlpha (0.55f * k), head, Colour (0x00ffb35a), head.translated (glowR, 0.0f), true));
                g.fillEllipse (Rectangle<float> (glowR * 2.0f, glowR * 2.0f).withCentre (head));
                // the pool of light on the road (between its near and far edges), fading as it reaches us
                if (z > 8.0f)
                {
                    const auto n = P (-5.0f, 0.0f, z - 5.0f), fa = P (-5.0f, 0.0f, z + 5.0f);
                    const float pw = 4.5f * f / z;
                    const float near = juce::jlimit (0.0f, 1.0f, (z - 8.0f) / 14.0f);
                    g.setColour (Colour (0xffffa040).withAlpha (0.07f * k * near));
                    g.fillEllipse (Rectangle<float> (pw * 2.0f, juce::jmax (1.5f, n.y - fa.y)).withCentre ({ n.x, (n.y + fa.y) * 0.5f }));
                }
            }
        }
        // overhead gantries with motorway signs now and then
        {
            const float period = 520.0f;
            const float z = period - std::fmod (st.travelled + 380.0f, period);
            if (z > nearZ + 1.0f && z < 280.0f)
            {
                const float k = juce::jlimit (0.0f, 1.0f, (280.0f - z) / 60.0f);
                juce::Graphics::ScopedSaveState s (g);
                g.setOpacity (k);
                const auto steel = fogged (Colour (0xff4a4d55), z);
                g.setColour (steel);
                for (float px : { -8.6f, 8.8f })
                    g.fillRect (Rectangle<float> (P (px - 0.2f, 6.6f, z), P (px + 0.2f, 0.0f, z)));
                g.fillRect (Rectangle<float> (P (-8.6f, 6.6f, z), P (8.8f, 6.2f, z)));
                const auto green = fogged (Colour (0xff0e6a3c), z), white = fogged (Colour (0xffeef2ee), z);
                const std::pair<float, const char*> signs[] = { { -3.6f, "A1  NORTE" }, { 3.8f, "SAIDA 12" } };
                for (auto& [sx, text] : signs)
                {
                    const auto panel = Rectangle<float> (P (sx - 2.9f, 6.15f, z), P (sx + 2.9f, 4.3f, z));
                    g.setColour (green);
                    g.fillRect (panel);
                    g.setColour (white);
                    g.drawRect (panel.reduced (panel.getHeight() * 0.06f), juce::jmax (0.6f, panel.getHeight() * 0.04f));
                    if (panel.getWidth() > 34.0f)
                    {
                        g.setFont (sans (panel.getHeight() * 0.36f));
                        g.drawText (juce::String (text), panel.reduced (panel.getHeight() * 0.15f), juce::Justification::centred, false);
                        // little arrow under the text
                        const auto ar = panel.withTrimmedTop (panel.getHeight() * 0.72f).withSizeKeepingCentre (panel.getHeight() * 0.3f, panel.getHeight() * 0.2f);
                        Path arrow; arrow.addTriangle (ar.getX(), ar.getBottom(), ar.getRight(), ar.getBottom(), ar.getCentreX(), ar.getY());
                        g.fillPath (arrow);
                    }
                }
            }
        }

        // traffic: far to near
        {
            std::vector<const State::Car*> order;
            for (auto& c : st.cars) order.push_back (&c);
            std::sort (order.begin(), order.end(), [] (auto* a, auto* b) { return a->z > b->z; });
            for (auto* c : order)
            {
                if (c->z < nearZ + 0.2f) continue;
                const float z = c->z;
                // fades in out of the haze, and out as it passes right next to us
                const float k = juce::jlimit (0.0f, 1.0f, (170.0f - z) / 30.0f) * juce::jlimit (0.0f, 1.0f, (z - nearZ) / 2.5f);
                const bool truck = c->seed % 5 == 2;
                const float sc = f / z;
                const float lit = 0.6f + 0.4f * c->brake;
                juce::Graphics::ScopedSaveState s (g);
                g.setOpacity (k);

                auto tailLight = [&] (Rectangle<float> lamp)
                {
                    g.setColour (Colour (0xffff2a1a).withAlpha (lit));
                    g.fillRect (lamp);
                    const float bloom = juce::jmax (2.0f, lamp.getHeight() * (2.5f + 3.0f * c->brake));
                    g.setGradientFill (juce::ColourGradient (Colour (0xffff2a1a).withAlpha (0.35f * lit), lamp.getCentre(),
                                                             Colour (0x00ff2a1a), lamp.getCentre().translated (bloom, 0.0f), true));
                    g.fillEllipse (Rectangle<float> (bloom * 2.0f, bloom * 2.0f).withCentre (lamp.getCentre()));
                    // its reflection on the wet road, straight down
                    const auto ground = P (c->x, 0.0f, z);
                    const auto refl = Rectangle<float> (lamp.getX(), ground.y, lamp.getWidth(), (ground.y - lamp.getBottom()) * 0.9f + 2.0f);
                    g.setGradientFill (juce::ColourGradient (Colour (0xffff2a1a).withAlpha (0.28f * lit), 0.0f, refl.getY(),
                                                             Colour (0x00ff2a1a), 0.0f, refl.getBottom(), false));
                    g.fillRect (refl);
                };

                g.setColour (Colour (0x90000000));
                g.fillEllipse (Rectangle<float> (P (c->x - (truck ? 1.4f : 1.1f), 0.0f, z), P (c->x + (truck ? 1.4f : 1.1f), 0.0f, z))
                                   .expanded (0.0f, juce::jmax (1.0f, 0.12f * sc)));
                if (truck)
                {
                    // a lorry from behind: tall box, doors, reflective tape, small lights
                    const auto bodyC = fogged (Colour (0xffb9bcc0).darker (0.25f * hash (c->seed)), z);
                    g.setColour (Colour (0xff0d0d0f));
                    for (float wx : { -0.95f, -0.62f, 0.62f, 0.95f })
                        g.fillRect (Rectangle<float> (P (c->x + wx - 0.15f, 0.55f, z), P (c->x + wx + 0.15f, 0.0f, z)));
                    const auto box = Rectangle<float> (P (c->x - 1.25f, 3.7f, z), P (c->x + 1.25f, 0.55f, z));
                    g.setColour (bodyC);
                    g.fillRect (box);
                    g.setColour (bodyC.darker (0.35f));
                    g.drawLine (box.getCentreX(), box.getY(), box.getCentreX(), box.getBottom(), juce::jmax (0.6f, 0.03f * sc));
                    for (float hy : { 1.6f, 2.6f })
                        for (float hx : { -0.18f, 0.18f })
                            g.fillRect (Rectangle<float> (P (c->x + hx - 0.03f, hy + 0.25f, z), P (c->x + hx + 0.03f, hy - 0.25f, z)));
                    // red / white reflective tape
                    for (int i = 0; i < 8; ++i)
                    {
                        const float x0 = -1.2f + 0.3f * (float) i;
                        g.setColour (fogged (i % 2 == 0 ? Colour (0xffd02a20) : Colour (0xffe8e8e0), z));
                        g.fillRect (Rectangle<float> (P (c->x + x0, 0.72f, z), P (c->x + x0 + 0.3f, 0.62f, z)));
                    }
                    for (float side : { -1.0f, 1.0f })
                        tailLight (Rectangle<float> (P (c->x + side * 1.18f, 0.95f, z), P (c->x + side * 0.9f, 0.8f, z)));
                    g.setColour (fogged (Colour (0xffd8c84a), z));
                    g.fillRect (Rectangle<float> (P (c->x - 0.26f, 0.5f, z), P (c->x + 0.26f, 0.38f, z)));
                    continue;
                }

                const auto body = fogged (carColour (c->seed), z);
                const float hw = 0.92f;
                const auto bl = P (c->x - hw, 0.25f, z), tr = P (c->x + hw, 0.95f, z);
                g.setColour (Colour (0xff0d0d0f));
                for (float wx : { -0.72f, 0.72f })
                    g.fillRect (Rectangle<float> (P (c->x + wx - 0.17f, 0.32f, z), P (c->x + wx + 0.17f, 0.0f, z)));
                // side mirrors
                for (float side : { -1.0f, 1.0f })
                    g.fillRect (Rectangle<float> (P (c->x + side * 0.88f, 1.05f, z), P (c->x + side * 1.04f, 0.92f, z)));
                g.setColour (body);
                g.fillRoundedRectangle (Rectangle<float> (bl, tr), 0.12f * sc);
                g.setColour (body.brighter (0.25f));            // shoulder line catching the light
                g.fillRect (Rectangle<float> (P (c->x - hw + 0.05f, 0.95f, z), P (c->x + hw - 0.05f, 0.9f, z)));
                Path cabin;
                cabin.startNewSubPath (P (c->x - 0.86f, 0.95f, z)); cabin.lineTo (P (c->x + 0.86f, 0.95f, z));
                cabin.lineTo (P (c->x + 0.66f, 1.42f, z)); cabin.lineTo (P (c->x - 0.66f, 1.42f, z)); cabin.closeSubPath();
                g.setColour (body.darker (0.25f));
                g.fillPath (cabin);
                Path glass;
                glass.startNewSubPath (P (c->x - 0.74f, 1.0f, z)); glass.lineTo (P (c->x + 0.74f, 1.0f, z));
                glass.lineTo (P (c->x + 0.6f, 1.36f, z)); glass.lineTo (P (c->x - 0.6f, 1.36f, z)); glass.closeSubPath();
                g.setColour (fogged (Colour (0xff10131a), z));
                g.fillPath (glass);
                // a streak of the street lights on the rear window
                Path shine;
                shine.startNewSubPath (P (c->x - 0.5f, 1.02f, z)); shine.lineTo (P (c->x - 0.3f, 1.02f, z));
                shine.lineTo (P (c->x + 0.05f, 1.34f, z)); shine.lineTo (P (c->x - 0.12f, 1.34f, z)); shine.closeSubPath();
                g.setColour (Colour (0x22ffe0c0));
                g.fillPath (shine);
                g.setColour (fogged (Colour (0xffc8c4b0), z));
                g.fillRect (Rectangle<float> (P (c->x - 0.22f, 0.58f, z), P (c->x + 0.22f, 0.46f, z)));      // plate
                g.setColour (Colour (0xff15151a));
                g.fillEllipse (Rectangle<float> (P (c->x + 0.5f, 0.33f, z), P (c->x + 0.66f, 0.25f, z)));   // exhaust
                for (float side : { -1.0f, 1.0f })
                    tailLight (Rectangle<float> (P (c->x + side * 0.88f, 0.86f, z), P (c->x + side * 0.52f, 0.74f, z)));
                // third brake light
                if (c->brake > 0.05f)
                {
                    g.setColour (Colour (0xffff2a1a).withAlpha (c->brake));
                    g.fillRect (Rectangle<float> (P (c->x - 0.2f, 1.4f, z), P (c->x + 0.2f, 1.37f, z)));
                }
            }
        }
        // speed streaks at the sides when we are flying
        if (! in.silent && st.speed > 40.0f)
        {
            const float k = juce::jlimit (0.0f, 1.0f, (st.speed - 40.0f) / 25.0f);
            for (int i = 0; i < 14; ++i)
            {
                const float side = (i % 2 == 0) ? -1.0f : 1.0f;
                const float ph = std::fmod ((float) in.seconds * 2.2f + hash (i) , 1.0f);
                const float z = 40.0f * (1.0f - ph) + 2.0f;
                const auto a = P (st.camX + side * (9.0f + 4.0f * hash (i + 3)), 0.5f + 4.0f * hash (i + 7), z);
                const auto b = P (st.camX + side * (9.0f + 4.0f * hash (i + 3)), 0.5f + 4.0f * hash (i + 7), z + 6.0f);
                g.setColour (juce::Colours::white.withAlpha (0.12f * k * ph));
                g.drawLine ({ a, b }, 1.2f);
            }
        }
        juce::ignoreUnused (wide);
    }

    /** The cockpit around the windscreen: pillars, mirror, dice, dashboard, gauges, wheel, radio. */
    void paintCockpit (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st)
    {
        const float W = r.getWidth(), H = r.getHeight(), X = r.getX(), Y = r.getY();
        const auto trim = Colour (0xff0b0c0f), trimHi = Colour (0xff23252b);

        // roof and A-pillars
        Path frame;
        frame.addRectangle (X, Y, W, H * 0.05f);
        frame.startNewSubPath (X, Y); frame.lineTo (X + W * 0.11f, Y); frame.lineTo (X + W * 0.025f, Y + H * 0.66f); frame.lineTo (X, Y + H * 0.66f); frame.closeSubPath();
        frame.startNewSubPath (X + W, Y); frame.lineTo (X + W * 0.89f, Y); frame.lineTo (X + W * 0.975f, Y + H * 0.66f); frame.lineTo (X + W, Y + H * 0.66f); frame.closeSubPath();
        g.setColour (trim);
        g.fillPath (frame);
        g.setColour (trimHi);
        g.strokePath (frame, juce::PathStrokeType (1.0f));

        // rear-view mirror: the road behind, with a car's headlights following us
        const auto mirror = Rectangle<float> (W * 0.2f, H * 0.075f).withCentre ({ X + W * 0.56f, Y + H * 0.1f });
        g.setColour (trim);
        g.fillRect (Rectangle<float> (W * 0.012f, H * 0.06f).withCentre ({ mirror.getCentreX(), Y + H * 0.05f }));
        g.fillRoundedRectangle (mirror.expanded (3.0f), H * 0.03f);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (mirror.toNearestInt());
            g.setGradientFill (juce::ColourGradient (Colour (0xff141020), 0.0f, mirror.getY(), Colour (0xff050507), 0.0f, mirror.getBottom(), false));
            g.fillRect (mirror);
            const float follow = 0.5f + 0.5f * std::sin ((float) in.seconds * 0.3f);
            for (float side : { -1.0f, 1.0f })
            {
                const auto p = Point<float> (mirror.getCentreX() + side * mirror.getWidth() * 0.07f * (0.6f + follow) + st.steer * 6.0f,
                                             mirror.getCentreY() + mirror.getHeight() * 0.15f);
                const float rr = mirror.getHeight() * (0.12f + 0.1f * follow);
                g.setGradientFill (juce::ColourGradient (Colour (0xfffff6e0), p, Colour (0x00fff6e0), p.translated (rr * 2.5f, 0.0f), true));
                g.fillEllipse (Rectangle<float> (rr * 5.0f, rr * 5.0f).withCentre (p));
            }
        }
        g.setColour (trimHi);
        g.drawRoundedRectangle (mirror.expanded (3.0f), H * 0.03f, 1.2f);

        // fuzzy dice hanging from the mirror
        {
            const auto pivot = Point<float> (mirror.getCentreX() - mirror.getWidth() * 0.3f, mirror.getBottom() + 3.0f);
            const float len = H * 0.12f, d = H * 0.045f;
            for (int i = 0; i < 2; ++i)
            {
                const float a = st.dice * (1.0f + 0.25f * (float) i) + (i == 0 ? -0.08f : 0.1f);
                const auto end = pivot + Point<float> (std::sin (a), std::cos (a)) * (len * (i == 0 ? 1.0f : 0.8f));
                g.setColour (Colour (0xff111111));
                g.drawLine ({ pivot, end }, 1.0f);
                juce::Graphics::ScopedSaveState s (g);
                g.addTransform (juce::AffineTransform::rotation (a * 0.7f + (float) i * 0.5f, end.x, end.y + d * 0.5f));
                const auto die = Rectangle<float> (d, d).withCentre (end.translated (0.0f, d * 0.5f));
                const auto fur = i == 0 ? t[Role::accent] : juce::Colour (0xfff2f2ee);
                g.setColour (fur);
                g.fillRoundedRectangle (die, d * 0.25f);
                g.setColour (fur.darker (0.4f));
                g.drawRoundedRectangle (die, d * 0.25f, 1.0f);
                g.setColour (i == 0 ? juce::Colours::white : juce::Colours::black);
                const int pips = i == 0 ? 5 : 3;
                const float pr = d * 0.14f;
                std::vector<Point<float>> at;
                if (pips == 5) at = { { 0.25f, 0.25f }, { 0.75f, 0.25f }, { 0.5f, 0.5f }, { 0.25f, 0.75f }, { 0.75f, 0.75f } };
                else at = { { 0.25f, 0.25f }, { 0.5f, 0.5f }, { 0.75f, 0.75f } };
                for (auto q : at) g.fillEllipse (Rectangle<float> (pr, pr).withCentre ({ die.getX() + q.x * d, die.getY() + q.y * d }));
            }
        }

        // the dashboard
        const float dashTop = Y + H * 0.7f;
        Path dash;
        dash.startNewSubPath (X, Y + H);
        dash.lineTo (X, dashTop + H * 0.04f);
        dash.quadraticTo (X + W * 0.33f, dashTop - H * 0.07f, X + W * 0.55f, dashTop + H * 0.015f);
        dash.quadraticTo (X + W * 0.8f, dashTop + H * 0.05f, X + W, dashTop);
        dash.lineTo (X + W, Y + H);
        dash.closeSubPath();
        g.setGradientFill (juce::ColourGradient (Colour (0xff1a1b20), 0.0f, dashTop - H * 0.05f, Colour (0xff060608), 0.0f, Y + H, false));
        g.fillPath (dash);
        g.setColour (Colour (0xff34363d));
        g.strokePath (dash, juce::PathStrokeType (1.3f));
        {
            // stitched leather along the top of the dash
            Path stitch;
            juce::PathStrokeType (1.0f).createDashedStroke (stitch, dash, std::array<float, 2> { 4.0f, 3.0f }.data(), 2,
                                                            juce::AffineTransform::translation (0.0f, H * 0.012f));
            g.setColour (Colour (0x55c8a070));
            g.fillPath (stitch);
        }
        // centre console: two air vents and the hazard button above the radio, climate knobs below
        {
            const float cx2 = X + W * 0.72f;
            for (float side : { -1.0f, 1.0f })
            {
                const auto vent = Rectangle<float> (W * 0.075f, H * 0.045f).withCentre ({ cx2 + side * W * 0.055f, Y + H * 0.745f });
                g.setColour (Colour (0xff08090b));
                g.fillRoundedRectangle (vent, 3.0f);
                g.setColour (Colour (0xff2c2e35));
                g.drawRoundedRectangle (vent, 3.0f, 1.0f);
                for (int i = 1; i < 4; ++i)
                {
                    const float y = vent.getY() + vent.getHeight() * (float) i / 4.0f;
                    g.drawLine (vent.getX() + 2.0f, y + st.steer * 1.5f, vent.getRight() - 2.0f, y - st.steer * 1.5f, 1.0f);
                }
            }
            const auto hz = Rectangle<float> (H * 0.04f, H * 0.04f).withCentre ({ cx2, Y + H * 0.745f });
            g.setColour (Colour (0xff15161a));
            g.fillRoundedRectangle (hz, 2.0f);
            Path tri;
            tri.addTriangle (hz.getCentreX(), hz.getY() + hz.getHeight() * 0.2f, hz.getX() + hz.getWidth() * 0.2f, hz.getBottom() - hz.getHeight() * 0.22f,
                             hz.getRight() - hz.getWidth() * 0.2f, hz.getBottom() - hz.getHeight() * 0.22f);
            g.setColour (in.clip ? Colour (0xffff3a2a) : Colour (0xffb02a20));
            g.strokePath (tri, juce::PathStrokeType (1.2f));
            for (float side : { -1.0f, 1.0f })
            {
                const auto knob = Point<float> (cx2 + side * W * 0.065f, Y + H * 0.95f);
                const float kr = H * 0.03f;
                g.setColour (Colour (0xff17181c));
                g.fillEllipse (Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (knob));
                g.setColour (Colour (0xff34363d));
                g.drawEllipse (Rectangle<float> (kr * 2.0f, kr * 2.0f).withCentre (knob), 1.0f);
                const float ka = -2.2f + 1.6f * (side < 0 ? in.low : in.high) + 0.8f;
                g.setColour (side < 0 ? Colour (0xff4fa8ff) : Colour (0xffff6a3a));
                g.drawLine ({ knob, knob + Point<float> (std::sin (ka), -std::cos (ka)) * kr * 0.8f }, 1.5f);
            }
        }
        // the windscreen catches a faint reflection of the dash
        {
            Path refl;
            refl.startNewSubPath (X + W * 0.15f, Y + H * 0.62f); refl.lineTo (X + W * 0.42f, Y + H * 0.62f);
            refl.lineTo (X + W * 0.36f, Y + H * 0.5f); refl.lineTo (X + W * 0.19f, Y + H * 0.5f); refl.closeSubPath();
            g.setColour (Colour (0x0affffff));
            g.fillPath (refl);
        }

        // instrument cluster, seen through the wheel: its two needles are a stereo VU meter
        // (VU ballistics, 0 VU = the reference of the VU monitor); speed and gear stay digital
        const auto glowC = t[Role::beam], needleC = t[Role::accent], tickC = t[Role::screenText];
        const float gr = H * 0.095f;
        st.needleL = smooth (st.needleL, juce::jlimit (-22.0f, 4.0f, in.vuL), st.dt, 300.0f);
        st.needleR = smooth (st.needleR, juce::jlimit (-22.0f, 4.0f, in.vuR), st.dt, 300.0f);
        auto vuPos = [] (float vu)        // a real VU scale is linear in voltage
        {
            const float g0 = std::pow (10.0f, -20.0f / 20.0f), g1 = std::pow (10.0f, 3.0f / 20.0f);
            return juce::jlimit (-0.03f, 1.03f, (std::pow (10.0f, vu / 20.0f) - g0) / (g1 - g0));
        };
        auto gauge = [&] (Point<float> c, float vu, const juce::String& label, const juce::String& readout)
        {
            g.setColour (Colour (0xff050507));
            g.fillEllipse (Rectangle<float> (gr * 2.2f, gr * 2.2f).withCentre (c));
            g.setColour (glowC.withAlpha (0.55f));
            g.drawEllipse (Rectangle<float> (gr * 2.1f, gr * 2.1f).withCentre (c), 1.2f);
            const float a0 = pi * 0.8f, a1 = pi * 2.2f;
            auto angleOf = [&] (float v) { return a0 + (a1 - a0) * vuPos (v); };
            // red arc over 0 .. +3
            Path red;
            red.addCentredArc (c.x, c.y, gr * 0.9f, gr * 0.9f, 0.0f, angleOf (0.0f) + pi * 0.5f, angleOf (3.0f) + pi * 0.5f, true);
            g.setColour (Colour (0xffff3030).withAlpha (0.85f));
            g.strokePath (red, juce::PathStrokeType (gr * 0.07f));
            const int marks[] = { -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 };
            g.setFont (sans (juce::jmax (6.5f, gr * 0.15f), false));
            for (int m : marks)
            {
                const float a = angleOf ((float) m);
                const auto dir = Point<float> (std::cos (a), std::sin (a));
                const bool major = m == -20 || m == -10 || m == -5 || m == 0 || m == 3;
                g.setColour ((m > 0 ? Colour (0xffff3030) : tickC).withAlpha (major ? 0.95f : 0.6f));
                g.drawLine ({ c + dir * (gr * (major ? 0.74f : 0.82f)), c + dir * (gr * 0.95f) }, major ? 1.5f : 1.0f);
                if (major && gr > 22.0f)
                    g.drawText (m > 0 ? "+" + juce::String (m) : juce::String (m),
                                Rectangle<float> (gr * 0.4f, gr * 0.2f).withCentre (c + dir * (gr * 0.58f)), juce::Justification::centred, false);
            }
            const float vuNow = label == "VU L" ? st.needleL : st.needleR;
            const float a = angleOf (vuNow);
            const auto tip = c + Point<float> (std::cos (a), std::sin (a)) * (gr * 0.92f);
            g.setColour (needleC.withAlpha (0.35f));
            g.drawLine ({ c, tip }, 4.0f);
            g.setColour (needleC);
            g.drawLine ({ c, tip }, 1.8f);
            g.setColour (Colour (0xff202228));
            g.fillEllipse (Rectangle<float> (gr * 0.22f, gr * 0.22f).withCentre (c));
            // peak lamp
            g.setColour (vu > 2.0f ? Colour (0xffff3030) : Colour (0xff3a1010));
            g.fillEllipse (Rectangle<float> (gr * 0.12f, gr * 0.12f).withCentre (c.translated (gr * 0.45f, -gr * 0.45f)));
            g.setColour (tickC.withAlpha (0.8f));
            g.setFont (sans (juce::jmax (7.0f, gr * 0.18f), false));
            g.drawText (label, Rectangle<float> (gr * 1.4f, gr * 0.3f).withCentre (c.translated (0.0f, gr * 0.3f)), juce::Justification::centred, false);
            g.setColour (glowC);
            g.setFont (sans (juce::jmax (8.0f, gr * 0.26f)));
            g.drawText (readout, Rectangle<float> (gr * 1.5f, gr * 0.36f).withCentre (c.translated (0.0f, gr * 0.62f)), juce::Justification::centred, false);
        };
        const float kmh = st.speed * 3.6f;
        const auto cA = Point<float> (X + W * 0.24f, Y + H * 0.85f), cB = Point<float> (X + W * 0.44f, Y + H * 0.85f);
        gauge (cA, in.vuL, "VU L", juce::String (juce::roundToInt (kmh)) + " km/h");
        gauge (cB, in.vuR, "VU R", "D" + juce::String (st.carGear));
        // shift lights over the cluster: they fill with the revs and flash at the limit
        {
            const int n = 7;
            const bool limit = st.rpm > 6.4f || in.clip;
            for (int i = 0; i < n; ++i)
            {
                const float on = juce::jlimit (0.0f, 1.0f, (st.rpm - 2.5f - (float) i * 0.55f) * 2.0f);
                const auto col = i < 3 ? Colour (0xff35ff6a) : (i < 5 ? Colour (0xffffc21a) : Colour (0xffff2a2a));
                const bool flash = limit && std::fmod ((float) in.seconds * 10.0f, 1.0f) < 0.5f;
                const auto p = Point<float> (X + W * (0.27f + 0.025f * (float) i), Y + H * 0.735f);
                g.setColour (col.withAlpha (flash ? 1.0f : 0.12f + 0.88f * on));
                g.fillEllipse (Rectangle<float> (H * 0.016f, H * 0.016f).withCentre (p));
            }
        }

        // car radio: the music on its little screen
        {
            const auto screen = Rectangle<float> (W * 0.2f, H * 0.12f).withCentre ({ X + W * 0.72f, Y + H * 0.84f });
            g.setColour (Colour (0xff050608));
            g.fillRoundedRectangle (screen.expanded (4.0f), 4.0f);
            g.setColour (Colour (0xff2a2c33));
            g.drawRoundedRectangle (screen.expanded (4.0f), 4.0f, 1.2f);
            const float bw = screen.getWidth() / 24.0f;
            for (size_t b = 0; b < in.bands.size(); ++b)
            {
                const float h = screen.getHeight() * 0.7f * juce::jlimit (0.02f, 1.0f, in.bands[b]);
                g.setColour (t[Role::beamAlt].interpolatedWith (glowC, (float) b / 24.0f).withAlpha (0.9f));
                g.fillRect (screen.getX() + (float) b * bw + 1.0f, screen.getBottom() - 2.0f - h, bw - 2.0f, h);
            }
            g.setColour (tickC.withAlpha (0.85f));
            g.setFont (sans (juce::jmax (7.0f, H * 0.03f)));
            g.drawText (in.silent ? "RADIO  --.-" : "RADIO  98.4 FM", screen.withHeight (H * 0.04f).translated (0.0f, 2.0f), juce::Justification::centred, false);
        }

        // steering wheel (we drive on the left), turning with the lane changes
        {
            const auto c = Point<float> (X + W * 0.34f, Y + H * 1.2f);
            const float R = H * 0.44f, th = H * 0.05f;
            juce::Graphics::ScopedSaveState s (g);
            g.addTransform (juce::AffineTransform::rotation (st.steer * 0.9f, c.x, c.y));
            Path ring;
            ring.addCentredArc (c.x, c.y, R, R, 0.0f, -pi * 0.62f, pi * 0.62f, true);
            g.setColour (Colour (0xff0e0f12));
            g.strokePath (ring, juce::PathStrokeType (th, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (Colour (0xff3a3d45));
            g.strokePath (ring, juce::PathStrokeType (th * 0.18f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                          juce::AffineTransform::translation (0.0f, -th * 0.3f));
            // spokes and hub
            for (float a : { -1.25f, 1.25f })
            {
                Path spoke;
                spoke.startNewSubPath (c); spoke.lineTo (c + Point<float> (std::sin (a), -std::cos (a)) * R);
                g.setColour (Colour (0xff121317));
                g.strokePath (spoke, juce::PathStrokeType (th * 0.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour (Colour (0xff15161a));
            g.fillEllipse (Rectangle<float> (R * 0.55f, R * 0.55f).withCentre (c));
            g.setColour (t[Role::accent].withAlpha (0.8f));
            g.drawEllipse (Rectangle<float> (R * 0.16f, R * 0.12f).withCentre (c.translated (0.0f, -R * 0.12f)), 1.5f);
        }
    }

    //==========================================================================
    //  13  FRACTALS: a Julia set that breathes with the music (its shape follows
    //  the bass and the mids, it zooms on the beats, the colours cycle with the
    //  level), and a kaleidoscope of branches on top grown from the spectrum.
    //==========================================================================
    void buildPalette (const Theme& t, State& st)
    {
        const auto key = t[Role::screen].getARGB() ^ (t[Role::beam].getARGB() * 3u) ^ (t[Role::beamAlt].getARGB() * 7u) ^ (t[Role::accent].getARGB() * 13u);
        if (key == st.paletteKey && st.paletteKey != 0) return;
        st.paletteKey = key;
        juce::ColourGradient grad;
        const auto deep = t[Role::screen].interpolatedWith (juce::Colours::black, 0.3f);
        grad.addColour (0.0,  deep);
        grad.addColour (0.2,  t[Role::beamAlt].darker (0.4f));
        grad.addColour (0.42, t[Role::beam]);
        grad.addColour (0.6,  juce::Colours::white.interpolatedWith (t[Role::beam], 0.35f));
        grad.addColour (0.78, t[Role::accent]);
        grad.addColour (1.0,  deep);                       // cyclic: the colours can rotate forever
        for (int i = 0; i < 256; ++i)
            st.palette[(size_t) i] = grad.getColourAtPosition ((double) i / 256.0).getPixelARGB();
    }

    void kaleidoBranch (Path& p, Point<float> a, float angle, float len, int depth, float spread, const Input& in)
    {
        const auto b = a + Point<float> (std::cos (angle), std::sin (angle)) * len;
        p.startNewSubPath (a);
        p.lineTo (b);
        if (depth <= 0) return;
        const float band = in.bands[(size_t) juce::jlimit (0, 23, 4 + depth * 3)];
        const float shrink = 0.6f + 0.18f * band;
        kaleidoBranch (p, b, angle - spread, len * shrink, depth - 1, spread * 1.04f, in);
        kaleidoBranch (p, b, angle + spread, len * shrink, depth - 1, spread * 1.04f, in);
    }

    /** Renders the Julia set for c into st.fracBuf: a view centred on `centre`, `halfH` high, turned by `rot`.
        `shift` is subtracted from the smooth escape count (keeps the colours continuous across the zoom loop). */
    void renderJulia (State& st, int w, int h, std::complex<double> c, std::complex<double> centre, double halfH, double rot,
                      double shift, int maxIter, int hueOff, juce::PixelARGB inside, std::vector<juce::PixelARGB>& out)
    {
        out.resize ((size_t) (w * h));
        const double scale = 2.0 * halfH / (double) h;
        const double ca = std::cos (rot), sa = std::sin (rot);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const double px = (x - w * 0.5) * scale, py = (y - h * 0.5) * scale;
                double zx = centre.real() + px * ca - py * sa, zy = centre.imag() + px * sa + py * ca;
                int it = 0;
                double m = 0.0;
                for (; it < maxIter; ++it)
                {
                    const double xx = zx * zx, yy = zy * zy;
                    m = xx + yy;
                    if (m > 32.0) break;
                    zy = 2.0 * zx * zy + c.imag();
                    zx = xx - yy + c.real();
                }
                juce::PixelARGB col = inside;
                if (it < maxIter)
                {
                    // dark far from the set, glowing filaments close to it
                    const double smoothIt = (double) it + 1.0 - std::log2 (std::log2 (juce::jmax (1.0001, m)) * 0.5) - shift;
                    const double k = juce::jlimit (0.0, 1.0, smoothIt / 28.0);
                    const auto pc = st.palette[(size_t) (((int) (smoothIt * 10.0) + hueOff) & 255)];
                    const int v = (int) (256.0 * std::pow (k, 0.6));
                    col.setARGB (255, (juce::uint8) juce::jmax ((int) inside.getRed(),   (pc.getRed()   * v) >> 8),
                                      (juce::uint8) juce::jmax ((int) inside.getGreen(), (pc.getGreen() * v) >> 8),
                                      (juce::uint8) juce::jmax ((int) inside.getBlue(),  (pc.getBlue()  * v) >> 8));
                }
                out[(size_t) (y * w + x)] = col;
            }
    }

    void paintFractal (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        buildPalette (t, st);
        const float dt = st.dt;
        // the shape wanders along the most beautiful family of Julia sets (|c| ~ 0.7885), moved by the music
        st.fracT += dt * (0.03f + 0.12f * in.level + 0.08f * in.mid);
        st.fracHue += dt * (in.silent ? 6.0f : 14.0f + 60.0f * in.level);
        st.spin += dt * (0.06f + 0.5f * in.level);
        const double rad = 0.7885 + 0.010 * (in.low - 0.5f) + 0.005 * std::sin (in.seconds * 0.7);
        const std::complex<double> c = std::polar (rad, (double) st.fracT);

        // Infinite zoom.  Near its fixed point b = (1 - sqrt(1 - 4c)) / 2 (repelling for every c on this
        // circle: it is outside the main cardioid) the arms of the Julia set meet and wind around b, and the
        // set is self-similar: z -> z^2 + c maps it onto itself, scaled by |l| and turned by arg(l), l = 2b.
        // So zooming in by |l| (and turning back by arg l) shows the same picture again: the zoom loops
        // forever without ever getting deeper (or slower).  Speed: faster with the music, a kick on the beats.
        const auto b = (1.0 - std::sqrt (1.0 - 4.0 * c)) * 0.5;
        const auto lam = 2.0 * b;
        const double L = juce::jmax (1.2, std::abs (lam)), theta = std::arg (lam);
        st.fracU += (double) dt * (0.10 + 0.35 * in.level + 0.6 * in.beat);
        st.fracU -= std::floor (st.fracU);
        const double u = st.fracU;
        const double halfH0 = 0.9;
        const int div = bg ? 6 : 3;
        const int w = juce::jmax (8, (int) std::ceil (r.getWidth() / (float) div)), h = juce::jmax (8, (int) std::ceil (r.getHeight() / (float) div));
        if (! st.fractal.isValid() || st.fractal.getWidth() != w || st.fractal.getHeight() != h)
            st.fractal = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        const int maxIter = bg ? 32 : 48;
        const int hueOff = (int) st.fracHue;
        const auto inside = t[Role::screen].darker (0.3f).getPixelARGB();
        const double rot0 = st.spin * 0.15;
        renderJulia (st, w, h, c, b, halfH0 * std::pow (L, -u), rot0 - theta * u, u, maxIter, hueOff, inside, st.fracBuf);
        // the end of the loop is not a perfect copy of its start far from b: cross-fade the last stretch
        // with the picture one step further out, so the wrap never shows
        const double fadeFrom = 0.84;
        if (u > fadeFrom)
        {
            static thread_local std::vector<juce::PixelARGB> outer;
            renderJulia (st, w, h, c, b, halfH0 * std::pow (L, 1.0 - u), rot0 - theta * (u - 1.0), u - 1.0, maxIter, hueOff, inside, outer);
            const int a = (int) (256.0 * (u - fadeFrom) / (1.0 - fadeFrom));
            for (size_t i = 0; i < st.fracBuf.size(); ++i)
            {
                auto& p = st.fracBuf[i];
                const auto& q = outer[i];
                p.setARGB (255, (juce::uint8) ((p.getRed()   * (256 - a) + q.getRed()   * a) >> 8),
                                (juce::uint8) ((p.getGreen() * (256 - a) + q.getGreen() * a) >> 8),
                                (juce::uint8) ((p.getBlue()  * (256 - a) + q.getBlue()  * a) >> 8));
            }
        }
        {
            // a soft blur (centre x4 + the 4 neighbours) takes the speckle off the boundary
            juce::Image::BitmapData bd (st.fractal, juce::Image::BitmapData::writeOnly);
            const auto& B = st.fracBuf;
            for (int y = 0; y < h; ++y)
            {
                auto* line = bd.getLinePointer (y);
                const int yu = juce::jmax (0, y - 1) * w, yd = juce::jmin (h - 1, y + 1) * w, yc = y * w;
                for (int x = 0; x < w; ++x)
                {
                    const int xl = juce::jmax (0, x - 1), xr = juce::jmin (w - 1, x + 1);
                    const auto& p0 = B[(size_t) (yc + x)];
                    const auto& up = B[(size_t) (yu + x)]; const auto& dn = B[(size_t) (yd + x)];
                    const auto& lf = B[(size_t) (yc + xl)]; const auto& rt = B[(size_t) (yc + xr)];
                    auto* px = reinterpret_cast<juce::PixelRGB*> (line + x * bd.pixelStride);
                    px->setARGB (255,
                                 (juce::uint8) ((p0.getRed()   * 4 + up.getRed()   + dn.getRed()   + lf.getRed()   + rt.getRed())   >> 3),
                                 (juce::uint8) ((p0.getGreen() * 4 + up.getGreen() + dn.getGreen() + lf.getGreen() + rt.getGreen()) >> 3),
                                 (juce::uint8) ((p0.getBlue()  * 4 + up.getBlue()  + dn.getBlue()  + lf.getBlue()  + rt.getBlue())  >> 3));
                }
            }
        }
        {
            juce::Graphics::ScopedSaveState s (g);
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImage (st.fractal, r, juce::RectanglePlacement::stretchToFit);
        }

        // nested kaleidoscopes grown from the spectrum, endlessly growing out of the centre
        // (each ring becomes the next one: the same infinite fall as the set behind)
        if (! bg || in.level > 0.05f)
        {
            const double K = 2.4;
            st.kalU += (double) dt * (0.08 + 0.3 * in.level + 0.4 * in.beat);
            st.kalU -= std::floor (st.kalU);
            const auto centre = r.getCentre();
            const float unit = juce::jmin (r.getWidth(), r.getHeight());
            const float spread = 0.32f + 0.55f * in.mid + 0.2f * in.high;
            const float alpha = in.silent ? 0.2f : 0.35f + 0.45f * in.level;
            for (int level = 0; level < 4; ++level)
            {
                const float scale = (float) std::pow (K, (double) level + st.kalU - 2.0);   // smallest -> biggest
                const float base = unit * 0.09f * scale;
                if (base < 2.0f) continue;
                // fade in from the centre, fade out as it grows past the frame
                const float fade = juce::jlimit (0.0f, 1.0f, (float) (level + st.kalU) / 1.2f) * juce::jlimit (0.0f, 1.0f, (3.6f - (float) (level + st.kalU)) / 1.2f);
                Path p;
                for (int k = 0; k < 6; ++k)
                {
                    const float a = st.spin * (level % 2 == 0 ? 1.0f : -1.0f) + (float) k * pi / 3.0f;
                    kaleidoBranch (p, centre, a, base, bg ? 3 : 4, spread, in);
                }
                g.setColour (t[Role::beam].withAlpha (0.2f * alpha * fade));
                g.strokePath (p, juce::PathStrokeType (bg ? 3.5f : 4.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (juce::Colours::white.interpolatedWith (level % 2 == 0 ? t[Role::beam] : t[Role::beamAlt], 0.4f).withAlpha (0.8f * alpha * fade));
                g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
        }
        // a flash in the middle on the hits
        if (in.beat > 0.05f && ! in.silent)
        {
            const auto centre = r.getCentre();
            const float R = juce::jmin (r.getWidth(), r.getHeight()) * (0.2f + 0.25f * in.beat);
            g.setGradientFill (juce::ColourGradient (t[Role::accent].withAlpha (0.2f * in.beat), centre, t[Role::accent].withAlpha (0.0f), centre.translated (R, 0.0f), true));
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (centre));
        }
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
        case towers:     paintTowers (g, area, t, in, st, asBackground); break;
        case aurora:     paintAurora (g, area, t, in, st, asBackground); break;
        case lissajous:  paintLissajous (g, area, t, in, st, asBackground); break;
        case machine:    paintMachine (g, area, t, in, st, asBackground); break;
        case skyline:    paintSkyline (g, area, t, in, st, asBackground); break;
        case tunnel:     paintTunnel (g, area, t, in, st, asBackground); break;
        case farm:       paintFarm (g, area, t, in, st, asBackground, characters); break;
        case highway:
            paintHighway (g, area, t, in, st, asBackground);
            if (! asBackground && characters) paintCockpit (g, area, t, in, st);
            break;
        case fractal:    paintFractal (g, area, t, in, st, asBackground); break;
        case hyperdrive:
        default:         paintHyperdrive (g, area, t, in, st, asBackground, characters); break;
    }
}

//==============================================================================
//  ROAM: Boi Burro's animals visiting the other windows of a group
//==============================================================================
namespace
{
    /** The windows reachable on foot from home: a chain of bodies side by side. */
    std::vector<Rectangle<float>> walkableRow (Rectangle<float> home, const std::vector<Roam::Window>& others)
    {
        std::vector<Rectangle<float>> row { home };
        for (bool grew = true; grew;)
        {
            grew = false;
            for (auto& w : others)
            {
                const auto b = w.body;
                if (std::find (row.begin(), row.end(), b) != row.end()) continue;
                for (auto& r : row)
                {
                    const float overlap = juce::jmin (r.getBottom(), b.getBottom()) - juce::jmax (r.getY(), b.getY());
                    const bool beside = std::abs (r.getRight() - b.getX()) <= 3.0f || std::abs (b.getRight() - r.getX()) <= 3.0f;
                    if (beside && overlap > 0.4f * juce::jmin (r.getHeight(), b.getHeight()))
                    {
                        row.push_back (b);
                        grew = true;
                        break;
                    }
                }
            }
        }
        return row;
    }

    const juce::StringArray& roamRemarks (bool ox)
    {
        static const juce::StringArray oxSays { "MUU?", "QUE GRAVES!", juce::String (juce::CharPointer_UTF8 ("ISTO MEXE!")) };
        static const juce::StringArray donkeySays { juce::String (juce::CharPointer_UTF8 ("I-\xc3\x93?")), "QUE AGUDOS!", "OLHA O PICO!" };
        return ox ? oxSays : donkeySays;
    }
}

juce::Rectangle<float> Roam::walkerBounds (const Walker& w) const
{
    const auto feet = homeBody.getTopLeft() + Point<float> (w.x, w.feetY);
    // the animal, its bubble above and some slack for the legs and tail
    return Rectangle<float> (feet.x - 150.0f * w.scale - 120.0f, feet.y - 250.0f * w.scale - 10.0f,
                             300.0f * w.scale + 240.0f, 262.0f * w.scale + 14.0f);
}

void Roam::update (Rectangle<float> scene, Rectangle<float> home, const std::vector<Window>& others, const Input& in, State& st)
{
    const float dt = lastMs > 0.0 ? juce::jlimit (0.0f, 0.1f, (float) (in.seconds - lastMs)) : 0.016f;
    lastMs = in.seconds;

    sceneArea = scene;
    homeBody = home;
    neighbours = others;
    active = true;

    const auto O = home.getTopLeft();
    const auto L = farmLayout (scene, false);
    unit = L.s;
    birdScale = L.s * 1.5f * 0.9f;
    nod = st.nod; ear = st.ear; jaw = st.donkeyJaw; tail = st.tail;
    seconds = in.seconds;
    lines = farmLines (st, in.seconds);

    // everything below is relative to the home body, so the animals move with the group
    std::vector<Rectangle<float>> row;
    for (auto& r : walkableRow (home, others)) row.push_back (r - O);
    const auto homeRel = home - O;
    auto placeAt = [&] (float x) -> const Rectangle<float>*
    {
        for (auto& r : row)
            if (x >= r.getX() && x < r.getRight()) return &r;
        return nullptr;
    };

    const bool calm = in.silent || st.night > 0.2f || st.silentFor > 1.5f;
    const Point<float> donkeyHome = L.donkeyAt - O, oxHome = L.oxAt - O;
    ox.isOx = true;
    ox.homeScale = L.s;            ox.homeDir = -1.0f;      // the ox looks left, at the donkey
    donkey.homeScale = L.s * 0.92f; donkey.homeDir = 1.0f;

    // now and then one of them goes for a walk into a neighbouring window
    if (nextTrip <= 0.0) nextTrip = in.seconds + 6.0 + 6.0 * rng.nextFloat();
    if (row.size() > 1 && ! calm && ox.stage == 0 && donkey.stage == 0 && in.seconds >= nextTrip)
    {
        std::vector<const Rectangle<float>*> places;
        for (auto& r : row)
            if (r != homeRel) places.push_back (&r);
        const auto& dest = *places[(size_t) rng.nextInt ((int) places.size())];
        const bool toTheRight = dest.getCentreX() > homeRel.getCentreX();
        // the ox lives on the right of the scene, the donkey on the left: usually the nearer one goes
        auto& w = ((rng.nextFloat() < 0.75f) == toTheRight) ? ox : donkey;
        const auto at = w.isOx ? oxHome : donkeyHome;
        w.stage = 1;
        w.x = at.x; w.feetY = at.y; w.scale = w.homeScale;
        w.target = dest.getX() + dest.getWidth() * (0.3f + 0.4f * rng.nextFloat());
        w.dir = w.target > w.x ? 1.0f : -1.0f;
        w.turned = false;
        (w.isOx ? st.oxAway : st.donkeyAway) = true;
        nextTrip = in.seconds + 16.0 + 14.0 * rng.nextFloat();
    }

    auto stepWalker = [&] (Walker& w, Point<float> at, bool& awayFlag)
    {
        if (w.stage == 0) { awayFlag = false; return; }
        if ((calm || row.size() < 2) && w.stage != 3) { w.stage = 3; w.target = at.x; }
        if (w.stage == 3) w.target = at.x;                  // home may have moved (resize)
        const float speed = (w.isOx ? 34.0f : 44.0f) * w.homeScale * (calm ? 2.2f : 1.0f) * (1.0f + 0.6f * in.level);

        if (w.stage == 1 || w.stage == 3)
        {
            const float d = w.target - w.x, step = speed * dt;
            if (std::abs (d) <= step)
            {
                w.x = w.target;
                if (w.stage == 1)
                {
                    w.stage = 2;
                    w.arrived = in.seconds;
                    w.until = in.seconds + 4.0 + 3.0 * rng.nextFloat();
                    w.remark = rng.nextFloat() < 0.7f ? rng.nextInt (roamRemarks (w.isOx).size()) : -1;
                }
                else
                {
                    w.stage = 0;
                    w.dir = w.homeDir;
                    awayFlag = false;           // the scene draws it again, in the same spot
                    return;
                }
            }
            else
            {
                w.x += d > 0.0f ? step : -step;
                w.dir = d > 0.0f ? 1.0f : -1.0f;
                w.walk += dt * speed / (7.0f * w.homeScale);
            }
        }
        else if (w.stage == 2)
        {
            // looks around the window it visits (turns once), nods to the music, then goes home
            if (! w.turned && in.seconds > w.arrived + (w.until - w.arrived) * 0.5)
            {
                w.turned = true;
                w.dir = -w.dir;
            }
            if (in.seconds >= w.until) { w.stage = 3; w.target = at.x; }
        }

        // the floor and the size of the place it is in (it shrinks to fit a small window)
        const auto* place = placeAt (w.x);
        float wantY = at.y, wantScale = w.homeScale;
        if (place != nullptr && *place != homeRel)
        {
            wantY = place->getBottom() - 5.0f;
            wantScale = juce::jlimit (w.homeScale * 0.35f, w.homeScale, (place->getHeight() - 30.0f) / 165.0f);
        }
        w.feetY += (wantY - w.feetY) * juce::jmin (1.0f, dt * 7.0f);
        w.scale += (wantScale - w.scale) * juce::jmin (1.0f, dt * 5.0f);
    };
    stepWalker (ox, oxHome, st.oxAway);
    stepWalker (donkey, donkeyHome, st.donkeyAway);

    // birds that just took off fly out over the group, land on another window, come back
    if (! others.empty() && ! calm)
        for (int i = 0; i < (int) st.birds.size(); ++i)
        {
            auto& b = st.birds[(size_t) i];
            if (b.mode != 1 || in.seconds - b.since > 0.5) continue;
            const auto& dest = others[(size_t) rng.nextInt ((int) others.size())].body - O;
            Flyer f;
            f.bird = i;
            f.from = f.pos = L.tree (b.x, b.y) - O;
            f.to = { dest.getX() + dest.getWidth() * (0.1f + 0.8f * rng.nextFloat()), dest.getBottom() - 4.0f - 3.0f * birdScale };
            f.length = juce::jlimit (1.0f, 4.0f, f.from.getDistanceFrom (f.to) / 170.0f);
            f.phase = b.phase;
            f.dir = f.to.x >= f.from.x ? 1.0f : -1.0f;
            b.mode = 3;
            flyers.push_back (f);
        }
    for (auto& f : flyers)
    {
        if (f.bird < 0 || f.bird >= (int) st.birds.size()) { f.stage = 0; continue; }
        auto& b = st.birds[(size_t) f.bird];
        const auto perch = L.tree (b.homeX, b.homeY) - O;
        if (calm && f.stage != 3) { f.stage = 3; f.from = f.pos; f.t = 0.0f; f.length = juce::jlimit (0.8f, 3.0f, f.pos.getDistanceFrom (perch) / 220.0f); }
        if (f.stage == 1 || f.stage == 3)
        {
            if (f.stage == 3) f.to = perch;
            f.t = juce::jmin (1.0f, f.t + dt / f.length);
            const float e = f.t * f.t * (3.0f - 2.0f * f.t);
            const Point<float> ctrl { (f.from.x + f.to.x) * 0.5f, juce::jmin (f.from.y, f.to.y) - 50.0f - 0.2f * std::abs (f.to.x - f.from.x) };
            const float u = 1.0f - e;
            f.pos = f.from * (u * u) + ctrl * (2.0f * u * e) + f.to * (e * e);
            f.phase += dt * 22.0f;
            f.dir = f.to.x >= f.from.x ? 1.0f : -1.0f;
            if (f.t >= 1.0f)
            {
                if (f.stage == 1) { f.stage = 2; f.until = in.seconds + 2.5 + 3.0 * rng.nextFloat(); }
                else { b.mode = 0; b.x = b.homeX; b.y = b.homeY; f.stage = 0; }
            }
        }
        else if (f.stage == 2)
        {
            // pecking around on the other window, hopping to the highs
            f.pos.y = f.to.y - std::max (0.0f, std::sin ((float) in.seconds * 9.0f + f.phase)) * 3.0f * in.high * birdScale;
            if (rng.nextFloat() < dt * 0.4f) f.dir = -f.dir;
            if (in.seconds >= f.until)
            {
                f.stage = 3; f.from = f.pos; f.t = 0.0f;
                f.length = juce::jlimit (1.0f, 4.0f, f.pos.getDistanceFrom (perch) / 170.0f);
            }
        }
    }
    flyers.erase (std::remove_if (flyers.begin(), flyers.end(), [] (const Flyer& f) { return f.stage == 0; }), flyers.end());
    finish (st);
}

void Roam::finish (State&)
{
    Rectangle<float> drawn;
    for (auto* w : { &ox, &donkey })
        if (w->stage != 0) drawn = drawn.isEmpty() ? walkerBounds (*w) : drawn.getUnion (walkerBounds (*w));
    for (auto& f : flyers)
    {
        const auto b = Rectangle<float> (24.0f * birdScale, 24.0f * birdScale).withCentre (homeBody.getTopLeft() + f.pos);
        drawn = drawn.isEmpty() ? b : drawn.getUnion (b);
    }
    dirtyArea = lastDrawn.isEmpty() ? drawn : (drawn.isEmpty() ? lastDrawn : lastDrawn.getUnion (drawn));
    lastDrawn = drawn;
}

void Roam::stop (State& st)
{
    for (auto& f : flyers)
        if (f.bird >= 0 && f.bird < (int) st.birds.size())
        {
            auto& b = st.birds[(size_t) f.bird];
            b.mode = 0; b.x = b.homeX; b.y = b.homeY;
        }
    flyers.clear();
    ox.stage = donkey.stage = 0;
    st.oxAway = st.donkeyAway = false;
    dirtyArea = lastDrawn;
    lastDrawn = {};
    active = false;
    nextTrip = 0.0;
}

void Roam::paint (juce::Graphics& g, Rectangle<float> body) const
{
    if (! active || lastDrawn.isEmpty() || ! lastDrawn.intersects (body)) return;
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (body.toNearestInt());
    const auto O = homeBody.getTopLeft();

    // the window an animal stands in: its bubble stays inside it
    auto windowAt = [&] (Point<float> p)
    {
        if (homeBody.contains (p)) return homeBody;
        for (auto& w : neighbours)
            if (w.body.contains (p)) return w.body;
        return homeBody;
    };
    const auto ink = Colour (0xff22180f), paper = Colour (0xfffffbf0);
    auto bubble = [&] (const juce::String& text, Point<float> feet, float sc, float dir, double start, double length)
    {
        const float age = (float) (seconds - start);
        if (age < 0.0f || age > (float) length) return;
        const float a = juce::jlimit (0.0f, 1.0f, juce::jmin (age / 0.12f, ((float) length - age) / 0.3f));
        float k = juce::jmax (0.72f, sc);       // never smaller than readable (13 px lettering)
        const auto mouth = feet.translated (dir * 70.0f * sc, -110.0f * sc);
        const auto area = windowAt (feet.translated (0.0f, -4.0f)).reduced (3.0f);
        // long lines shrink to fit the window they are said in
        k = juce::jmax (0.55f, juce::jmin (k, (area.getWidth() - 4.0f) / juce::jmax (1.0f, suite::textWidth (comicFont (18.6f), text) + 22.0f)));
        const auto f = comicFont (18.6f * k);
        const float w = suite::textWidth (f, text) + 22.0f * k;
        auto box = Rectangle<float> (w, 30.0f * k).withCentre (mouth.translated (-dir * 20.0f * sc, -62.0f * sc));
        box = box.withX (juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - w), box.getX()))
                 .withY (juce::jmax (area.getY() + 2.0f, box.getY()));
        speechBubble (g, box, mouth, text, paper, ink, a);
    };

    for (auto* w : { &donkey, &ox })
    {
        if (w->stage == 0 || ! walkerBounds (*w).intersects (body)) continue;
        const bool moving = w->stage == 1 || w->stage == 3;
        const auto feet = O + Point<float> (w->x, w->feetY);
        const float bob = moving ? -std::abs (std::sin (w->walk)) * 2.5f * w->scale : 0.0f;
        const auto xf = juce::AffineTransform::scale (w->dir * w->scale, w->scale).translated (feet.x, feet.y + bob);
        if (w->isOx)
        {
            OxPose op;
            op.nod = w->stage == 2 ? nod : nod * 0.3f;
            op.tail = std::sin ((float) seconds * 1.6f) * 0.7f;
            op.walk = w->walk; op.stride = moving ? 0.38f : 0.0f;
            drawOx (g, xf, op);
        }
        else
        {
            DonkeyPose dp;
            dp.ear = ear; dp.jaw = jaw; dp.tail = tail;
            dp.walk = w->walk; dp.stride = moving ? 0.42f : 0.0f;
            drawDonkey (g, xf, dp);
        }

        // what they say out there (they still talk to each other across the windows)
        bool talking = false;
        for (auto& line : lines)
            if (line.ox == w->isOx)
            {
                bubble (line.text, feet, w->scale, w->dir, line.start, line.length);
                talking = true;
            }
        if (! talking && w->stage == 2 && w->remark >= 0)
            bubble (roamRemarks (w->isOx)[w->remark], feet, w->scale, w->dir, w->arrived + 0.3, 1.8);
    }
    // dark against the sky of the scene, light over the (dark) screens of the other windows
    for (auto& f : flyers)
    {
        const auto p = O + f.pos;
        bird (g, p, birdScale, f.phase, f.stage != 2, f.dir, sceneArea.contains (p) ? Colour (0xff2b2420) : Colour (0xffeee3cc));
    }
}

} // namespace suite::scene
