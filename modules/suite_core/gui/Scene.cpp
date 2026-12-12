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
    juce::Image gradientImage (Rectangle<int> size, Colour top, Colour bottom, float bottomAt)
    {
        juce::Image img (juce::Image::RGB, juce::jmax (1, size.getWidth()), juce::jmax (1, size.getHeight()), false);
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
    //  1  HYPERDRIVE: the spectrum as a 3D terrain flying towards the viewer
    //==========================================================================
    void paintHyperdrive (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        constexpr int cols = 27, numRows = 24;
        const float spacing = 1.0f, halfWidth = 16.0f;
        const auto beam = t[Role::beam], alt = t[Role::beamAlt], accent = t[Role::accent];
        const auto ground = t[Role::screen].darker (0.4f);

        // sky
        const float horizonY = r.getY() + r.getHeight() * 0.5f;
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (r.toNearestInt(), t[Role::screen].darker (0.6f), accent.withMultipliedBrightness (0.45f).withMultipliedSaturation (0.8f), 0.5f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        // stars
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

        // terrain rows: each new row is the spectrum right now; the rows travel towards you.
        // Low frequencies rise next to the road, highs on the far sides; the road itself trembles with the waveform.
        if (st.rows.size() != (size_t) numRows)
        {
            st.rows.assign ((size_t) numRows, {});
            for (auto& row : st.rows) row.fill (0.0f);
        }
        const float speed = (bg ? 3.5f : 5.0f) + 12.0f * in.level + 8.0f * in.beat;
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
                if (side < 0.12f)
                {
                    const int k = juce::jlimit (0, 63, (int) ((float) c / (float) (cols - 1) * 63.0f));
                    row[(size_t) c] = 0.25f * std::abs (in.wave[(size_t) k]) * (0.4f + in.level);
                    continue;
                }
                const float m = juce::jlimit (0.0f, 1.0f, (side - 0.12f) / 0.88f);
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
                const float ramp = juce::jlimit (0.0f, 1.0f, (side - 0.12f) / 0.18f);
                row[(size_t) c] = ramp * (0.2f + 5.2f * std::pow (band, 1.35f) * (0.8f + 0.2f * n) + 0.5f * n * m);
            }
            st.rows.erase (st.rows.begin());
            st.rows.push_back (row);
        }

        // every beat sends a wave of light from the horizon towards you
        if (in.beat > 0.95f && st.lastBeat <= 0.95f)
            for (auto& p : st.pulses)
                if (p < 0.0f) { p = 1.2f + (float) numRows * spacing; break; }
        st.lastBeat = in.beat;
        for (auto& p : st.pulses)
            if (p >= 0.0f) { p -= st.dt * (18.0f + speed); if (p < 0.4f) p = -1.0f; }

        // horizon line (behind the mountains)
        g.setColour (beam.withAlpha (0.6f));
        g.fillRect (r.getX(), horizonY - 0.5f, r.getWidth(), 1.0f);

        const float camH = 2.4f, f = r.getWidth() * 0.55f;
        auto project = [&] (float x, float y, float z) { return Point<float> (r.getCentreX() + x / z * f, horizonY + (camH - y) / z * f); };
        const float hotLevel = 1.7f;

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
                const float x = -halfWidth + 2.0f * halfWidth * (float) c / (float) (cols - 1);
                pts[(size_t) c] = project (x, hs[(size_t) c], z);
                maxH = juce::jmax (maxH, hs[(size_t) c]);
            }
            // how close is a beat wave to this row
            float pulse = 0.0f;
            for (auto p : st.pulses)
                if (p >= 0.0f) pulse = juce::jmax (pulse, 1.0f - std::abs (p - z) / 1.3f);
            pulse = juce::jlimit (0.0f, 1.0f, pulse);

            // surface between this row and the farther one (strip fill: ~1x overdraw)
            const auto stripCol = ground.interpolatedWith (alt, juce::jlimit (0.0f, 0.22f, maxH * 0.035f))
                                        .interpolatedWith (accent, 0.35f * pulse);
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
                below.startNewSubPath (pts[0].x, r.getBottom() + 4.0f);
                for (int c = 0; c < cols; ++c) below.lineTo (pts[(size_t) c]);
                below.lineTo (pts[cols - 1].x, r.getBottom() + 4.0f);
                below.closeSubPath();
                g.setColour (ground);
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
            const auto coolCol = beam.interpolatedWith (accent, pulse);
            const auto hotCol  = alt.interpolatedWith (juce::Colours::white, 0.25f * pulse);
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
                    if (hs[(size_t) c] > 3.2f)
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
    //  2  COMIC: masked villain on the mic
    //==========================================================================
    const char* const comicWords[] = { "BOOM!", "BAM!", "POW!", "WHAM!", "THUD!", "BLAM!" };

    void makeHalftone (State& st, Rectangle<int> size, const Theme& t)
    {
        st.halftone = juce::Image (juce::Image::ARGB, juce::jmax (1, size.getWidth()), juce::jmax (1, size.getHeight()), true);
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
    void villain (juce::Graphics& g, Point<float> base, float H, float jaw, float beat, const Theme& t, double seconds)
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

        // villain
        st.jaw = smooth (st.jaw, in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.mid * 1.4f + in.level * 0.4f), st.dt, 45.0f);
        const float H = juce::jmin (r.getHeight() * 0.9f, r.getWidth() * (bg ? 0.4f : 0.9f));
        if (characters)
            villain (g, { focus.x, r.getBottom() + 2.0f }, H, st.jaw, in.beat, t, in.seconds);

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
        st.hills = juce::Image (juce::Image::ARGB, juce::jmax (1, size.getWidth()), juce::jmax (1, size.getHeight()), true);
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
            st.sky = gradientImage (r.toNearestInt(), dayTop, dayLow, 0.56f);
            st.skyNight = gradientImage (r.toNearestInt(), nightTop, nightLow, 0.56f);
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
        case farm:       paintFarm (g, area, t, in, st, asBackground, characters); break;
        case hyperdrive:
        default:         paintHyperdrive (g, area, t, in, st, asBackground, characters); break;
    }
}

} // namespace suite::scene
