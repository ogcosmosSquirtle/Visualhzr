#include <complex>
#include "Render3D.h"
#include "MarsPictures.h"
#include "ScopePictures.h"
#if JUCE_INTEL
 #include <emmintrin.h>
#elif defined (__aarch64__) || defined (_M_ARM64)
 #include <arm_neon.h>
#endif

namespace suite::scene
{

//==============================================================================
/**
    The Mandelbrot dive's renderer: works on its own low-priority thread, so the deep
    zoom (hundreds of iterations per pixel) never slows the interface.  The view asks for
    a picture of a given window of the complex plane; the thread renders it and hands it
    back with the escape counts (the autopilot reads them to find where the detail is).
*/

/** Two points of the plane at once: what the processor offers everywhere (SSE2, or NEON on a Mac's own chips). */
struct Two
{
   #if JUCE_INTEL
    __m128d v;
    static Two of (double a, double b) noexcept         { return { _mm_set_pd (b, a) }; }
    friend Two operator+ (Two a, Two b) noexcept        { return { _mm_add_pd (a.v, b.v) }; }
    friend Two operator- (Two a, Two b) noexcept        { return { _mm_sub_pd (a.v, b.v) }; }
    friend Two operator* (Two a, Two b) noexcept        { return { _mm_mul_pd (a.v, b.v) }; }
    /** Bit 0: a > b in the first; bit 1: in the second. */
    static int greater (Two a, Two b) noexcept          { return _mm_movemask_pd (_mm_cmpgt_pd (a.v, b.v)); }
    double operator[] (int i) const noexcept            { double d[2]; _mm_storeu_pd (d, v); return d[i]; }
   #elif defined (__aarch64__) || defined (_M_ARM64)
    float64x2_t v;
    static Two of (double a, double b) noexcept         { const double d[2] = { a, b }; return { vld1q_f64 (d) }; }
    friend Two operator+ (Two a, Two b) noexcept        { return { vaddq_f64 (a.v, b.v) }; }
    friend Two operator- (Two a, Two b) noexcept        { return { vsubq_f64 (a.v, b.v) }; }
    friend Two operator* (Two a, Two b) noexcept        { return { vmulq_f64 (a.v, b.v) }; }
    static int greater (Two a, Two b) noexcept          { const auto m = vcgtq_f64 (a.v, b.v); return (int) (vgetq_lane_u64 (m, 0) & 1) | (int) (vgetq_lane_u64 (m, 1) & 2); }
    double operator[] (int i) const noexcept            { double d[2]; vst1q_f64 (d, v); return d[i]; }
   #else
    double v[2];
    static Two of (double a, double b) noexcept         { return { { a, b } }; }
    friend Two operator+ (Two a, Two b) noexcept        { return { { a.v[0] + b.v[0], a.v[1] + b.v[1] } }; }
    friend Two operator- (Two a, Two b) noexcept        { return { { a.v[0] - b.v[0], a.v[1] - b.v[1] } }; }
    friend Two operator* (Two a, Two b) noexcept        { return { { a.v[0] * b.v[0], a.v[1] * b.v[1] } }; }
    static int greater (Two a, Two b) noexcept          { return (a.v[0] > b.v[0] ? 1 : 0) | (a.v[1] > b.v[1] ? 2 : 0); }
    double operator[] (int i) const noexcept            { return v[i]; }
   #endif
};

struct FractalDive : private juce::Thread
{
    struct View
    {
        double cx = -0.6, cy = 0.0;      // centre
        double halfH = 1.3;              // half the image height, in the complex plane
        double rot = 0.0;
        int w = 0, h = 0, maxIter = 80;
        int way = 0;                     // the dive it belongs to
    };

    struct Frame
    {
        juce::Image image;
        View view;
        double renderMs = 0.0;
    };

    /** Shared by every dive on screen (each window has its own), one picture at a time: together they never take more
        than half of the computer, and the windows and the meters keep the rest. */
    struct Workers
    {
        juce::ThreadPool pool { juce::ThreadPoolOptions().withThreadName ("Visualhzr fractal band")
                                                         .withNumberOfThreads (juce::jlimit (1, 3, juce::SystemStats::getNumCpus() / 2 - 1))
                                                         .withDesiredThreadPriority (juce::Thread::Priority::low) };
        juce::CriticalSection turn;
    };

    FractalDive() : juce::Thread ("Visualhzr fractal")
    {
        startThread (juce::Thread::Priority::low);
    }

    ~FractalDive() override
    {
        signalThreadShouldExit();
        wake.signal();
        stopThread (5000);           // (waits for its picture: no band of it is left in the shared pool)
    }

    void request (const View& v, const std::array<juce::PixelARGB, 256>& pal, int hue, juce::PixelARGB insideCol, juce::PixelARGB glowCol)
    {
        const juce::ScopedLock sl (lock);
        pending = v; palette = pal; hueOffset = hue; inside = insideCol; glow = glowCol;
        hasPending = true;
        wake.signal();
    }

    Frame shown;                         // the picture on screen (the scene's own thread only)
    Frame last;                          // the end of the dive before, while it fades (the same)

    /** The newest finished picture, if there is one since the last call. */
    bool fetch (Frame& out)
    {
        const juce::ScopedLock sl (lock);
        if (! fresh) return false;
        std::swap (out, ready);
        fresh = false;
        return true;
    }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            wake.wait (200);
            View v;
            std::array<juce::PixelARGB, 256> pal;
            int hue;
            juce::PixelARGB in, gl;
            {
                const juce::ScopedLock sl (lock);
                if (! hasPending) continue;
                v = pending; pal = palette; hue = hueOffset; in = inside; gl = glow;
                hasPending = false;
            }
            Frame f;
            {
                const juce::ScopedLock myTurn (workers->turn);
                if (threadShouldExit()) break;
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                renderParallel (v, pal, hue, in, gl, f);
                f.renderMs = juce::Time::getMillisecondCounterHiRes() - t0;
            }
            if (threadShouldExit()) break;
            const double took = f.renderMs;
            {
                const juce::ScopedLock sl (lock);
                ready = std::move (f);
                fresh = true;
            }
            // at most ~24 pictures a second, and never more than about half of one core
            const double rest = juce::jmax (1000.0 / 24.0 - took, took * 0.8);
            wait ((int) rest);
        }
    }

    /** The picture in horizontal bands, one per core of the pool (+ this thread). */
    void renderParallel (const View& v, const std::array<juce::PixelARGB, 256>& pal, int hue,
                         juce::PixelARGB in, juce::PixelARGB gl, Frame& f)
    {
        const int w = juce::jmax (4, v.w), h = juce::jmax (4, v.h);
        f.view = v;
        f.image = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        juce::Image::BitmapData bd (f.image, juce::Image::BitmapData::writeOnly);
        const int bands = workers->pool.getNumThreads() + 1;
        std::atomic<int> left { bands - 1 };
        juce::WaitableEvent done;
        // interleaved rows: every band gets its share of the expensive parts of the picture
        for (int b = 1; b < bands; ++b)
            workers->pool.addJob ([&, b]
            {
                renderRows (v, pal, hue, in, gl, bd, b, bands);
                if (--left == 0) done.signal();
            });
        renderRows (v, pal, hue, in, gl, bd, 0, bands);
        if (bands > 1) done.wait (-1);

        // a light blur (centre x4 + the 4 neighbours): one sample per pixel of an endlessly detailed
        // set aliases into speckle; this keeps the filaments crisp but calm
        scratch.resize ((size_t) (w * h));
        for (int y = 0; y < h; ++y)
        {
            const auto* line = bd.getLinePointer (y);
            for (int x = 0; x < w; ++x)
                scratch[(size_t) (y * w + x)] = reinterpret_cast<const juce::PixelRGB*> (line + x * bd.pixelStride)->getNativeARGB();
        }
        auto ch = [] (juce::uint32 c, int shift) { return (int) ((c >> shift) & 0xff); };
        for (int y = 0; y < h; ++y)
        {
            auto* line = bd.getLinePointer (y);
            const int yu = juce::jmax (0, y - 1) * w, yd = juce::jmin (h - 1, y + 1) * w, yc = y * w;
            for (int x = 0; x < w; ++x)
            {
                const int xl = juce::jmax (0, x - 1), xr = juce::jmin (w - 1, x + 1);
                const auto c = scratch[(size_t) (yc + x)], u = scratch[(size_t) (yu + x)], d = scratch[(size_t) (yd + x)];
                const auto l = scratch[(size_t) (yc + xl)], r = scratch[(size_t) (yc + xr)];
                auto mix = [&] (int shift) { return (juce::uint8) ((ch (c, shift) * 4 + ch (u, shift) + ch (d, shift) + ch (l, shift) + ch (r, shift)) >> 3); };
                reinterpret_cast<juce::PixelRGB*> (line + x * bd.pixelStride)->setARGB (255, mix (16), mix (8), mix (0));
            }
        }
    }

    std::vector<juce::uint32> scratch;

    static void renderRows (const View& v, const std::array<juce::PixelARGB, 256>& pal, int hue,
                            juce::PixelARGB in, juce::PixelARGB gl, juce::Image::BitmapData& bd, int first, int stride)
    {
        const int w = juce::jmax (4, v.w), h = juce::jmax (4, v.h);
        const double px = 2.0 * v.halfH / (double) h;          // one pixel, in the plane
        const double ca = std::cos (v.rot), sa = std::sin (v.rot);
        const double eps2 = (px * 1.0e-3) * (px * 1.0e-3);
        for (int y = first; y < h; y += stride)
        {
            auto* line = bd.getLinePointer (y);
            for (int x = 0; x < w; x += 2)
            {
                Orbit orbit[2];
                double cr[2], ci[2];
                for (int k = 0; k < 2; ++k)
                {
                    const double ox = (x + k - w * 0.5) * px, oy = (y - h * 0.5) * px;
                    cr[k] = v.cx + ox * ca - oy * sa; ci[k] = v.cy + ox * sa + oy * ca;
                    // inside the main cardioid or the period-2 bulb: no need to iterate
                    const double q = (cr[k] - 0.25) * (cr[k] - 0.25) + ci[k] * ci[k];
                    orbit[k].known = q * (q + (cr[k] - 0.25)) <= 0.25 * ci[k] * ci[k] || (cr[k] + 1.0) * (cr[k] + 1.0) + ci[k] * ci[k] <= 0.0625;
                }
                follow (cr, ci, v.maxIter, eps2, orbit);
                for (int k = 0; k < 2 && x + k < w; ++k)
                {
                    juce::PixelARGB col = in;
                    colour (orbit[k], px, pal, hue, in, gl, col);
                    reinterpret_cast<juce::PixelRGB*> (line + (x + k) * bd.pixelStride)->set (col);
                }
            }
        }
    }

    /** Where a point goes when the set's rule is applied to it again and again. */
    struct Orbit
    {
        bool known = false, escaped = false, periodic = false;      // known: inside, without having to look
        int it = 0;
        double m = 0.0, dr = 0.0, di = 0.0;                         // when it escaped: its size squared, its derivative
    };

    static void follow (const double* cr, const double* ci, int maxIter, double eps2, Orbit* o) noexcept
    {
        int active = (o[0].known ? 0 : 1) | (o[1].known ? 0 : 2);
        const auto c = Two::of (cr[0], cr[1]), d = Two::of (ci[0], ci[1]);
        const auto zero = Two::of (0.0, 0.0), one = Two::of (1.0, 1.0), two = Two::of (2.0, 2.0), far = Two::of (1.0e6, 1.0e6), near_ = Two::of (eps2, eps2);
        auto zr = zero, zi = zero, dr = zero, di = zero, pr = zero, pi2 = zero;
        for (int it = 0, period = 8; it < maxIter && active != 0; ++it)
        {
            // derivative (for the distance estimate) and the orbit
            const auto ndr = two * (zr * dr - zi * di) + one, ndi = two * (zr * di + zi * dr);
            dr = ndr; di = ndi;
            const auto nzi = two * zr * zi + d;
            zr = zr * zr - zi * zi + c; zi = nzi;
            const auto m = zr * zr + zi * zi;
            // periodic orbit = inside: stop early (Brent)
            const auto ddr = zr - pr, ddi = zi - pi2;
            const int out = Two::greater (m, far) & active, round = Two::greater (near_, ddr * ddr + ddi * ddi) & active & ~out;
            if ((out | round) != 0)
                for (int k = 0; k < 2; ++k)
                    if (((out | round) >> k & 1) != 0)
                    {
                        o[k].escaped = (out >> k & 1) != 0;
                        o[k].periodic = ! o[k].escaped;
                        o[k].it = it; o[k].m = m[k]; o[k].dr = dr[k]; o[k].di = di[k];
                        active &= ~(1 << k);
                    }
            if (it == period) { pr = zr; pi2 = zi; period *= 2; }
        }
    }

    /** Its colour, and its smooth escape count (-1 inside the set). */
    static void colour (const Orbit& o, double px, const std::array<juce::PixelARGB, 256>& pal, int hue,
                         juce::PixelARGB in, juce::PixelARGB gl, juce::PixelARGB& col)
    {
        if (o.known || o.periodic) return;
        if (! o.escaped)
        {
            // (inside a small copy the figures settle before they are seen to repeat: how much they still depend on the
            // place tells it from the edge)
            if (std::sqrt (o.dr * o.dr + o.di * o.di) * px < 1.0) return;
            // undecided after maxIter: right on the edge of the set (not inside it) - edge-lit,
            // not black (deep down these used to speckle the filaments black)
            col.setARGB (255, (juce::uint8) ((gl.getRed() * 3 + in.getRed()) / 4), (juce::uint8) ((gl.getGreen() * 3 + in.getGreen()) / 4),
                         (juce::uint8) ((gl.getBlue() * 3 + in.getBlue()) / 4));
            return;
        }
        const double logm = std::log (o.m);
        const auto mu = (float) ((double) o.it + 1.0 - std::log2 (logm * 0.5));
        // distance to the set: bright filaments right at its edge
        const double dz = std::sqrt (o.dr * o.dr + o.di * o.di);
        const double de = dz > 0.0 ? 0.5 * std::sqrt (o.m) * logm / dz : 1.0;
        const double edge = juce::jlimit (0.0, 1.0, de / (px * 3.0));
        const auto pc = pal[(size_t) (((int) (std::sqrt (mu) * 13.0f) + hue) & 255)];   // calm bands even when deep
        double lit = 0.3, gk = 0.0;                                 // (away from the edge, most of the picture)
        if (edge < 1.0) { lit = 0.3 + 0.7 * std::pow (1.0 - edge, 1.6); gk = std::pow (1.0 - edge, 10.0) * 0.3; }   // a hint of white right on the edge
        auto mix = [&] (int a, int b) { return (juce::uint8) juce::jlimit (0, 255, (int) (a * lit * (1.0 - gk) + b * gk)); };
        col.setARGB (255, mix (pc.getRed(), gl.getRed()), mix (pc.getGreen(), gl.getGreen()), mix (pc.getBlue(), gl.getBlue()));
    }

    juce::SharedResourcePointer<Workers> workers;
    juce::CriticalSection lock;
    juce::WaitableEvent wake;
    View pending;
    std::array<juce::PixelARGB, 256> palette {};
    int hueOffset = 0;
    juce::PixelARGB inside, glow;
    bool hasPending = false, fresh = false;
    Frame ready;
};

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
        Canvas gCanvas (img); auto& g = gCanvas.g;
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
    /** Lines made of separate straight segments (no joints between them): each segment a thin quad, all
        filled at once - the same picture as strokePath with butt ends, without the stroker's cost (the
        stroker was most of the terrain's cost: 40 % of Hyperdrive alone). */
    /** Lays a (premultiplied) ARGB picture over an RGB target at `at` (target pixels), with an extra opacity
        (256 = as is); transparent pixels are skipped.  The renderer's own image fill does the same through
        its clip and edge-table machinery, at a good deal more per pixel. */
    void blendARGB (juce::Image& target, const juce::Image& img, juce::Point<int> at, juce::uint32 extraAlpha = 256u)
    {
        const auto dstArea = juce::Rectangle<int> (at.x, at.y, img.getWidth(), img.getHeight()).getIntersection (target.getBounds());
        if (dstArea.isEmpty() || extraAlpha == 0) return;
        const juce::Image::BitmapData s (img, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData d (target, dstArea.getX(), dstArea.getY(), dstArea.getWidth(), dstArea.getHeight(), juce::Image::BitmapData::readWrite);
        const int sx0 = dstArea.getX() - at.x, sy0 = dstArea.getY() - at.y;
        for (int y = 0; y < dstArea.getHeight(); ++y)
        {
            auto* sp = reinterpret_cast<const juce::PixelARGB*> (s.getPixelPointer (sx0, sy0 + y));
            auto* dp = reinterpret_cast<juce::PixelRGB*> (d.getLinePointer (y));
            if (extraAlpha >= 256u)
            {
                for (int x = 0; x < dstArea.getWidth(); ++x)
                {
                    const auto a = sp[x].getAlpha();
                    if (a == 0) continue;
                    if (a == 255) dp[x].set (sp[x]);
                    else dp[x].blend (sp[x], juce::BlendMode::sourceOver);
                }
            }
            else
                for (int x = 0; x < dstArea.getWidth(); ++x)
                    if (sp[x].getAlpha() != 0) dp[x].blend (sp[x], juce::BlendMode::sourceOver, extraAlpha);
        }
    }

    /** True when the scene may write straight into its target picture (RGB, mapped by a scale and offset). */
    // the direct loops step through rows as arrays of PixelRGB: software RGB pictures are packed 3 bytes a pixel
    static_assert (sizeof (juce::PixelRGB) == 3, "PixelRGB must be packed");
    bool directTarget (const State& st)
    {
        const auto& X = st.targetXf;
        return st.target != nullptr && st.target->getFormat() == juce::Image::RGB
               && std::abs (X.mat01) < 1.0e-4f && std::abs (X.mat10) < 1.0e-4f;
    }

    /** A CRT's darkening over `r`: a black scanline every `every` rows at `lineAlpha` (of 255), and optionally a
        radial vignette from clear in the middle to `vignetteAlpha` at the corners.  In the target's pixels it is one
        multiply per channel from a factor map made once per size (the renderer drew one rectangle per scanline and
        a full-window radial gradient every frame: half of the terminal scene).  Without a known target it is
        drawn by the renderer, as before. */
    void crtDarken (juce::Graphics& g, State& st, Rectangle<float> r, int every, int lineAlpha, int vignetteAlpha)
    {
        if (directTarget (st))
        {
            const auto dev = r.transformedBy (st.targetXf);
            const auto area = dev.getSmallestIntegerContainer().getIntersection (st.target->getBounds());
            if (area.isEmpty()) return;
            const int key = every * 65536 + lineAlpha * 256 + vignetteAlpha;
            const int w = area.getWidth(), h = area.getHeight();
            if (st.darkFor != area.toFloat() || st.darkKey != key || (int) st.darkMap.size() != w * h)
            {
                st.darkFor = area.toFloat();
                st.darkKey = key;
                st.darkMap.assign ((size_t) (w * h), 255);
                const float sy = std::abs (st.targetXf.mat11);
                const auto c = dev.getCentre();
                const float R = c.getDistanceFrom (dev.getTopLeft());
                for (int y = 0; y < h; ++y)
                {
                    const float yy = (float) (area.getY() + y) + 0.5f;
                    const float rowScene = (yy - dev.getY()) / sy;          // scanlines are in scene units
                    const bool line = std::fmod (rowScene, (float) every) < 1.0f;
                    for (int x = 0; x < w; ++x)
                    {
                        float keep = line ? 1.0f - (float) lineAlpha / 255.0f : 1.0f;
                        if (vignetteAlpha > 0)
                        {
                            const float d = juce::jmin (1.0f, Point<float> ((float) (area.getX() + x) + 0.5f, yy).getDistanceFrom (c) / R);
                            keep *= 1.0f - d * (float) vignetteAlpha / 255.0f;
                        }
                        st.darkMap[(size_t) (y * w + x)] = (uint8_t) juce::jlimit (0, 255, juce::roundToInt (keep * 255.0f));
                    }
                }
            }
            juce::Image::BitmapData d (*st.target, area.getX(), area.getY(), w, h, juce::Image::BitmapData::readWrite);
            const int ps = d.pixelStride;
            for (int y = 0; y < h; ++y)
            {
                auto* px = d.getLinePointer (y);
                const uint8_t* f = st.darkMap.data() + (size_t) (y * w);
                if (vignetteAlpha == 0 && f[0] == 255) continue;        // scanlines only: the rows between are untouched
                for (int x = 0; x < w; ++x)
                {
                    const int k = f[x] + 1;
                    auto* q = px + x * ps;
                    q[0] = (uint8_t) ((q[0] * k) >> 8);
                    q[1] = (uint8_t) ((q[1] * k) >> 8);
                    q[2] = (uint8_t) ((q[2] * k) >> 8);
                }
            }
            return;
        }
        g.setColour (Colour ((juce::uint8) 0, (juce::uint8) 0, (juce::uint8) 0, (juce::uint8) lineAlpha));
        for (float y = r.getY(); y < r.getBottom(); y += (float) every) g.fillRect (r.getX(), y, r.getWidth(), 1.0f);
        if (vignetteAlpha > 0)
        {
            g.setGradientFill (juce::ColourGradient (Colour (0x00000000), r.getCentre(), Colour ((juce::uint8) 0, (juce::uint8) 0, (juce::uint8) 0, (juce::uint8) vignetteAlpha), r.getTopLeft(), true));
            g.fillRect (r);
        }
    }

    void fillSegments (juce::Graphics& g, const std::vector<juce::Line<float>>& segs, float width)
    {
        if (segs.empty()) return;
        // segments wholly outside what can be seen are left out: the renderer still walks every scanline
        // an edge crosses, even off to the side (the terrain's near rows run far past both edges)
        const auto vis = g.getClipBounds().toFloat().expanded (width + 2.0f);
        Path p;
        p.preallocateSpace ((int) segs.size() * 16);
        int n = 0;
        for (const auto& l : segs)
        {
            const auto a = l.getStart(), b = l.getEnd();
            if ((a.x < vis.getX() && b.x < vis.getX()) || (a.x > vis.getRight() && b.x > vis.getRight())
                || (a.y < vis.getY() && b.y < vis.getY()) || (a.y > vis.getBottom() && b.y > vis.getBottom()))
                continue;
            p.addLineSegment (l, width);
            ++n;
        }
        if (n > 0) g.fillPath (p);
    }

    /** A world as the graphics card drew it: copied straight into the target when their pixels match. */
    void showWorld (juce::Graphics& g, Rectangle<float> r, const State& st)
    {
        const auto& from = st.world;
        if (g.isClipEmpty() || (st.target != nullptr && st.target->getPixelData() == from.getPixelData())) return;       // (it is what we draw upon)
        if (st.target != nullptr && st.target->getBounds() == from.getBounds() && st.target->getFormat() == juce::Image::ARGB)
        {
            const juce::Image::BitmapData a (from, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData b (*st.target, juce::Image::BitmapData::writeOnly);
            draw::byRows (a.width, a.height, st.helper, [&] (int first, int last) { for (int y = first; y < last; ++y) std::memcpy (b.getLinePointer (y), a.getLinePointer (y), (size_t) a.width * 4); });
            return;
        }
        if (st.target != nullptr && st.target->getBounds() == from.getBounds() && st.target->getFormat() == juce::Image::RGB)
        {
            const juce::Image::BitmapData a (from, juce::Image::BitmapData::readOnly);
            const juce::Image::BitmapData b (*st.target, juce::Image::BitmapData::writeOnly);
            draw::byRows (a.width, a.height, st.helper, [&] (int first, int last)
            {
                for (int y = first; y < last; ++y)
                {
                    auto* s = reinterpret_cast<const juce::PixelARGB*> (a.getLinePointer (y));
                    auto* d = b.getLinePointer (y);
                    for (int x = 0; x < a.width; ++x, d += b.pixelStride) reinterpret_cast<juce::PixelRGB*> (d)->set (s[x]);
                }
            });
            return;
        }
        g.setOpacity (1.0f);
        g.drawImage (from, r);
    }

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
        float fillByHeight = 0.035f;    // how much the mountains' faces light up with their height...
        float fillMax = 0.22f;          // ...up to this much of `hot`
        float lineAlpha = 1.0f;
        float focalPx = 0.0f;           // lens (px); 0 = 0.55 x the width (a wide, low window wants less)
    };

    constexpr int terrainCols = 27;             // the music's landscape: points across, 1 apart towards the horizon...
    constexpr float terrainZ0 = 1.2f;           // ...the first row this far in front of the camera

    /** The landscape moves on: new rows of the spectrum at the far end, waves of light on the beats.  Draws nothing. */
    /** A window of another shape shows more of the last seconds, or fewer: what there is stays (the newest are at the end). */
    void keepNewest (std::vector<std::array<float, 33>>& rows, size_t many)
    {
        if (rows.size() > many) rows.erase (rows.begin(), rows.end() - (std::ptrdiff_t) many);
        else rows.insert (rows.begin(), many - rows.size(), std::array<float, 33> {});
    }

    void stepTerrain (const Input& in, State& st, const TerrainLook& L, bool bg)
    {
        constexpr int cols = terrainCols;
        constexpr float spacing = 1.0f;
        const int numRows = L.numRows;
        if ((int) st.rows.size() != numRows)
        {
            keepNewest (st.rows, (size_t) numRows);
        }
        // (a window of another shape: the mountains that are there already are as high as those to come)
        if (st.terrainHigh > 0.0f && ! juce::exactlyEqual (st.terrainHigh, L.heightScale))
            for (auto& row : st.rows) for (auto& h : row) h *= L.heightScale / st.terrainHigh;
        st.terrainHigh = L.heightScale;
        const float speed = st.terrainSpeed = L.speed * ((bg ? 3.5f : 5.0f) + 12.0f * in.level + 8.0f * in.beat);
        st.scroll += st.dt * speed;
        const bool haveBands = std::any_of (in.bands.begin(), in.bands.end(), [] (float b) { return b > 0.001f; });
        while (st.scroll >= spacing)
        {
            st.scroll -= spacing;
            ++st.rowCount;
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
                if (p < 0.0f) { p = terrainZ0 + (float) numRows * spacing; break; }
        st.lastBeat = in.beat;
        for (auto& p : st.pulses)
            if (p >= 0.0f) { p -= st.dt * (18.0f + speed); if (p < 0.4f) p = -1.0f; }
    }

    void drawTerrain (juce::Graphics& g, Rectangle<float> r, const State& st, const TerrainLook& L)
    {
        constexpr int cols = terrainCols;
        constexpr float spacing = 1.0f, z0 = terrainZ0;
        const int numRows = L.numRows;
        const float horizonY = r.getY() + r.getHeight() * L.horizon;
        const float f = L.focalPx > 0.0f ? L.focalPx : r.getWidth() * 0.55f;
        const float fillBottom = r.getBottom() + 4.0f + L.extend;
        auto project = [&] (float x, float y, float z) { return Point<float> (r.getCentreX() + x / z * f, horizonY + (L.camH - y) / z * f); };

        // the plain beyond the music rows: a perspective grid running to the horizon
        const float zFar = z0 + (float) (numRows - 1) * spacing - st.scroll;
        {
            g.setColour (L.ground);
            g.fillRect (Rectangle<float> (r.getX() - L.extend, horizonY, r.getWidth() + 2.0f * L.extend, fillBottom - horizonY));
            std::vector<juce::Line<float>> grid;
            grid.reserve (75);
            const float colStep = 2.0f * L.halfWidth / (float) (cols - 1);
            for (int k = -30; k <= 30; ++k)
                grid.push_back ({ project ((float) k * colStep, 0.0f, zFar), project ((float) k * colStep, 0.0f, 400.0f) });
            const float frac = st.scroll / spacing;
            for (int k = 1; k < 13; ++k)
            {
                const float z = zFar * std::pow (1.2f, (float) k - frac);
                grid.push_back ({ project (-2000.0f, 0.0f, z), project (2000.0f, 0.0f, z) });
            }
            g.setColour (L.line.withAlpha (0.2f));
            fillSegments (g, grid, 0.7f);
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
            const auto stripCol = L.ground.interpolatedWith (L.hot, juce::jlimit (0.0f, L.fillMax, maxH * L.fillByHeight))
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
            std::vector<juce::Line<float>> cool, hot;
            cool.reserve (2 * cols); hot.reserve (2 * cols);
            for (int c = 1; c < cols; ++c)
            {
                auto& segs = (hs[(size_t) c] + hs[(size_t) c - 1]) * 0.5f > hotLevel ? hot : cool;
                segs.push_back ({ pts[(size_t) c - 1], pts[(size_t) c] });
            }
            if (havePrev)
                for (int c = 0; c < cols; ++c)
                {
                    auto& segs = (hs[(size_t) c] + prevH[(size_t) c]) * 0.5f > hotLevel ? hot : cool;
                    segs.push_back ({ pts[(size_t) c], prev[(size_t) c] });
                }
            const auto coolCol = L.line.interpolatedWith (L.pulse, pulse);
            const auto hotCol  = L.hot.interpolatedWith (juce::Colours::white, 0.25f * pulse);
            const float w = 0.7f + 0.8f * fade + 1.6f * pulse;
            if (i < L.glowRows || pulse > 0.05f)       // glow on the nearest rows and on the beat wave
            {
                g.setColour (coolCol.withAlpha ((0.10f + 0.25f * pulse) * juce::jmax (fade, pulse)));
                fillSegments (g, cool, w * 3.0f);
                g.setColour (hotCol.withAlpha (0.25f * juce::jmax (fade, 0.4f)));
                fillSegments (g, hot, w * 3.5f);
            }
            g.setColour (coolCol.withAlpha (juce::jmin (1.0f, 0.25f + 0.65f * fade + 0.5f * pulse)));
            fillSegments (g, cool, w);
            g.setColour (hotCol.withAlpha (juce::jmin (1.0f, 0.45f + 0.55f * fade)));
            fillSegments (g, hot, w * 1.15f);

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
        TerrainLook L;
        L.line = beam; L.hot = alt; L.pulse = accent;
        L.ground = t[Role::screen].darker (0.4f);
        L.haze = accent.withMultipliedBrightness (0.55f);
        stepTerrain (in, st, L, bg);
        if (! bg && st.world.isValid()) { showWorld (g, r, st); return; }
        const float horizonY = r.getY() + r.getHeight() * 0.5f;
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), t[Role::screen].darker (0.6f), accent.withMultipliedBrightness (0.45f).withMultipliedSaturation (0.8f), 0.5f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        for (int i = 0; i < 90; ++i)
        {
            const auto x = r.getX() + hash (i * 3) * r.getWidth();
            const auto y = r.getY() + hash (i * 3 + 1) * (horizonY - r.getY()) * 0.92f;
            const auto tw = 0.35f + 0.65f * (0.5f + 0.5f * std::sin (draw::animClock (in.seconds) * (1.0f + hash (i) * 3.0f) + (float) i));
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
            const float drift = std::fmod (draw::animClock (in.seconds) * 0.12f, 0.14f);
            for (int i = 0; i < 7; ++i)
            {
                const float y = c.y + R * (0.05f + drift + 0.14f * (float) i);
                if (y < c.y + R) g.fillRect (c.x - R, y, R * 2.0f, 1.5f + (float) i * 0.9f);
            }
            g.setColour (beam.withAlpha (0.12f + 0.15f * in.level));
            g.fillEllipse (Rectangle<float> (R * 2.8f, R * 2.8f).withCentre (c));
        }

        drawTerrain (g, r, st, L);

        // a wireframe icosahedron floating in the sky, pulsing with the beat
        if (characters)
        {
            const auto& verts = r3d::icosahedron();
            static const auto edges = r3d::edgesOf (verts, 1.2f);
            const float a = draw::animClock (in.seconds) * 0.4f;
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
    /** Doubles an RGB picture into `dst` over `area` (its pixels), bilinear (the exact 2x pattern: each output
        pixel is 3/4 of its nearest source pixel and 1/4 of the next, in both directions), cropped to whatever
        of `area` lies in `dst`.  Plain loops over bytes, which the compiler vectorises: a small fraction of the
        renderer's general filtered transform, which handles any rotation and pays for it on every pixel. */
    void upscale2x (const juce::Image& src, juce::Image& dst, juce::Rectangle<int> area)
    {
        const auto full = area;
        area = area.getIntersection (dst.getBounds());
        if (area.isEmpty() || ! src.isValid()) return;
        const juce::Image::BitmapData s (src, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData d (dst, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::Image::BitmapData::writeOnly);
        if (s.pixelFormat != juce::Image::RGB || d.pixelFormat != juce::Image::RGB || s.pixelStride != 3 || d.pixelStride != 3) return;
        const int sw = s.width, sh = s.height;
        const int ox = area.getX() - full.getX(), oy = area.getY() - full.getY();      // the crop, in output pixels
        // one doubled row of the whole source, 3 bytes a pixel, built from two blended source rows
        thread_local std::vector<uint16_t> vrow;
        thread_local std::vector<uint8_t> hrow;
        vrow.resize ((size_t) sw * 3);
        hrow.resize ((size_t) sw * 6);
        for (int y = 0; y < area.getHeight(); ++y)
        {
            const int Y = y + oy;                                   // output row in the full doubled picture
            // source rows and the weight (of 4) of the lower one: (Y + 0.5) / 2 - 0.5
            const int j0 = Y == 0 ? 0 : (Y - 1) / 2;
            const int w1 = Y == 0 ? 0 : ((Y & 1) ? 1 : 3);
            const int ja = juce::jmin (sh - 1, j0), jb = juce::jmin (sh - 1, j0 + 1);
            const uint8_t* r0 = s.getLinePointer (ja);
            const uint8_t* r1 = s.getLinePointer (jb);
            const int w0 = 4 - w1;
            const int n = sw * 3;
            uint16_t* v = vrow.data();
            for (int k = 0; k < n; ++k) v[k] = (uint16_t) (r0[k] * w0 + r1[k] * w1);
            // horizontal: output pixel 0 is source pixel 0; then each source gap gives two pixels (3:1, 1:3)
            uint8_t* h = hrow.data();
            for (int c = 0; c < 3; ++c) h[c] = (uint8_t) ((v[c] * 4 + 8) >> 4);
            for (int px = 0; px < sw - 1; ++px)
            {
                const uint16_t* a = v + px * 3;
                uint8_t* o = h + (2 * px + 1) * 3;
                o[0] = (uint8_t) ((a[0] * 3 + a[3] + 8) >> 4);
                o[1] = (uint8_t) ((a[1] * 3 + a[4] + 8) >> 4);
                o[2] = (uint8_t) ((a[2] * 3 + a[5] + 8) >> 4);
                o[3] = (uint8_t) ((a[0] + a[3] * 3 + 8) >> 4);
                o[4] = (uint8_t) ((a[1] + a[4] * 3 + 8) >> 4);
                o[5] = (uint8_t) ((a[2] + a[5] * 3 + 8) >> 4);
            }
            for (int c = 0; c < 3; ++c) h[(2 * sw - 1) * 3 + c] = (uint8_t) ((v[n - 3 + c] * 4 + 8) >> 4);
            const int copyPx = juce::jmin (area.getWidth(), 2 * sw - ox);
            if (copyPx > 0) std::memcpy (d.getLinePointer (y), h + ox * 3, (size_t) copyPx * 3);
        }
    }

    /** A picture of a scene's still parts, made once at the pixels it is shown at and laid over the target
        directly (no resampling); with no known target it is drawn by the renderer.  `area` is in scene units. */
    struct Baked
    {
        // the area in the target's pixels when the target is known, else in scene units; and its scale
        static Rectangle<float> keyFor (const State& st, Rectangle<float> area)
        {
            const auto& X = st.targetXf;
            if (st.target != nullptr && std::abs (X.mat01) < 1.0e-4f && std::abs (X.mat10) < 1.0e-4f)
                return area.transformedBy (X).getSmallestIntegerContainer().toFloat();
            return area;
        }
        static juce::Image make (const State& st, Rectangle<float> key)
        {
            juce::ignoreUnused (st);
            return juce::Image (juce::Image::ARGB, juce::jmax (1, (int) key.getWidth()), juce::jmax (1, (int) key.getHeight()), true, juce::SoftwareImageType());
        }
        /** A Graphics drawing into `img` in scene units.  On the background thread (`bg`) text must not touch the
            glyph cache: a tiny rotation makes the renderer draw glyphs as paths, as in the background layer. */
        static void prepare (juce::Graphics& bg, const State& st, Rectangle<float> area, Rectangle<float> key, bool onBgThread)
        {
            const float sx = key.getWidth() / juce::jmax (1.0f, area.getWidth()), sy = key.getHeight() / juce::jmax (1.0f, area.getHeight());
            auto xf = juce::AffineTransform::translation (-area.getX(), -area.getY()).scaled (sx, sy);
            if (onBgThread) xf = xf.rotated (1.0e-6f);
            bg.addTransform (xf);
            juce::ignoreUnused (st);
        }
        static void draw (juce::Graphics& g, State& st, const juce::Image& img, Rectangle<float> area, Rectangle<float> key)
        {
            if (st.target != nullptr && key != area && st.target->getFormat() == juce::Image::RGB)
            {
                blendARGB (*st.target, img, key.getPosition().toInt());
                return;
            }
            g.setOpacity (1.0f);             // (a picture takes the strength of the last colour: the jet's panel faded with a radar echo)
            g.drawImage (img, area);
        }
    };

    /** An opaque RGB picture made for `r` at the target's own pixels (Baked::keyFor): plain row copies where that can be. */
    void showOpaque (juce::Graphics& g, State& st, const juce::Image& img, Rectangle<float> r, Rectangle<float> key)
    {
        const bool direct = st.target != nullptr && st.target->getFormat() == juce::Image::RGB && st.target->getPixelData()->createType()->getTypeID() == juce::SoftwareImageType().getTypeID();
        if (key == r || ! direct) { g.setOpacity (1.0f); g.drawImage (img, r); return; }
        const auto at = key.getPosition().toInt();
        const auto dst = juce::Rectangle<int> (at.x, at.y, img.getWidth(), img.getHeight()).getIntersection (st.target->getBounds());
        if (dst.isEmpty()) return;
        const juce::Image::BitmapData sd (img, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData dd (*st.target, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(), juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < dst.getHeight(); ++y)
            std::memcpy (dd.getLinePointer (y), sd.getPixelPointer (dst.getX() - at.x, dst.getY() - at.y + y), (size_t) (dst.getWidth() * sd.pixelStride));
    }

    /** A soft round glow, `col` at the centre fading linearly to nothing at `radius`.  When the scene's target
        picture is known it is blended straight into its pixels: a table of the fade indexed by the squared
        distance, no square root, no anti-aliased outline (the glow is already nothing there) - about a third
        of the renderer's radial gradient, which was more than half of the Rust scene. */
    void softGlow (juce::Graphics& g, State& st, Point<float> centre, float radius, Colour col)
    {
        if (radius < 0.5f || col.getAlpha() == 0) return;
        const auto& X = st.targetXf;
        if (st.target != nullptr && st.target->getFormat() == juce::Image::RGB && std::abs (X.mat01) < 1.0e-4f && std::abs (X.mat10) < 1.0e-4f)
        {
            const auto c = centre.transformedBy (X);
            const float rx = radius * std::abs (X.mat00), ry = radius * std::abs (X.mat11);
            const auto box = Rectangle<float> (rx * 2.0f, ry * 2.0f).withCentre (c).getSmallestIntegerContainer().getIntersection (st.target->getBounds());
            if (box.isEmpty()) return;
            // the fade, by squared normalised distance: 256 steps over 0..1
            constexpr int N = 256;
            static const auto fade = [] { std::array<float, N + 1> f {}; for (int i = 0; i <= N; ++i) f[(size_t) i] = 256.0f * juce::jmax (0.0f, 1.0f - std::sqrt ((float) i / (float) N)); return f; }();
            std::array<uint16_t, N + 1> lut;
            const float a0 = col.getFloatAlpha();
            for (size_t i = 0; i < lut.size(); ++i) lut[i] = (uint16_t) (int) (a0 * fade[i] + 0.5f);
            const int cr = col.getRed(), cg = col.getGreen(), cb = col.getBlue();
            juce::Image::BitmapData d (*st.target, box.getX(), box.getY(), box.getWidth(), box.getHeight(), juce::Image::BitmapData::readWrite);
            const float ix = 1.0f / (rx * rx), iy = 1.0f / (ry * ry);
            for (int y = 0; y < box.getHeight(); ++y)
            {
                const float dy = (float) (box.getY() + y) + 0.5f - c.y;
                const float yy = dy * dy * iy;
                if (yy >= 1.0f) continue;
                auto* px = reinterpret_cast<juce::PixelRGB*> (d.getLinePointer (y));
                // only the span of this row inside the ellipse, the squared distance stepped along it
                const float half = rx * std::sqrt (1.0f - yy);
                const int xa = juce::jmax (0, (int) std::floor (c.x - half) - box.getX());
                const int xb = juce::jmin (box.getWidth(), (int) std::ceil (c.x + half) - box.getX() + 1);
                float dx = (float) (box.getX() + xa) + 0.5f - c.x;
                float q = (dx * dx * ix + yy) * (float) N;
                const float ixN = ix * (float) N;
                for (int x = xa; x < xb; ++x)
                {
                    const int qi = (int) q;
                    q += (2.0f * dx + 1.0f) * ixN;
                    dx += 1.0f;
                    if (qi >= N || qi < 0) continue;
                    const int a = lut[(size_t) qi];
                    auto& p = px[x];
                    p = juce::PixelRGB ((uint8_t) (p.getRed()   + (((cr - p.getRed())   * a) >> 8)),
                                        (uint8_t) (p.getGreen() + (((cg - p.getGreen()) * a) >> 8)),
                                        (uint8_t) (p.getBlue()  + (((cb - p.getBlue())  * a) >> 8)));
                }
            }
            return;
        }
        g.setGradientFill (juce::ColourGradient (col, centre, col.withAlpha (0.0f), centre.translated (radius, 0.0f), true));
        g.fillEllipse (Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre));
    }

    /** A part of a picture, made smaller (or larger): every point of it counts, by how much of it a new point covers. */
    juce::Image resized (const juce::Image& from, juce::Rectangle<int> part, int w, int h, Colour haze = Colour(), float hazy = 0.0f)
    {
        w = juce::jmax (1, w); h = juce::jmax (1, h);
        juce::Image out (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        const juce::Image::BitmapData s (from, juce::Image::BitmapData::readOnly), d (out, juce::Image::BitmapData::writeOnly);
        struct Span { int first; std::vector<float> w; };
        auto spans = [] (int at, int size, int into)
        {
            std::vector<Span> all ((size_t) into);
            const float step = (float) size / (float) into, reach = juce::jmax (1.0f, step);
            for (int i = 0; i < into; ++i)
            {
                const float middle = ((float) i + 0.5f) * step;
                const int a = juce::jlimit (0, size - 1, (int) std::floor (middle - reach)), b = juce::jlimit (a, size - 1, (int) std::ceil (middle + reach));
                Span sp { at + a, {} };
                float sum = 0.0f;
                for (int k = a; k <= b; ++k) { const float v = juce::jmax (0.0f, 1.0f - std::abs ((float) k + 0.5f - middle) / reach); sp.w.push_back (v); sum += v; }
                for (auto& v : sp.w) v /= juce::jmax (1.0e-6f, sum);
                all[(size_t) i] = std::move (sp);
            }
            return all;
        };
        const auto across = spans (part.getX(), part.getWidth(), w), down = spans (part.getY(), part.getHeight(), h);
        std::vector<std::array<float, 4>> rows ((size_t) (part.getHeight() * w));          // first across, then down
        for (int y = 0; y < part.getHeight(); ++y)
        {
            const auto* line = s.getLinePointer (part.getY() + y);
            for (int x = 0; x < w; ++x)
            {
                std::array<float, 4> sum {};
                const auto& sp = across[(size_t) x];
                for (size_t k = 0; k < sp.w.size(); ++k) { const auto* p = line + (sp.first + (int) k) * 4; for (size_t c = 0; c < 4; ++c) sum[c] += sp.w[k] * (float) p[c]; }
                rows[(size_t) (y * w + x)] = sum;
            }
        }
        const float hz[3] = { (float) haze.getBlue(), (float) haze.getGreen(), (float) haze.getRed() };
        for (int y = 0; y < h; ++y)
        {
            auto* line = d.getLinePointer (y);
            const auto& sp = down[(size_t) y];
            for (int x = 0; x < w; ++x)
            {
                std::array<float, 4> sum {};
                for (size_t k = 0; k < sp.w.size(); ++k) { const auto& p = rows[(size_t) ((sp.first - part.getY() + (int) k) * w + x)]; for (size_t c = 0; c < 4; ++c) sum[c] += sp.w[k] * p[c]; }
                const float a = juce::jlimit (0.0f, 255.0f, sum[3]);
                auto* o = line + x * 4;
                for (size_t c = 0; c < 3; ++c) o[c] = (juce::uint8) juce::roundToInt (juce::jlimit (0.0f, a, sum[c] + (hz[c] * a / 255.0f - sum[c]) * hazy));
                o[3] = (juce::uint8) juce::roundToInt (a);
            }
        }
        return out;
    }

    /** Lays a picture over the target, `top` its corner in the scene; `light` 1: as it is, less: darker and bluer, as by night. */
    void stamp (juce::Graphics& g, State& st, const juce::Image& img, Point<float> top, float scale, float light = 1.0f, int rowsFrom = 0, int rowsTo = -1)
    {
        if (! img.isValid()) return;
        if (rowsTo < 0) rowsTo = img.getHeight();
        if (rowsTo <= rowsFrom) return;
        if (! directTarget (st))
        {
            juce::Graphics::ScopedSaveState s (g);
            g.setOpacity (1.0f);
            g.reduceClipRegion (Rectangle<float> (top.x, top.y + (float) rowsFrom / scale, (float) img.getWidth() / scale, (float) (rowsTo - rowsFrom) / scale).getSmallestIntegerContainer());
            g.drawImage (img, Rectangle<float> ((float) img.getWidth() / scale, (float) img.getHeight() / scale).withPosition (top));
            if (light < 0.99f) { g.setColour (Colour (0xff0b0d1c).withAlpha (1.0f - light)); g.reduceClipRegion (img, juce::AffineTransform::scale (1.0f / scale).translated (top)); g.fillAll(); }
            return;
        }
        const auto at = top.transformedBy (st.targetXf).roundToInt();
        const auto dst = juce::Rectangle<int> (at.x, at.y + rowsFrom, img.getWidth(), rowsTo - rowsFrom).getIntersection (st.target->getBounds());
        if (dst.isEmpty()) return;
        const juce::Image::BitmapData sd (img, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData dd (*st.target, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(), juce::Image::BitmapData::readWrite);
        const int kr = juce::roundToInt (256.0f * juce::jmap (light, 0.10f, 1.0f)), kg = juce::roundToInt (256.0f * juce::jmap (light, 0.12f, 1.0f)), kb = juce::roundToInt (256.0f * juce::jmap (light, 0.22f, 1.0f));
        const bool plain = light > 0.99f;
        for (int y = 0; y < dst.getHeight(); ++y)
        {
            auto* p = reinterpret_cast<const juce::PixelARGB*> (sd.getPixelPointer (dst.getX() - at.x, dst.getY() - at.y + y));
            auto* q = reinterpret_cast<juce::PixelRGB*> (dd.getLinePointer (y));
            for (int x = 0; x < dst.getWidth(); ++x)
            {
                const auto a = p[x].getAlpha();
                if (a == 0) continue;
                auto c = p[x];
                if (! plain) c = juce::PixelARGB ((uint8_t) a, (uint8_t) ((c.getRed() * kr) >> 8), (uint8_t) ((c.getGreen() * kg) >> 8), (uint8_t) ((c.getBlue() * kb) >> 8));
                if (a == 255) q[x].set (c); else q[x].blend (c, juce::BlendMode::sourceOver);
            }
        }
    }

    /** The same at any fraction of a point, and turned: `about`, a point of the picture, comes to lie at `to`; `angle` is
        clockwise.  `spans`, when known: where each row of the picture begins and ends, so that what is empty is not read.
        `zoom`: how many times as large (a little smaller than it is, usually). */
    void stampTurned (juce::Graphics& g, State& st, const juce::Image& img, Point<float> about, Point<float> to, float angle, float scale, float light = 1.0f,
                      const std::vector<std::array<int, 2>>* spans = nullptr, float zoom = 1.0f)
    {
        if (! img.isValid()) return;
        if (! directTarget (st))
        {
            const auto xf = juce::AffineTransform::translation (-about.x, -about.y).rotated (angle).scaled (zoom / scale).translated (to);
            juce::Graphics::ScopedSaveState s (g);
            g.setOpacity (1.0f);
            g.drawImageTransformed (img, xf);
            if (light < 0.99f) { g.setColour (Colour (0xff0b0d1c).withAlpha (1.0f - light)); g.reduceClipRegion (img, xf); g.fillAll(); }
            return;
        }
        const auto at = to.transformedBy (st.targetXf);
        const float c = std::cos (angle) / zoom, s = std::sin (angle) / zoom;                    // (points of the picture for one of the window)
        const int w = img.getWidth(), h = img.getHeight();
        const auto whole = Rectangle<float> (-about.x, -about.y, (float) w, (float) h).transformedBy (juce::AffineTransform::rotation (angle).scaled (zoom)) + at;
        const auto dst = whole.getSmallestIntegerContainer().expanded (1).getIntersection (st.target->getBounds());
        if (dst.isEmpty()) return;
        const juce::Image::BitmapData sd (img, juce::Image::BitmapData::readOnly);
        juce::Image::BitmapData dd (*st.target, dst.getX(), dst.getY(), dst.getWidth(), dst.getHeight(), juce::Image::BitmapData::readWrite);
        const int kr = juce::roundToInt (256.0f * juce::jmap (light, 0.10f, 1.0f)), kg = juce::roundToInt (256.0f * juce::jmap (light, 0.12f, 1.0f)), kb = juce::roundToInt (256.0f * juce::jmap (light, 0.22f, 1.0f));
        const bool plain = light > 0.99f;
        const int stepX = juce::roundToInt (c * 65536.0f), stepY = juce::roundToInt (-s * 65536.0f);
        for (int y = 0; y < dst.getHeight(); ++y)
        {
            const float dy = (float) (dst.getY() + y) + 0.5f - at.y, dx = (float) dst.getX() + 0.5f - at.x;
            // (where in the picture this row begins, half a point back: between which four it lies)
            const float u0 = c * dx + s * dy + about.x - 0.5f, v0 = c * dy - s * dx + about.y - 0.5f;
            // only as much of the row as lies on the picture
            float from = 0.0f, until = (float) dst.getWidth();
            auto within = [&] (float start, float step, float size)
            {
                if (std::abs (step) < 1.0e-6f) { if (start <= -1.0f || start >= size) until = 0.0f; return; }
                const float a = (-1.0f - start) / step, b = (size - start) / step;
                from = juce::jmax (from, juce::jmin (a, b)); until = juce::jmin (until, juce::jmax (a, b));
            };
            within (u0, c, (float) w); within (v0, -s, (float) h);
            if (spans != nullptr && c > 0.5f && until > from)
            {
                // (this row of the window crosses these of the picture: the widest of them)
                const float a = v0 - s * from, b = v0 - s * until;
                int left = w, right = -1;
                for (int j = juce::jmax (0, (int) std::floor (juce::jmin (a, b))), end = juce::jmin (h - 1, (int) std::floor (juce::jmax (a, b)) + 1); j <= end; ++j) { left = juce::jmin (left, (*spans)[(size_t) j][0]); right = juce::jmax (right, (*spans)[(size_t) j][1]); }
                if (right < left) continue;
                from = juce::jmax (from, ((float) left - 1.0f - u0) / c); until = juce::jmin (until, ((float) right + 1.0f - u0) / c);
            }
            const int first = juce::jmax (0, (int) std::ceil (from)), last = juce::jmin (dst.getWidth(), (int) std::ceil (until));
            int u = juce::roundToInt ((u0 + c * (float) first) * 65536.0f), v = juce::roundToInt ((v0 - s * (float) first) * 65536.0f);
            auto* q = reinterpret_cast<juce::PixelRGB*> (dd.getLinePointer (y));
            for (int x = first; x < last; ++x, u += stepX, v += stepY)
            {
                const int iu = u >> 16, iv = v >> 16;
                auto read = [&] (int i, int j) -> juce::uint32
                {
                    if (i < 0 || j < 0 || i >= w || j >= h) return 0;
                    juce::uint32 p; std::memcpy (&p, sd.getPixelPointer (i, j), 4); return p;
                };
                juce::uint32 p[4];
                if (iu >= 0 && iv >= 0 && iu + 1 < w && iv + 1 < h)
                {
                    const auto* a = sd.getPixelPointer (iu, iv);
                    std::memcpy (p, a, 8); std::memcpy (p + 2, a + sd.lineStride, 8);
                }
                else { p[0] = read (iu, iv); p[1] = read (iu + 1, iv); p[2] = read (iu, iv + 1); p[3] = read (iu + 1, iv + 1); }
                if ((p[0] | p[1] | p[2] | p[3]) == 0) continue;
                const auto fu = (juce::uint32) ((u >> 8) & 255), fv = (juce::uint32) ((v >> 8) & 255);
                const auto w3 = (fu * fv) >> 8, w1 = fu - w3, w2 = fv - w3, w0 = 256u - fu - w2;
                constexpr juce::uint32 lanes = 0x00ff00ffu;
                const auto mixed = ((((p[0] & lanes) * w0 + (p[1] & lanes) * w1 + (p[2] & lanes) * w2 + (p[3] & lanes) * w3) >> 8) & lanes)
                                 | (((((p[0] >> 8) & lanes) * w0 + ((p[1] >> 8) & lanes) * w1 + ((p[2] >> 8) & lanes) * w2 + ((p[3] >> 8) & lanes) * w3)) & ~lanes);
                juce::PixelARGB o;
                std::memcpy (static_cast<void*> (&o), &mixed, 4);
                const auto alpha = o.getAlpha();
                if (alpha == 0) continue;
                if (! plain) o = juce::PixelARGB (alpha, (uint8_t) ((o.getRed() * kr) >> 8), (uint8_t) ((o.getGreen() * kg) >> 8), (uint8_t) ((o.getBlue() * kb) >> 8));
                if (alpha == 255) q[x].set (o); else q[x].blend (o, juce::BlendMode::sourceOver);
            }
        }
    }

    /** A caption inside a scene: the first of the wordings (longest first) that fits `area` whole - none if none
        does - on a plate when `behind` is given, so that it reads over the picture. */
    void sceneText (juce::Graphics& g, std::initializer_list<juce::String> wordings, Rectangle<float> area, const juce::Font& f,
                    Colour c, juce::Justification j, Colour behind = Colour())
    {
        for (auto& text : wordings)
        {
            const float w = textWidth (f, text);
            if (w > area.getWidth()) continue;
            if (! behind.isTransparent())
            {
                g.setColour (behind);
                g.fillRect (j.appliedToRectangle (Rectangle<float> (w, f.getHeight()), area).expanded (3.0f, 1.0f));
            }
            g.setColour (c);
            g.setFont (f);
            g.drawText (text, area, j, false);
            return;
        }
    }

    void hudText (juce::Graphics& g, const juce::String& text, Rectangle<float> r, Colour c, float size, juce::Justification j)
    {
        g.setFont (mono (size, true));
        g.setColour (c);
        g.drawText (text, r, j, false);
    }

    //---- the jet's instrument panel (both versions of the scene; painted further down, with Night Drive's dials)
    /** How much of the window's height it takes. */
    float fighterPanel (Rectangle<float> r)
    {
        const float aspect = r.getWidth() / juce::jmax (1.0f, r.getHeight());
        const float share = aspect > 2.2f ? 0.29f + 0.08f * juce::jlimit (0.0f, 1.0f, (aspect - 2.2f) / 2.0f) : 0.29f;
        return juce::jmax (share, juce::jmin (0.36f, 46.0f / juce::jmax (1.0f, r.getHeight())));      // (in a tiny window still large enough to make out)
    }

    /** The edge of the shield over it, seen against the world (GpuFighter.h ends the world on the same line). */
    float fighterShield (Rectangle<float> r, float x)
    {
        const float high = juce::jmax (1.0f, r.getHeight()), aspect = r.getWidth() / high, u = (x - r.getCentreX()) / high, edge = u / (0.5f * aspect), small = juce::jmin (1.0f, aspect);
        const float k = juce::jlimit (0.0f, 1.0f, (std::abs (u) - 0.32f * small) / (-0.17f * small)), hump = k * k * (3.0f - 2.0f * k);
        return r.getY() + high * (1.0f - fighterPanel (r) * (0.86f - 0.08f * edge * edge + 0.14f * hump));
    }

    void paintJetPanel (juce::Graphics&, Rectangle<float>, const Theme&, const Input&, State&);

    float fighterHorizon (Rectangle<float> r, const State& st)      { return (r.getWidth() > r.getHeight() * 2.2f ? 0.3f : 0.46f) + st.pitch; }

    /** The fighter's landscape: its colours, its lens and how fast it goes by. */
    TerrainLook fighterLook (Rectangle<float> r, const Theme& t, float horizon, float ext, bool bg)
    {
        const auto hud = t[Role::beam], amber = t[Role::beamAlt], scr = t[Role::screen];
        // night vision: dark valleys, the mountains' faces lighting up green with their height,
        // bright ridge lines - so the relief reads at a glance, even in a small window
        // (behind the panels it stays the calmer, darker look: there the panels are what you read)
        TerrainLook L;
        if (bg)
        {
            L.line = hud; L.hot = amber; L.pulse = juce::Colours::white.interpolatedWith (hud, 0.3f);
            L.ground = scr.interpolatedWith (hud, 0.06f);
            L.heightScale = 1.6f;
        }
        else
        {
            // coloured relief: green valleys turning amber up the slopes, bright green ridge lines,
            // amber crests - colour and contrast at once
            L.line = hud.interpolatedWith (juce::Colours::white, 0.25f);
            L.hot = amber;
            L.pulse = juce::Colours::white.interpolatedWith (hud, 0.3f);
            L.ground = scr.interpolatedWith (hud, 0.14f);
            L.fillByHeight = 0.11f; L.fillMax = 0.72f;
            L.heightScale = r.getWidth() > r.getHeight() * 2.2f ? 1.5f : 2.1f;
            // a wide, low window: a longer lens would only show a slice of a few giant slopes;
            // this one shows the whole relief, ridges and valleys
            if (r.getWidth() > r.getHeight() * 2.2f)
                L.focalPx = juce::jmin (r.getWidth() * 0.55f, r.getHeight() * 1.9f);
        }
        L.haze = hud.withMultipliedBrightness (0.5f);
        L.camH = 5.0f; L.horizon = horizon; L.halfWidth = 24.0f; L.speed = 1.7f; L.valley = 0.16f;
        L.numRows = 24; L.glowRows = 2;
        L.extend = ext;
        return L;
    }

    /** The pitch ladder; it rolls with the world (the caller turns it). */
    void pitchLadder (juce::Graphics& g, Rectangle<float> r, const State& st, Point<float> centre, Colour hud, bool bg)
    {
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
            // numbers on the inner rungs only (text is costly in the scaled layer); none behind the panels:
            // this layer has no rotation, and text drawn on the background's thread without one would use
            // the glyph cache that the UI thread uses at the same time
            if (std::abs (k) <= 2 && ! bg)
                hudText (g, juce::String (std::abs (k) * 5), Rectangle<float> (26.0f, 12.0f).withCentre ({ centre.x - w * 1.85f, y }), col, 9.0f, juce::Justification::centred);
        }
    }

    /** The fighter's world, upright (sky, music terrain, pitch ladder); the caller rotates it. */
    void renderFighterWorld (juce::Graphics& g, Rectangle<float> r, const State& st, const Theme& t,
                             float horizon, Point<float> centre, float ext, bool bg)
    {
        const auto hud = t[Role::beam], scr = t[Role::screen];
        // night-vision sky
        g.setColour (scr.darker (0.3f));
        g.fillRect (r.expanded (ext));
        g.setGradientFill (juce::ColourGradient (hud.withAlpha (0.0f), 0.0f, centre.y - r.getHeight() * 0.35f, hud.withAlpha (0.16f), 0.0f, centre.y, false));
        g.fillRect (Rectangle<float> (r.getX() - ext, centre.y - r.getHeight() * 0.35f, r.getWidth() + 2.0f * ext, r.getHeight() * 0.35f));

        const auto L = fighterLook (r, t, horizon, ext, bg);
        drawTerrain (g, r, st, L);
        pitchLadder (g, r, st, centre, hud, bg);
    }

    void paintFighter (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto hud = t[Role::beam], amber = t[Role::beamAlt], warn = t[Role::bad];
        const auto scr = t[Role::screen];

        // flight: bank with the stereo balance (and a slow weave), the nose pulls up on the beats
        const float t0 = draw::animClock (in.seconds);
        const float rollTarget = juce::jlimit (-0.4f, 0.4f, in.balance * 0.9f + std::sin (t0 * 0.23f) * 0.14f + std::sin (t0 * 0.71f) * 0.05f);
        st.roll = smooth (st.roll, rollTarget, st.dt, 500.0f);
        st.pitch = smooth (st.pitch, in.beat * 0.06f + in.level * 0.02f, st.dt, in.beat > st.pitch ? 60.0f : 260.0f);
        // a wide, low window shows more ground (the horizon higher up)
        const float horizon = fighterHorizon (r, st);
        const Point<float> centre { r.getCentreX(), r.getY() + r.getHeight() * horizon };
        const float ext = juce::jmax (r.getWidth(), r.getHeight()) * 0.22f;

        stepTerrain (in, st, fighterLook (r, t, horizon, ext, bg), bg);

        // the target picture's pixels for this scene, when the caller says how they map (a scale and offset)
        const auto& X = st.targetXf;
        const bool direct = st.target != nullptr && st.target->getFormat() == juce::Image::RGB
                            && std::abs (X.mat01) < 1.0e-4f && std::abs (X.mat10) < 1.0e-4f;
        if (! bg && st.world.isValid())
        {
            showWorld (g, r, st);
            juce::Graphics::ScopedSaveState ss (g);
            // (on the glass, not on the instrument panel under it)
            g.reduceClipRegion (r.withTrimmedBottom (r.getHeight() * fighterPanel (r) * 0.9f).toNearestInt());
            g.addTransform (juce::AffineTransform::rotation (st.roll, centre.x, centre.y));
            pitchLadder (g, r, st, centre, hud, bg);
        }
        else if (direct)
        {
            // three cheap steps instead of one dear one: the world drawn upright at half the target's
            // resolution, rotated by the renderer still at half resolution (a quarter of the pixels), then
            // doubled straight into the target by a plain bilinear loop.  (The renderer's filtered
            // rotate-and-scale at full size was 60 % of this scene's cost; drawing the world already banked
            // made every rectangle and gradient a slow path and cost as much.)
            const auto dev = r.transformedBy (X).getSmallestIntegerContainer();
            const float hx = 0.5f * X.mat00, hy = 0.5f * X.mat11;               // scene units -> half-target pixels
            const auto layerArea = r.expanded (ext);
            const int lw = juce::jmax (1, juce::roundToInt (layerArea.getWidth() * hx)), lh = juce::jmax (1, juce::roundToInt (layerArea.getHeight() * hy));
            if (st.layer.getWidth() != lw || st.layer.getHeight() != lh)
                st.layer = juce::Image (juce::Image::RGB, lw, lh, false, juce::SoftwareImageType());
            {
                Canvas lgCanvas (st.layer); auto& lg = lgCanvas.g;
                lg.addTransform (juce::AffineTransform::translation (-layerArea.getPosition()).scaled (hx, hy));
                renderFighterWorld (lg, r, st, t, horizon, centre, ext, bg);
            }
            const int rw = juce::jmax (1, (dev.getWidth() + 1) / 2), rh = juce::jmax (1, (dev.getHeight() + 1) / 2);
            if (st.layer2.getWidth() != rw || st.layer2.getHeight() != rh)
                st.layer2 = juce::Image (juce::Image::RGB, rw, rh, false, juce::SoftwareImageType());
            {
                Canvas rgCanvas (st.layer2); auto& rg = rgCanvas.g;
                rg.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                rg.drawImageTransformed (st.layer, juce::AffineTransform::scale (1.0f / hx, 1.0f / hy)
                                                       .translated (layerArea.getPosition())
                                                       .rotated (st.roll, centre.x, centre.y)
                                                       .followedBy (X)
                                                       .translated ((float) -dev.getX(), (float) -dev.getY())
                                                       .scaled (0.5f));
            }
            upscale2x (st.layer2, *st.target, dev);
        }
        else
        {
            // no target known (thumbnails, tests): the world is drawn upright into a half-size layer, then
            // the layer is rotated once by the renderer
            constexpr float k = 0.5f;
            const auto layerArea = r.expanded (ext).toNearestInt();
            const int lw = juce::jmax (1, juce::roundToInt ((float) layerArea.getWidth() * k)), lh = juce::jmax (1, juce::roundToInt ((float) layerArea.getHeight() * k));
            if (st.layer.getWidth() != lw || st.layer.getHeight() != lh)
                st.layer = juce::Image (juce::Image::RGB, lw, lh, false, juce::SoftwareImageType());
            {
                Canvas lgCanvas (st.layer); auto& lg = lgCanvas.g;
                lg.addTransform (juce::AffineTransform::translation (-layerArea.getPosition().toFloat()).scaled (k));
                renderFighterWorld (lg, r, st, t, horizon, centre, ext, bg);
            }
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (r.toNearestInt());
            g.drawImageTransformed (st.layer, juce::AffineTransform::scale (1.0f / k)
                                                  .translated (layerArea.getPosition().toFloat())
                                                  .rotated (st.roll, centre.x, centre.y));
        }
        if (! characters) return;      // behind the panels: only the flight, no instruments
        const bool cockpit = ! bg;
        if (cockpit) paintJetPanel (g, r, t, in, st);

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
        // the figures keep a readable size in any shape of window (a strip along the top, a column at the
        // side), on dark plates: over the terrain green on olive could not be read
        const float ts = juce::jlimit (10.5f, 15.0f, 3.4f * u);
        const auto dark = scr.withAlpha (0.66f);
        const auto figures = mono (ts, true), small = mono (ts * 0.88f, true);
        // heading tape
        {
            const float heading = std::fmod (360.0f + t0 * 3.0f + st.roll * 40.0f, 360.0f);
            const float tapeW = juce::jmin (r.getWidth() * 0.8f, juce::jmax (r.getWidth() * 0.4f, ts * 14.0f));
            const auto tape = Rectangle<float> (tapeW, ts * 1.9f).withPosition (r.getCentreX() - tapeW * 0.5f, r.getY() + 5.0f);
            const float tick = ts * 0.55f;
            for (int d = -30; d <= 30; d += 5)
            {
                const float hd = std::floor (heading / 5.0f) * 5.0f + (float) d;
                const float x = tape.getCentreX() + (hd - heading) / 30.0f * tape.getWidth() * 0.5f;
                if (x < tape.getX() || x > tape.getRight()) continue;
                const bool major = std::fmod (hd + 360.0f, 10.0f) < 0.5f;
                g.setColour (hudCol);
                g.fillRect (x, tape.getBottom() - (major ? tick : tick * 0.6f), 1.0f, major ? tick : tick * 0.6f);
                if (major && x > tape.getX() + ts * 0.7f && x < tape.getRight() - ts * 0.7f)
                    hudText (g, juce::String (((int) hd + 360) % 360 / 10).paddedLeft ('0', 2), Rectangle<float> (ts * 2.0f, ts * 1.2f).withCentre ({ x, tape.getY() + ts * 0.6f }), hudCol, ts * 0.88f, juce::Justification::centred);
            }
            const auto now = Rectangle<float> (ts * 2.7f, ts * 1.4f).withPosition (tape.getCentreX() - ts * 1.35f, tape.getBottom() + 2.0f);
            g.setColour (dark);
            g.fillRect (now);
            g.setColour (hudCol);
            g.drawRect (now, 1.0f);
            hudText (g, juce::String ((int) heading).paddedLeft ('0', 3), now, hudCol, ts, juce::Justification::centred);
        }
        // speed (level) and altitude (bass) boxes, G on the beats
        {
            const int kts = 320 + (int) (in.level * 560.0f);
            const int alt = 1200 + (int) (in.low * 9000.0f);
            const float bw = juce::jmax (13.0f * u, ts * 3.9f), bh = juce::jmax (4.4f * u, ts * 1.45f);
            // (clear of the canopy's frame, where there is one)
            const bool framed = ! bg && st.world.isValid();
            const float aspect = r.getWidth() / juce::jmax (1.0f, r.getHeight()), rim = framed && aspect < 1.6f ? r.getWidth() * 0.045f + 5.0f : 6.0f;
            const float inset = juce::jmax (r.getWidth() * 0.16f, bw * 0.5f + rim);
            auto box = [&] (const juce::String& label, const juce::String& value, float x)
            {
                const auto b = Rectangle<float> (bw, bh).withCentre ({ x, bore.y });
                g.setColour (dark);
                g.fillRect (b);
                g.setColour (hudCol);
                g.drawRect (b, 1.0f);
                hudText (g, value, b, hudCol, ts, juce::Justification::centred);
                sceneText (g, { label }, b.translated (0.0f, -bh * 0.5f - ts * 0.72f).withSizeKeepingCentre (bw, ts), small, hud, juce::Justification::centred, dark);
            };
            box ("SPD", juce::String (kts), r.getX() + inset);
            box ("ALT", juce::String (alt), r.getRight() - inset);
            // (over the instrument panel, where there is one)
            const float side = juce::jmax (8.0f, r.getWidth() * 0.06f);
            const auto foot = Rectangle<float> (r.getX() + side, cockpit ? fighterShield (r, r.getX() + side + ts * 2.5f) - ts * 1.5f : r.getBottom() - ts * 2.0f, r.getWidth() - 2.0f * side, ts * 1.2f);
            sceneText (g, { "G " + juce::String (1.0f + 6.5f * in.beat, 1) }, foot, figures, hud, juce::Justification::centredLeft, dark);
            sceneText (g, { in.silent ? "AUTOPILOT" : "MASTER ARM" }, foot.withTrimmedLeft (ts * 5.0f), figures, hud, juce::Justification::centredRight, dark);
        }
        // clipping: PULL UP
        if (in.clip || in.seconds - st.lastClip < 0.9)
        {
            if (in.clip) st.lastClip = in.seconds;
            if (std::fmod (in.seconds * 6.0, 1.0) < 0.6)
            {
                const float size = juce::jlimit (14.0f, 26.0f, 5.0f * u);
                const auto b = Rectangle<float> (textWidth (mono (size, true), "PULL UP") + size * 1.6f, size * 1.5f)
                                   .withCentre ({ bore.x, juce::jmin (bore.y + 16.0f * u, r.getBottom() - size * 1.6f) });
                g.setColour (dark);
                g.fillRect (b);
                g.setColour (warn.withAlpha (0.25f));
                g.fillRect (b);
                g.setColour (warn);
                g.drawRect (b, 2.0f);
                hudText (g, "PULL UP", b, warn.brighter (0.25f), size, juce::Justification::centred);
            }
        }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  5  DOLPHIN: car-stereo dot display, a dolphin riding the sound waves
    //==========================================================================
    using draw::DotBatch;

    void paintDolphinSea (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto c = t[Role::beam], alt = t[Role::beamAlt], scr = t[Role::screen];
        const bool tall = r.getHeight() > r.getWidth() * 1.3f;
        const bool strip = r.getWidth() > r.getHeight() * 2.5f;
        const float d = juce::jlimit (2.0f, 4.0f, (tall ? r.getWidth() * 2.5f : r.getHeight()) / 110.0f);     // dot size
        const float pitch = d * 1.6f;

        // the screen and its unlit LCD matrix: thousands of dots that never change, drawn once into a
        // picture (drawn every frame they cost up to 30 ms in the rotated background layer)
        if (skyNeedsUpdate (st, r) || st.bakedC != c)
        {
            st.bakedC = c;
            st.sky = newImage (st, juce::Image::RGB, r.toNearestInt(), false);
            Canvas bg2Canvas (st.sky); auto& bg2 = bg2Canvas.g;
            bg2.fillAll (scr);
            bg2.setColour (c.withAlpha (0.045f));
            juce::RectangleList<float> dots;
            for (float y = pitch * 0.5f; y < r.getHeight(); y += pitch * 2.0f)
                for (float x = pitch * 0.5f; x < r.getWidth(); x += pitch * 2.0f)
                    dots.addWithoutMerging ({ x, y, d, d });
            bg2.fillRectList (dots);
        }
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        DotBatch dots;

        // car-stereo spectrum: 16 dot bars along the top, with falling peak dots
        {
            const int bars = 16;
            // a tall window: the bars stand lower, just above the sea, instead of hanging from the top;
            // a low strip: they take half the height (a quarter of a strip left them two dots to move in)
            const auto top = tall  ? r.withTrimmedTop (r.getHeight() * 0.3f).withHeight (r.getHeight() * 0.4f).reduced (r.getWidth() * 0.06f, pitch * 2.0f)
                           : strip ? r.withTrimmedTop (r.getHeight() * 0.1f).withHeight (r.getHeight() * 0.5f).reduced (r.getWidth() * 0.06f, pitch * 0.5f)
                                   : r.withHeight (r.getHeight() * 0.28f).reduced (r.getWidth() * 0.06f, pitch * 2.0f);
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
                        dots.add ({ x, top.getBottom() - (float) k * pitch }, d, (k > rowsN * 3 / 4 || peak) ? alt : c.withAlpha (0.85f));
                }
            }
        }

        // the sea: a slow swell that rises with the loudness; every hit of the bass falls in like a drop, and its rings
        // spread.  (It was the sound's own wave, another one in every picture: with music it only shook)
        const float water = r.getY() + r.getHeight() * (tall ? 0.76f : (strip ? 0.73f : 0.7f));
        st.seaLoud = smooth (st.seaLoud, in.silent ? 0.0f : in.level, st.dt, 900.0f);
        st.seaPhase += st.dt * (0.42f + 0.30f * st.seaLoud);
        auto drop = [&] (float at, float how)
        {
            const float middle = 1.0f + juce::jlimit (0.0f, 1.0f, at) * 95.0f;
            for (int k = 1; k < 97; ++k) { const float o = ((float) k - middle) / 3.4f; const float push = how * std::exp (-o * o); st.sea[(size_t) k] += push; st.seaWas[(size_t) k] += push; }
        };
        if (! in.silent && in.beat > 0.75f && st.seaBeat <= 0.75f) drop (0.08f + 0.84f * st.rng.nextFloat(), -0.30f - 0.45f * in.low);
        st.seaBeat = in.beat;
        for (st.seaStep = juce::jmin (0.1f, st.seaStep + st.dt); st.seaStep >= 1.0f / 60.0f; st.seaStep -= 1.0f / 60.0f)
        {
            // rings cross the picture in some five seconds and die away in two
            std::array<float, 98> next {};
            for (size_t k = 1; k < 97; ++k) next[k] = (st.sea[k] + (st.sea[k] - st.seaWas[k]) * 0.985f + 0.105f * (st.sea[k - 1] + st.sea[k + 1] - 2.0f * st.sea[k])) * 0.994f;
            next[0] = next[1]; next[97] = next[96];
            st.seaWas = st.sea; st.sea = next;
        }
        const float amp = r.getHeight() * (strip ? 0.040f + 0.070f * st.seaLoud : 0.022f + 0.050f * st.seaLoud), waves = juce::jlimit (0.7f, 2.4f, r.getWidth() / r.getHeight() * 0.7f);
        auto surface = [&] (float u, float lag)
        {
            const float at = 1.0f + juce::jlimit (0.0f, 1.0f, u) * 95.0f;
            const auto k = (size_t) at;
            const float ring = st.sea[k] + (st.sea[juce::jmin ((size_t) 97, k + 1)] - st.sea[k]) * (at - (float) k);
            return (0.62f * std::sin (u * 7.0f * waves + st.seaPhase - lag) + 0.38f * std::sin (u * 11.6f * waves - st.seaPhase * 0.7f + 1.3f + lag * 0.6f) - ring) * amp;
        };
        // the water itself: the display's own dots, lit under the surface and fading with the depth
        {
            const float step = pitch * 2.0f, deep = juce::jmax (pitch * 6.0f, (r.getBottom() - water) * 0.95f);
            const auto foot = [&] (float v) { return (std::floor (v / step) + 0.5f) * step; };
            for (float x = foot (0.0f); x < r.getWidth(); x += step)
            {
                const float top = water + surface (x / r.getWidth(), 0.0f);
                for (float y = foot (juce::jmax (0.0f, top - r.getY())); y < r.getHeight(); y += step)
                {
                    const float under = r.getY() + y - top;
                    if (under < pitch) continue;
                    const int shade = juce::roundToInt ((1.0f - under / deep) * 6.0f);
                    if (shade > 0) dots.add ({ r.getX() + x, r.getY() + y }, d, c.withAlpha (0.045f + 0.045f * (float) juce::jmin (6, shade)));
                }
            }
        }
        for (int layer = 2; layer >= 0; --layer)
        {
            const float down = (float) layer * juce::jmax (pitch * 2.0f, amp * 0.55f), calm = 1.0f - 0.22f * (float) layer;
            for (float x = r.getX() + pitch * 0.5f; x < r.getRight(); x += pitch)
                dots.add ({ x, water + down + surface ((x - r.getX()) / r.getWidth(), 0.8f * (float) layer) * calm }, d, c.withAlpha (layer == 0 ? 0.95f : 0.62f - 0.2f * (float) layer));
        }

        if (! characters) { dots.flush (g); return; }

        // the dolphin swims along on the swell and leaps now and then, on a beat
        st.dolphinX += st.dt * (0.045f + 0.05f * st.seaLoud);
        if (st.dolphinX > 1.2f) st.dolphinX = -0.2f;
        st.dolphinRest -= st.dt;
        if (st.jump < 0.0f && st.dolphinRest <= 0.0f && ! in.silent && in.beat > 0.8f && st.dolphinX > 0.08f && st.dolphinX < 0.8f)
        {
            st.jump = 0.0f;
            st.jumpHeight = 0.22f + 0.30f * st.seaLoud;
            drop (st.dolphinX, 0.5f);
        }
        const float size = juce::jlimit (14.0f, 70.0f, juce::jmin (r.getHeight() * 0.16f, r.getWidth() * 0.1f));
        const float across = size * 0.9f / r.getWidth();
        const float ride = surface (st.dolphinX, 0.0f), lean = std::atan2 (surface (st.dolphinX + across, 0.0f) - surface (st.dolphinX - across, 0.0f), size * 1.8f);
        st.dolphinTilt = smooth (st.dolphinTilt, juce::jlimit (-0.35f, 0.35f, lean * 0.8f), st.dt, 260.0f);
        const float bob = std::sin (draw::animClock (in.seconds) * 1.7f);
        float y = water + ride + size * (0.12f + 0.05f * bob);
        float angle = st.dolphinTilt + 0.04f * std::sin (draw::animClock (in.seconds) * 1.7f + 1.0f);
        if (st.jump >= 0.0f)
        {
            st.jump += st.dt / 1.5f;
            const float j = juce::jlimit (0.0f, 1.0f, st.jump), out = juce::jmin (1.0f, 4.0f * juce::jmin (j, 1.0f - j));
            y -= std::sin (j * pi) * r.getHeight() * st.jumpHeight;
            angle += (-std::cos (j * pi) * 0.8f - angle) * out;
            if (st.jump >= 1.0f)
            {
                st.jump = -1.0f; st.splash = draw::animClock (in.seconds);
                st.dolphinRest = 4.0f + 4.0f * st.rng.nextFloat();
                drop (st.dolphinX + across, -1.3f);
            }
        }
        const float x = r.getX() + r.getWidth() * st.dolphinX;
        const auto pose = juce::AffineTransform::scale (size, size).rotated (angle).translated (x, y);
        for (const auto& p0 : draw::dolphinDotPoints())
        {
            const auto p = p0.transformedBy (pose);
            const bool under = p.y > water + ride + 2.0f;
            dots.add (p, d * 0.85f, under ? c.withAlpha (0.30f) : c.brighter (0.15f));
        }
        // splash when it dives back in
        const float sp = 1.0f - (float) (in.seconds - st.splash) / 0.6f;
        if (sp > 0.0f)
            for (int i = 0; i < 9; ++i)
            {
                const float a = pi * (0.1f + 0.8f * (float) i / 8.0f);
                const float rr = size * (0.4f + 0.6f * (1.0f - sp));
                dots.add ({ x + size * 0.3f - std::cos (a) * rr, water - std::sin (a) * rr * sp }, d, alt.withAlpha (sp));
            }
        dots.flush (g);
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  2  COMIC: masked villain on the mic
    //==========================================================================
    const char* const comicWords[] = { "BOOM!", "BAM!", "POW!", "WHAM!", "THUD!", "BLAM!" };

    /** The comic's paper with its Ben-Day dots, as one opaque picture (paper + a see-through dot layer
        on top of it every frame cost a third of the scene). */
    void makeHalftone (State& st, Rectangle<int> size, const Theme& t)
    {
        st.halftone = newImage (st, juce::Image::RGB, size, false);
        Canvas gCanvas (st.halftone); auto& g = gCanvas.g;
        g.fillAll (t[Role::chassis]);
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
        const float bob = std::sin (draw::animClock (seconds) * 2.2f) * 0.6f + beat * 1.6f;     // head nods with the beat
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

    /** Where the small pictures of the comic go: beside the villain, one on each side, the size that leaves him room; in a tall
        window one above him and one at his feet. */
    struct ComicLayout
    {
        Rectangle<float> speaker, eyes;                     // (empty: not in this window)
        float left = 0.0f, right = 0.0f;                    // what they leave free between them (x)
        ComicLayout (Rectangle<float> r, float underCaption)
        {
            const float W = r.getWidth(), H = r.getHeight();
            left = r.getX(); right = r.getRight();
            if (W <= 260.0f) return;
            if (W > H * 2.5f)
            {
                const float top = r.getY() + 9.0f, high = H - 18.0f, room = W - 2.1f * H - 18.0f;
                if (room > high * 0.9f) { const float y = juce::jmax (top, underCaption + 5.0f); speaker = { r.getX() + 9.0f, y, high * 0.86f, r.getBottom() - 9.0f - y }; left = speaker.getRight() + 7.0f; }
                if (room > high * 2.4f) { eyes = Rectangle<float> (high * 1.42f, high).withPosition (r.getRight() - 9.0f - high * 1.42f, top); right = eyes.getX() - 7.0f; }
                return;
            }
            if (H > W * 1.25f)
            {
                eyes = Rectangle<float> (W - 18.0f, juce::jmin (W * 0.42f, H * 0.21f)).withPosition (r.getX() + 9.0f, underCaption + 6.0f);
                speaker = Rectangle<float> (W * 0.36f, H * 0.20f).withPosition (r.getX() + 12.0f, r.getBottom() - H * 0.20f - 14.0f);
                return;
            }
            speaker = Rectangle<float> (W * 0.24f, H * 0.30f).withPosition (r.getX() + 12.0f, r.getBottom() - H * 0.30f - 14.0f);
            eyes = Rectangle<float> (W * 0.27f, H * 0.17f).withPosition (r.getRight() - W * 0.27f - 14.0f, r.getY() + 12.0f);
        }
    };

    /** One small picture: its shadow, its flat colour with printed dots and what stands still in it (made once), then what
        moves, then its frame. */
    template <typename Still, typename Paint> void comicPanel (juce::Graphics& g, State& st, size_t which, Rectangle<float> box, Colour fill, Colour dots, Still&& still, Paint&& paint)
    {
        const auto ink = Colour (0xff0b0b0b);
        g.setColour (ink); g.fillRect (box.translated (4.0f, 4.0f));
        const auto area = box.getSmallestIntegerContainer().toFloat(), key = Baked::keyFor (st, area);
        if (! st.insets[which].isValid() || st.insetsFor[which] != key)
        {
            st.insetsFor[which] = key;
            st.insets[which] = Baked::make (st, key);
            Canvas canvas (st.insets[which]);
            auto& sg = canvas.g;
            Baked::prepare (sg, st, area, key, false);
            sg.setColour (fill); sg.fillRect (area);
            // the dots grow towards the lower corner, as they are printed
            draw::DotBatch batch;
            const float step = 7.0f;
            int row = 0;
            for (float y = box.getY() + 3.0f; y < box.getBottom(); y += step * 0.86f, ++row)
                for (float x = box.getX() + (row % 2 == 0 ? 2.0f : 2.0f + step * 0.5f); x < box.getRight(); x += step)
                {
                    const float k = ((x - box.getX()) / box.getWidth() + (y - box.getY()) / box.getHeight()) * 0.5f;
                    if (k > 0.22f) batch.add (Point<float> (x, y), 1.0f + std::floor (k * 3.4f), dots);
                }
            batch.flush (sg);
            still (sg);
        }
        g.setOpacity (1.0f);
        Baked::draw (g, st, st.insets[which], area, key);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (box.toNearestInt());
            paint();
        }
        g.setColour (ink); g.drawRect (box, 2.5f);
    }

    /** His eyes, close up: they follow the balance, narrow as it gets louder, and burn when it clips. */
    void eyesInset (juce::Graphics& g, Rectangle<float> box, const Input& in, const Theme& t, State& st, float rage, float seconds)
    {
        const auto ink = Colour (0xff0b0b0b);
        const auto c = box.getCentre();
        const float w = box.getWidth(), h = box.getHeight(), shake = in.beat * h * 0.03f;
        comicPanel (g, st, 0, box, t[Role::accent], t[Role::accent].darker (0.55f), [&] (juce::Graphics& sg)
        {
            // the mask: steel, a ridge down the middle, scratches in ink
            Path mask;
            mask.startNewSubPath (box.getX() - 2.0f, c.y - h * 0.42f); mask.lineTo (c.x, c.y - h * 0.52f); mask.lineTo (box.getRight() + 2.0f, c.y - h * 0.42f);
            mask.lineTo (box.getRight() + 2.0f, c.y + h * 0.40f); mask.lineTo (c.x + w * 0.16f, c.y + h * 0.50f); mask.lineTo (c.x, c.y + h * 0.26f); mask.lineTo (c.x - w * 0.16f, c.y + h * 0.50f); mask.lineTo (box.getX() - 2.0f, c.y + h * 0.40f); mask.closeSubPath();
            sg.setColour (Colour (0xffc9ced6)); sg.fillPath (mask);
            Path shade; shade.startNewSubPath (c.x + w * 0.04f, c.y - h * 0.52f); shade.lineTo (box.getRight() + 2.0f, c.y - h * 0.42f); shade.lineTo (box.getRight() + 2.0f, c.y + h * 0.40f); shade.lineTo (c.x + w * 0.16f, c.y + h * 0.50f); shade.lineTo (c.x, c.y + h * 0.26f); shade.closeSubPath();
            sg.setColour (Colour (0xff8d95a1)); sg.fillPath (shade);
            sg.setColour (ink); sg.strokePath (mask, juce::PathStrokeType (2.6f));
            Path hatch;
            for (int k = 0; k < 9; ++k) { const float x = c.x + w * (0.10f + 0.042f * (float) k); hatch.startNewSubPath (x, c.y - h * 0.44f); hatch.lineTo (x + w * 0.035f, c.y - h * (0.24f + 0.10f * hash (k * 3))); hatch.startNewSubPath (x - w * 0.02f, c.y + h * (0.24f + 0.08f * hash (k * 5))); hatch.lineTo (x + w * 0.02f, c.y + h * 0.42f); }
            sg.strokePath (hatch, juce::PathStrokeType (1.4f));
        }, [&]
        {
            // the slits, and what looks out of them
            const float open = h * (0.17f - 0.07f * juce::jlimit (0.0f, 1.0f, in.level) + 0.03f * in.beat) * (in.silent ? 0.35f : 1.0f);
            for (float side : { -1.0f, 1.0f })
            {
                const Point<float> e (c.x + side * w * 0.235f, c.y - h * 0.03f + shake);
                Path slit;
                slit.startNewSubPath (e.x - side * w * 0.150f, e.y + open * 1.25f); slit.lineTo (e.x - side * w * 0.165f, e.y - open * 0.25f); slit.lineTo (e.x + side * w * 0.155f, e.y - open * 1.35f); slit.lineTo (e.x + side * w * 0.150f, e.y + open * 0.80f); slit.closeSubPath();
                g.setColour (ink); g.fillPath (slit); g.strokePath (slit, juce::PathStrokeType (4.0f, juce::PathStrokeType::mitered));
                const float look = juce::jlimit (-1.0f, 1.0f, in.balance * 2.0f + 0.35f * std::sin (seconds * 0.7f)) * w * 0.045f;
                const auto iris = Rectangle<float> (juce::jmax (4.0f, open * 1.25f), juce::jmax (3.0f, open * 1.05f)).withCentre (e.translated (look, 0.0f));
                if (rage > 0.05f) { g.setColour (Colour (0xffff3020).withAlpha (0.45f * rage)); g.fillEllipse (iris.expanded (open * 0.8f)); }
                g.setColour (rage > 0.3f ? Colour (0xffff5a30) : juce::Colours::white); g.fillEllipse (iris);
            }
        });
    }

    /** Close-up inset panel: the speaker cone pumping with the bass. */
    void speakerInset (juce::Graphics& g, Rectangle<float> box, const Theme& t, State& st, float pump)
    {
        const auto ink = Colour (0xff0b0b0b);
        const auto paper = t[Role::chassis].brighter (0.04f);
        comicPanel (g, st, 1, box, paper, paper.interpolatedWith (t[Role::accent], 0.42f), [] (juce::Graphics&) {}, [&]
        {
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
                // as big as the panel is wide (in a tall panel it was sized by the height, and shown as "...")
                const auto f = comicFont (juce::jmax (12.0f, juce::jmin (box.getHeight() * 0.28f, box.getWidth() * 0.32f)));
                const float w = juce::jmin (box.getWidth() - 6.0f, textWidth (f, "WUB!") + 10.0f);
                extrudedText (g, "WUB!", Rectangle<float> (w, f.getHeight() * 1.2f).withPosition (box.getRight() - w - 3.0f, box.getY() + 4.0f),
                              f, t[Role::warn], ink, ink, 2.0f, { 1.0f, 1.0f });
            }
        });
    }

    /** The city behind him in ink: its houses are the 24 bands, their windows light up as far as the band is loud. */
    void comicCity (juce::Graphics& g, Rectangle<float> r, const Input& in, const Theme& t, State& st, bool bg)
    {
        const auto ink = Colour (0xff141210);
        const float W = r.getWidth(), H = r.getHeight(), foot = r.getBottom();
        for (size_t b = 0; b < 24; ++b) st.wireBands[b] = smooth (st.wireBands[b], in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.bands[b]), st.dt, in.bands[b] > st.wireBands[b] ? 40.0f : 190.0f);
        draw::DotBatch rects;
        // far away, flat and pale
        const auto pale = t[Role::beamAlt].interpolatedWith (t[Role::chassis], 0.45f).withAlpha (bg ? 0.45f : 0.85f);
        const int back = juce::jlimit (12, 60, (int) (W / 21.0f));
        for (int k = 0; k < back; ++k) rects.add (Rectangle<float>::leftTopRightBottom (r.getX() + W * (float) k / (float) back, foot - H * (0.20f + 0.26f * hash (k * 17 + 3)), r.getX() + W * (float) (k + 1) / (float) back + 0.5f, foot), pale);
        rects.flush (g);
        // near: black, with lit windows
        const float each = W / 24.0f, cell = juce::jlimit (4.0f, 9.0f, each / juce::jmax (2.0f, std::floor (each / 9.0f)));
        const auto black = ink.withAlpha (bg ? 0.55f : 1.0f), lit = t[Role::warn].withAlpha (bg ? 0.7f : 1.0f), dim = Colour (0xff3b352e).withAlpha (bg ? 0.4f : 1.0f);
        for (int b = 0; b < 24; ++b)
        {
            const float x = r.getX() + each * (float) b, tall = H * (0.13f + 0.10f * hash (b * 29 + 7)) , v = st.wireBands[(size_t) b], top = foot - tall - H * 0.20f * v;
            const float in_ = each * 0.05f * hash (b * 5);
            rects.add (Rectangle<float>::leftTopRightBottom (x + in_, top, x + each - in_ + 0.4f, foot), black);
            // a roof of its own: a tank, an aerial, steps
            const float h1 = hash (b * 71 + 1);
            if (h1 < 0.35f) rects.add ({ x + each * 0.44f, top - H * 0.075f, juce::jmax (1.2f, each * 0.05f), H * 0.075f }, black);
            else if (h1 < 0.62f) rects.add ({ x + each * 0.24f, top - H * 0.030f, each * 0.52f, H * 0.032f }, black);
            else if (h1 < 0.80f) { rects.add ({ x + each * 0.30f, top - H * 0.050f, each * 0.34f, H * 0.036f }, black); rects.add ({ x + each * 0.34f, top - H * 0.018f, each * 0.05f, H * 0.02f }, black); rects.add ({ x + each * 0.55f, top - H * 0.018f, each * 0.05f, H * 0.02f }, black); }
            const int cols = juce::jmax (1, (int) ((each - 2.0f * in_ - 2.0f) / cell)), rows = juce::jmax (1, (int) ((foot - top - 4.0f) / (cell * 1.25f)));
            const float margin = (each - (float) cols * cell) * 0.5f;
            const int on = (int) (v * 1.15f * (float) rows);
            for (int y = 0; y < rows; ++y)
                for (int c = 0; c < cols; ++c)
                {
                    const bool light = y < on && hash (b * 101 + y * 13 + c * 7) > 0.16f;
                    if (! light && hash (b * 57 + y * 3 + c * 19) > 0.35f) continue;
                    rects.add ({ x + margin + cell * ((float) c + 0.24f), foot - 5.0f - cell * 1.25f * ((float) y + 1.0f), cell * 0.52f, cell * 0.66f }, light ? lit : dim);
                }
        }
        rects.flush (g);
    }

    void comicIntruder (juce::Graphics&, Rectangle<float>, const Theme&, const Input&, State&, float, Point<float>, float);
    juce::String utf8 (const char* s);
    /** How long a visit lasts: the donkey stays a little longer, to tell the villain off once it is hit. */
    float intruderLength (const State& st)   { return st.intruderOx ? 3.7f : 4.2f; }

    void paintComic (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto paper = t[Role::chassis];
        const auto ink = Colour (0xff111111);
        const auto yellow = t[Role::warn], red = t[Role::accent];

        const auto key = r.toNearestInt();
        if (! st.halftone.isValid() || st.cachedFor.getWidth() != key.getWidth() || st.cachedFor.getHeight() != key.getHeight())
        {
            st.cachedFor = key;
            makeHalftone (st, key, t);
        }
        g.drawImageAt (st.halftone, key.getX(), key.getY());           // the paper and its dots
        juce::ignoreUnused (paper);

        // the caption's box (the small pictures keep clear of it): sized by the short side; a narrow window gets it on two or
        // three lines, never cut
        const auto caption = in.silent ? juce::String ("LATER THAT NIGHT...") : juce::String ("MEANWHILE, IN THE MIX...");
        const auto captionFont = comicFont (juce::jlimit (11.0f, 22.0f, juce::jmin (r.getHeight() * 0.075f, r.getWidth() * 0.085f)));
        const float captionMax = juce::jmax (40.0f, (r.getWidth() > r.getHeight() ? r.getWidth() * 0.6f : r.getWidth() - 16.0f)), captionText = suite::textWidth (captionFont, caption);
        const int captionLines = juce::jlimit (1, 3, (int) std::ceil (captionText / juce::jmax (1.0f, captionMax - 14.0f)));
        const auto captionBox = Rectangle<float> (captionLines == 1 ? captionText + 16.0f : captionMax, captionFont.getHeight() * (float) captionLines * 1.05f + 10.0f).withPosition (r.getX() + 9.0f, r.getY() + 9.0f);
        const ComicLayout small (r, captionBox.getBottom());
        const bool panels = characters && ! bg;

        // speed lines radiating from the villain
        const Point<float> focus { bg ? r.getRight() - r.getWidth() * 0.2f : r.getCentreX(), r.getY() + r.getHeight() * 0.42f };
        {
            Path lines;
            const float R = std::hypot (r.getWidth(), r.getHeight());
            const float inner = juce::jmin (r.getWidth(), r.getHeight()) * (0.32f - 0.06f * in.beat);
            const float rot = draw::animClock (in.seconds) * 0.05f;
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

        // the moon jumps on the beat; the city plays the spectrum
        {
            const float R = juce::jmin (r.getWidth(), r.getHeight()) * (0.21f + 0.018f * in.beat);
            const bool low_ = r.getWidth() > r.getHeight() * 2.5f;
            const Point<float> moon (low_ && panels ? (focus.x + small.right) * 0.5f + r.getHeight() * 0.18f : focus.x + juce::jmin (r.getWidth() * 0.29f, r.getHeight() * 0.62f), r.getY() + r.getHeight() * (low_ ? 0.34f : 0.36f));
            g.setColour (ink.withAlpha (bg ? 0.35f : 1.0f)); g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (moon.translated (R * 0.05f, R * 0.06f)).expanded (2.2f));
            g.setColour (yellow.interpolatedWith (juce::Colours::white, 0.25f).withAlpha (bg ? 0.5f : 1.0f)); g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (moon));
            g.setColour (yellow.darker (0.18f).withAlpha (bg ? 0.4f : 0.9f));
            for (auto [x, y, q] : { std::array<float, 3> { -0.35f, -0.30f, 0.24f }, { 0.30f, 0.10f, 0.30f }, { -0.18f, 0.42f, 0.17f }, { 0.36f, -0.46f, 0.13f }, { -0.62f, 0.16f, 0.11f } }) g.fillEllipse (Rectangle<float> (2.0f * R * q, 2.0f * R * q).withCentre (moon + Point<float> (x, y) * R));
        }
        comicCity (g, r, in, t, st, bg);

        // explosions on the big hits, away from the villain
        const bool hit = in.beat > 0.95f && st.comicBeat <= 0.95f;
        st.comicBeat = in.beat;
        // on the big hits, and at least every couple of seconds while there is music
        const bool due = ! in.silent && in.level > 0.12f && in.seconds - st.lastBoom > 2.2;
        const bool intruderOnStage = ! bg && in.seconds - st.intruderStart < (double) intruderLength (st);   // the laser scene has the stage
        if (((hit && ! in.silent && in.level > 0.25f && in.seconds - st.lastBoom > 0.45) || due) && st.booms.size() < 3 && ! intruderOnStage)
        {
            State::Boom b;
            const bool leftSide = bg ? true : st.rng.nextBool();
            b.x = leftSide ? 0.06f + 0.26f * st.rng.nextFloat() : 0.68f + 0.26f * st.rng.nextFloat();
            if (bg) b.x = 0.05f + 0.55f * st.rng.nextFloat();
            else if (r.getWidth() > r.getHeight() * 2.5f)          // (between the small pictures and him)
            {
                const float a = small.left - r.getX(), e = small.right - r.getX(), mid = r.getWidth() * 0.5f, him = r.getHeight() * 0.42f;
                b.x = (leftSide ? a + juce::jmax (0.0f, mid - him - a) * st.rng.nextFloat() : mid + him + juce::jmax (0.0f, e - mid - him) * st.rng.nextFloat()) / r.getWidth();
            }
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
        float rage = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (in.seconds - st.lastBolt) / 1.2f);

        // a rare event, to be treasured: the ox or the donkey - never both - peeks in from a side, and
        // the villain fires lasers from his eyes; the head gets charred and runs away.  The first visit
        // comes after 4-7 minutes of music, then one every 8-15 minutes (only while something plays)
        const bool intruders = characters && ! bg;
        if (intruders)
        {
            if (st.nextIntruder <= 0.0) st.nextIntruder = in.seconds + 240.0 + 180.0 * st.rng.nextFloat();
            if (in.silent) st.nextIntruder += st.dt;                // the clock only runs with music
            if (! in.silent && in.seconds >= st.nextIntruder && in.seconds - st.intruderStart > 4.5)
            {
                st.intruderStart = in.seconds;
                st.intruderOx = st.rng.nextBool();
                st.intruderHeadOnly = st.rng.nextBool();
                st.nextIntruder = in.seconds + 480.0 + 420.0 * st.rng.nextFloat();
            }
        }
        const float iT = (float) (in.seconds - st.intruderStart);
        const bool intruding = intruders && iT >= 0.0f && iT < intruderLength (st);
        if (intruding && iT > 0.9f && iT < 2.1f) rage = 1.0f;           // his eyes burn before and while he fires

        // the small pictures (he may step out over their edges, and so may a visitor)
        if (panels)
        {
            if (! small.eyes.isEmpty()) eyesInset (g, small.eyes, in, t, st, rage, draw::animClock (in.seconds));
        }
        if (characters)
            villain (g, { focus.x, r.getBottom() + 2.0f }, H, st.jaw, in.beat, t, in.seconds, rage);
        if (intruding)
            comicIntruder (g, r, t, in, st, iT, { focus.x, r.getBottom() + 2.0f }, H);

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
        if (panels && ! small.speaker.isEmpty()) speakerInset (g, small.speaker, t, st, juce::jlimit (0.0f, 1.0f, in.low * 0.7f + in.beat * 0.6f));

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
            const float bob = std::sin (draw::animClock (in.seconds) * 1.5f) * 3.0f;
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
                const float ph = std::fmod (draw::animClock (in.seconds) * 0.35f + (float) i / 3.0f, 1.0f);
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
        else if (! in.silent && in.beat > 0.85f && in.seconds - st.lastWord > 1.1 && ! intruderOnStage)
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
            auto pos = krak ? Point<float> (r.getX() + r.getWidth() * 0.3f, r.getY() + r.getHeight() * 0.3f) : st.wordPos;
            if (! bg)                       // never behind the caption (in a small window that is where it used to fall): below it, or else beside it
            {
                const float full = juce::jmin (r.getWidth(), r.getHeight()) * (krak ? 0.2f : 0.15f), half = full * 1.3f, side = full * 1.5f;
                if (pos.x - side < captionBox.getRight() && pos.y - half < captionBox.getBottom())
                {
                    if (captionBox.getBottom() + 2.0f * half < r.getY() + r.getHeight() * 0.72f) pos.y = captionBox.getBottom() + half;
                    else pos.x = juce::jmin (r.getRight() - side, captionBox.getRight() + side);
                }
            }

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
            g.setColour (yellow);
            g.fillRect (captionBox);
            g.setColour (ink);
            g.drawRect (captionBox, 2.0f);
            g.setFont (captionFont);
            g.drawFittedText (caption, captionBox.reduced (6.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, captionLines, 0.9f);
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

    /** Light on a body's back, shade under it: `body` as drawn, its height (in its own frame) from `top` down. */
    void shadedBody (juce::Graphics& g, const Path& body, juce::AffineTransform xf, float top, float height)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (body);
        const auto a = Point<float> (0.0f, top).transformedBy (xf), b = Point<float> (0.0f, top + height).transformedBy (xf);
        juce::ColourGradient light (juce::Colours::white.withAlpha (0.20f), a, juce::Colours::black.withAlpha (0.26f), b, false);
        light.addColour (0.34, juce::Colours::white.withAlpha (0.0f));
        light.addColour (0.62, juce::Colours::black.withAlpha (0.0f));
        g.setGradientFill (light);
        g.fillRect (body.getBounds());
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
        shadedBody (g, T (body), xf, -112.0f, 68.0f);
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
        shadedBody (g, T (body), xf, -84.0f, 42.0f);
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

    /** The ox or the donkey peeking into the comic; the villain lasers it, it gets charred and runs.
        It comes in from the right, away from the caption (top left): either sliding in from the side or,
        now and then, only its head popping up from the bottom corner.  Hit, the donkey tells him off.
        T: seconds since it started (0 .. intruderLength).  base / Hv: where the villain stands and his size. */
    void comicIntruder (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, float T,
                        Point<float> base, float Hv)
    {
        const float W = r.getWidth(), H = r.getHeight();
        auto ease = [] (float x) { x = juce::jlimit (0.0f, 1.0f, x); return x * x * (3.0f - 2.0f * x); };
        // in (0 - 0.7 s), looking around, lasered (1.2 - 2.0 s), charred, out (the last 0.8 s)
        const float outAt = intruderLength (st) - 0.9f;
        const float inside = ease (T / 0.7f) * (1.0f - ease ((T - outAt) / 0.8f));
        const float charred = ease ((T - 1.4f) / 0.6f);
        const bool donkey = ! st.intruderOx;
        const float sA = H / 210.0f;
        const float look = std::sin (T * 9.0f) * 2.0f * sA * (T > 0.7f && T < 1.2f ? 1.0f : 0.0f);   // a nervous little shake
        const Point<float> head = st.intruderHeadOnly
            ? Point<float> (r.getRight() - juce::jmin (W * 0.12f, 95.0f * sA) + look,          // just the head, up from below
                            r.getBottom() + H * 0.3f - inside * H * 0.52f)
            : Point<float> (r.getRight() - juce::jmin (W * 0.16f, 120.0f * sA) + (1.0f - inside) * juce::jmax (W * 0.4f, 200.0f * sA) + look,
                            r.getY() + H * 0.5f);

        // the animal, drawn on its own layer so it can be charred (its exact silhouette darkened)
        const auto sz = r.getSmallestIntegerContainer().withZeroOrigin();
        if (! st.intruderImg.isValid() || st.intruderImg.getBounds() != sz)
            st.intruderImg = newImage (st, juce::Image::ARGB, sz, true);
        st.intruderImg.clear (sz);
        {
            Canvas lgCanvas (st.intruderImg); auto& lg = lgCanvas.g;
            lg.addTransform (juce::AffineTransform::translation (-r.getX(), -r.getY()));
            if (donkey)
            {
                // facing left, towards the villain; the jaw flaps while it shouts at him
                const bool shouting = T > 1.35f && T < outAt;
                DonkeyPose dp; dp.ear = 0.6f + 0.4f * std::sin (T * 12.0f);
                dp.jaw = shouting ? 0.45f + 0.4f * std::abs (std::sin (T * 16.0f)) : 0.1f;
                drawDonkey (lg, juce::AffineTransform::scale (-sA, sA).translated (head - Point<float> (-58.0f, -118.0f) * sA), dp);
            }
            else
            {
                OxPose op; op.nod = 0.3f * std::sin (T * 6.0f);
                drawOx (lg, juce::AffineTransform::scale (-sA, sA).translated (head - Point<float> (-100.0f, -104.0f) * sA), op);
            }
        }
        g.drawImageAt (st.intruderImg, (int) r.getX(), (int) r.getY());
        if (charred > 0.0f)
        {
            g.setColour (Colour (0xff1b130e).withAlpha (0.82f * charred));
            g.drawImageAt (st.intruderImg, (int) r.getX(), (int) r.getY(), true);     // the silhouette, burnt
        }

        // the lasers: two beams from his eye slits, jittering, sparks where they hit
        const float s = Hv / 100.0f;
        const float bob = std::sin (draw::animClock (in.seconds) * 2.2f) * 0.6f + in.beat * 1.6f;
        const Point<float> eyes[] = { { base.x - 7.5f * s, base.y + (-68.5f + bob) * s }, { base.x + 7.5f * s, base.y + (-68.5f + bob) * s } };
        if (T > 1.2f && T < 2.0f)
        {
            const float w = juce::jmax (3.0f, Hv * 0.025f);
            const auto hit = head.translated (std::sin (draw::animClock (in.seconds) * 53.0f) * 6.0f * sA, std::cos (draw::animClock (in.seconds) * 41.0f) * 6.0f * sA);
            for (auto e : eyes)
            {
                g.setColour (Colour (0xffff2a1a).withAlpha (0.28f));
                g.drawLine ({ e, hit }, w * 2.4f);
                g.setColour (Colour (0xffff3b2a));
                g.drawLine ({ e, hit }, w);
                g.setColour (Colour (0xfffff2d0));
                g.drawLine ({ e, hit }, w * 0.35f);
            }
            Path burst;
            burst.addStar (hit, 10, H * 0.04f, H * (0.085f + 0.02f * std::sin (draw::animClock (in.seconds) * 40.0f)), draw::animClock (in.seconds) * 3.0f);
            g.setColour (Colour (0xffffd23f));
            g.fillPath (burst);
            g.setColour (Colour (0xff111111));
            g.strokePath (burst, juce::PathStrokeType (2.0f));
            extrudedText (g, "ZZAP!", Rectangle<float> (H * 0.42f, H * 0.16f).withCentre (hit.translated (-H * 0.12f, -H * 0.2f)),
                          comicFont (H * 0.12f), Colour (0xffe23a2e), Colour (0xff111111), Colour (0xff111111), juce::jmax (2.0f, H * 0.008f), { 1.0f, 1.0f });
        }
        // smoke off the charred head
        if (charred > 0.0f)
            for (int i = 0; i < 6; ++i)
            {
                const float ph = std::fmod (T * 0.9f + (float) i / 6.0f, 1.0f);
                const auto p = head.translated ((hash (i * 7) - 0.5f) * 30.0f * sA + std::sin (ph * 6.0f + (float) i) * 6.0f * sA, -ph * H * 0.3f);
                const float rr = (6.0f + 14.0f * ph) * sA;
                g.setColour (Colour (0xff5a5550).withAlpha (0.5f * (1.0f - ph) * charred));
                g.fillEllipse (Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (p));
            }
        // hit, the donkey tells him off (only once it is attacked)
        if (donkey && T > 1.35f && T < outAt + 0.3f)
        {
            const auto text = utf8 ("OLHA A\xc3\x8d OH EST\xc3\x9aPIDO!");
            const float a = juce::jlimit (0.0f, 1.0f, juce::jmin ((T - 1.35f) / 0.12f, (outAt + 0.3f - T) / 0.3f));
            auto f = comicFont (juce::jlimit (12.0f, 26.0f, H * 0.085f));
            const float pad = f.getHeight() * 0.9f;
            float w = suite::textWidth (f, text) + pad;
            if (w > W * 0.7f)
            {
                f = f.withHeight (juce::jmax (10.0f, f.getHeight() * (W * 0.7f - pad) / (w - pad)));
                w = suite::textWidth (f, text) + pad;
            }
            const float bh = f.getHeight() + 10.0f;
            auto box = Rectangle<float> (w, bh).withCentre (head.translated (-w * 0.45f - 20.0f * sA, -70.0f * sA - bh * 0.5f));
            box = box.withX (juce::jlimit (r.getX() + 4.0f, juce::jmax (r.getX() + 4.0f, r.getRight() - w - 4.0f), box.getX()))
                     .withY (juce::jlimit (r.getY() + 4.0f, juce::jmax (r.getY() + 4.0f, r.getBottom() - bh - 4.0f), box.getY()));
            speechBubble (g, box, head.translated (-8.0f * sA, -4.0f * sA), text, Colour (0xfffffdf4), Colour (0xff111111), a);
        }
        juce::ignoreUnused (t);
    }


    /** A cork oak far away, with its shadow. */
    void farOak (juce::Graphics& g, Point<float> p, float s, float haze)
    {
        const auto air = Colour (0xffcfd0b4);
        g.setColour (Colour (0xff3e4a22).withAlpha (0.28f * (1.0f - haze)));
        g.fillEllipse (Rectangle<float> (30.0f * s, 6.0f * s).withCentre (p.translated (-8.0f * s, 1.0f * s)));
        g.setColour (Colour (0xff5a4636).interpolatedWith (air, haze));
        g.fillRect (p.x - 1.6f * s, p.y - 11.0f * s, 3.2f * s, 11.0f * s);
        const auto leaf = Colour (0xff4a6332).interpolatedWith (air, haze);
        g.setColour (leaf.darker (0.25f));
        g.fillEllipse (Rectangle<float> (30.0f * s, 13.0f * s).withCentre (p.translated (0.0f, -14.0f * s)));
        g.setColour (leaf);
        g.fillEllipse (Rectangle<float> (21.0f * s, 11.0f * s).withCentre (p.translated (-3.0f * s, -17.5f * s)));
        g.setColour (leaf.brighter (0.22f));
        g.fillEllipse (Rectangle<float> (11.0f * s, 5.5f * s).withCentre (p.translated (4.0f * s, -19.5f * s)));
    }

    /** A whitewashed village on its hill: houses with a blue foot and tiled roofs, the church among them. */
    void village (juce::Graphics& g, Point<float> p, float s)
    {
        const auto wall = Colour (0xfff7f2e4), shade = Colour (0xffdcd5c4), tile = Colour (0xffc0673f), blue = Colour (0xff4f7fb5), dark = Colour (0xff5b5248);
        auto house = [&] (float x, float y, float w, float h)
        {
            const auto b = Rectangle<float> (w * s, h * s).withPosition (p.x + x * s, p.y + (y - h) * s);
            g.setColour (wall);  g.fillRect (b);
            g.setColour (shade); g.fillRect (b.withTrimmedLeft (b.getWidth() * 0.70f));
            g.setColour (blue);  g.fillRect (b.withTop (b.getBottom() - 1.4f * s));
            Path roof; roof.addQuadrilateral (b.getX() - 0.8f * s, b.getY(), b.getX() + 1.8f * s, b.getY() - 3.2f * s, b.getRight() - 1.8f * s, b.getY() - 3.2f * s, b.getRight() + 0.8f * s, b.getY());
            g.setColour (tile);  g.fillPath (roof);
            g.setColour (dark);
            g.fillRect (b.getX() + b.getWidth() * 0.22f, b.getY() + 2.0f * s, 1.3f * s, 1.7f * s);
            g.fillRect (b.getX() + b.getWidth() * 0.52f, b.getY() + 2.0f * s, 1.3f * s, 1.7f * s);
        };
        house (-30, -4, 11, 6); house (-14, -6, 9, 6); house (13, -5, 11, 7); house (26, -2, 10, 6);
        // the church: its nave, its tower with the bell and a small dome
        const auto nave = Rectangle<float> (13.0f * s, 11.0f * s).withPosition (p.x - 5.0f * s, p.y - 15.0f * s), tower = Rectangle<float> (6.0f * s, 20.0f * s).withPosition (p.x - 9.0f * s, p.y - 24.0f * s);
        g.setColour (wall); g.fillRect (nave); g.fillRect (tower);
        g.setColour (shade); g.fillRect (nave.withTrimmedLeft (nave.getWidth() * 0.75f)); g.fillRect (tower.withTrimmedLeft (tower.getWidth() * 0.68f));
        Path gable; gable.addTriangle (nave.getX(), nave.getY(), nave.getRight(), nave.getY(), nave.getCentreX(), nave.getY() - 5.0f * s);
        g.setColour (tile); g.fillPath (gable);
        g.setColour (blue); g.fillRect (tower.withHeight (1.2f * s)); g.fillRect (tower.withTop (tower.getBottom() - 1.5f * s)); g.fillRect (nave.withTop (nave.getBottom() - 1.5f * s));
        Path dome; dome.addPieSegment (Rectangle<float> (6.0f * s, 7.0f * s).withCentre ({ tower.getCentreX(), tower.getY() }), -pi * 0.5f, pi * 0.5f, 0.0f);
        g.setColour (wall.darker (0.06f)); g.fillPath (dome);
        g.setColour (dark); g.fillRect (tower.getCentreX() - 1.1f * s, tower.getY() + 3.0f * s, 2.2f * s, 3.4f * s);
        g.fillRect (tower.getCentreX() - 0.35f * s, tower.getY() - 6.6f * s, 0.7f * s, 3.4f * s); g.fillRect (tower.getCentreX() - 1.2f * s, tower.getY() - 5.8f * s, 2.4f * s, 0.6f * s);
        g.fillRect (nave.getCentreX() - 1.0f * s, nave.getBottom() - 4.2f * s, 2.0f * s, 4.2f * s);
        house (-37, 0, 10, 6); house (-23, 0, 12, 7); house (9, 0, 12, 7); house (23, 1, 9, 6); house (34, 1, 11, 6);
    }

    /** Where the village and the windmill stand: on the hills, between the animals if there is room, else over the ox. */
    struct FarmFar { Point<float> village, mill; float scale; };

    int farmLandFrom (int height)       { return (int) ((float) height * 0.42f); }

    /** Everything of the farm that stands still, from the far ridges to the meadow at our feet. */
    void makeHills (State& st, Rectangle<int> size, float groundY, float s, FarmFar far)
    {
        // (only from where the first ridge stands: laying the empty sky over the sky cost as much as the land)
        const int from = farmLandFrom (size.getHeight());
        st.hills = newImage (st, juce::Image::ARGB, size.withHeight (juce::jmax (1, size.getHeight() - from)), true);
        Canvas gCanvas (st.hills); auto& g = gCanvas.g;
        g.addTransform (juce::AffineTransform::translation (0.0f, (float) -from));
        const float W = (float) size.getWidth(), H = (float) size.getHeight();
        // ridges, blue with distance
        for (int k = 0; k < 2; ++k)
        {
            Path ridge;
            ridge.startNewSubPath (-2.0f, H * 0.70f);
            const float u0 = juce::jmax (1.0f, W / H);
            for (int i = 0; i <= 48; ++i)
            {
                const float u = (float) i / 48.0f * u0;
                ridge.lineTo (W * (float) i / 48.0f + (i == 48 ? 2.0f : 0.0f), H * ((k == 0 ? 0.475f : 0.515f) - 0.030f * std::sin (u * (3.1f + (float) k) + (float) k * 2.0f) - 0.014f * std::sin (u * 7.7f + 1.0f + (float) k)));
            }
            ridge.lineTo (W + 2.0f, H * 0.70f);
            ridge.closeSubPath();
            g.setColour (k == 0 ? Colour (0xffa9bcc0) : Colour (0xffb3bd9f));
            g.fillPath (ridge);
        }
        // the plain between them and the meadow
        g.setGradientFill (juce::ColourGradient (Colour (0x00b9bd8c), 0.0f, H * 0.54f, Colour (0xffb5a95c), 0.0f, H * 0.66f, false));
        g.fillRect (0.0f, H * 0.54f, W, groundY - H * 0.54f);
        r3d::Camera cam;
        cam.view = size.withZeroOrigin().toFloat();
        if (size.getHeight() > size.getWidth())
        {
            // a tall window: the same landscape view, wider than the window and cropped to its middle
            // (framed by the width alone, the few big triangles looked like shards)
            const float wv = (float) size.getHeight() * 1.3f;
            cam.view = { ((float) size.getWidth() - wv) * 0.5f, 0.0f, wv, (float) size.getHeight() };
        }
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

        // vines in their rows, a track to the village, cork oaks here and there
        auto rows = [&] (Point<float> at, float w, float h, float lean, Colour earth, Colour vine, int n)
        {
            Path field; field.addQuadrilateral (at.x, at.y, at.x + w, at.y - h * 0.10f, at.x + w * 1.10f + lean, at.y + h, at.x - w * 0.16f + lean, at.y + h * 1.06f);
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (field);
            g.setColour (earth); g.fillRect (Rectangle<float> (at.x - w, at.y - h, w * 4.0f, h * 4.0f));
            g.setColour (vine);
            for (int i = -1; i <= n; ++i)
            {
                const float u = (float) i / (float) n;
                Path row; row.addQuadrilateral (at.x + w * u, at.y - h * 0.2f, at.x + w * (u + 0.42f / (float) n), at.y - h * 0.2f, at.x + w * (-0.16f + 1.26f * (u + 0.55f / (float) n)) + lean, at.y + h * 1.1f, at.x + w * (-0.16f + 1.26f * u) + lean, at.y + h * 1.1f);
                g.fillPath (row);
            }
        };
        const float gap = juce::jmax (1.0f, W / H / 1.5f);              // (a wide window has room for more of it)
        for (int k = 0; k < (int) (1.6f * gap); ++k)
        {
            const float x = W * (0.05f + 0.90f * ((float) k + 0.5f) / (1.6f * gap));
            const bool vines = k % 2 == 0;
            rows ({ x, H * (0.665f + 0.02f * hash (k + 3)) }, 78.0f * s, 34.0f * s, (hash (k) - 0.5f) * 60.0f * s, vines ? Colour (0xffb99a5a) : Colour (0xffd2b765), vines ? Colour (0xff6f8a3a) : Colour (0xffc3a552), vines ? 9 : 14);
        }
        {
            Path track;
            const auto gate = Point<float> (far.village.x + 40.0f * s, groundY), to = far.village.translated (4.0f * far.scale, 1.0f);
            track.startNewSubPath (gate.x - 9.0f * s, gate.y);
            track.cubicTo (gate.x - 60.0f * s, gate.y - (gate.y - to.y) * 0.45f, to.x + 46.0f * s, to.y + (gate.y - to.y) * 0.35f, to.x - 1.0f, to.y);
            track.lineTo (to.x + 1.5f, to.y);
            track.cubicTo (to.x + 54.0f * s, to.y + (gate.y - to.y) * 0.35f, gate.x - 38.0f * s, gate.y - (gate.y - to.y) * 0.45f, gate.x + 11.0f * s, gate.y);
            track.closeSubPath();
            g.setColour (Colour (0xffe3cf9c).withAlpha (0.85f));
            g.fillPath (track);
        }
        village (g, far.village, far.scale);
        const int oaks = juce::jlimit (9, 40, (int) (15.0f * gap));
        for (int i = 0; i < oaks; ++i)
        {
            const float near_ = ((float) i + 0.5f) / (float) oaks;       // from far to near
            const Point<float> at (W * hash (i * 13 + 5), H * (0.575f + 0.19f * near_ * near_ + 0.02f * hash (i + 70)));
            if (std::abs (at.x - far.village.x) < 52.0f * far.scale && at.y < far.village.y + 10.0f * s) continue;
            farOak (g, at, s * (0.32f + 0.72f * near_), 0.42f * (1.0f - near_));
        }

        // the meadow: darker towards us, with flowers, stones and tufts
        g.setGradientFill (juce::ColourGradient (Colour (0xff93a548), 0.0f, groundY - 4.0f, Colour (0xff5c6f2a), 0.0f, H, false));
        g.fillRect (0.0f, groundY - 4.0f, W, H - groundY + 4.0f);
        const float deep = juce::jmax (4.0f, H - groundY - 4.0f);
        const int many = juce::jlimit (30, 260, (int) (W / 5.0f));
        for (int i = 0; i < many; ++i)
        {
            const float v = hash (i * 7 + 2), big = juce::jmax (0.9f, s * (1.1f + 1.7f * v));
            const Point<float> at (W * hash (i * 11 + 1), groundY + 2.0f + deep * v);
            if (i % 3 == 0)
            {
                Path tuft;
                for (int k = -1; k <= 1; ++k) tuft.addTriangle (at.x + (float) k * big - big * 0.4f, at.y, at.x + (float) k * big + big * 0.4f, at.y, at.x + (float) k * big * 2.0f, at.y - big * 3.0f);
                g.setColour (Colour (0xff50632a).withAlpha (0.75f)); g.fillPath (tuft);
                continue;
            }
            const Colour petals[] = { Colour (0xfff6d64a), Colour (0xfffaf6ea), Colour (0xffa678c8), Colour (0xffd8322a) };
            g.setColour (petals[(size_t) (hash (i * 3 + 9) * 3.99f)]);
            g.fillEllipse (Rectangle<float> (big * 1.5f, big * 1.2f).withCentre (at));
            if (big > 1.6f) { g.setColour (Colour (0xffe39a2a)); g.fillEllipse (Rectangle<float> (big * 0.55f, big * 0.45f).withCentre (at)); }
        }
        for (int i = 0; i < juce::jmax (3, (int) (5.0f * gap)); ++i)
        {
            const float v = hash (i * 19 + 4), big = s * (5.0f + 7.0f * v);
            const Point<float> at (W * hash (i * 23 + 8), groundY + 4.0f + deep * 0.85f * v);
            g.setColour (Colour (0x30202810)); g.fillEllipse (Rectangle<float> (big * 1.9f, big * 0.6f).withCentre (at.translated (0.0f, big * 0.34f)));
            g.setColour (Colour (0xff9a9482)); g.fillEllipse (Rectangle<float> (big * 1.5f, big * 0.9f).withCentre (at));
            g.setColour (Colour (0xffc2bca8)); g.fillEllipse (Rectangle<float> (big * 0.9f, big * 0.42f).withCentre (at.translated (-big * 0.15f, -big * 0.16f)));
        }
    }

    /** Three clouds, each painted once: heaped, white above, blue-grey below. */
    void makeClouds (State& st, float unit)
    {
        st.clouds.clear();
        for (int k = 0; k < 3; ++k)
        {
            const int w = juce::jmax (12, juce::roundToInt (unit * (0.30f + 0.09f * (float) k))), h = juce::jmax (6, juce::roundToInt ((float) w * 0.36f));
            juce::Image image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
            {
                Canvas canvas (image); auto& g = canvas.g;
                Path heap;
                const float fw = (float) w, fh = (float) h;
                heap.addRoundedRectangle (fw * 0.04f, fh * 0.62f, fw * 0.92f, fh * 0.34f, fh * 0.17f);
                for (int i = 0; i < 6; ++i)
                {
                    const float u = 0.14f + 0.72f * (float) i / 5.0f, R = fh * (0.22f + 0.24f * std::sin (u * pi) * (0.7f + 0.5f * hash (k * 9 + i)));
                    heap.addEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre ({ fw * u, fh * 0.70f - R * 0.45f }));
                }
                heap.setUsingNonZeroWinding (true);
                g.setGradientFill (juce::ColourGradient (Colour (0xffffffff), 0.0f, fh * 0.15f, Colour (0xffcfdce2), 0.0f, fh * 0.96f, false));
                g.fillPath (heap);
            }
            st.clouds.push_back (image);
        }
    }

    /** A sheep, from the side, looking left; `graze`: 0 looks up .. 1 its head in the grass. */
    void sheep (juce::Graphics& g, Point<float> p, float s, float graze, bool faceRight)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (faceRight ? -s : s, s).translated (p));
        g.setColour (Colour (0x30202810)); g.fillEllipse (-17.0f, -2.5f, 34.0f, 5.0f);
        const auto dark = Colour (0xff3a3029), wool = Colour (0xfff3ecdc);
        g.setColour (dark);
        for (float x : { -9.0f, -4.0f, 6.0f, 10.0f }) g.fillRect (x, -9.0f, 2.4f, 9.0f);
        g.setColour (wool.darker (0.18f));
        g.fillEllipse (-15.0f, -22.0f, 30.0f, 15.0f);
        g.setColour (wool);
        for (int i = 0; i < 5; ++i) g.fillEllipse (-15.0f + 5.4f * (float) i, -24.0f - (i % 2 == 0 ? 0.0f : 2.0f), 9.5f, 10.0f);
        const float hx = -16.0f - 2.0f * graze, hy = -21.0f + 15.0f * graze;
        g.setColour (dark);
        g.fillEllipse (hx - 4.5f, hy - 3.5f, 10.0f, 7.5f);
        g.fillEllipse (hx + 2.0f, hy - 5.5f, 6.0f, 3.0f);
        g.setColour (juce::Colours::white); g.fillEllipse (hx - 1.6f, hy - 1.8f, 1.8f, 1.8f);
    }

    /** A hen (or, small and yellow, a chick), looking right; `peck`: 0 .. 1 its beak on the ground. */
    void hen (juce::Graphics& g, Point<float> p, float s, float peck, bool faceLeft, bool chick)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::rotation (0.75f * peck, 2.0f, -5.0f).scaled (faceLeft ? -s : s, s).translated (p));
        const auto body = chick ? Colour (0xfff7d358) : Colour (0xffb5552e), line = Colour (0xff22180f), beak = Colour (0xffeda73a);
        g.setColour (beak);
        g.fillRect (-1.5f, -5.0f, 1.0f, 5.0f); g.fillRect (2.0f, -5.0f, 1.0f, 5.0f);
        Path b;
        if (chick) b.addEllipse (-5.0f, -12.0f, 10.0f, 9.0f);
        else       { b.startNewSubPath (-13.0f, -20.0f); b.quadraticTo (-9.0f, -4.0f, 1.0f, -4.5f); b.quadraticTo (10.0f, -5.0f, 9.0f, -15.0f); b.lineTo (6.0f, -22.0f); b.quadraticTo (2.0f, -13.0f, -5.0f, -14.0f); b.closeSubPath(); }
        fillStroke (g, b, body, line, chick ? 0.7f : 1.1f);
        const Point<float> head = chick ? Point<float> (5.0f, -14.0f) : Point<float> (7.5f, -23.0f);
        const float R = chick ? 3.6f : 4.0f;
        if (! chick)
        {
            Path wing; wing.addEllipse (-6.0f, -13.5f, 10.0f, 6.0f); g.setColour (body.darker (0.35f)); g.fillPath (wing);
            Path comb; for (int i = 0; i < 3; ++i) comb.addEllipse (head.x - 4.0f + 2.4f * (float) i, head.y - 7.0f - (i == 1 ? 1.0f : 0.0f), 3.0f, 4.0f);
            g.setColour (Colour (0xffd8322a)); g.fillPath (comb); g.fillEllipse (head.x + 1.5f, head.y + 2.0f, 2.4f, 4.0f);
        }
        Path nib; nib.addTriangle (head.x + R - 0.6f, head.y - 1.4f, head.x + R - 0.6f, head.y + 1.6f, head.x + R + 3.2f, head.y + 0.4f);
        fillStroke (g, nib, beak, line, 0.5f);
        Path h; h.addEllipse (head.x - R, head.y - R, R * 2.0f, R * 2.0f);
        fillStroke (g, h, body.brighter (chick ? 0.1f : 0.12f), line, chick ? 0.7f : 1.0f);
        g.setColour (line); g.fillEllipse (head.x + 0.6f, head.y - 1.4f, 1.6f, 1.6f);
    }

    /** A small red tractor, driving right; `puff`: how hard it works. */
    void tractor (juce::Graphics& g, Point<float> p, float s, float turn, float puff, double seconds, bool faceLeft)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (faceLeft ? -s : s, s).translated (p));
        const auto line = Colour (0xff22180f), red = Colour (0xffc8382a), tyre = Colour (0xff2b2622);
        for (int i = 0; i < 4; ++i)
        {
            const float u = std::fmod (draw::animClock (seconds) * 0.55f + (float) i * 0.25f, 1.0f), R = 2.0f + 6.0f * u;
            g.setColour (Colour (0xff6d675f).withAlpha ((0.16f + 0.34f * puff) * (1.0f - u)));
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre ({ 13.0f - 20.0f * u, -33.0f - 16.0f * u }));
        }
        g.setColour (Colour (0x30202810)); g.fillEllipse (-22.0f, -2.5f, 46.0f, 5.0f);
        Path body; body.addRoundedRectangle (-6.0f, -22.0f, 26.0f, 11.0f, 2.5f); fillStroke (g, body, red, line, 1.2f);
        Path pipe; pipe.addRectangle (12.0f, -32.0f, 2.2f, 10.0f); g.setColour (line); g.fillPath (pipe);
        // its driver: a hat and a check shirt
        Path back; back.addRoundedRectangle (-12.0f, -29.0f, 9.0f, 12.0f, 3.0f); fillStroke (g, back, Colour (0xff3f6fa8), line, 1.0f);
        Path head; head.addEllipse (-11.0f, -37.0f, 8.0f, 8.0f); fillStroke (g, head, Colour (0xffe2b48c), line, 1.0f);
        Path hat; hat.addEllipse (-14.0f, -37.5f, 14.0f, 3.2f); hat.addRoundedRectangle (-11.0f, -41.0f, 8.0f, 4.5f, 1.5f); hat.setUsingNonZeroWinding (true); fillStroke (g, hat, Colour (0xffd9b45c), line, 0.9f);
        auto wheel = [&] (Point<float> c, float R)
        {
            g.setColour (tyre); g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c));
            g.setColour (Colour (0xffe8b93c)); g.fillEllipse (Rectangle<float> (R * 1.1f, R * 1.1f).withCentre (c));
            g.setColour (tyre);
            for (int i = 0; i < 3; ++i) { const float a = turn / R * 8.0f + (float) i * pi / 3.0f; const auto d = Point<float> (std::cos (a), std::sin (a)) * R * 0.55f; g.drawLine ({ c - d, c + d }, R * 0.16f); }
        };
        wheel ({ -9.0f, -10.0f }, 10.5f); wheel ({ 16.0f, -6.0f }, 6.0f);
    }

    /** A stork on its nest, up on a pole; `clap`: how far its beak is open. */
    void stork (juce::Graphics& g, Point<float> p, float s, float clap)
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.addTransform (juce::AffineTransform::scale (s).translated (p));
        const auto line = Colour (0xff22180f), wood = Colour (0xff6b4a2b), red = Colour (0xffe2542c);
        g.setColour (wood); g.fillRect (-2.0f, -96.0f, 4.0f, 96.0f);
        g.setColour (Colour (0x30202810)); g.fillEllipse (-14.0f, -2.5f, 28.0f, 5.0f);
        // looking up while it claps, as they do
        const float up = -0.55f * clap;
        g.setColour (red); g.drawLine (-1.0f, -100.0f, -1.0f, -112.0f, 1.3f); g.drawLine (3.0f, -100.0f, 3.0f, -112.0f, 1.3f);
        Path body; body.addEllipse (-13.0f, -124.0f, 25.0f, 14.0f); fillStroke (g, body, Colour (0xfff8f4ea), line, 1.1f);
        Path wing; wing.startNewSubPath (-16.0f, -112.0f); wing.quadraticTo (-8.0f, -122.0f, 3.0f, -118.0f); wing.quadraticTo (-3.0f, -110.0f, -16.0f, -112.0f); wing.closeSubPath(); g.setColour (line); g.fillPath (wing);
        Path neck; neck.startNewSubPath (9.0f, -118.0f); neck.quadraticTo (15.0f, -126.0f, 11.0f, -135.0f); g.setColour (line); g.strokePath (neck, juce::PathStrokeType (5.4f)); g.setColour (Colour (0xfff8f4ea)); g.strokePath (neck, juce::PathStrokeType (3.6f));
        const auto turn = juce::AffineTransform::rotation (up, 11.0f, -137.0f);
        for (float half : { -1.0f, 1.0f }) { Path beak; beak.addTriangle (13.0f, -138.5f, 13.0f, -135.5f, 31.0f, -136.0f); beak.applyTransform (juce::AffineTransform::rotation (half * 0.16f * clap, 13.0f, -137.0f).followedBy (turn)); g.setColour (half < 0.0f ? red : red.darker (0.25f)); g.fillPath (beak); }
        Path head; head.addEllipse (6.5f, -141.5f, 9.0f, 9.0f); head.applyTransform (turn); fillStroke (g, head, Colour (0xfff8f4ea), line, 1.0f);
        Path eye; eye.addEllipse (11.5f, -139.0f, 1.8f, 1.8f); eye.applyTransform (turn); g.setColour (line); g.fillPath (eye);
        // the nest, in front of its feet
        for (int i = 0; i < 16; ++i)
        {
            g.setColour (i % 3 == 0 ? wood.brighter (0.35f) : wood.darker (0.2f * hash (i)));
            const float y = -103.0f + 8.0f * hash (i + 3), x = -17.0f + 30.0f * hash (i * 5 + 1);
            g.drawLine (x - 7.0f, y + 2.0f * hash (i), x + 9.0f, y + 3.0f * hash (i + 9) - 1.0f, 1.7f);
        }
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

    /** A cartoon red barn (original drawing): chunky gambrel roof, bulging walls, thick ink outline,
        white trim and X-braced doors, seen a little from the side.  It squashes and stretches on the beat
        like a rubber-hose cartoon, the doors bang open a crack with the bass, a hen pops up in the round
        hayloft window on the big kicks, the rooster on the weathervane spins with the music, and at night
        the loft is lit.  `base` is the front's bottom-left corner on the grass. */
    void barn (juce::Graphics& g, Point<float> base, float bs, float night, const Input& in, State& st)
    {
        st.barnBump = juce::jmax (in.silent ? 0.0f : in.beat * (0.5f + 0.5f * in.low), st.barnBump - st.dt * 3.5f);
        const float bump = st.barnBump;
        const float sx = 1.0f + 0.05f * bump, sy = 1.0f - 0.07f * bump;      // squash on the hit, from the ground up
        const float lean = 0.025f * std::sin (draw::animClock (in.seconds) * 1.7f) * (0.3f + in.level);
        auto P = [&] (float x, float y)
        {
            const float yy = y * sy;
            return Point<float> (base.x + (45.0f + (x - 45.0f) * sx - yy * lean) * bs, base.y + yy * bs);
        };
        const auto dusk = Colour (0xff1a2230);
        auto lit = [&] (Colour c, float k = 0.55f) { return c.interpolatedWith (dusk, k * night); };
        const auto red = lit (Colour (0xffd8402f)), redSide = lit (Colour (0xffa02a21)), roof = lit (Colour (0xff4d4048)),
                   roofTop = lit (Colour (0xff63545c)), trim = lit (Colour (0xfffbf5e8), 0.45f), ink = Colour (0xff2a1714);
        const float ow = juce::jmax (1.5f, 2.6f * bs);                       // the ink outline
        const float tw = juce::jmax (1.2f, 2.4f * bs);                       // the white trim
        auto outline = [&] (const Path& p) { g.setColour (ink); g.strokePath (p, juce::PathStrokeType (ow, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); };

        // shadow on the grass
        g.setColour (Colour (0x38000000));
        g.fillEllipse (Rectangle<float> (base.x - 26.0f * bs, base.y - 5.0f * bs, 160.0f * bs, 11.0f * bs));

        // the side wall and its roof, going back to the right
        Path side;
        side.startNewSubPath (P (88, 0)); side.lineTo (P (122, -10));
        side.quadraticTo (P (126, -34), P (122, -60)); side.lineTo (P (90, -52));
        side.quadraticTo (P (94, -26), P (88, 0)); side.closeSubPath();
        g.setColour (redSide); g.fillPath (side);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (side);
            g.setColour (redSide.darker (0.3f));
            for (int k = 1; k < 4; ++k)
            {
                const float x = 88.0f + 34.0f * (float) k / 4.0f;
                g.drawLine ({ P (x, -2.0f - 10.0f * (float) k / 4.0f), P (x + 1.0f, -70.0f) }, juce::jmax (0.8f, 1.0f * bs));
            }
        }
        outline (side);
        Path roofLow, roofHigh;
        roofLow.startNewSubPath (P (100, -50)); roofLow.lineTo (P (80, -80)); roofLow.lineTo (P (112, -92)); roofLow.lineTo (P (132, -60)); roofLow.closeSubPath();
        roofHigh.startNewSubPath (P (80, -80)); roofHigh.lineTo (P (45, -100)); roofHigh.lineTo (P (77, -112)); roofHigh.lineTo (P (112, -92)); roofHigh.closeSubPath();
        g.setColour (roof);    g.fillPath (roofLow);
        g.setColour (roofTop); g.fillPath (roofHigh);
        outline (roofLow); outline (roofHigh);

        // the front (gable), its walls bulging a little
        Path front;
        front.startNewSubPath (P (0, 0)); front.lineTo (P (88, 0));
        front.quadraticTo (P (94, -26), P (90, -52));
        front.lineTo (P (76, -78)); front.lineTo (P (45, -94)); front.lineTo (P (14, -78)); front.lineTo (P (0, -52));
        front.quadraticTo (P (-5, -26), P (0, 0)); front.closeSubPath();
        g.setColour (red); g.fillPath (front);
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (front);
            g.setColour (red.darker (0.2f));
            for (int k = 1; k < 7; ++k)                                       // a few boards, cartoon-sparse
                g.drawLine ({ P ((float) k * 13.0f, -2), P ((float) k * 13.0f, -96) }, juce::jmax (0.8f, 0.9f * bs));
            g.setColour (red.brighter (0.25f).withAlpha (0.6f));             // a highlight down the left
            g.fillRect (Rectangle<float> (P (3, -50), P (9, -4)));
        }
        // the roof's front edge: a thick overhanging band
        Path eave;
        eave.startNewSubPath (P (-10, -48)); eave.lineTo (P (12, -80)); eave.lineTo (P (45, -100)); eave.lineTo (P (78, -80)); eave.lineTo (P (100, -48));
        g.setColour (ink);   g.strokePath (eave, juce::PathStrokeType (10.0f * bs + ow * 2.0f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        g.setColour (roof);  g.strokePath (eave, juce::PathStrokeType (10.0f * bs, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        g.setColour (roofTop.brighter (0.2f)); g.strokePath (eave, juce::PathStrokeType (2.0f * bs, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        outline (front);

        // the big doors: two leaves banging open a crack with the bass
        const float open = juce::jlimit (0.0f, 1.0f, in.silent ? 0.0f : in.low * 1.3f - 0.35f);
        const auto doorway = Rectangle<float> (P (25, -40), P (65, 0));
        g.setColour (Colour (0xff2a1a12).interpolatedWith (Colour (0xffffc860), 0.6f * night));
        g.fillRect (doorway);
        for (int leaf = 0; leaf < 2; ++leaf)
        {
            const float w = doorway.getWidth() * 0.5f * (1.0f - 0.35f * open);
            const auto d = leaf == 0 ? doorway.withWidth (w) : doorway.withTrimmedLeft (doorway.getWidth() - w);
            g.setColour (red.darker (0.08f)); g.fillRect (d);
            g.setColour (trim);
            g.drawRect (d.reduced (tw * 0.5f), tw);
            g.drawLine ({ d.getTopLeft(), d.getBottomRight() }, tw);
            g.drawLine ({ d.getTopRight(), d.getBottomLeft() }, tw);
            g.setColour (ink);
            g.drawRect (d, juce::jmax (1.0f, ow * 0.6f));
        }
        // the round hayloft window: a hen pops up on the big kicks; lit at night
        st.barnLoft = smooth (st.barnLoft, (! in.silent && in.low > 0.6f && in.beat > 0.5f) ? 1.0f : 0.0f, st.dt, st.barnLoft < 0.5f ? 60.0f : 700.0f);
        const auto win = Rectangle<float> (16.0f * bs, 16.0f * bs).withCentre (P (45, -64));
        g.setColour (Colour (0xff2b1d14).interpolatedWith (Colour (0xffffc860), 0.85f * night));
        g.fillEllipse (win);
        if (night > 0.05f)
        {
            g.setColour (Colour (0xffffc860).withAlpha (0.22f * night));
            g.fillEllipse (win.expanded (win.getWidth() * 0.8f));
        }
        if (st.barnLoft > 0.02f)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (win.toNearestInt());
            const auto head = win.getCentre().translated (0.0f, win.getHeight() * (0.75f - 0.65f * st.barnLoft));
            const float hr = win.getWidth() * 0.32f;
            g.setColour (lit (Colour (0xfffaf7f0), 0.3f)); g.fillEllipse (Rectangle<float> (hr * 2.0f, hr * 2.0f).withCentre (head));
            g.setColour (Colour (0xffe0352b));             g.fillEllipse (Rectangle<float> (hr * 0.9f, hr * 0.7f).withCentre (head.translated (-hr * 0.2f, -hr * 1.05f)));
            g.setColour (Colour (0xfff0b23a));
            Path beak; beak.addTriangle (head.translated (hr * 0.8f, -hr * 0.1f), head.translated (hr * 1.5f, hr * 0.15f), head.translated (hr * 0.8f, hr * 0.4f));
            g.fillPath (beak);
            g.setColour (ink); g.fillEllipse (Rectangle<float> (hr * 0.35f, hr * 0.35f).withCentre (head.translated (hr * 0.25f, -hr * 0.2f)));
        }
        g.setColour (trim);
        g.drawLine ({ win.getCentreX(), win.getY(), win.getCentreX(), win.getBottom() }, tw * 0.7f);
        g.drawLine ({ win.getX(), win.getCentreY(), win.getRight(), win.getCentreY() }, tw * 0.7f);
        g.drawEllipse (win, tw);
        g.setColour (ink); g.drawEllipse (win.expanded (tw * 0.5f + ow * 0.4f), ow * 0.7f);

        // the weathervane: a rooster on an arrow, spinning with the music
        st.barnVane += st.dt * (in.silent ? 0.1f : 0.3f + 2.4f * in.level);
        {
            const auto top = P (45, -100), tip = P (45, -118);
            g.setColour (ink);
            g.drawLine ({ top, tip }, juce::jmax (1.2f, 1.5f * bs));
            const float c = std::cos (st.barnVane);
            const float len = 15.0f * bs;
            g.drawLine ({ tip.translated (-len * c, 0.0f), tip.translated (len * c, 0.0f) }, juce::jmax (1.2f, 1.4f * bs));
            Path rooster;
            rooster.addEllipse (Rectangle<float> (8.0f * bs * std::abs (c) + 1.5f, 6.0f * bs).withCentre (tip.translated (0.0f, -3.5f * bs)));
            rooster.addEllipse (Rectangle<float> (4.0f * bs, 4.0f * bs).withCentre (tip.translated (3.5f * bs * c, -7.5f * bs)));
            g.fillPath (rooster);
            Path arrow; arrow.addTriangle (tip.translated (len * c, 0.0f), tip.translated (len * c - 5.0f * bs * c, -3.0f * bs), tip.translated (len * c - 5.0f * bs * c, 3.0f * bs));
            g.fillPath (arrow);
        }
        // a hay bale by the door, with a pitchfork
        const auto bale = Rectangle<float> (P (-24, -16), P (-3, 0));
        g.setColour (lit (Colour (0xffe8c25e)));
        g.fillRoundedRectangle (bale, 3.5f * bs);
        g.setColour (lit (Colour (0xffb58f3c)));
        for (int k = 1; k < 4; ++k)
            g.drawLine (bale.getX() + 2.0f, bale.getY() + bale.getHeight() * (float) k / 4.0f, bale.getRight() - 2.0f, bale.getY() + bale.getHeight() * (float) k / 4.0f, juce::jmax (0.8f, 0.8f * bs));
        g.setColour (ink);
        g.drawRoundedRectangle (bale, 3.5f * bs, juce::jmax (1.2f, ow * 0.8f));
        g.drawLine ({ P (-8, -2), P (-16, -34) }, juce::jmax (1.2f, 1.6f * bs));
        for (int k = -1; k <= 1; ++k)
            g.drawLine ({ P (-16.0f + 2.0f * (float) k, -33), P (-17.5f + 3.0f * (float) k, -40) }, juce::jmax (1.0f, 1.2f * bs));
    }

    /** Poppies on a grassy bank in the close-up: they nod with the music and open a little on the beats. */
    void poppies (juce::Graphics& g, Rectangle<float> r, float y0, float bulge, int seed, const Input& in, float night)
    {
        const float W = r.getWidth();
        const int n = juce::jmax (4, (int) (W / 38.0f));
        for (int i = 0; i < n; ++i)
        {
            const float u = (float) (i + 0.5f) / (float) n + (hash (i * 13 + seed) - 0.5f) * 0.6f / (float) n;
            const float x = r.getX() + u * W;
            const float y = y0 + bulge * (1.0f - 4.0f * u * (1.0f - u)) * 0.8f + 6.0f + 10.0f * hash (i * 5 + seed);
            const float h = W * (0.05f + 0.04f * hash (i * 7 + seed));
            const float sway = std::sin (draw::animClock (in.seconds) * 2.2f + (float) i * 1.3f + (float) seed) * (2.0f + 7.0f * in.level);
            const auto head = Point<float> (x + sway, y - h);
            g.setColour (Colour (0xff4f6a28).interpolatedWith (Colour (0xff141a24), 0.5f * night));
            Path stem; stem.startNewSubPath (x, y); stem.quadraticTo (x + sway * 0.2f, y - h * 0.55f, head.x, head.y);
            g.strokePath (stem, juce::PathStrokeType (juce::jmax (1.0f, W * 0.004f)));
            const float pr = W * (0.018f + 0.006f * hash (i + seed)) * (1.0f + 0.25f * in.beat);
            g.setColour (Colour (0xffd8322a).interpolatedWith (Colour (0xff3a1c2a), 0.6f * night));
            for (int k = 0; k < 4; ++k)
            {
                const float a = (float) k / 4.0f * 2.0f * pi + (float) i;
                g.fillEllipse (Rectangle<float> (pr * 1.3f, pr * 1.3f).withCentre (head + Point<float> (std::cos (a), std::sin (a) * 0.7f) * pr * 0.55f));
            }
            g.setColour (Colour (0xff1c1414));
            g.fillEllipse (Rectangle<float> (pr * 0.55f, pr * 0.55f).withCentre (head));
        }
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
        const bool tall = r.getHeight() > r.getWidth() * 1.2f;       // a tall window: the animals fill the width
        L.s = juce::jmin (r.getHeight() / 270.0f, r.getWidth() / (bg ? 900.0f : (tall ? 350.0f : 520.0f)));
        L.treeX = r.getX() + r.getWidth() * 0.12f;
        // a tall window: closer together, so the ox (the bigger one, on the right) is not cut by the edge
        L.donkeyAt = { r.getX() + r.getWidth() * (bg ? 0.36f : (tall ? 0.28f : 0.32f)), L.groundY + 2.0f };
        L.oxAt     = { r.getX() + r.getWidth() * (bg ? 0.66f : (tall ? 0.64f : 0.72f)), L.groundY + 4.0f };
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

    /** The close-up (tall window) extras: two butterflies whose wings beat with the highs, wandering
        around the heads, and dandelion seeds lifted by the beats. */
    void closeUpExtras (juce::Graphics& g, Rectangle<float> r, const Input& in, State& st, float night)
    {
        const float W = r.getWidth(), H = r.getHeight();
        if (night < 0.7f)
            for (int i = 0; i < 2; ++i)
            {
                const float ts = draw::animClock (in.seconds) * (0.35f + 0.1f * (float) i) + (float) i * 2.1f;
                const auto p = Point<float> (r.getX() + W * (0.5f + 0.38f * std::sin (ts * 1.3f) * std::cos (ts * 0.4f)),
                                             r.getY() + H * (0.25f + 0.5f * (float) i + 0.08f * std::sin (ts * 2.1f)));
                const float flap = std::abs (std::sin (draw::animClock (in.seconds) * (9.0f + 25.0f * in.high) + (float) i));
                const float sz = W * 0.035f;
                const auto wing = i == 0 ? Colour (0xfff2b632) : Colour (0xff8fc7f0);
                g.setColour (wing.withAlpha (1.0f - night));
                for (float side : { -1.0f, 1.0f })
                {
                    g.fillEllipse (Rectangle<float> (sz * flap + 1.0f, sz * 1.2f).withCentre (p.translated (side * sz * 0.55f * flap, -sz * 0.2f)));
                    g.fillEllipse (Rectangle<float> (sz * 0.7f * flap + 1.0f, sz * 0.8f).withCentre (p.translated (side * sz * 0.45f * flap, sz * 0.5f)));
                }
                g.setColour (Colour (0xff2b1a10).withAlpha (1.0f - night));
                g.fillRoundedRectangle (p.x - 0.8f, p.y - sz * 0.6f, 1.6f, sz * 1.3f, 0.8f);
            }
        // dandelion seeds: a puff on each beat, drifting up and away
        if (in.beat > 0.95f && ! in.silent && st.seeds.size() < 40)
            for (int k = 0; k < 4; ++k)
                st.seeds.push_back ({ r.getX() + W * st.rng.nextFloat(), r.getBottom() - H * 0.05f * st.rng.nextFloat(),
                                      (st.rng.nextFloat() - 0.5f) * 20.0f, -(25.0f + 30.0f * st.rng.nextFloat()), 0.0f });
        for (auto& sd : st.seeds)
        {
            sd.age += st.dt;
            sd.x += (sd.vx + std::sin (sd.age * 2.0f + sd.y * 0.05f) * 12.0f) * st.dt;
            sd.y += sd.vy * st.dt;
            const float a = juce::jlimit (0.0f, 1.0f, 1.0f - sd.age / 7.0f);
            g.setColour (juce::Colours::white.withAlpha (0.8f * a));
            const float sz = W * 0.012f;
            for (int k = 0; k < 6; ++k)
            {
                const float ang = (float) k / 6.0f * pi * 2.0f;
                g.drawLine (sd.x, sd.y, sd.x + std::cos (ang) * sz, sd.y + std::sin (ang) * sz - sz * 0.4f, 0.7f);
            }
            g.drawLine (sd.x, sd.y, sd.x, sd.y + sz * 1.6f, 0.7f);
        }
        st.seeds.erase (std::remove_if (st.seeds.begin(), st.seeds.end(), [] (const State::Seed& sd) { return sd.age > 7.0f; }), st.seeds.end());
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
            // its rays turn slowly and reach out on the beat
            {
                Path rays;
                const float turn = draw::animClock (in.seconds) * 0.06f;
                for (int i = 0; i < 12; ++i)
                {
                    const float a = turn + (float) i * pi / 6.0f, far = R * (i % 2 == 0 ? 3.3f : 2.6f) * (1.0f + 0.14f * in.beat);
                    auto at = [&] (float angle, float radius) { return orb + Point<float> (std::cos (angle), std::sin (angle)) * radius; };
                    rays.addTriangle (at (a - 0.11f, R * 1.25f), at (a + 0.11f, R * 1.25f), at (a, far));
                }
                g.setColour (Colour (0xfffff0b8).withAlpha (0.42f * (1.0f - night)));
                g.fillPath (rays);
            }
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
                g.setColour (juce::Colours::white.withAlpha (night * (0.3f + 0.5f * hash (i + 40)) * (0.6f + 0.4f * std::sin (draw::animClock (in.seconds) * 2.0f + (float) i))));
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

        // the land (3D hills, the village, the meadow: painted once)
        const auto key = r.toNearestInt();
        const float groundY = L.groundY;
        const bool tallWindow = r.getHeight() > r.getWidth() * 1.2f;
        FarmFar far;
        far.scale = juce::jmin (r.getHeight() / 270.0f, r.getWidth() / (bg ? 900.0f : (tallWindow ? 300.0f : 520.0f))) * 0.62f;
        {
            // on the hill between the donkey and the ox when the window is wide enough to leave a gap; otherwise over the ox's back
            const float gapL = L.donkeyAt.x + 90.0f * L.s * 0.92f, gapR = L.oxAt.x - 126.0f * L.s;
            const bool gap = gapR - gapL > 60.0f * far.scale + 20.0f, room = gapR - gapL > 190.0f * far.scale;
            const float hill = r.getY() + r.getHeight() * 0.6f;
            far.mill = { gap ? (room ? gapL + (gapR - gapL) * 0.72f : (gapL + gapR) * 0.5f) : r.getX() + r.getWidth() * 0.93f, hill };
            far.village = { room ? gapL + (gapR - gapL) * 0.27f : (gap ? (L.treeX + L.donkeyAt.x) * 0.5f : r.getX() + r.getWidth() * (tallWindow ? 0.80f : 0.70f)), hill - (room ? 0.0f : r.getHeight() * 0.025f) };
        }
        if (! st.hills.isValid() || st.cachedFor.getWidth() != key.getWidth() || st.cachedFor.getHeight() != key.getHeight())
        {
            st.cachedFor = key;
            auto here = far;
            here.village -= r.getPosition(); here.mill -= r.getPosition();
            makeHills (st, key, groundY - r.getY(), L.s, here);
            makeClouds (st, juce::jmin (r.getHeight(), r.getWidth()) * 1.0f);
        }
        // clouds drift by behind the hills
        if (night < 0.95f)
        {
            const int n = juce::jlimit (3, 8, (int) (2.6f * r.getWidth() / r.getHeight()));
            const float unit = juce::jmin (r.getHeight(), r.getWidth()), span = r.getWidth() + unit * 0.6f, speed = r.getHeight() * 0.010f;
            for (int i = 0; i < n; ++i)
            {
                // (each in its own share of the sky, all at one pace: they never slide over each other)
                const auto& cloud = st.clouds[(size_t) i % st.clouds.size()];
                const float share = span / (float) n, x = r.getX() - unit * 0.55f + std::fmod (((float) i + 0.55f * hash (i * 3 + 1) * juce::jmax (0.0f, 1.0f - (float) cloud.getWidth() / share)) * share + draw::animClock (in.seconds) * speed, span);
                g.setOpacity (0.94f * (1.0f - night));
                g.drawImageTransformed (cloud, juce::AffineTransform::translation (x, r.getY() + r.getHeight() * (0.045f + 0.17f * hash (i * 7 + 2))));
            }
        }
        g.setOpacity (1.0f);
        g.drawImageAt (st.hills, key.getX(), key.getY() + farmLandFrom (key.getHeight()));

        // the windmill: its sails turn faster the louder it gets
        st.millAngle += st.dt * (in.silent ? 0.15f : 0.4f + 5.0f * in.level + 3.0f * in.beat);
        windmill (g, far.mill, far.scale * 0.9f, st.millAngle);

        // a tractor on the far track, now one way, now the other; it smokes on the beat
        {
            const float way = r.getWidth() + 120.0f * L.s;
            st.tractorX += st.dt * L.s * (in.silent ? 3.0f : 9.0f + 10.0f * in.level) * (1.0f - night);
            const float lap = std::fmod (st.tractorX + way * 0.35f, way * 2.0f);
            const bool back = lap > way;
            if (night < 0.9f && ! tallWindow) tractor (g, { r.getX() - 60.0f * L.s + (back ? way * 2.0f - lap : lap), groundY - 36.0f * L.s }, L.s * 0.72f, st.tractorX / juce::jmax (0.05f, L.s) * 0.14f, in.beat, in.seconds, back);
        }
        // sheep behind the fence, looking up when the bass hits
        if (! tallWindow)
        {
            const float gapL = L.donkeyAt.x + 74.0f * L.s, gapR = L.oxAt.x - 118.0f * L.s, wide = gapR - gapL;
            const int flock = wide > 150.0f * L.s ? 5 : 2;
            for (int i = 0; i < flock; ++i)
            {
                const float u = ((float) i + 0.5f + 0.5f * (hash (i + 31) - 0.5f)) / (float) flock;
                const float x = flock == 2 ? (i == 0 ? L.treeX + 62.0f * L.s : r.getRight() - 34.0f * L.s) : gapL + wide * u;
                const float up = juce::jlimit (0.0f, 1.0f, st.nod * 1.4f * (hash (i * 3 + 2) > 0.35f ? 1.0f : 0.3f)), chew = 0.06f * std::sin (draw::animClock (in.seconds) * 5.0f + (float) i * 2.0f);
                sheep (g, { x, groundY - (14.0f + 10.0f * hash (i + 8)) * L.s }, L.s * (0.62f + 0.1f * hash (i)), juce::jlimit (0.0f, 1.0f, 1.0f - up + chew) , hash (i * 5) > 0.5f);
            }
        }
        // grass at the meadow's edge, swaying with the music
        {
            Path grass;
            const float sway = std::sin (draw::animClock (in.seconds) * 2.5f) * 2.0f + in.level * 6.0f;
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
        auto shadowUnder = [&] (Point<float> p, float w) { g.setColour (Colour (0x38202810)); g.fillEllipse (Rectangle<float> (w, juce::jmax (3.0f, w * 0.085f)).withCentre (p)); };

        // animals and props scale with the scene
        const float s = L.s;
        const float treeX = L.treeX;
        shadowUnder ({ treeX + 6.0f * s, groundY + 2.0f }, 120.0f * s);
        corkOak (g, { treeX, groundY }, s * 1.5f, std::sin (draw::animClock (in.seconds) * 0.8f) * 3.0f + in.level * 4.0f);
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
                                         : (std::sin (draw::animClock (in.seconds) * 0.5f + b.phase) > 0.0f ? 1.0f : -1.0f);
                const float hop = flying ? 0.0f : -std::max (0.0f, std::sin (draw::animClock (in.seconds) * 9.0f + b.phase)) * 1.5f * in.high;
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

        // the cartoon barn, on the grass with the animals (in front of the fence), to the right of the ox;
        // in the tall close-up, on the grassy bank to the right of the donkey's head
        {
            const bool tallView = ! bg && characters && r.getHeight() > r.getWidth() * 1.3f;
            float bs = s * 0.8f;
            Point<float> base;                               // the front's bottom-left (the bale reaches 24 units left)
            if (tallView)
            {
                bs = r.getWidth() / 400.0f;
                const float bankTop = r.getY() + r.getHeight() * 0.4f + 62.0f * r.getWidth() / 150.0f;
                base = { r.getX() + r.getWidth() * 0.62f, bankTop + 10.0f };
            }
            else
            {
                // to the right of the ox, past its tail, whole in the frame (tucked behind the ox in a squarish
                // window); the drawing spans -24 (hay bale) .. 132 (side roof) units from `base`
                const float x0 = L.oxAt.x + 90.0f * s;
                bs = juce::jlimit (s * 0.45f, s * 0.8f, (r.getRight() - 4.0f - x0) / 156.0f);
                base = { juce::jmin (x0 + 24.0f * bs, r.getRight() - 4.0f - 132.0f * bs), groundY + 1.0f };
            }
            barn (g, base, bs, night, in, st);
            // a wide window: a stork on its pole past the barn, clapping its beak with the highs
            if (! tallView && r.getRight() - (base.x + 132.0f * bs) > 60.0f * s)
                stork (g, { base.x + 132.0f * bs + 34.0f * s, groundY + 2.0f }, s * 0.95f,
                       sleeping || in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.high * 1.5f) * (0.5f + 0.5f * std::sin (draw::animClock (in.seconds) * 34.0f)));
        }

        // reactions
        st.nod = smooth (st.nod, sleeping ? 0.9f : in.beat, st.dt, in.beat > st.nod ? 25.0f : 160.0f);
        st.ear = smooth (st.ear, sleeping ? 0.0f : juce::jlimit (0.0f, 1.0f, in.high * 1.6f), st.dt, 40.0f);
        st.tail = std::sin (draw::animClock (in.seconds) * (2.0f + 6.0f * in.mid));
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
        const bool donkeyHere = characters && ! st.donkeyAway, oxHere = characters && ! st.oxAway;
        // a tall Art window: the two heads up front, the donkey higher (peeping over a grassy bank, its
        // body leaving the frame on the left), the ox lower and closer (its body off to the right)
        const bool closeUp = ! bg && characters && r.getHeight() > r.getWidth() * 1.3f;
        const float sD = closeUp ? r.getWidth() / 150.0f : s * 0.92f;          // donkey scale
        const float sO = closeUp ? r.getWidth() / 118.0f : s;                  // ox scale
        const Point<float> donkeyHead = closeUp ? Point<float> (r.getX() + r.getWidth() * 0.4f, r.getY() + r.getHeight() * 0.4f) : Point<float>();
        const Point<float> oxHead     = closeUp ? Point<float> (r.getX() + r.getWidth() * 0.56f, r.getY() + r.getHeight() * 0.7f) : Point<float>();
        const Point<float> donkeyAt = closeUp ? donkeyHead - Point<float> (64.0f, -112.0f) * sD : L.donkeyAt;
        const Point<float> oxAt     = closeUp ? oxHead - Point<float> (-100.0f, -100.0f) * sO : L.oxAt;
        auto grassBank = [&] (float topY, float bulge, float seed)
        {
            // a rounded bank of meadow, with a fringe of grass blades along its edge
            Path bank;
            bank.startNewSubPath (r.getX() - 4.0f, r.getBottom() + 4.0f);
            bank.lineTo (r.getX() - 4.0f, topY + bulge);
            bank.cubicTo (r.getX() + r.getWidth() * 0.3f, topY - bulge * 0.4f, r.getX() + r.getWidth() * 0.7f, topY - bulge * 0.2f, r.getRight() + 4.0f, topY + bulge * 0.8f);
            bank.lineTo (r.getRight() + 4.0f, r.getBottom() + 4.0f);
            bank.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0xff93a548).interpolatedWith (Colour (0xff1a2230), 0.5f * night), 0.0f, topY, Colour (0xff566a28).interpolatedWith (Colour (0xff141a24), 0.5f * night), 0.0f, topY + r.getHeight() * 0.42f, false));
            g.fillPath (bank);
            for (int i = 0; i < 34; ++i)
            {
                // flowers and tufts all over it
                const int k = i * 7 + (int) seed * 101;
                const float v = hash (k + 2), big = r.getWidth() * (0.006f + 0.010f * v);
                const Point<float> at (r.getX() + r.getWidth() * hash (k + 1), topY + bulge + 14.0f + (r.getBottom() - topY - bulge) * v);
                if (at.y > r.getBottom()) continue;
                const Colour petals[] = { Colour (0xfff6d64a), Colour (0xfffaf6ea), Colour (0xffa678c8) };
                if (i % 2 == 0)
                {
                    Path tuft;
                    for (int m = -1; m <= 1; ++m) tuft.addTriangle (at.x + (float) m * big - big * 0.4f, at.y, at.x + (float) m * big + big * 0.4f, at.y, at.x + (float) m * big * 2.0f, at.y - big * 3.0f);
                    g.setColour (Colour (0xff50632a).withAlpha (0.75f)); g.fillPath (tuft);
                }
                else
                {
                    g.setColour (petals[(size_t) (hash (k + 9) * 2.99f)].interpolatedWith (Colour (0xff1a2230), 0.5f * night));
                    g.fillEllipse (Rectangle<float> (big * 1.5f, big * 1.2f).withCentre (at));
                    g.setColour (Colour (0xffe39a2a)); g.fillEllipse (Rectangle<float> (big * 0.5f, big * 0.42f).withCentre (at));
                }
            }
            Path blades;
            const float sway = std::sin (draw::animClock (in.seconds) * 2.5f + seed) * 2.0f + in.level * 6.0f;
            for (int i = 0; i < (int) (r.getWidth() / 6.0f); ++i)
            {
                const float u = (float) i / juce::jmax (1.0f, r.getWidth() / 6.0f);
                const float x = r.getX() + u * r.getWidth() + hash (i + (int) seed * 31) * 4.0f;
                const float y = topY + bulge * (1.0f - 4.0f * u * (1.0f - u)) * 0.8f + 2.0f;
                const float h = 7.0f + 9.0f * hash (i * 3 + (int) seed);
                blades.startNewSubPath (x, y + 3.0f);
                blades.quadraticTo (x + sway * 0.4f, y - h * 0.5f, x + sway, y - h);
            }
            g.setColour (Colour (0xff5f7030).interpolatedWith (Colour (0xff141a24), 0.5f * night));
            g.strokePath (blades, juce::PathStrokeType (1.6f));
        };
        if (! closeUp)
        {
            if (donkeyHere) shadowUnder (donkeyAt.translated (-6.0f * s, 1.0f), 128.0f * s);
            if (oxHere)     shadowUnder (oxAt.translated (6.0f * s, 1.0f), 176.0f * s);
        }
        if (donkeyHere)
        {
            DonkeyPose dp; dp.ear = st.ear; dp.jaw = st.donkeyJaw; dp.tail = st.tail; dp.sleeping = sleeping;
            drawDonkey (g, juce::AffineTransform::scale (sD).translated (donkeyAt), dp);
        }
        if (closeUp)
        {
            grassBank (donkeyHead.y + 62.0f * sD, 18.0f, 1.0f);              // hides the donkey below its chest
            poppies (g, r, donkeyHead.y + 62.0f * sD, 18.0f, 1, in, night);
        }
        if (oxHere)
        {
            OxPose op; op.nod = st.nod; op.tail = std::sin (draw::animClock (in.seconds) * 1.6f) * 0.7f; op.sleeping = sleeping;
            drawOx (g, juce::AffineTransform::scale (-sO, sO).translated (oxAt), op);
        }
        if (closeUp)
        {
            grassBank (oxHead.y + 70.0f * sO, 14.0f, 2.0f);                 // and the ox below its chest
            poppies (g, r.withTrimmedLeft (r.getWidth() * 0.45f), oxHead.y + 70.0f * sO, 14.0f, 2, in, night);
            closeUpExtras (g, r, in, st, night);
        }
        // a hen with her chicks in front of it all, pecking on the beat
        if (characters && night < 0.6f)
        {
            const float hs = closeUp ? r.getWidth() / 260.0f : s * 0.92f, stroll = std::sin (draw::animClock (in.seconds) * 0.13f);
            const bool left = std::cos (draw::animClock (in.seconds) * 0.13f) < 0.0f;
            const auto home = closeUp ? Point<float> (r.getX() + r.getWidth() * 0.20f, r.getBottom() - r.getHeight() * 0.045f)
                                      : Point<float> ((L.donkeyAt.x + L.oxAt.x) * 0.5f, groundY + juce::jmin (17.0f * s, (r.getBottom() - groundY) * 0.55f));
            const float roam = closeUp ? r.getWidth() * 0.10f : juce::jmin (70.0f * s, (L.oxAt.x - L.donkeyAt.x) * 0.2f);
            auto at = [&] (float behind, float down) { return home + Point<float> (roam * stroll + (left ? behind : -behind) * hs, down * hs); };
            hen (g, at (0.0f, 0.0f), hs, juce::jlimit (0.0f, 1.0f, st.nod * 1.2f), left, false);
            for (int i = 0; i < 3; ++i)
                hen (g, at (20.0f + 11.0f * (float) i, 2.0f + 2.0f * (float) (i % 2)).translated (0.0f, -std::abs (std::sin (draw::animClock (in.seconds) * 6.0f + (float) i * 1.7f)) * 1.8f * hs * (0.3f + in.high)), hs * 0.72f,
                     juce::jlimit (0.0f, 1.0f, st.nod * (i == 1 ? 1.3f : 0.6f)), left, true);
        }


        // night: blue tint, sleep and fireflies
        if (night > 0.01f)
        {
            // (the dark comes down with the land, without an edge across the sky)
            const float from = r.getY() + r.getHeight() * 0.28f, full = r.getY() + r.getHeight() * 0.45f;
            const auto dark = Colour (0xff0a1030).withAlpha (0.66f * night);
            g.setGradientFill (juce::ColourGradient (dark.withAlpha (0.0f), 0.0f, from, dark, 0.0f, full, false));
            g.fillRect (Rectangle<float>::leftTopRightBottom (r.getX(), from, r.getRight(), full));
            g.setColour (dark);
            g.fillRect (r.withTop (full));
            for (int i = 0; i < 18; ++i)
            {
                const float x = r.getX() + r.getWidth() * hash (i * 11) + std::sin (draw::animClock (in.seconds) * 0.7f + (float) i) * 12.0f;
                const float y = horizonY + (groundY - horizonY) * hash (i * 11 + 2) + std::cos (draw::animClock (in.seconds) * 0.9f + (float) i) * 8.0f;
                const float glow = night * (0.4f + 0.6f * (0.5f + 0.5f * std::sin (draw::animClock (in.seconds) * 3.0f + (float) i * 1.7f)));
                g.setColour (Colour (0xfffff39a).withAlpha (0.25f * glow));
                g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
                g.setColour (Colour (0xfffff39a).withAlpha (glow));
                g.fillEllipse (x - 1.5f, y - 1.5f, 3.0f, 3.0f);
            }
            if (sleeping && characters)
                for (int i = 0; i < 3; ++i)
                {
                    const float ph = std::fmod (draw::animClock (in.seconds) * 0.5f + (float) i / 3.0f, 1.0f);
                    std::vector<Point<float>> heads;
                    if (donkeyHere) heads.push_back (closeUp ? donkeyHead.translated (0.0f, -20.0f * sD) : donkeyAt.translated (60.0f * s, -130.0f * s));
                    if (oxHere)     heads.push_back (closeUp ? oxHead.translated (0.0f, -20.0f * sO) : oxAt.translated (-100.0f * s, -120.0f * s));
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
                const auto anchor = closeUp ? (line.ox ? oxHead.translated (-r.getWidth() * 0.12f, -48.0f * sO) : donkeyHead.translated (r.getWidth() * 0.12f, -60.0f * sD))
                                            : (line.ox ? oxAt.translated (-90.0f * s, -205.0f * s) : donkeyAt.translated (30.0f * s, -175.0f * s));
                const auto mouth  = closeUp ? (line.ox ? oxHead : donkeyHead)
                                            : (line.ox ? oxAt.translated (-100.0f * s, -100.0f * s) : donkeyAt.translated (64.0f * s, -112.0f * s));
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
    /** The field of light towers and where it is seen from. */
    struct TowerField { int n; float spacing, half, heightScale; r3d::Camera cam; };       // n x n of them, 2 x half wide

    /** How far out a tower stands, 0..1: the middle ones follow the bass, the outer ones the highs. */
    float towerDistance (float x, float z, int n, float spacing)      { return juce::jmin (1.0f, std::hypot (x, z) / ((float) n * spacing * 0.61f)); }

    TowerField towerField (Rectangle<float> r, const Input& in, const State& st)
    {
        // A square-ish window: a 6 x 6 field seen from an orbiting camera.  A wide, low strip (a monitor
        // along the top of the screen): a long row of towers across the whole width - a 3D spectrum city.
        const float aspect = r.getWidth() / juce::jmax (1.0f, r.getHeight());
        const bool strip = aspect > 2.2f;
        const bool tall = aspect < 0.8f;
        const int nx = strip ? 8 : 6;
        const float spacing = strip ? 2.9f : 2.2f;
        // a tall window: the towers a little taller (not stretched to fit: the camera flies among them)
        const float heightScale = tall ? juce::jlimit (1.0f, 1.7f, 0.42f / juce::jmax (0.1f, aspect)) : 1.0f;

        r3d::Camera cam;
        cam.view = r;
        if (! strip)
        {
            const float R = 14.0f, a = st.spin;
            cam.eye = { R * std::sin (a), 7.0f, -R * std::cos (a) };
            cam.yaw = std::atan2 (-cam.eye.x, -cam.eye.z);
            cam.pitch = 0.38f;               // looking down at the whole field
            cam.focal = 1.25f * juce::jmin (1.0f, r.getHeight() * 1.5f / juce::jmax (1.0f, r.getWidth()));
            cam.horizon = 0.42f;
            if (tall)
            {
                // a tall window: close in, hovering and orbiting among the towers - weaving in and out
                // between them, rising and sinking slowly - a view of a few at a time, not the whole field
                const float ts = draw::animClock (in.seconds);
                const float R2 = 10.0f + 1.6f * std::sin (a * 0.7f + 0.6f);          // skimming the edge of the field
                const float eyeY = 3.6f + 1.6f * std::sin (ts * 0.21f);
                cam.eye = { R2 * std::sin (a), eyeY, -R2 * std::cos (a) };
                cam.yaw = std::atan2 (-cam.eye.x, -cam.eye.z) + 0.18f * std::sin (ts * 0.13f);   // looking around a little
                cam.pitch = 0.04f + 0.05f * std::sin (ts * 0.21f);
                cam.focal = 1.75f;
                cam.horizon = 0.7f;
            }
        }
        else
        {
            // a wide, low window: in among the towers, a narrow slice of a big field - they rise past the
            // frame, close and dramatic; the slice is aimed at mid-height, so quiet (short) towers stay whole
            // the camera rides with the towers: low among them in silence, rising with the sound to keep
            // their tops in the frame
            const float R = 13.0f, a = st.spin;
            const float eyeY = 1.6f + 0.75f * st.towerLift;
            const float aimY = 0.6f + 0.85f * st.towerLift;
            cam.eye = { R * std::sin (a), eyeY, -R * std::cos (a) };
            cam.yaw = std::atan2 (-cam.eye.x, -cam.eye.z);
            cam.pitch = std::atan ((eyeY - aimY) / (R - 4.0f));
            cam.focal = 0.95f;
            cam.horizon = 0.5f;
        }
        return { nx, spacing, tall ? 0.7f : 0.55f, heightScale, cam };
    }

    /** The towers rise and fall with the sound and the camera flies on.  Draws nothing. */
    void stepTowers (Rectangle<float> r, const Input& in, State& st)
    {
        st.spin += st.dt * (0.07f + 0.15f * in.level);
        const bool strip = r.getWidth() > r.getHeight() * 2.2f;
        const int n = strip ? 8 : 6;
        const float spacing = strip ? 2.9f : 2.2f;
        const bool others = ! st.towerH.empty() && (int) st.towerH.size() != n * n;       // (a window of another shape shows another field: as high as the sound is now)
        if ((int) st.towerH.size() != n * n) st.towerH.assign ((size_t) (n * n), 1.0f);
        float sum = 0.0f, top = 0.0f;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
            {
                const float dist = towerDistance (((float) i - (float) (n - 1) * 0.5f) * spacing, ((float) j - (float) (n - 1) * 0.5f) * spacing, n, spacing);
                const int b = juce::jlimit (0, 23, (int) (dist * 23.0f));
                const float target = 1.0f + 2.2f * hash (i * 7 + j) + 7.0f * in.bands[(size_t) b] * (1.0f - 0.3f * dist);
                auto& h = st.towerH[(size_t) (i * n + j)];
                h = others ? target : smooth (h, target, st.dt, target > h ? 60.0f : 300.0f);
                sum += h; top = juce::jmax (top, h);
            }
        // a wide, low window: the camera rides with the towers, low among them in silence, rising with the sound
        const float follow = 0.45f * sum / (float) (n * n) + 0.35f * top;         // where the eye wants to look
        if (strip) st.towerLift = others ? follow : smooth (st.towerLift, follow, st.dt, follow > st.towerLift ? 350.0f : 900.0f);
    }

    void paintTowers (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        stepTowers (r, in, st);
        if (! bg && st.world.isValid()) { showWorld (g, r, st); return; }
        const auto deep = t[Role::screen].interpolatedWith (Colour (0xff020617), 0.5f);
        const auto glowC = t[Role::beam], alt = t[Role::beamAlt];
        // the sky and the glow on the floor in one picture (made again only for a new size or colour)
        if (skyNeedsUpdate (st, r) || st.towerGlowC != glowC)
        {
            st.towerGlowC = glowC;
            st.sky = gradientImage (st, r.toNearestInt(), deep, deep.interpolatedWith (glowC, 0.18f), 1.0f);
            Canvas ggCanvas (st.sky); auto& gg = ggCanvas.g;
            const auto lr = st.sky.getBounds().toFloat();
            gg.setGradientFill (juce::ColourGradient (glowC.withAlpha (0.18f), lr.getCentreX(), lr.getHeight() * 0.62f,
                                                      glowC.withAlpha (0.0f), 0.0f, lr.getBottom(), true));
            gg.fillAll();
        }
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        // a starry sky, twinkling (denser towards the top)
        for (int i = 0; i < 150; ++i)
        {
            const float y = r.getY() + r.getHeight() * 0.75f * hash (i * 7 + 2) * hash (i * 7 + 3);
            const float x = r.getX() + r.getWidth() * hash (i * 7 + 1);
            const float tw = 0.55f + 0.45f * std::sin (draw::animClock (in.seconds) * (1.3f + hash (i) * 2.0f) + (float) i);
            const float sz = 0.8f + 1.3f * hash (i * 7 + 4);
            g.setColour (juce::Colours::white.interpolatedWith (glowC, 0.3f * hash (i + 1)).withAlpha ((0.25f + 0.6f * hash (i * 3)) * tw));
            g.fillRect (x, y, sz, sz);
        }

        const auto [n, spacing, w, heightScale, cam] = towerField (r, in, st);
        const int nx = n, nz = n;
        std::vector<r3d::Tri> tris;
        tris.reserve ((size_t) (nx * nz * 10));
        auto colFor = [&] (float k, float alpha) { return glowC.interpolatedWith (alt, k).withAlpha (alpha); };
        for (int i = 0; i < nx; ++i)
            for (int j = 0; j < nz; ++j)
            {
                const float cx = ((float) i - (float) (nx - 1) * 0.5f) * spacing, cz = ((float) j - (float) (nz - 1) * 0.5f) * spacing;
                const float dist = towerDistance (cx, cz, nx, spacing);
                const float height = st.towerH[(size_t) (i * nz + j)] * heightScale;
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
        r3d::Light light;
        light.direction = { 0.3f, 1.0f, -0.5f };
        light.ambient = 0.7f;
        r3d::drawTriangles (g, cam, tris, light, glowC.withAlpha (0.25f), 0.6f, true);

        // a light fog lying among the feet of the towers, drifting slowly.  When the target picture is known
        // the fog goes straight into its pixels (one colour per row for the rising haze, a plain blend loop
        // for the banks): through the renderer's image fills the fog was nearly half of this scene
        {
            const auto sz = r.getSmallestIntegerContainer().withZeroOrigin();
            const auto mist = juce::Colours::white.interpolatedWith (glowC, 0.5f);
            const bool direct = directTarget (st);
            const auto& X = st.targetXf;
            const float sx = direct ? std::abs (X.mat00) : 1.0f, sy = direct ? std::abs (X.mat11) : 1.0f;
            if (direct)
            {
                // the haze: transparent at 35 % of the height, 0.34 at the bottom
                const auto dev = r.transformedBy (X);
                const auto rows = dev.getSmallestIntegerContainer().getIntersection (st.target->getBounds());
                if (! rows.isEmpty())
                {
                    juce::Image::BitmapData d (*st.target, rows.getX(), rows.getY(), rows.getWidth(), rows.getHeight(), juce::Image::BitmapData::readWrite);
                    const int mr = mist.getRed(), mg = mist.getGreen(), mb = mist.getBlue();
                    for (int y = 0; y < rows.getHeight(); ++y)
                    {
                        const float f = ((float) (rows.getY() + y) + 0.5f - dev.getY()) / juce::jmax (1.0f, dev.getHeight());
                        if (f <= 0.35f) continue;
                        // (0.34 x 0.25: the haze picture was always drawn at the quarter opacity left over from
                        // the towers' edges - the look as it has been shown, now stated)
                        const int a = juce::roundToInt (256.0f * 0.34f * 0.25f * juce::jmin (1.0f, (f - 0.35f) / 0.65f));
                        if (a <= 0) continue;
                        auto* px = reinterpret_cast<juce::PixelRGB*> (d.getLinePointer (y));
                        for (int x = 0; x < rows.getWidth(); ++x)
                        {
                            auto& p = px[x];
                            p = juce::PixelRGB ((uint8_t) (p.getRed()   + (((mr - p.getRed())   * a) >> 8)),
                                                (uint8_t) (p.getGreen() + (((mg - p.getGreen()) * a) >> 8)),
                                                (uint8_t) (p.getBlue()  + (((mb - p.getBlue())  * a) >> 8)));
                        }
                    }
                }
            }
            else
            {
                if (! st.towerFog.isValid() || st.towerFog.getBounds() != sz || st.towerFogC != glowC)
                {
                    st.towerFog = newImage (st, juce::Image::ARGB, sz, true);
                    st.towerFogC = glowC;
                    Canvas fgCanvas (st.towerFog); auto& fg = fgCanvas.g;
                    const auto fr = sz.toFloat();
                    fg.setGradientFill (juce::ColourGradient (mist.withAlpha (0.0f), 0.0f, fr.getHeight() * 0.35f,
                                                              mist.withAlpha (0.34f), 0.0f, fr.getBottom(), false));
                    fg.fillAll();
                }
                // (the fog starts at 35 % of the height: only that band is drawn; at a quarter opacity, as shown so far)
                const int fogTop = (int) ((float) sz.getHeight() * 0.35f);
                g.setOpacity (0.25f);
                g.drawImage (st.towerFog, (int) r.getX(), (int) r.getY() + fogTop, sz.getWidth(), sz.getHeight() - fogTop,
                             0, fogTop, sz.getWidth(), sz.getHeight() - fogTop);
            }
            // drifting banks: wide, flat and soft-edged (a radial fade), whatever the window's shape - each
            // made once as a picture, at the pixels it is shown at
            const float unit = juce::jmin (r.getWidth(), r.getHeight());
            const float bw = juce::jmax (r.getWidth() * 1.1f, unit * 1.6f);
            const auto bankKey = direct ? r.transformedBy (X).getSmallestIntegerContainer().withZeroOrigin() : sz;
            if (st.fogBanks.size() != 8 || st.fogBanksFor != bankKey || st.fogBanksC != mist)
            {
                st.fogBanks.clear();
                st.fogBanksFor = bankKey;
                st.fogBanksC = mist;
                for (int i = 0; i < 8; ++i)
                {
                    const float h = unit * (0.12f + 0.1f * hash (i * 9));
                    const float iw = bw * sx, ih = h * sy;
                    auto img = newImage (st, juce::Image::ARGB, Rectangle<float> (iw, ih).getSmallestIntegerContainer(), true);
                    Canvas bgfxCanvas (img); auto& bgfx = bgfxCanvas.g;
                    const float cx = iw * 0.5f, cy = ih * 0.5f;
                    bgfx.setGradientFill (juce::ColourGradient (mist, cx, cy, mist.withAlpha (0.0f), cx, cy - ih * 0.5f, true));
                    bgfx.addTransform (juce::AffineTransform::scale (iw / ih, 1.0f, cx, cy));     // the round fade stretched flat
                    bgfx.fillEllipse (cx - ih * 0.5f, cy - ih * 0.5f, ih, ih);
                    st.fogBanks.push_back (img);
                }
            }
            {
                const float opacity = 0.1f + 0.05f * in.low;
                juce::Graphics::ScopedSaveState ss (g);
                if (! direct) g.setOpacity (opacity);
                for (int i = 0; i < 8; ++i)
                {
                    const float drift = std::fmod (draw::animClock (in.seconds) * (0.008f + 0.006f * hash (i)) + hash (i * 13), 1.6f) - 0.3f;
                    const auto c = Point<float> (r.getX() + r.getWidth() * drift, r.getY() + r.getHeight() * (0.45f + 0.47f * hash (i * 5)));
                    const auto& img = st.fogBanks[(size_t) i];
                    if (direct)
                    {
                        const auto dc = c.transformedBy (X);
                        blendARGB (*st.target, img, { juce::roundToInt (dc.x - (float) img.getWidth() * 0.5f), juce::roundToInt (dc.y - (float) img.getHeight() * 0.5f) },
                                   (juce::uint32) juce::roundToInt (256.0f * opacity));
                    }
                    else
                        g.drawImageAt (img, juce::roundToInt (c.x - (float) img.getWidth() * 0.5f), juce::roundToInt (c.y - (float) img.getHeight() * 0.5f));
                }
            }
        }

        // motes of light drifting up
        for (int i = 0; i < 50; ++i)
        {
            const float ph = std::fmod (draw::animClock (in.seconds) * (0.04f + 0.05f * hash (i)) + hash (i + 9), 1.0f);
            const float x = r.getX() + r.getWidth() * hash (i * 3);
            const float y = r.getBottom() - ph * r.getHeight();
            const float sz = 1.2f + 2.0f * hash (i * 5) + 2.0f * in.high;
            g.setColour (juce::Colours::white.withAlpha (0.6f * std::sin (ph * pi)));
            g.fillEllipse (x - sz * 0.5f, y - sz * 0.5f, sz, sz);
        }
        juce::ignoreUnused (bg);
    }

    //==========================================================================
    //  7  AURORA (Arctic): northern lights over icy peaks and a frozen lake that
    //  mirrors them; pines on the shore, a cabin with a warm window and smoke,
    //  snow drifting down, a shooting star on the big hits
    //==========================================================================
    /** On the frozen lake: a fisherman on his bucket by a hole in the ice (the rod bobs on the beats,
        a fish jumps out on a clip) and a polar bear walking slowly across. */
    void arcticLife (juce::Graphics& g, Rectangle<float> r, float shoreY, const Input& in, State& st)
    {
        const float W = r.getWidth(), H = r.getHeight();
        const float lakeH = r.getBottom() - shoreY;
        if (lakeH < 30.0f) return;
        const float u = juce::jmin (W / 140.0f, H / 300.0f);          // size unit
        const auto ink = Colour (0xff0b1220);

        // --- the polar bear, further away, walking right to left (it stops in the silence):
        // a long body with the shoulder hump, the head low on a long neck, thick legs in a slow walk
        {
            const float ub = u * 0.62f;
            const float span = W + 120.0f * ub;
            st.bearX += st.dt * (in.silent ? 0.0f : W / 55.0f);
            const float x = r.getRight() + 60.0f * ub - std::fmod (st.bearX, span);
            const auto B = Point<float> (x, shoreY + lakeH * 0.3f);
            const float walk = in.silent ? 0.0f : draw::animClock (in.seconds) * 3.2f;
            const float bob = std::sin (walk * 2.0f) * 0.4f;
            auto P = [&] (float px, float py) { return Point<float> (B.x + px * ub, B.y + (py + (py < -4.0f ? bob : 0.0f)) * ub); };
            const auto fur = Colour (0xfff1f5f7), furShade = Colour (0xffc9d5de), farFur = Colour (0xffd5dfe6);

            g.setColour (juce::Colours::black.withAlpha (0.16f));
            g.fillEllipse (B.x - 30.0f * ub, B.y - 2.0f * ub, 62.0f * ub, 5.0f * ub);          // its shadow on the ice
            // legs: the far pair behind the body, the near pair in front, swinging in opposite phase
            auto leg = [&] (float hipX, float phase, Colour c)
            {
                const float sw = std::sin (walk + phase) * 3.5f;
                Path l;
                l.startNewSubPath (P (hipX - 3.0f, -10.0f));
                l.lineTo (P (hipX + 3.5f, -10.0f));
                l.lineTo (P (hipX + 3.0f + sw, -1.0f));
                l.quadraticTo (P (hipX + 4.5f + sw, 0.2f), P (hipX - 0.5f + sw, 0.2f));     // the paw
                l.lineTo (P (hipX - 3.5f + sw, -0.6f));
                l.closeSubPath();
                g.setColour (c);
                g.fillPath (l);
            };
            leg (-8.0f, 0.0f, farFur);  leg (16.0f, pi, farFur);
            Path body;
            body.startNewSubPath (P (-31.0f, -12.0f));                       // the nose
            body.quadraticTo (P (-29.0f, -15.5f), P (-24.0f, -16.5f));        // snout to brow
            body.quadraticTo (P (-21.0f, -19.5f), P (-16.0f, -18.0f));        // the top of the head
            body.quadraticTo (P (-11.0f, -17.0f), P (-6.0f, -21.5f));         // neck up to the shoulder hump
            body.quadraticTo (P (2.0f, -24.0f), P (12.0f, -21.0f));           // the back
            body.quadraticTo (P (22.0f, -20.5f), P (25.5f, -14.0f));          // the rump
            body.quadraticTo (P (27.0f, -9.0f), P (22.0f, -7.0f));            // round to the hind leg
            body.lineTo (P (-2.0f, -7.5f));                                     // the belly
            body.quadraticTo (P (-10.0f, -7.0f), P (-14.0f, -10.0f));         // the chest
            body.quadraticTo (P (-20.0f, -10.5f), P (-24.0f, -10.0f));        // under the neck and jaw
            body.quadraticTo (P (-29.0f, -10.0f), P (-31.0f, -12.0f));
            body.closeSubPath();
            g.setColour (fur);
            g.fillPath (body);
            {
                // a cool shade along the belly and the neck's underside
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (body);
                g.setColour (furShade.withAlpha (0.7f));
                g.fillRect (Rectangle<float>::leftTopRightBottom (P (-32.0f, -11.0f).x, P (0.0f, -11.5f).y, P (28.0f, 0.0f).x, P (0.0f, -6.0f).y));
            }
            leg (-12.0f, pi * 0.5f, fur);  leg (19.0f, pi * 1.5f, fur);
            g.setColour (furShade);
            g.fillEllipse (Rectangle<float> (4.2f * ub, 3.6f * ub).withCentre (P (-16.0f, -18.6f)));   // the ear
            g.setColour (Colour (0xff141b24));
            g.fillEllipse (Rectangle<float> (2.6f * ub, 2.2f * ub).withCentre (P (-30.6f, -12.6f)));   // nose
            g.fillEllipse (Rectangle<float> (1.4f * ub, 1.4f * ub).withCentre (P (-24.5f, -15.0f)));   // eye
            g.setColour (Colour (0xff9fb3c4).withAlpha (0.5f));
            g.drawLine ({ P (-30.0f, -10.8f), P (-26.5f, -10.6f) }, 0.6f * ub);                      // the mouth line
        }

        // --- the ice fisherman on his bucket, facing his hole
        {
            const auto F = Point<float> (r.getX() + W * 0.64f, shoreY + lakeH * 0.66f);     // where he sits
            const auto hole = F.translated (-27.0f * u, 1.0f * u);
            if (in.beat > 0.95f && ! in.silent) st.fishBite = 1.0f;
            st.fishBite = juce::jmax (0.0f, st.fishBite - st.dt * 2.2f);
            if (in.clip) st.fishJump = draw::animClock (in.seconds);

            g.setColour (juce::Colours::black.withAlpha (0.2f));
            g.fillEllipse (F.x - 12.0f * u, F.y - 1.0f * u, 18.0f * u, 3.5f * u);
            g.setColour (Colour (0xff02060c));
            g.fillEllipse (Rectangle<float> (18.0f * u, 6.0f * u).withCentre (hole));                 // the hole
            g.setColour (Colour (0xffa8cbe6).withAlpha (0.7f));
            g.drawEllipse (Rectangle<float> (18.0f * u, 6.0f * u).withCentre (hole), 1.2f * u);
            if (st.fishBite > 0.0f)                                                                   // a ripple on the bite
            {
                const float k = 1.0f - st.fishBite;
                g.setColour (Colour (0xffcfe6f7).withAlpha (0.6f * st.fishBite));
                g.drawEllipse (Rectangle<float> ((8.0f + 10.0f * k) * u, (2.5f + 3.0f * k) * u).withCentre (hole), 1.0f);
            }
            g.setColour (Colour (0xff3a4452));
            g.fillRoundedRectangle (F.x - 5.0f * u, F.y - 9.0f * u, 10.0f * u, 9.0f * u, 1.0f * u);   // bucket
            g.setColour (Colour (0xff57637a));
            g.drawLine (F.x - 5.0f * u, F.y - 8.0f * u, F.x + 5.0f * u, F.y - 8.0f * u, 1.0f * u);
            // legs, knees forward
            Path legs;
            legs.startNewSubPath (F.x - 1.0f * u, F.y - 10.0f * u);
            legs.lineTo (F.x - 9.0f * u, F.y - 10.5f * u);
            legs.lineTo (F.x - 10.0f * u, F.y - 0.5f * u);
            g.setColour (Colour (0xff1c2430));
            g.strokePath (legs, juce::PathStrokeType (3.2f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            // parka and hood
            const auto parka = Colour (0xffc8452c);
            g.setColour (parka);
            g.fillRoundedRectangle (F.x - 6.5f * u, F.y - 23.0f * u, 11.0f * u, 14.0f * u, 3.5f * u);
            const auto hd = Point<float> (F.x - 2.5f * u, F.y - 26.5f * u);
            g.fillEllipse (Rectangle<float> (9.5f * u, 9.5f * u).withCentre (hd));
            g.setColour (Colour (0xff2a1d18));
            g.fillEllipse (Rectangle<float> (5.0f * u, 5.5f * u).withCentre (hd.translated (-1.5f * u, 0.5f * u)));   // face in the hood
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawEllipse (Rectangle<float> (6.5f * u, 7.0f * u).withCentre (hd.translated (-1.5f * u, 0.5f * u)), 1.3f * u);   // fur rim
            // arm and rod: the tip dips on the bite
            const auto hands = F.translated (-8.0f * u, -16.0f * u);
            const auto tip = F.translated (-26.0f * u, -31.0f * u + 7.0f * u * st.fishBite);
            g.setColour (parka.darker (0.3f));
            g.drawLine ({ F.translated (-3.0f * u, -19.0f * u), hands }, 2.6f * u);
            Path rod;
            rod.startNewSubPath (hands);
            rod.quadraticTo (hands.x - 9.0f * u, hands.y - 12.0f * u, tip.x, tip.y);
            g.setColour (Colour (0xff1e1e1e));
            g.strokePath (rod, juce::PathStrokeType (1.1f * u));
            g.setColour (juce::Colours::white.withAlpha (0.45f));
            g.drawLine ({ tip, hole.translated (0.0f, -0.5f * u) }, 0.7f);
            // a clip: a fish leaps out of the hole and dives back
            const float fj = (float) (in.seconds - st.fishJump) / 0.9f;
            if (fj >= 0.0f && fj <= 1.0f)
            {
                const auto p = hole.translated (-6.0f * u + 12.0f * u * fj, -std::sin (fj * pi) * 22.0f * u);
                juce::Graphics::ScopedSaveState fs (g);
                g.addTransform (juce::AffineTransform::rotation (-0.9f + 1.8f * fj, p.x, p.y));
                Path fish;
                fish.addEllipse (p.x - 4.0f * u, p.y - 1.6f * u, 8.0f * u, 3.2f * u);
                fish.addTriangle (p.x + 3.5f * u, p.y, p.x + 6.5f * u, p.y - 2.2f * u, p.x + 6.5f * u, p.y + 2.2f * u);
                g.setColour (Colour (0xffa9c7d6));
                g.fillPath (fish);
            }

            // --- a penguin keeping him company: it paces up and down beside him, waddling, bobs on
            // the beats, and when a fish leaps out (a clip) it hops about flapping its flippers
            {
                const float pu = u * 1.05f, pi2 = juce::MathConstants<float>::pi;
                st.pengWalk += st.dt * (in.silent ? 0.0f : 0.3f);
                const float sweep = 0.5f - 0.5f * std::cos (st.pengWalk);           // 0..1 and back
                const bool facingRight = std::sin (st.pengWalk) >= 0.0f;
                const float px = F.x + (13.0f + 24.0f * sweep) * u;
                const float fjp = (float) (in.seconds - st.fishJump) / 1.4f;
                const bool excited = fjp >= 0.0f && fjp <= 1.0f;
                const float hop = (excited ? std::abs (std::sin (fjp * pi2 * 3.0f)) * 5.0f * (1.0f - fjp) : 0.0f) + in.beat * 1.2f;
                const auto foot = Point<float> (px, F.y + 0.5f * u);
                g.setColour (juce::Colours::black.withAlpha (0.2f));
                g.fillEllipse (Rectangle<float> (11.0f * pu, 2.5f * pu).withCentre (foot));        // its shadow stays on the ice
                const auto base = foot.translated (0.0f, -hop * pu);
                juce::Graphics::ScopedSaveState ps (g);
                const float waddle = in.silent ? 0.0f : std::sin (draw::animClock (in.seconds) * 7.5f) * 0.13f;
                auto tr = juce::AffineTransform::rotation (waddle, base.x, base.y);
                if (! facingRight) tr = juce::AffineTransform::scale (-1.0f, 1.0f, base.x, base.y).followedBy (tr);
                g.addTransform (tr);
                auto Q = [&] (float x, float y) { return Point<float> (base.x + x * pu, base.y + y * pu); };
                const auto black = Colour (0xff10151d), orange = Colour (0xffe8902a);
                g.setColour (orange);                                                           // feet
                g.fillEllipse (Rectangle<float> (4.0f * pu, 1.8f * pu).withCentre (Q (-1.6f, -0.6f)));
                g.fillEllipse (Rectangle<float> (4.0f * pu, 1.8f * pu).withCentre (Q (2.2f, -0.6f)));
                // the flippers, out when excited
                const float flap = excited ? 0.5f + 0.5f * std::sin (fjp * pi2 * 8.0f) : 0.0f;
                for (float side : { -1.0f, 1.0f })
                {
                    juce::Graphics::ScopedSaveState fs (g);
                    const auto sh = Q (side * 4.2f, -13.0f);
                    g.addTransform (juce::AffineTransform::rotation (side * (0.18f + 0.9f * flap), sh.x, sh.y));
                    g.setColour (black.brighter (0.15f));
                    g.fillEllipse (Rectangle<float> (2.6f * pu, 9.0f * pu).withCentre (sh.translated (0.0f, 4.0f * pu)));
                }
                g.setColour (black);
                g.fillEllipse (Rectangle<float> (10.5f * pu, 17.0f * pu).withCentre (Q (0.0f, -8.8f)));     // body
                g.setColour (Colour (0xfff4f6f8));
                g.fillEllipse (Rectangle<float> (6.6f * pu, 12.5f * pu).withCentre (Q (1.3f, -7.6f)));     // belly
                g.setColour (black);
                g.fillEllipse (Rectangle<float> (8.0f * pu, 7.6f * pu).withCentre (Q (0.6f, -18.4f)));     // head
                g.setColour (Colour (0xfff4f6f8));
                g.fillEllipse (Rectangle<float> (3.2f * pu, 3.0f * pu).withCentre (Q (2.4f, -18.6f)));     // face patch
                g.setColour (juce::Colours::black);
                g.fillEllipse (Rectangle<float> (1.3f * pu, 1.3f * pu).withCentre (Q (2.8f, -18.9f)));     // eye
                Path beak;
                beak.addTriangle (Q (4.0f, -19.0f), Q (7.3f, -17.9f), Q (4.0f, -17.2f));
                g.setColour (orange);
                g.fillPath (beak);
            }
        }
    }

    void paintAurora (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), Colour (0xff020611), Colour (0xff0e2645), 0.62f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        const float W = r.getWidth(), H = r.getHeight();
        const float shoreY = r.getY() + H * 0.66f;
        for (int i = 0; i < 120; ++i)
        {
            const auto x = r.getX() + hash (i * 5) * W, y = r.getY() + hash (i * 5 + 1) * (shoreY - r.getY()) * 0.85f;
            g.setColour (juce::Colours::white.withAlpha (0.2f + 0.55f * hash (i) * (0.7f + 0.3f * std::sin (draw::animClock (in.seconds) * 2.0f + (float) i))));
            g.fillRect (x, y, 1.3f, 1.3f);
        }

        // the curtains: green at the foot, violet on top, made of fine rays that sway with the bands
        const Colour foot (0xff3dff9a), mid (0xff35d6e8), crown (0xffb06cff);
        const float energy[] = { in.low, in.mid, in.high };
        st.spin += st.dt * (0.18f + 0.5f * in.level);
        std::vector<std::vector<Point<float>>> curtains;
        for (int k = 0; k < 3; ++k)
        {
            const float e = 0.3f + 0.7f * energy[k];
            const float baseY = r.getY() + H * (0.3f + 0.07f * (float) k);
            std::vector<Point<float>> upper;
            const int steps = 60;
            for (int i = 0; i <= steps; ++i)
            {
                const float u = (float) i / (float) steps;
                const int b = juce::jlimit (0, 23, (int) (u * 23.0f));
                const float y = baseY + std::sin (u * 5.0f + st.spin * (1.0f + 0.3f * (float) k) + (float) k * 1.7f) * H * 0.06f
                                      + std::sin (u * 15.0f - st.spin * 1.6f) * H * 0.018f
                                      - in.bands[(size_t) b] * H * 0.07f;
                upper.push_back ({ r.getX() + u * W, y });
            }
            curtains.push_back (upper);
            const float len = H * (0.16f + 0.16f * e);
            // rays: each a thin vertical gradient (foot green -> crown violet), flickering.  Straight into the
            // target when it is known, one colour per row of each ray (183 gradient fills a frame, each building
            // its colour table, were most of this scene)
            const bool direct = directTarget (st);
            std::unique_ptr<juce::Image::BitmapData> bd;
            if (direct) bd = std::make_unique<juce::Image::BitmapData> (*st.target, juce::Image::BitmapData::readWrite);
            for (size_t i = 0; i < upper.size(); ++i)
            {
                const float flick = 0.55f + 0.45f * std::sin (draw::animClock (in.seconds) * (2.0f + (float) k) + (float) i * 1.7f);
                const auto p = upper[i];
                const float top = p.y - len * (0.6f + 0.4f * flick);
                const auto footC = k == 2 ? mid : foot;
                const float alphaFoot = 0.34f * e * flick;
                const auto ray = Rectangle<float> (p.x - W / (float) steps * 0.5f, top, W / (float) steps + 0.5f, p.y - top);
                if (bd != nullptr)
                {
                    const auto dr = ray.transformedBy (st.targetXf);
                    const int x0 = juce::jmax (0, (int) std::floor (dr.getX())), x1 = juce::jmin (bd->width, (int) std::ceil (dr.getRight()));
                    const int y0 = juce::jmax (0, (int) std::floor (dr.getY())), y1 = juce::jmin (bd->height, (int) std::ceil (dr.getBottom()));
                    for (int y = y0; y < y1; ++y)
                    {
                        const float tt = juce::jlimit (0.0f, 1.0f, ((float) y + 0.5f - dr.getY()) / juce::jmax (1.0f, dr.getHeight()));
                        const int a = (int) (256.0f * alphaFoot * tt);
                        if (a <= 0) continue;
                        const auto c = crown.interpolatedWith (footC, tt);
                        const int cr = c.getRed(), cg = c.getGreen(), cb = c.getBlue();
                        auto* px = reinterpret_cast<juce::PixelRGB*> (bd->getLinePointer (y));
                        for (int x = x0; x < x1; ++x)
                        {
                            auto& q = px[x];
                            q = juce::PixelRGB ((uint8_t) (q.getRed()   + (((cr - q.getRed())   * a) >> 8)),
                                                (uint8_t) (q.getGreen() + (((cg - q.getGreen()) * a) >> 8)),
                                                (uint8_t) (q.getBlue()  + (((cb - q.getBlue())  * a) >> 8)));
                        }
                    }
                }
                else
                {
                    g.setGradientFill (juce::ColourGradient (crown.withAlpha (0.0f), 0.0f, top, footC.withAlpha (alphaFoot), 0.0f, p.y, false));
                    g.fillRect (ray);
                }
            }
            bd.reset();
            // the bright lower hem
            Path hem;
            hem.startNewSubPath (upper.front());
            for (auto& p : upper) hem.lineTo (p);
            g.setColour (foot.interpolatedWith (mid, (float) k * 0.4f).withAlpha (0.18f * e));
            g.strokePath (hem, juce::PathStrokeType (7.0f));
            g.setColour (foot.interpolatedWith (mid, (float) k * 0.4f).withAlpha (0.55f * e));
            g.strokePath (hem, juce::PathStrokeType (2.0f));
        }

        // a shooting star now and then on a big hit
        if (in.beat > 0.95f && in.level > 0.5f && in.seconds - st.lastFlight > 4.0)
        {
            st.lastFlight = in.seconds;
            st.wordPos = { r.getX() + W * (0.2f + 0.6f * st.rng.nextFloat()), r.getY() + H * 0.08f };
            st.wordAngle = 0.35f + 0.3f * st.rng.nextFloat();
        }
        if (in.seconds - st.lastFlight < 0.8)
        {
            const float age = (float) (in.seconds - st.lastFlight) / 0.8f;
            const auto dir = Point<float> (std::cos (st.wordAngle), std::sin (st.wordAngle));
            const auto head = st.wordPos + dir * (W * 0.35f * age);
            g.setColour (juce::Colours::white.withAlpha (1.0f - age));
            g.drawLine ({ head - dir * (W * 0.08f), head }, 1.6f);
        }

        // icy peaks: three layers, lit on their left flank
        for (int layer = 0; layer < 3; ++layer)
        {
            const float base = shoreY - H * (0.02f * (float) (2 - layer));
            const int n = 9 + layer * 3;
            std::vector<Point<float>> ridge;
            for (int i = 0; i <= n; ++i)
            {
                const float x = r.getX() + W * (float) i / (float) n;
                const float peak = (i % 2 == 0 ? 0.2f - 0.04f * (float) layer : 0.05f) * (0.55f + 0.9f * hash (i * 3 + layer * 17));
                ridge.push_back ({ x, base - H * peak });
            }
            Path m;
            m.startNewSubPath (r.getX(), shoreY + 1.0f);
            for (auto& p : ridge) m.lineTo (p);
            m.lineTo (r.getRight(), shoreY + 1.0f);
            m.closeSubPath();
            const Colour body = layer == 0 ? Colour (0xff1b2f4d) : (layer == 1 ? Colour (0xff27466b) : Colour (0xff3a5f88));
            g.setColour (body);
            g.fillPath (m);
            // snow on the peaks and the lit flank
            for (size_t i = 1; i + 1 < ridge.size(); ++i)
            {
                if (ridge[i].y > ridge[i - 1].y || ridge[i].y > ridge[i + 1].y) continue;          // only the peaks
                Path cap;
                const auto p = ridge[i];
                cap.startNewSubPath (p);
                cap.lineTo (p + (ridge[i - 1] - p) * 0.3f);
                cap.lineTo (p.x - 2.0f, p.y + (ridge[i - 1].y - p.y) * 0.22f);
                cap.lineTo (p + (ridge[i + 1] - p) * 0.25f);
                cap.closeSubPath();
                g.setColour (Colour (0xffe8f1fb).withAlpha (0.85f - 0.2f * (float) (2 - layer)));
                g.fillPath (cap);
                Path flank;
                flank.startNewSubPath (p); flank.lineTo (ridge[i - 1]); flank.lineTo (ridge[i - 1].x + (p.x - ridge[i - 1].x) * 0.6f, shoreY);
                flank.closeSubPath();
                g.setColour (foot.withAlpha (0.05f + 0.06f * in.low));       // the aurora's light on the snow
                g.fillPath (flank);
            }
        }

        // the frozen lake: the sky and the curtains mirrored, rippled
        {
            const auto lake = Rectangle<float> (r.getX(), shoreY, W, r.getBottom() - shoreY);
            g.setColour (Colour (0xff17304a));               // ice, not black water
            g.fillRect (lake);
            for (size_t k = 0; k < curtains.size(); ++k)
            {
                Path refl;
                bool first = true;
                for (size_t i = 0; i < curtains[k].size(); i += 2)
                {
                    const auto p = curtains[k][i];
                    const float my = shoreY + (shoreY - p.y) * 0.35f + std::sin (draw::animClock (in.seconds) * 2.0f + (float) i) * 1.5f;
                    if (first) { refl.startNewSubPath (p.x, my); first = false; } else refl.lineTo (p.x, my);
                }
                g.setColour (foot.interpolatedWith (mid, (float) k * 0.4f).withAlpha (0.12f + 0.1f * energy[k]));
                g.strokePath (refl, juce::PathStrokeType (3.0f));
            }
            // the ice gets paler and snowier towards us (it is a frozen lake, not dark water)
            g.setGradientFill (juce::ColourGradient (Colour (0x10dbe8f5), 0.0f, shoreY + lake.getHeight() * 0.1f,
                                                     Colour (0x90dbe8f5), 0.0f, lake.getBottom(), false));
            g.fillRect (lake);
            for (int i = 0; i < 6; ++i)
            {
                const float dw = W * (0.25f + 0.3f * hash (i * 4 + 1)), dh = lake.getHeight() * (0.05f + 0.05f * hash (i * 4 + 2));
                const float dx = r.getX() + W * hash (i * 4 + 3) - dw * 0.5f, dy = shoreY + lake.getHeight() * (0.35f + 0.6f * hash (i * 4));
                g.setColour (Colour (0xffeef5fb).withAlpha (0.07f));
                g.fillEllipse (dx, dy, dw, dh);
            }
            // ice cracks and shine
            for (int i = 0; i < 7; ++i)
            {
                const float y = shoreY + lake.getHeight() * (0.2f + 0.12f * (float) i);
                const float x = r.getX() + W * hash (i * 9);
                g.setColour (Colour (0x30cfe6ff));
                g.drawLine (x, y, x + W * (0.1f + 0.2f * hash (i)), y + 1.0f, 1.0f);
            }
        }

        // pines along the shore and the cabin
        {
            Path pines;
            const int count = (int) (W / 22.0f);
            for (int i = 0; i < count; ++i)
            {
                const float x = r.getX() + W * hash (i * 13 + 5);
                if (x > r.getX() + W * 0.62f && x < r.getX() + W * 0.78f) continue;       // room for the cabin
                const float h = juce::jmin (H, W * 1.1f) * (0.05f + 0.07f * hash (i * 7));   // a tall window: sized by the width
                const float y = shoreY + 2.0f;
                pines.addTriangle (x - h * 0.28f, y, x + h * 0.28f, y, x, y - h);
                pines.addTriangle (x - h * 0.22f, y - h * 0.35f, x + h * 0.22f, y - h * 0.35f, x, y - h * 1.15f);
            }
            g.setColour (Colour (0xff04101c));
            g.fillPath (pines);

            const float cw = juce::jmin (H * 0.12f, W * 0.24f), ch = cw * 0.6f;
            const auto cab = Rectangle<float> (cw, ch).withPosition (juce::jmin (r.getX() + W * 0.68f, r.getRight() - cw * 1.25f), shoreY - ch + 2.0f);
            g.setColour (Colour (0xff1a1410));
            g.fillRect (cab);
            Path roof;
            roof.addTriangle (cab.getX() - cw * 0.12f, cab.getY(), cab.getRight() + cw * 0.12f, cab.getY(), cab.getCentreX(), cab.getY() - ch * 0.7f);
            g.setColour (Colour (0xffd8e6f2));                     // snow on the roof
            g.fillPath (roof);
            const auto win = Rectangle<float> (cw * 0.22f, ch * 0.32f).withCentre ({ cab.getX() + cw * 0.3f, cab.getCentreY() });
            const float warm = 0.75f + 0.25f * std::sin (draw::animClock (in.seconds) * 7.0f) * std::sin (draw::animClock (in.seconds) * 3.1f);
            g.setColour (Colour (0xffffb347).withAlpha (warm));
            g.fillRect (win);
            g.setGradientFill (juce::ColourGradient (Colour (0xffffb347).withAlpha (0.25f * warm), win.getCentre(), Colour (0x00ffb347), win.getCentre().translated (cw * 0.6f, 0.0f), true));
            g.fillEllipse (Rectangle<float> (cw * 1.2f, cw * 1.2f).withCentre (win.getCentre()));
            // its reflection on the ice
            g.setColour (Colour (0xffffb347).withAlpha (0.18f * warm));
            g.fillRect (win.getX(), shoreY + (shoreY - win.getBottom()), win.getWidth(), win.getHeight() * 1.4f);
            // chimney smoke
            for (int i = 0; i < 6; ++i)
            {
                const float ph = std::fmod (draw::animClock (in.seconds) * 0.25f + (float) i / 6.0f, 1.0f);
                const auto p = Point<float> (cab.getRight() - cw * 0.2f + std::sin (ph * 5.0f) * cw * 0.15f + ph * cw * 0.4f, cab.getY() - ch * 0.6f - ph * H * 0.15f);
                g.setColour (juce::Colours::white.withAlpha (0.12f * (1.0f - ph)));
                g.fillEllipse (Rectangle<float> (cw * (0.12f + 0.25f * ph), cw * (0.1f + 0.2f * ph)).withCentre (p));
            }
        }

        if (! bg) arcticLife (g, r, shoreY, in, st);       // the fisherman and the bear live in the Art monitor

        // snow, a little thicker when it is loud
        const int flakes = 40 + (int) (60.0f * in.level);
        for (int i = 0; i < flakes; ++i)
        {
            const float ph = std::fmod (draw::animClock (in.seconds) * (0.05f + 0.05f * hash (i)) + hash (i + 7), 1.0f);
            const float x = r.getX() + W * hash (i * 3) + std::sin (draw::animClock (in.seconds) + (float) i) * 8.0f;
            const float y = r.getY() + ph * H;
            g.setColour (juce::Colours::white.withAlpha (0.5f + 0.4f * hash (i + 2)));
            const float sz = 1.0f + 1.8f * hash (i * 11);
            g.fillEllipse (x, y, sz, sz);
        }
        juce::ignoreUnused (t, bg);
    }

    //==========================================================================
    //  8  VECTOR SCOPE (Phosphor / Amber / Oscilloscope): an oscilloscope
    //  front: a CRT with its graticule where 3D wireframes morph and turn,
    //  bent by the waveform, with phosphor afterglow; beside it the panel's
    //  knobs turn with the music and the TRIG'D lamp lights on the beats
    //==========================================================================
    using Wire = std::vector<std::pair<r3d::V3, r3d::V3>>;

    constexpr size_t wireCount = 8;
    const char* const wireNames[wireCount] = { "CUBE", "TREFOIL", "SATURN", "ICOSAHEDRON", "HELIX", "TORUS", "LOTUS", "MICROPHONE" };

    const std::array<Wire, wireCount>& wireShapes()
    {
        static const std::array<Wire, wireCount> shapes = []
        {
            std::array<Wire, wireCount> s;
            // cube
            for (int i = 0; i < 8; ++i)
                for (int b = 0; b < 3; ++b)
                {
                    const int j = i ^ (1 << b);
                    if (j < i) continue;
                    auto v = [] (int k) { return r3d::V3 { (k & 1) ? 1.0f : -1.0f, (k & 2) ? 1.0f : -1.0f, (k & 4) ? 1.0f : -1.0f } * 0.62f; };
                    s[0].push_back ({ v (i), v (j) });
                }
            // icosahedron
            {
                const float p = 0.5f * (1.0f + std::sqrt (5.0f));
                std::vector<r3d::V3> v { { -1, p, 0 }, { 1, p, 0 }, { -1, -p, 0 }, { 1, -p, 0 }, { 0, -1, p }, { 0, 1, p },
                                         { 0, -1, -p }, { 0, 1, -p }, { p, 0, -1 }, { p, 0, 1 }, { -p, 0, -1 }, { -p, 0, 1 } };
                for (auto& q : v) q = q.normalized();
                for (size_t a = 0; a < v.size(); ++a)
                    for (size_t b = a + 1; b < v.size(); ++b)
                        if ((v[a] - v[b]).length() < 1.1f) s[3].push_back ({ v[a], v[b] });
            }
            // torus
            {
                const int nu = 16, nv = 8;
                auto at = [] (int u, int v2)
                {
                    const float a = (float) u / 16.0f * 2.0f * pi, b = (float) v2 / 8.0f * 2.0f * pi;
                    return r3d::V3 { (0.68f + 0.28f * std::cos (b)) * std::cos (a), 0.28f * std::sin (b), (0.68f + 0.28f * std::cos (b)) * std::sin (a) };
                };
                for (int u = 0; u < nu; ++u)
                    for (int v2 = 0; v2 < nv; ++v2)
                    {
                        s[5].push_back ({ at (u, v2), at ((u + 1) % nu, v2) });
                        s[5].push_back ({ at (u, v2), at (u, (v2 + 1) % nv) });
                    }
            }
            auto ring = [&s] (size_t to, int n, auto&& at) { for (int k = 0; k < n; ++k) s[to].push_back ({ at ((float) k / (float) n), at ((float) (k + 1) / (float) n) }); };
            // a trefoil knot: two strands side by side and the rungs between them
            {
                auto at = [] (float u, float side)
                {
                    const float a = u * 2.0f * pi, x = std::sin (a) + 2.0f * std::sin (2.0f * a), y = std::cos (a) - 2.0f * std::cos (2.0f * a), z = -std::sin (3.0f * a);
                    const float k = 0.325f * (1.0f + side * 0.10f);
                    return r3d::V3 { x * k, y * k, z * 0.34f + side * 0.09f * std::cos (3.0f * a) };
                };
                for (float side : { -1.0f, 1.0f }) ring (1, 90, [&] (float u) { return at (u, side); });
                for (int k = 0; k < 36; ++k) s[1].push_back ({ at ((float) k / 36.0f, -1.0f), at ((float) k / 36.0f, 1.0f) });
            }
            // a planet with its rings
            {
                for (int lat = -2; lat <= 2; ++lat) { const float y = (float) lat / 3.0f, rr = std::sqrt (1.0f - y * y) * 0.58f; ring (2, 18, [&] (float u) { return r3d::V3 { rr * std::cos (u * 2.0f * pi), y * 0.58f, rr * std::sin (u * 2.0f * pi) }; }); }
                for (int m = 0; m < 4; ++m) { const float a = (float) m / 4.0f * pi; ring (2, 16, [&] (float u) { const float b = u * 2.0f * pi; return r3d::V3 { 0.58f * std::sin (b) * std::cos (a), 0.58f * std::cos (b), 0.58f * std::sin (b) * std::sin (a) }; }); }
                for (float rr : { 0.84f, 0.97f, 1.10f }) ring (2, 30, [&] (float u) { return r3d::V3 { rr * std::cos (u * 2.0f * pi), 0.34f * rr * std::cos (u * 2.0f * pi), rr * std::sin (u * 2.0f * pi) }; });
            }
            // a double helix
            {
                auto at = [] (float u, float side) { const float a = u * 4.6f * pi + (side > 0.0f ? pi : 0.0f); return r3d::V3 { 0.42f * std::cos (a), 2.1f * (u - 0.5f), 0.42f * std::sin (a) }; };
                for (float side : { -1.0f, 1.0f }) ring (4, 72, [&] (float u) { return at (u, side); });
                for (int k = 0; k <= 22; ++k) s[4].push_back ({ at ((float) k / 22.0f, -1.0f), at ((float) k / 22.0f, 1.0f) });
            }
            // a flower: petals of a wave laid round a ball, one ring inside the other
            for (int layer = 0; layer < 4; ++layer)
            {
                const float up = 0.62f - 0.34f * (float) layer, open_ = 0.26f + 0.19f * (float) layer;
                ring (6, 60, [&] (float u) { const float a = u * 2.0f * pi, p = open_ * (1.0f + 0.27f * std::cos (6.0f * a + (float) (layer % 2) * pi)); return r3d::V3 { p * std::cos (a), up * 0.75f + 0.16f * std::cos (6.0f * a + (float) (layer % 2) * pi), p * std::sin (a) }; });
            }
            // a microphone: the grille's ball, its collar, the tapering handle
            {
                const r3d::V3 mid { 0.0f, 0.62f, 0.0f };
                const float q = 0.40f;
                for (int lat = -2; lat <= 2; ++lat) { const float y = (float) lat / 3.0f, rr = std::sqrt (1.0f - y * y) * q; ring (7, 16, [&] (float u) { return mid + r3d::V3 { rr * std::cos (u * 2.0f * pi), y * q, rr * std::sin (u * 2.0f * pi) }; }); }
                for (int m = 0; m < 6; ++m) { const float a = (float) m / 6.0f * pi; ring (7, 14, [&] (float u) { const float b = u * 2.0f * pi; return mid + r3d::V3 { q * std::sin (b) * std::cos (a), q * std::cos (b), q * std::sin (b) * std::sin (a) }; }); }
                for (auto [y, rr] : { std::pair (0.24f, 0.26f), std::pair (0.12f, 0.26f), std::pair (-0.42f, 0.18f), std::pair (-1.05f, 0.14f) }) ring (7, 14, [&] (float u) { return r3d::V3 { rr * std::cos (u * 2.0f * pi), y, rr * std::sin (u * 2.0f * pi) }; });
                for (int m = 0; m < 7; ++m) { const float a = (float) m / 7.0f * 2.0f * pi; s[7].push_back ({ { 0.26f * std::cos (a), 0.12f, 0.26f * std::sin (a) }, { 0.14f * std::cos (a), -1.05f, 0.14f * std::sin (a) } }); }
            }
            return s;
        }();
        return shapes;
    }

    /** One front-panel knob: `face` draws the still parts (scale, skirt, cap, knurling, label), `pointer`
        the line that turns with `value01` (the faces are made once into the panel's picture). */
    /** The wireframes, each cut into the same number of short segments (the longest edges into the
        most pieces) and put in one order - by the direction of each segment from the centre, in bands of
        latitude, along longitude - so that segment i of one shape lies where segment i of the next will
        be: moving each segment from one to the other turns one shape smoothly into the next. */
    const std::array<Wire, wireCount>& morphShapes()
    {
        static const std::array<Wire, wireCount> shapes = []
        {
            const auto& raw = wireShapes();
            size_t K = 0;
            for (auto& w : raw) K = juce::jmax (K, w.size());
            std::array<Wire, wireCount> out;
            for (size_t si = 0; si < wireCount; ++si)
            {
                const auto& w = raw[si];
                std::vector<float> len (w.size());
                float total = 0.0f;
                for (size_t e = 0; e < w.size(); ++e) { len[e] = (w[e].second - w[e].first).length(); total += len[e]; }
                std::vector<int> n (w.size(), 1);
                int sum = (int) w.size();
                while (sum < (int) K)                       // the edge whose pieces are longest gets one more
                {
                    size_t best = 0;
                    for (size_t e = 1; e < w.size(); ++e)
                        if (len[e] / (float) n[e] > len[best] / (float) n[best]) best = e;
                    ++n[best]; ++sum;
                }
                Wire segs;
                for (size_t e = 0; e < w.size(); ++e)
                    for (int k = 0; k < n[e]; ++k)
                    {
                        const float t0 = (float) k / (float) n[e], t1 = (float) (k + 1) / (float) n[e];
                        segs.push_back ({ w[e].first + (w[e].second - w[e].first) * t0, w[e].first + (w[e].second - w[e].first) * t1 });
                    }
                auto key = [] (const std::pair<r3d::V3, r3d::V3>& sgm)
                {
                    const auto m = (sgm.first + sgm.second) * 0.5f;
                    const float r = juce::jmax (1.0e-4f, m.length());
                    const float elev = std::asin (juce::jlimit (-1.0f, 1.0f, m.y / r));
                    const int band = juce::jlimit (0, 7, (int) ((elev + pi * 0.5f) / pi * 8.0f));
                    const float az = std::atan2 (m.z, m.x);
                    return (float) band * 10.0f + (band % 2 == 0 ? az : -az);        // serpentine: neighbours stay near
                };
                std::stable_sort (segs.begin(), segs.end(), [&] (const auto& a, const auto& b) { return key (a) < key (b); });
                out[si] = std::move (segs);
            }
            return out;
        }();
        return shapes;
    }

    /** For the change from shape s to shape s+1: segment i of s goes to segment pairTarget[i] of s+1, its
        ends swapped if that is shorter.  Each segment takes the nearest free one (by midpoint), so pieces
        travel short ways and the shape seems to turn into the next, not to scatter and regather. */
    struct MorphPair { std::vector<int> target; std::vector<bool> flip; };
    const std::array<MorphPair, wireCount>& morphPairs()
    {
        static const std::array<MorphPair, wireCount> pairs = []
        {
            const auto& sh = morphShapes();
            std::array<MorphPair, wireCount> out;
            for (size_t si = 0; si < wireCount; ++si)
            {
                const auto& A = sh[si];
                const auto& B = sh[(si + 1) % wireCount];
                const size_t n = juce::jmin (A.size(), B.size());
                std::vector<bool> used (n, false);
                auto& mp = out[si];
                mp.target.assign (n, 0);
                mp.flip.assign (n, false);
                // the pieces farthest from the centre choose first (the outline keeps its shape best)
                std::vector<size_t> order (n);
                for (size_t i = 0; i < n; ++i) order[i] = i;
                std::sort (order.begin(), order.end(), [&] (size_t a, size_t b)
                {
                    return ((A[a].first + A[a].second) * 0.5f).length() > ((A[b].first + A[b].second) * 0.5f).length();
                });
                for (auto i : order)
                {
                    const auto ma = (A[i].first + A[i].second) * 0.5f;
                    float bestD = 1.0e9f; size_t best = 0;
                    for (size_t j = 0; j < n; ++j)
                    {
                        if (used[j]) continue;
                        const float d = (((B[j].first + B[j].second) * 0.5f) - ma).length();
                        if (d < bestD) { bestD = d; best = j; }
                    }
                    used[best] = true;
                    mp.target[i] = (int) best;
                    const float straight = (B[best].first - A[i].first).length() + (B[best].second - A[i].second).length();
                    const float crossed  = (B[best].second - A[i].first).length() + (B[best].first - A[i].second).length();
                    mp.flip[i] = crossed < straight;
                }
            }
            return out;
        }();
        return pairs;
    }

    //  The front panel (Oscilloscope): brushed metal, sections engraved on it, and the controls as pictures taken of 3D
    //  models (ScopePictures.h).  The large ones point at figures, and those are measured: the level (VU) and the loudest
    //  frequency.  The small ones have none: the loudness turns INTENSITY, the highs FOCUS, BALANCE and TRIGGER do as they say.
    const juce::Image& scopeShots()
    {
        static const juce::Image all = []
        {
            juce::MemoryInputStream in (SuiteAssets::scope_webp, (size_t) SuiteAssets::scope_webpSize, false);
            juce::WebPImageFormat webp;
            auto img = webp.decodeImage (in);
            if (! img.isValid() || img.getWidth() != scope::width || img.getHeight() != scope::height) return juce::Image (juce::Image::ARGB, scope::width, scope::height, true, juce::SoftwareImageType());
            return juce::SoftwareImageType().convert (img.convertedToFormat (juce::Image::ARGB));
        }();
        return all;
    }

    /** What is where on the panel, for a panel of this size. */
    struct ScopePanel
    {
        enum What { dial, knob, lever, socket, lamp, screw };
        struct Item { What what; Point<float> at; float radius; int id; const char *name, *brief; float room, nameY; };       // room: how wide its name may be; nameY: where that begins
        struct Section { Rectangle<float> box; const char* title; };
        std::vector<Item> items;
        std::vector<Section> sections;
        float dialR = 0, knobR = 0, small = 0, text = 9.0f;
        static constexpr float figuresFrom = 21.5f;             // a dial has figures round it from this size on

        enum Id { intensity = 0, focus, volts, time, position, level, trig, ready, power, slope, ch1, ch2 };
        struct Want { What what; int id; const char *name, *brief; };

        /** A section: its large controls side by side (or below each other), its small ones in a row under them or beside them. */
        struct Plan { Rectangle<float> box; const char* title; std::vector<Want> big, little; bool littleBeside; };

        explicit ScopePanel (Rectangle<float> p)
        {
            if (p.getWidth() < 40.0f || p.getHeight() < 40.0f) return;
            const Want INTENSITY { knob, intensity, "INTENSITY", "INT" }, FOCUS { knob, focus, "FOCUS", "FOC" }, VOLTS { dial, volts, "LEVEL VU", "VU" }, TIME { dial, time, "PEAK HZ", "HZ" },
                       POSITION { knob, position, "BALANCE", "BAL" }, LEVEL { knob, level, "TRIGGER", "TRG" }, TRIG { lamp, trig, "TRIG'D", "TRIG" }, READY { lamp, ready, "READY", "RDY" },
                       POWER { lever, power, "POWER", "PWR" }, SLOPE { lever, slope, "SLOPE", "SLP" }, CH1 { socket, ch1, "CH 1", "1" }, CH2 { socket, ch2, "CH 2", "2" };
            const float w = p.getWidth(), h = p.getHeight(), gap = juce::jlimit (3.0f, 9.0f, juce::jmin (w, h) * 0.030f);
            text = juce::jlimit (8.5f, 13.0f, juce::jmin (w * 0.040f, h * 0.045f));
            auto area = p.reduced (gap * 1.6f, gap * 1.6f);
            std::vector<Plan> plans;
            const bool tiny = w < 150.0f || h < 92.0f;
            if (tiny)
            {
                const bool over = h > w;
                auto a = over ? area.removeFromTop (area.getHeight() * 0.5f) : area.removeFromLeft (area.getWidth() * 0.5f);
                plans.push_back ({ a, "", { VOLTS }, {}, false });
                plans.push_back ({ area, "", { TIME }, {}, false });
            }
            else if (w > h * 1.9f)
            {
                // beside a low screen: all in one row
                const float unit = area.getWidth() / 9.5f;
                plans.push_back ({ area.removeFromLeft (unit * 2.2f).withTrimmedRight (gap), "DISPLAY", { INTENSITY, FOCUS }, { POWER, READY, TRIG }, false });
                plans.push_back ({ area.removeFromLeft (unit * 2.95f).withTrimmedRight (gap), "VERTICAL", { VOLTS, POSITION }, {}, false });
                plans.push_back ({ area.removeFromLeft (unit * 2.95f).withTrimmedRight (gap), "SWEEP / TRIGGER", { TIME, LEVEL }, {}, false });
                plans.push_back ({ area, "INPUT", {}, { CH1, CH2 }, false });
            }
            else if (w > h * 1.05f)
            {
                // under a tall screen
                auto top = area.removeFromTop (area.getHeight() * 0.54f).withTrimmedBottom (gap);
                plans.push_back ({ top.removeFromLeft (top.getWidth() * 0.5f).withTrimmedRight (gap * 0.5f), "VERTICAL", { VOLTS, POSITION }, {}, false });
                plans.push_back ({ top.withTrimmedLeft (gap * 0.5f), "SWEEP / TRIGGER", { TIME, LEVEL }, {}, false });
                plans.push_back ({ area.removeFromLeft (area.getWidth() * 0.62f).withTrimmedRight (gap * 0.5f), "DISPLAY", { INTENSITY, FOCUS }, { TRIG, READY }, true });
                plans.push_back ({ area.withTrimmedLeft (gap * 0.5f), "INPUT", {}, { CH1, CH2 }, false });
            }
            else
            {
                // beside the screen
                const float all = area.getHeight();
                plans.push_back ({ area.removeFromTop (all * 0.200f).withTrimmedBottom (gap), "DISPLAY", { INTENSITY, FOCUS }, { READY, POWER }, true });
                plans.push_back ({ area.removeFromTop (all * 0.305f).withTrimmedBottom (gap), "VERTICAL", { VOLTS, POSITION }, {}, false });
                plans.push_back ({ area.removeFromTop (all * 0.305f).withTrimmedBottom (gap), "SWEEP / TRIGGER", { TIME, LEVEL }, {}, false });
                plans.push_back ({ area, "INPUT", {}, { TRIG, SLOPE, CH1, CH2 }, false });
            }

            // the same size for all of a kind: as large as the tightest place allows
            const float label = text * 1.25f;
            dialR = knobR = small = 1.0e6f;
            struct Cell { Rectangle<float> r; Want want; int row; };
            std::vector<Cell> cells;
            int rows = 0;
            for (auto& s : plans)
            {
                sections.push_back ({ s.box, s.title });
                auto in = s.box.reduced (gap * 0.6f, gap * 0.5f);
                if (*s.title != 0) in.removeFromTop (text * 0.80f);
                Rectangle<float> rest;
                if (! s.big.empty() && ! s.little.empty())
                    rest = s.littleBeside ? in.removeFromRight (in.getWidth() * 0.38f) : in.removeFromBottom (in.getHeight() * 0.40f);
                else if (s.big.empty()) rest = in;
                float parts = 0.0f;
                for (auto& b : s.big) parts += b.what == dial ? 2.05f : 1.0f;
                const float width = in.getWidth();
                for (auto& b : s.big) cells.push_back ({ in.removeFromLeft (width * (b.what == dial ? 2.05f : 1.0f) / parts), b, rows });
                if (s.littleBeside) --rows;                          // (all on one line)
                const float each = rest.getWidth() / (float) juce::jmax ((size_t) 1, s.little.size());
                for (auto& b : s.little) cells.push_back ({ rest.removeFromLeft (each), b, rows + 1 });
                rows += 2;
            }
            // what each kind needs above its middle and below it (of its own radius): its scale, its front standing out, its name
            const auto above = [this] (What w_) { return w_ == dial ? (dialR > figuresFrom ? 1.58f : 1.24f) : (w_ == knob ? 1.20f : (w_ == socket ? 2.0f : 1.0f)); };
            const auto below = [] (What w_)     { return w_ == dial ? 1.42f : (w_ == knob ? 1.44f : (w_ == socket ? 1.7f : (w_ == lever ? 1.72f : 1.45f))); };
            for (auto& c : cells)
            {
                const float room = c.r.getHeight() - label;
                if (c.want.what == dial)
                {
                    // with its figures, if there is room for both; else larger, without them
                    const float with_ = juce::jmin ((c.r.getWidth() * 0.5f - 9.5f) / 1.34f, room / 3.0f), without = juce::jmin (c.r.getWidth() * 0.36f, room / 2.66f);
                    dialR = juce::jmin (dialR, with_ > figuresFrom ? with_ : juce::jmin (without, figuresFrom));
                }
                else if (c.want.what == knob) knobR = juce::jmin (knobR, c.r.getWidth() * 0.36f, room / 2.64f);
                else                          small = juce::jmin (small, c.r.getWidth() * 0.36f, room / (c.want.what == socket ? 3.7f : 2.75f));
            }
            knobR = juce::jmin (knobR, dialR * 0.74f);
            small = juce::jmin (small, knobR * 0.70f);
            // the names of a row stand on one line, and what they belong to right above them
            std::vector<float> line ((size_t) (rows + 2), 0.0f);
            const auto size = [this] (What w_) { return w_ == dial ? dialR : (w_ == knob ? knobR : small); };
            for (auto& c : cells)
            {
                const float R = size (c.want.what), all = (above (c.want.what) + below (c.want.what)) * R + label;
                line[(size_t) c.row] = juce::jmax (line[(size_t) c.row], c.r.getY() + juce::jmax (0.0f, c.r.getHeight() - all) * 0.5f + all - label);
            }
            for (auto& c : cells)
            {
                const float R = size (c.want.what), y = line[(size_t) c.row];
                items.push_back ({ c.want.what, { c.r.getCentreX(), y - below (c.want.what) * R }, R, c.want.id, c.want.name, c.want.brief, c.r.getWidth() - 2.0f, c.want.what == socket ? y - (below (socket) + 1.35f) * R - label : y });
            }
            // screws in the corners, where nothing else is
            const float s = juce::jlimit (2.2f, 7.0f, gap * 0.62f);
            for (int i = 0; i < 4; ++i) items.push_back ({ screw, { i % 2 == 0 ? p.getX() + gap * 0.85f : p.getRight() - gap * 0.85f, i < 2 ? p.getY() + gap * 0.85f : p.getBottom() - gap * 0.85f }, s, i, "", "", 0.0f, 0.0f });
        }
    };

    /** The two large knobs point at what is measured: the level (0 VU as the VU monitor has it) and the loudest frequency.
        The figures round them, and what each stands for. */
    constexpr int dialPlaces = 10;
    const char* const levelFigures[dialPlaces] = { "-30", "-20", "-15", "-10", "-7", "-5", "-3", "0", "+3", "+6" };
    constexpr float levelMarks[dialPlaces] = { -30.0f, -20.0f, -15.0f, -10.0f, -7.0f, -5.0f, -3.0f, 0.0f, 3.0f, 6.0f };
    const char* const hertzFigures[dialPlaces] = { "40", "80", "160", "315", "630", "1.2k", "2.5k", "5k", "10k", "16k" };
    constexpr float hertzMarks[dialPlaces] = { 40.0f, 80.0f, 160.0f, 315.0f, 630.0f, 1250.0f, 2500.0f, 5000.0f, 10000.0f, 16000.0f };
    /** Where a value stands between the marks: 0 at the first .. 1 at the last; just off the scale when there is none. */
    float onDial (float v, const float (&marks)[dialPlaces], bool byEar)
    {
        if (v <= marks[0]) return v <= (byEar ? 1.0f : -39.0f) ? -0.055f : 0.0f;
        for (int k = 1; k < dialPlaces; ++k)
            if (v <= marks[k])
                return ((float) (k - 1) + (byEar ? std::log (v / marks[k - 1]) / std::log (marks[k] / marks[k - 1]) : (v - marks[k - 1]) / (marks[k] - marks[k - 1]))) / (float) (dialPlaces - 1);
        return 1.0f;
    }
    float dialAngle (float v)                   { return juce::jmap (v, pi * 0.75f, pi * 2.25f); }

    /** Metal that was brushed from side to side, a shade lighter at the top. */
    void brushedPanel (juce::Image& img, Rectangle<int> part, Colour metal)
    {
        part = part.getIntersection (img.getBounds());
        if (part.isEmpty()) return;
        juce::Image::BitmapData d (img, part.getX(), part.getY(), part.getWidth(), part.getHeight(), juce::Image::BitmapData::readWrite);
        juce::Random rng (11);
        std::vector<float> hair ((size_t) part.getWidth());
        for (int y = 0; y < part.getHeight(); ++y)
        {
            const float v = (float) y / (float) part.getHeight(), whole = (rng.nextFloat() - 0.5f) * 0.022f;
            float run = 0.0f;
            for (int x = 0; x < part.getWidth(); ++x)
            {
                if (rng.nextInt (46) == 0) run = (rng.nextFloat() - 0.5f) * 0.048f;                // (a scratch begins, and fades)
                run *= 0.985f;
                hair[(size_t) x] = hair[(size_t) x] * 0.35f + run;
                const float u = (float) x / (float) part.getWidth(), sheen = 0.055f * std::exp (-(u - 0.30f) * (u - 0.30f) * 9.0f), light = 1.045f - 0.10f * v + sheen + whole + hair[(size_t) x];
                auto* p = reinterpret_cast<juce::PixelRGB*> (d.getPixelPointer (x, y));
                p->setARGB (255, (uint8_t) juce::jlimit (0.0f, 255.0f, (float) metal.getRed() * light), (uint8_t) juce::jlimit (0.0f, 255.0f, (float) metal.getGreen() * light), (uint8_t) juce::jlimit (0.0f, 255.0f, (float) metal.getBlue() * light));
            }
        }
    }

    /** The panel's still parts: engravings, names, screws, sockets with their cables. */
    void scopePanelStill (juce::Graphics& g, Rectangle<float> panel, Rectangle<float> whole, const ScopePanel& P, const Theme& t, float scale)
    {
        const auto metal = t[Role::chassis], ink = t[Role::label], blue = t[Role::accent];
        const bool light = t.isLightChassis();
        const auto shine = light ? juce::Colours::white.withAlpha (0.65f) : juce::Colours::black.withAlpha (0.5f);
        const auto titleFont = labelFont (P.text, true);
        const auto print = draw::readable (blue, metal, 4.6f);
        for (auto& s : P.sections)
        {
            const auto b = s.box.withTrimmedTop (*s.title != 0 ? P.text * 0.45f : 0.0f);
            const float corner = juce::jmin (7.0f, b.getHeight() * 0.10f), w = textWidth (titleFont, s.title) + 8.0f;
            g.setColour (print.withAlpha (light ? 0.055f : 0.10f));
            g.fillRoundedRectangle (b, corner);
            // the frame is engraved, and leaves room for its title
            Path frame;
            const bool named = *s.title != 0 && w < b.getWidth() - corner * 2.0f - 8.0f;
            const float from = b.getX() + corner + 5.0f;
            if (named)
            {
                frame.startNewSubPath (from, b.getY());
                frame.lineTo (b.getX() + corner, b.getY());
                frame.addArc (b.getX(), b.getY(), corner * 2.0f, corner * 2.0f, 0.0f, -pi * 0.5f);
                frame.lineTo (b.getX(), b.getBottom() - corner);
                frame.addArc (b.getX(), b.getBottom() - corner * 2.0f, corner * 2.0f, corner * 2.0f, -pi * 0.5f, -pi);
                frame.lineTo (b.getRight() - corner, b.getBottom());
                frame.addArc (b.getRight() - corner * 2.0f, b.getBottom() - corner * 2.0f, corner * 2.0f, corner * 2.0f, pi, pi * 0.5f);
                frame.lineTo (b.getRight(), b.getY() + corner);
                frame.addArc (b.getRight() - corner * 2.0f, b.getY(), corner * 2.0f, corner * 2.0f, pi * 0.5f, 0.0f);
                frame.lineTo (from + w, b.getY());
            }
            else frame.addRoundedRectangle (b, corner);
            g.setColour (shine);
            g.strokePath (frame, juce::PathStrokeType (1.0f), juce::AffineTransform::translation (0.7f, 0.9f));
            g.setColour (print.withAlpha (0.75f));
            g.strokePath (frame, juce::PathStrokeType (1.1f));
            if (named)
            {
                g.setColour (print);
                g.setFont (titleFont);
                g.drawText (s.title, Rectangle<float> (from, b.getY() - titleFont.getHeight() * 0.5f, w, titleFont.getHeight()), juce::Justification::centred, false);
            }
        }
        const auto nameFont = labelFont (P.text, true), figures = labelFont (juce::jlimit (7.0f, 11.0f, P.dialR * 0.24f), true);
        const auto& all = scopeShots();
        auto put = [&] (const scope::Shot& s, const ScopePanel::Item& i, int col)
        {
            const float to = i.radius / s.unit;
            const auto pic = resized (all, { s.x + col * s.w, s.y, s.w, s.h }, juce::roundToInt ((float) s.w * to * scale), juce::roundToInt ((float) s.h * to * scale));
            g.setOpacity (1.0f);
            g.drawImage (pic, Rectangle<float> ((float) s.w * to, (float) s.h * to).withPosition (i.at - Point<float> (s.cx, s.cy) * to));
        };
        for (auto& i : P.items)
        {
            if (i.what == ScopePanel::dial || i.what == ScopePanel::knob)
            {
                // its scale: marks, and figures where they can be read
                const bool large = i.what == ScopePanel::dial;
                const bool written = large && P.dialR > ScopePanel::figuresFrom && (i.id == ScopePanel::volts || i.id == ScopePanel::time);
                const int marks = large ? dialPlaces - 1 : 10;
                Path thin, thick;
                for (int k = 0; k <= marks; ++k)
                {
                    const float a = dialAngle ((float) k / (float) marks);
                    const auto d = Point<float> (std::cos (a), std::sin (a));
                    const bool major = large || k % 5 == 0;
                    (major ? thick : thin).addLineSegment ({ i.at + d * (i.radius * 1.07f), i.at + d * (i.radius * (major ? 1.19f : 1.15f)) }, 1.0f);
                    if (written)
                    {
                        const char* figure = i.id == ScopePanel::volts ? levelFigures[k] : hertzFigures[k];
                        const float out_ = k == marks ? 1.10f : 1.0f;                    // (the last one clear of the knob's shadow)
                        const float half = std::abs (d.x) * textWidth (figures, figure) * 0.5f + std::abs (d.y) * figures.getHeight() * 0.36f;
                        const auto c = i.at + d * (juce::jmax (i.radius * 1.19f + 1.8f + half, i.radius * 1.33f) * out_);
                        g.setColour (ink.withAlpha (0.92f));
                        g.setFont (figures);
                        g.drawText (figure, Rectangle<float> (40.0f, figures.getHeight()).withCentre (c), juce::Justification::centred, false);
                    }
                }
                g.setColour (ink.withAlpha (0.60f)); g.fillPath (thin);
                g.setColour (ink.withAlpha (0.95f)); g.fillPath (thick);
            }
            if (i.what == ScopePanel::dial || i.what == ScopePanel::knob) put (i.what == ScopePanel::dial ? scope::dial : scope::knob, i, 0);
            if (i.what == ScopePanel::screw) put (scope::screw, i, i.id % 3);
            if (i.what == ScopePanel::lever) put (scope::lever, i, i.id == ScopePanel::power ? 0 : 1);
            if (i.what == ScopePanel::lamp)  put (scope::lamp, i, i.id == ScopePanel::trig ? 0 : 2);
            if (i.what == ScopePanel::socket)
            {
                // the cable goes on, down and out of the picture
                const float to = i.radius / scope::socket.unit;
                const auto end = i.at + Point<float> (0.0f, ((float) scope::socket.h - scope::socket.cy) * to - 1.0f);
                Path cable;
                cable.startNewSubPath (end.translated (0.0f, -2.0f));
                cable.cubicTo (end.translated (0.0f, i.radius * 0.9f), Point<float> (end.x + i.radius * (i.id == ScopePanel::ch1 ? -0.7f : 0.5f), whole.getBottom() - i.radius * 0.4f), Point<float> (end.x + i.radius * (i.id == ScopePanel::ch1 ? -1.0f : 0.8f), whole.getBottom() + 3.0f));
                const float w = i.radius * 0.30f;
                g.setColour (juce::Colours::black.withAlpha (0.28f));
                g.strokePath (cable, juce::PathStrokeType (w * 1.25f), juce::AffineTransform::translation (w * 0.75f, w * 0.65f));
                g.setColour (Colour (0xff17181a)); g.strokePath (cable, juce::PathStrokeType (w));
                g.setColour (Colour (0xff4a4d52)); g.strokePath (cable, juce::PathStrokeType (w * 0.28f), juce::AffineTransform::translation (-w * 0.18f, 0.0f));
                put (i.id == ScopePanel::ch1 ? scope::socket : scope::socket2, i, 0);
            }
            // its name: whole, else short, else none
            if (*i.name != 0)
                sceneText (g, { i.name, i.brief }, Rectangle<float> (i.at.x - i.room * 0.5f, i.nameY, i.room, nameFont.getHeight()), nameFont, ink, juce::Justification::centred);
        }
        juce::ignoreUnused (panel);
    }

    void paintVectorScope (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto panel = t[Role::chassis], edge = t[Role::chassisEdge];
        const auto phos = t[Role::beam];
        const auto screen = t[Role::screen];

        // the screen on the left (or on top), the front panel beside it
        auto area = r;
        Rectangle<float> crt, front;
        if (bg) crt = r;
        else
        {
            const float w = r.getWidth(), h = r.getHeight();
            if (w > h * 2.4f)       front = area.removeFromRight (juce::jmin (w * 0.47f, h * 3.9f));         // a wide, low window
            else if (w > h * 1.25f) front = area.removeFromRight (juce::jmin (w * 0.39f, h * 0.66f));
            else                    front = area.removeFromBottom (juce::jmin (h * 0.42f, w * 0.95f));
            const float rim = juce::jlimit (6.0f, 14.0f, juce::jmin (w, h) * 0.028f);
            crt = area.reduced (rim);
        }
        const auto grat = crt.reduced (crt.getWidth() * 0.04f, crt.getHeight() * 0.05f);
        const bool havePanel = ! bg && ! front.isEmpty();
        const ScopePanel P (front);

        // everything that stands still - panel, bezel, tube, glow, graticule, knob faces, lamps (off), inputs -
        // made once per size and colours into an opaque picture at the target's pixels and copied in each frame
        // (drawn every frame these were most of this scene: strokes, rounded shapes, gradients, text)
        {
            const auto key = Baked::keyFor (st, r);
            const auto ckey = panel.interpolatedWith (edge, 0.5f).interpolatedWith (phos, 0.33f).interpolatedWith (screen, 0.25f)
                                   .interpolatedWith (t[Role::grid], 0.2f).interpolatedWith (t[Role::label], 0.17f);
            if (! st.scopeImg.isValid() || st.scopeFor != key || st.scopeC != ckey)
            {
                st.scopeFor = key;
                st.scopeC = ckey;
                st.scopeImg = juce::Image (juce::Image::RGB, juce::jmax (1, (int) key.getWidth()), juce::jmax (1, (int) key.getHeight()), true, juce::SoftwareImageType());
                const float scale = key.getWidth() / juce::jmax (1.0f, r.getWidth());
                if (! bg) brushedPanel (st.scopeImg, st.scopeImg.getBounds(), panel);
                Canvas sgCanvas (st.scopeImg); auto& sg = sgCanvas.g;
                Baked::prepare (sg, st, r, key, bg);
                if (! bg)
                {
                    // the frame round the tube: a moulded ring, dark, lit from above
                    const float rim = crt.getX() - r.getX();
                    sg.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.35f), 0.0f, crt.getY(), juce::Colours::white.withAlpha (0.55f), 0.0f, crt.getBottom() + rim * 0.75f, false));
                    sg.fillRoundedRectangle (crt.expanded (rim * 0.76f), 13.0f);
                    sg.setGradientFill (juce::ColourGradient (Colour (0xff4c5157), 0.0f, crt.getY() - rim * 0.65f, Colour (0xff17191c), 0.0f, crt.getBottom() + rim * 0.65f, false));
                    sg.fillRoundedRectangle (crt.expanded (rim * 0.62f), 12.0f);
                    sg.setGradientFill (juce::ColourGradient (Colour (0xff0b0c0e), 0.0f, crt.getY() - rim * 0.3f, Colour (0xff3a3e44), 0.0f, crt.getBottom() + rim * 0.3f, false));
                    sg.fillRoundedRectangle (crt.expanded (rim * 0.26f), 9.0f);
                }
                sg.setColour (screen);
                sg.fillRoundedRectangle (crt, bg ? 0.0f : 8.0f);
                {
                    // phosphor glow towards the middle of the tube
                    const float R = juce::jmax (crt.getWidth(), crt.getHeight()) * 0.6f;
                    sg.setGradientFill (juce::ColourGradient (phos.withAlpha (0.08f), crt.getCentre(), phos.withAlpha (0.0f), crt.getCentre().translated (R, 0.0f), true));
                    sg.fillRect (crt);
                }
                {
                    // graticule: 10 x 8 divisions, minor ticks on the centre lines
                    juce::Graphics::ScopedSaveState clip (sg);
                    sg.reduceClipRegion (crt.toNearestInt());
                    Path gp, minor;
                    for (int i = 0; i <= 10; ++i) { const float x = grat.getX() + grat.getWidth() * (float) i / 10.0f; gp.startNewSubPath (x, grat.getY()); gp.lineTo (x, grat.getBottom()); }
                    for (int j = 0; j <= 8; ++j)  { const float y = grat.getY() + grat.getHeight() * (float) j / 8.0f; gp.startNewSubPath (grat.getX(), y); gp.lineTo (grat.getRight(), y); }
                    for (int i = 0; i <= 50; ++i)
                    {
                        const float x = grat.getX() + grat.getWidth() * (float) i / 50.0f;
                        minor.startNewSubPath (x, grat.getCentreY() - 3.0f); minor.lineTo (x, grat.getCentreY() + 3.0f);
                    }
                    for (int j = 0; j <= 40; ++j)
                    {
                        const float y = grat.getY() + grat.getHeight() * (float) j / 40.0f;
                        minor.startNewSubPath (grat.getCentreX() - 3.0f, y); minor.lineTo (grat.getCentreX() + 3.0f, y);
                    }
                    sg.setColour (t[Role::grid].withAlpha (0.9f));
                    sg.strokePath (gp, juce::PathStrokeType (0.8f));
                    sg.strokePath (minor, juce::PathStrokeType (0.8f));
                }
                if (! bg)
                {
                    // the glass: darker under the upper edge, a window's light on it
                    juce::Graphics::ScopedSaveState clip (sg);
                    Path glass;
                    glass.addRoundedRectangle (crt, 8.0f);
                    sg.reduceClipRegion (glass);
                    sg.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.42f), 0.0f, crt.getY(), juce::Colours::transparentBlack, 0.0f, crt.getY() + juce::jmin (26.0f, crt.getHeight() * 0.14f), false));
                    sg.fillRect (crt);
                    Path shine;
                    const float a = juce::jmin (crt.getHeight() * 0.9f, crt.getWidth() * 0.45f);
                    shine.addQuadrilateral (crt.getX(), crt.getY(), crt.getX() + a, crt.getY(), crt.getX() + a * 0.42f, crt.getY() + a * 0.72f, crt.getX(), crt.getY() + a * 0.60f);
                    sg.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.075f), crt.getX(), crt.getY(), juce::Colours::white.withAlpha (0.0f), crt.getX() + a * 0.6f, crt.getY() + a * 0.7f, false));
                    sg.fillPath (shine);
                }
                st.scopePics.clear();
                if (havePanel)
                {
                    scopePanelStill (sg, front, r, P, t, scale);
                    // the parts that move, at this size: the knobs in every step of their turn, the lamps lit
                    const auto& all = scopeShots();
                    auto part = [&] (const scope::Shot& q, float R, int col, int row)
                    {
                        const float to = R / q.unit * scale;
                        auto pic = resized (all, { q.x + col * q.w, q.y + row * q.h, q.w, q.h }, juce::roundToInt ((float) q.w * to), juce::roundToInt ((float) q.h * to));
                        // (only the part itself: its shadow never moves, and lies on the panel already)
                        const juce::Image::BitmapData px (pic, juce::Image::BitmapData::readWrite);
                        const float k = 1.0f / (q.unit * to), down = &q == &scope::dial ? scope::dialFace * scope::tilt : (&q == &scope::knob ? scope::knobFace * scope::tilt : 0.0f), rim = &q == &scope::lamp ? 0.80f : 1.015f;
                        for (int y = 0; y < px.height; ++y)
                            for (int x = 0; x < px.width; ++x)
                            {
                                const float dx = ((float) x + 0.5f) * k - q.cx / q.unit, dy = ((float) y + 0.5f) * k - q.cy / q.unit;
                                if (dx * dx + dy * dy > rim * rim && dx * dx + (dy - down) * (dy - down) > 0.93f * 0.93f) reinterpret_cast<juce::PixelARGB*> (px.getPixelPointer (x, y))->setARGB (0, 0, 0, 0);
                            }
                        st.scopePics.push_back (std::move (pic));
                    };
                    for (int i = 0; i < scope::dialSteps; ++i) part (scope::dial, P.dialR, i % 5, i / 5);
                    for (int i = 0; i < scope::knobSteps; ++i) part (scope::knob, P.knobR, i, 0);
                    part (scope::lamp, P.small, 1, 0); part (scope::lamp, P.small, 3, 0);
                }
                st.scopeScale = scale;
            }
            showOpaque (g, st, st.scopeImg, r, key);
        }

        // what moves, inside the tube
        {
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (crt.toNearestInt());
        // the wireframe: one shape at a time, turning calmly.  Every motion is eased (quick up, slower down: raw levels made
        // it lurch); the size breathes with the level and jumps a little on the beat, the spin speeds up with the mids.  The
        // shape itself stays itself: only a slight ripple (pulled out far by the spectrum a cube looked dented); what a beat
        // does to it is thrown off as an echo.  Behind it lies the spectrum of the last seconds, ridge after ridge
        auto follow = [&] (float cur, float target, float upMs, float downMs) { return smooth (cur, target, st.dt, target > cur ? upMs : downMs); };
        const float lvl = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.level);
        st.wireSpeed  = follow (st.wireSpeed, 0.25f + 1.3f * in.mid, 250.0f, 700.0f);
        st.wireSize   = follow (st.wireSize, 0.22f + 0.11f * lvl, 70.0f, 300.0f);
        st.wireWobble = follow (st.wireWobble, 0.012f + 0.050f * juce::jlimit (0.0f, 1.0f, in.low), 60.0f, 260.0f);
        st.wireKick   = juce::jmax (in.silent ? 0.0f : in.beat, st.wireKick - st.dt * 3.0f);
        st.wireGlow   = juce::jmax (in.beat, st.wireGlow - st.dt * 2.5f);
        for (size_t b = 0; b < 24; ++b)
            st.wireBands[b] = follow (st.wireBands[b], in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.bands[b]), 60.0f, 220.0f);
        st.morph = std::fmod (st.morph + st.dt * 0.085f, (float) wireCount);                      // a new shape every ~12 s
        st.spin += st.dt * st.wireSpeed;
        // one shape turns into the next: every segment slides from where it is in this shape to where it is in
        // the next (over ~4 s, eased in and out), the whole swelling a little on the way
        const auto& shapes = morphShapes();
        const int sA = juce::jlimit (0, (int) wireCount - 1, (int) st.morph), sB = (sA + 1) % (int) wireCount;
        float mf = juce::jlimit (0.0f, 1.0f, (std::fmod (st.morph, 1.0f) - 0.78f) / 0.22f);
        mf = mf * mf * mf * (mf * (mf * 6.0f - 15.0f) + 10.0f);                  // smootherstep
        const float ax = st.spin * 0.55f, ay = st.spin, az = st.spin * 0.21f;
        const bool low_ = grat.getWidth() > grat.getHeight() * 2.2f, high_ = grat.getHeight() > grat.getWidth() * 1.2f;
        const float scale = juce::jmin (grat.getWidth(), grat.getHeight() * (low_ ? 1.42f : 1.10f)) * st.wireSize * (1.0f + 0.12f * st.wireKick * st.wireKick);
        const auto cc = Point<float> (grat.getCentreX(), grat.getY() + grat.getHeight() * (low_ ? 0.47f : (high_ ? 0.40f : 0.42f)));

        // the ridges: the spectrum now in front, what it was going away behind it, each hiding what lies further back
        {
            constexpr float every = 0.115f;
            for (st.ridgeStep += st.dt; st.ridgeStep >= every; st.ridgeStep -= every) { st.ridges.insert (st.ridges.begin(), st.wireBands); if (st.ridges.size() > 15) st.ridges.pop_back(); }
            const int rows = juce::jmin ((int) st.ridges.size(), low_ ? 9 : 14), points = juce::jlimit (36, 110, (int) (grat.getWidth() / 5.5f));
            const float nearRow = grat.getBottom() - grat.getHeight() * 0.045f, back = grat.getY() + grat.getHeight() * (low_ ? 0.36f : 0.54f), tall_ = grat.getHeight() * (low_ ? 0.46f : 0.27f);
            const auto ground = screen.interpolatedWith (phos, 0.045f);
            for (int k = rows; k >= 0; --k)
            {
                const auto& row = k == 0 ? st.wireBands : st.ridges[(size_t) (k - 1)];
                const float far = k == 0 ? 0.0f : juce::jlimit (0.0f, 1.0f, ((float) (k - 1) + st.ridgeStep / every) / (float) (low_ ? 9 : 14));
                const float persp = 1.0f / (1.0f + 1.7f * far), near_ = (persp - 1.0f / 2.7f) / (1.0f - 1.0f / 2.7f), y0 = back + (nearRow - back) * near_, half = grat.getWidth() * 0.5f * (0.52f + 0.48f * persp);
                Path ridge;
                for (int q = 0; q <= points; ++q)
                {
                    const float u = (float) q / (float) points, at = juce::jlimit (0.0f, 22.999f, u * 24.0f - 0.5f), f = at - std::floor (at), e = f * f * (3.0f - 2.0f * f);
                    const float v = row[(size_t) at] + (row[(size_t) at + 1] - row[(size_t) at]) * e, rim = juce::jmin (1.0f, juce::jmin (u, 1.0f - u) * 16.0f);
                    const Point<float> p (grat.getCentreX() + (2.0f * u - 1.0f) * half, y0 - tall_ * persp * rim * v * (0.35f + 0.65f * v));
                    if (q == 0) ridge.startNewSubPath (p); else ridge.lineTo (p);
                }
                {
                    Path body = ridge;
                    body.lineTo (grat.getCentreX() + half, y0 + 2.0f); body.lineTo (grat.getCentreX() - half, y0 + 2.0f); body.closeSubPath();
                    g.setColour (ground);
                    g.fillPath (body);
                }
                const float fresh = (1.0f - far) * (1.0f - far);
                if (k == 0) { g.setColour (phos.withAlpha (0.18f)); g.strokePath (ridge, juce::PathStrokeType (4.0f)); }
                g.setColour (phos.withAlpha (k == 0 ? 0.95f : 0.12f + 0.62f * fresh));
                g.strokePath (ridge, juce::PathStrokeType (k == 0 ? 1.5f : 1.0f));
            }
        }
        auto project = [&] (r3d::V3 v, float grow)
        {
            // a ripple round the shape and the spectrum pulling each vertex out along its direction: both depend
            // on the vertex alone (not on the edge being drawn), so the shape always stays whole
            const float azim = std::atan2 (v.z, v.x);
            const float ripple = std::sin (3.0f * azim + 2.0f * v.y + st.spin * 1.7f);
            const float u = (azim / pi + 1.0f) * 0.5f;                              // 0..1 around the vertical axis
            const float bandPos = juce::jlimit (0.0f, 22.999f, (0.5f + 0.5f * v.y) * 11.0f + u * 12.0f);
            const int bi = (int) bandPos;
            const float band = st.wireBands[(size_t) bi] + (st.wireBands[(size_t) bi + 1] - st.wireBands[(size_t) bi]) * (bandPos - (float) bi);
            v = v * (grow * (1.0f + st.wireWobble * ripple + 0.05f * band));
            v = v.rotatedX (ax).rotatedY (ay).rotatedZ (az);
            const float persp = 1.0f / (1.0f + v.z * 0.32f);
            return std::pair (Point<float> (cc.x + v.x * scale * persp, cc.y - v.y * scale * persp), v.z);
        };
        Path wire;
        std::array<Path, 3> deep;                  // the same lines by how far away they are: the far side dimmer
        {
            const auto& A = shapes[(size_t) sA];
            const auto& B = shapes[(size_t) sB];
            const auto& mp = morphPairs()[(size_t) sA];
            const float swell = 1.0f + 0.1f * std::sin (pi * mf);
            for (size_t i = 0; i < A.size() && i < mp.target.size(); ++i)
            {
                const auto& b = B[(size_t) mp.target[i]];
                const auto b0 = mp.flip[i] ? b.second : b.first, b1 = mp.flip[i] ? b.first : b.second;
                const auto [p0, z0] = project (mf <= 0.0f ? A[i].first  : A[i].first  + (b0 - A[i].first)  * mf, swell);
                const auto [p1, z1] = project (mf <= 0.0f ? A[i].second : A[i].second + (b1 - A[i].second) * mf, swell);
                wire.startNewSubPath (p0); wire.lineTo (p1);
                auto& at = deep[(size_t) juce::jlimit (0, 2, (int) ((z0 + z1) * 0.5f * 1.6f + 1.5f))];          // (0 the nearest)
                at.startNewSubPath (p0); at.lineTo (p1);
            }
        }

        // what a beat throws off: the figure again, larger and fainter
        const bool struck = ! in.silent && in.beat > 0.75f && st.scopeBeat <= 0.75f;
        st.scopeBeat = in.beat;
        for (auto& e : st.echoes) e += st.dt * 1.7f;
        if (struck) *std::max_element (st.echoes.begin(), st.echoes.end()) = 0.0f;
        for (float e : st.echoes)
        {
            if (e >= 1.0f) continue;
            const float size = 1.0f + 0.95f * (1.0f - (1.0f - e) * (1.0f - e));
            g.setColour (phos.withAlpha (0.34f * (1.0f - e) * (1.0f - e)));
            g.strokePath (wire, juce::PathStrokeType (1.0f / size), juce::AffineTransform::scale (size, size, cc.x, cc.y));
        }
        // afterglow: the last frames' traces fade like phosphor
        st.trails.insert (st.trails.begin(), wire);
        if (st.trails.size() > 3) st.trails.resize (3);
        for (size_t i = st.trails.size(); i-- > 1;)
        {
            g.setColour (phos.withAlpha (0.16f * (1.0f - (float) i / 3.0f) * t.persistence));
            g.strokePath (st.trails[i], juce::PathStrokeType (1.2f));
        }
        const auto bright = phos.interpolatedWith (juce::Colours::white, 0.30f + 0.20f * st.wireGlow);
        g.setColour (phos.withAlpha ((0.12f + 0.1f * st.wireGlow) * (0.4f + t.glow)));
        g.strokePath (deep[0], juce::PathStrokeType (5.0f));
        for (size_t k = 3; k-- > 0;)
        {
            g.setColour (bright.withAlpha (k == 0 ? 1.0f : (k == 1 ? 0.66f : 0.30f)));
            g.strokePath (deep[k], juce::PathStrokeType (k == 0 ? 1.6f : 1.1f));
        }
        if (! bg)          // what it is, as such a tube would write it
            sceneText (g, { wireNames[mf > 0.5f ? sB : sA] }, grat.reduced (6.0f, 4.0f).removeFromTop (14.0f), labelFont (juce::jlimit (8.5f, 11.5f, grat.getHeight() * 0.035f)), phos.withAlpha (0.75f), juce::Justification::topRight);
                }
        if (! havePanel) return;

        // the knobs turn with the music, the lamps light
        st.knobs[0] = smooth (st.knobs[0], 0.3f + 0.6f * in.level, st.dt, 200.0f);   // intensity
        st.knobs[1] = smooth (st.knobs[1], 0.2f + 0.7f * in.high, st.dt, 160.0f);    // focus
        st.scopeLoudest.follow (in, st.dt);
        st.dialShown[0] = smooth (st.dialShown[0], onDial (in.silent ? -40.0f : juce::jmax (in.vuL, in.vuR), levelMarks, false), st.dt, 70.0f);
        st.dialShown[1] = smooth (st.dialShown[1], onDial (in.silent || st.scopeLoudest.band < 0 ? 0.0f : st.scopeLoudest.hz, hertzMarks, true), st.dt, 130.0f);
        st.knobs[4] = smooth (st.knobs[4], 0.5f + 0.4f * in.balance, st.dt, 300.0f); // position
        st.knobs[5] = smooth (st.knobs[5], 0.2f + 0.7f * in.beat, st.dt, 80.0f);     // trigger level
        const float scale = st.scopeScale;
        if (st.scopePics.size() < (size_t) (scope::dialSteps + scope::knobSteps + 2)) return;
        for (const auto& i : P.items)
        {
            if (i.what == ScopePanel::dial || i.what == ScopePanel::knob)
            {
                const bool large = i.what == ScopePanel::dial;
                const float v = large ? st.dialShown[i.id == ScopePanel::volts ? 0 : 1] : juce::jlimit (0.0f, 1.0f, st.knobs[(size_t) i.id]);
                const float a = dialAngle (v), period = 2.0f * pi / (large ? 10.0f : 16.0f), turn = (a - pi * 0.75f) / period;
                const int steps = large ? scope::dialSteps : scope::knobSteps, step = (int) ((turn - std::floor (turn)) * (float) steps) % steps;
                const auto& q = large ? scope::dial : scope::knob;
                const float to = i.radius / q.unit;
                stamp (g, st, st.scopePics[(size_t) ((large ? 0 : scope::dialSteps) + step)], i.at - Point<float> (q.cx, q.cy) * to, scale);
                // its mark, on the front that stands out of the panel
                const auto face = i.at.translated (0.0f, (large ? scope::dialFace : scope::knobFace) * scope::tilt * i.radius), d = Point<float> (std::cos (a), std::sin (a));
                const float w = juce::jmax (1.2f, i.radius * (large ? 0.075f : 0.10f));
                g.setColour (juce::Colours::white.withAlpha (0.95f));
                g.drawLine ({ face + d * (i.radius * (large ? 0.68f : 0.58f)), face + d * (i.radius * (large ? 0.86f : 0.73f)) }, w);
                if (! large) { g.setColour (Colour (0xff1b1d20)); g.drawLine ({ face + d * (i.radius * 0.14f), face + d * (i.radius * 0.54f) }, w * 0.8f); }
            }
            else if (i.what == ScopePanel::lamp)
            {
                const bool green = i.id == ScopePanel::trig;
                const float on = green ? (in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, (in.beat - 0.15f) * 2.0f)) : (in.silent ? 0.0f : 1.0f);
                if (on < 0.05f) continue;
                const auto& q = scope::lamp;
                const auto& pic = st.scopePics[(size_t) (scope::dialSteps + scope::knobSteps + (green ? 0 : 1))];
                const float to = i.radius / q.unit;
                g.setOpacity (on);
                g.drawImage (pic, Rectangle<float> ((float) pic.getWidth(), (float) pic.getHeight()) .withSizeKeepingCentre ((float) q.w * to, (float) q.h * to).withPosition (i.at - Point<float> (q.cx, q.cy) * to));
                g.setOpacity (1.0f);
                softGlow (g, st, i.at, i.radius * 2.1f, (green ? Colour (0xff4dff7a) : Colour (0xffffc040)).withAlpha (0.34f * on));
            }
        }
    }

    //==========================================================================
    //  9  MARS (Rust): everything here is rust.  A small rover crosses the
    //  plain at the end of the day; the giants on the horizon are the spectrum,
    //  and a little helicopter hovers over the loudest one and says which
    //  frequency that is.  Rover, stones and giants are pictures taken of 3D
    //  models (MarsPictures.h); the ground moves under it all in perspective.
    //==========================================================================
    /** Unevenness that repeats every 256 points, 0..1: for materials that are worked out pixel by pixel. */
    float rough (float x, float y)
    {
        static const auto table = []
        {
            std::vector<float> all (256 * 256);
            for (int y0 = 0; y0 < 256; ++y0)
                for (int x0 = 0; x0 < 256; ++x0)
                {
                    float sum = 0.0f, part = 0.5f;
                    for (int cells = 8; cells <= 128; cells *= 2, part *= 0.5f)
                    {
                        const float u = (float) (x0 * cells) / 256.0f, v = (float) (y0 * cells) / 256.0f;
                        const int i = (int) u, j = (int) v;
                        float a = u - (float) i, b = v - (float) j;
                        a = a * a * (3.0f - 2.0f * a); b = b * b * (3.0f - 2.0f * b);
                        auto at = [cells] (int k, int l) { return hash ((k % cells) * 7919 + (l % cells) * 104729 + cells); };
                        sum += part * ((at (i, j) * (1.0f - a) + at (i + 1, j) * a) * (1.0f - b) + (at (i, j + 1) * (1.0f - a) + at (i + 1, j + 1) * a) * b);
                    }
                    all[(size_t) (y0 * 256 + x0)] = sum / 0.96875f;
                }
            return all;
        }();
        const float fx = std::floor (x), fy = std::floor (y), a = x - fx, b = y - fy;
        const int i = (int) fx & 255, j = (int) fy & 255, i1 = (i + 1) & 255, j1 = (j + 1) & 255;
        const auto at = [] (int k, int l) { return table[(size_t) (l * 256 + k)]; };
        return (at (i, j) * (1.0f - a) + at (i1, j) * a) * (1.0f - b) + (at (i, j1) * (1.0f - a) + at (i1, j1) * a) * b;
    }

    /** A lamp's beam in dusty air, from `from` (half as wide as `w0`) to `to` (`w1`): brightest in its middle and near the
        lamp, with the dust that drifts through it. */
    void lightBeam (juce::Graphics& g, State& st, Point<float> from, Point<float> to, float w0, float w1, Colour col, float drift)
    {
        const auto way = to - from;
        const float len = way.getDistanceFromOrigin();
        if (len < 2.0f || col.getAlpha() == 0) return;
        const auto& X = st.targetXf;
        const auto format = st.target != nullptr ? st.target->getFormat() : juce::Image::UnknownFormat;
        if ((format != juce::Image::RGB && format != juce::Image::ARGB) || std::abs (X.mat01) > 1.0e-4f || std::abs (X.mat10) > 1.0e-4f)
        {
            const Point<float> n (-way.y / len, way.x / len);
            Path p;
            p.startNewSubPath (from + n * w0); p.lineTo (to + n * w1); p.lineTo (to - n * w1); p.lineTo (from - n * w0); p.closeSubPath();
            g.setGradientFill (juce::ColourGradient (col, from, col.withMultipliedAlpha (0.45f), to, false));
            g.fillPath (p);
            return;
        }
        const float k = std::abs (X.mat00);
        const auto a = from.transformedBy (X), u = way / len;
        const float L_ = len * k, wa = w0 * k, wb = w1 * k, wide = juce::jmax (wa, wb);
        const auto box = Rectangle<float> (a, a + u * L_).expanded (wide + 1.0f).getSmallestIntegerContainer().getIntersection (st.target->getBounds());
        if (box.isEmpty()) return;
        juce::Image::BitmapData d (*st.target, box.getX(), box.getY(), box.getWidth(), box.getHeight(), juce::Image::BitmapData::readWrite);
        const int cr = col.getRed(), cg = col.getGreen(), cb = col.getBlue();
        const float strong = col.getFloatAlpha() * 256.0f;
        auto rows = [&]<typename Pixel> (Pixel*)
        {
            for (int y = 0; y < box.getHeight(); ++y)
            {
                auto* px = reinterpret_cast<Pixel*> (d.getLinePointer (y));
                for (int x = 0; x < box.getWidth(); ++x)
                {
                    const float dx = (float) (box.getX() + x) + 0.5f - a.x, dy = (float) (box.getY() + y) + 0.5f - a.y;
                    const float s = (dx * u.x + dy * u.y) / L_;
                    if (s <= 0.0f || s >= 1.0f) continue;
                    const float across = (dx * u.y - dy * u.x) / (wa + (wb - wa) * s), q = 1.0f - across * across;
                    if (q <= 0.0f) continue;
                    const float dust = 0.72f + 0.56f * rough ((across * 5.0f + s * 9.0f) * 3.0f + drift * 3.0f, s * 34.0f - drift * 11.0f);
                    const int m = (int) (strong * q * q * (1.0f - 0.55f * s) * dust * juce::jmin (1.0f, (1.0f - s) * 9.0f));
                    if (m <= 0) continue;
                    auto& o = px[x];
                    const int r_ = o.getRed(), g_ = o.getGreen(), b_ = o.getBlue();
                    o.setARGB (255, (uint8_t) (r_ + (((cr - r_) * m) >> 8)), (uint8_t) (g_ + (((cg - g_) * m) >> 8)), (uint8_t) (b_ + (((cb - b_) * m) >> 8)));
                }
            }
        };
        if (format == juce::Image::RGB) rows ((juce::PixelRGB*) nullptr); else rows ((juce::PixelARGB*) nullptr);
    }

    /** The pictures of the rover and the rest, as they lie in the program. */
    const juce::Image& marsShots()
    {
        static const juce::Image all = []
        {
            juce::MemoryInputStream in (SuiteAssets::mars_webp, (size_t) SuiteAssets::mars_webpSize, false);
            juce::WebPImageFormat webp;
            auto img = webp.decodeImage (in);
            if (! img.isValid() || img.getWidth() != mars::width || img.getHeight() != mars::height) return juce::Image (juce::Image::ARGB, mars::width, mars::height, true, juce::SoftwareImageType());
            img = juce::SoftwareImageType().convert (img.convertedToFormat (juce::Image::ARGB));
            // a giant's skull shows how loud its band is: its top is brought to the same row in every picture
            img.duplicateIfShared();
            const juce::Image::BitmapData px (img, juce::Image::BitmapData::readWrite);
            const auto& s = mars::giant;
            const int row = juce::roundToInt (s.top * mars::giantStep), middle = juce::roundToInt (-s.left * mars::giantStep);
            for (int k = 0; k < mars::giants * mars::looks; ++k)
            {
                const int x = s.x + (k % mars::looksInRow) * s.w, y = s.y + (k / mars::looksInRow) * s.h;
                auto solid = [&] (int j) { int n = 0; for (int i = middle - 12; i < middle + 12; ++i) n += reinterpret_cast<const juce::PixelARGB*> (px.getPixelPointer (x + i, y + j))->getAlpha() > 128 ? 1 : 0; return n >= 12; };
                int top = 0;
                while (top < s.h && ! solid (top)) ++top;
                const int off = juce::jlimit (-20, 20, top - row), bytes = s.w * px.pixelStride;
                for (int i = 0; i < s.h; ++i)
                {
                    const int j = off > 0 ? i : s.h - 1 - i, from = j + off;
                    if (from >= 0 && from < s.h) std::memmove (px.getPixelPointer (x, y + j), px.getPixelPointer (x, y + from), (size_t) bytes);
                    else                         std::memset (px.getPixelPointer (x, y + j), 0, (size_t) bytes);
                }
            }
            return img;
        }();
        return all;
    }

    /** Who stands where on the horizon.  (Every other one further away: each head is only ever seen near or far.) */
    constexpr std::array<int, 24> marsGiants { 0, 1, 4, 5, 2, 3, 0, 5, 2, 1, 4, 3, 0, 1, 2, 3, 4, 5, 2, 3, 0, 5, 4, 1 };

    /** Where things are on Mars, for the processor and for the graphics card. */
    struct MarsLook
    {
        float top = 0;
        float horizon = 0, rise = 0, ground = 0;        // rows: the horizon, the highest a giant's skull gets above it, where the rover's origin stands
        float metre = 0;                                // of the scene, where the rover is
        float roverX = 0, left = 0, step = 0;           // the giants: where the first one's place begins, from one to the next
        float giant = 0;                                // ...and what one of their own units is: a step, or less in a low window, where their heads would hide how long their necks are
        bool strip = false, tall = false, small = false;
        Point<float> sun;                               // where it stands, and how large everything in the sky is
        Point<float> gate;                              // the portal of the graphics card's version: its middle...
        float reach = 0;                                // ...and how far it may reach
        float keeper() const        { return reach / 0.55f; }                  // what one of the units is of those who hold it
        float unit = 0;
        float droneSize (bool card) const { return metre * (card && strip ? 0.45f : 0.62f); }         // the helicopter, from its feet to its rotors (in a strip it would hide the portal)
        float eyeHeight() const     { return (ground - horizon) / metre; }
        float focal() const         { return metre * mars::eyeAway; }
        Point<float> at (float x, float y, float z) const           // a place on the rover
        {
            const auto p = mars::seen (x, y, z);
            return { roverX + p.x * metre, ground - p.y * metre };
        }
        Point<float> onGround (float x, float z) const              // a place on the plain: metres to the right of the rover, and away from us
        {
            const float k = mars::eyeAway / juce::jmax (0.5f, mars::eyeAway + z);
            return { roverX + x * metre * k, horizon + (ground - horizon) * k };
        }
        /** A place on the ground along the rover's way.  Near it, seen as the rover is, whose picture was taken from one height
            (the wheels stood up to 19 points over the stones that they climb); further on as the plain is. */
        Point<float> onTrack (float ahead, float beside) const
        {
            const float c = std::cos (mars::heading), s = std::sin (mars::heading), far = juce::jlimit (0.0f, 1.0f, (std::abs (ahead) - 1.3f) / 2.4f);
            const auto plain = onGround (c * ahead + s * beside, c * beside - s * ahead);
            return far >= 1.0f ? plain : at (ahead, 0.0f, beside) + (plain - at (ahead, 0.0f, beside)) * (far * far * (3.0f - 2.0f * far));
        }
    };
    MarsLook marsLook (Rectangle<float> r, bool bg)
    {
        MarsLook L;
        const float W = r.getWidth(), H = r.getHeight();
        L.strip = W > H * 2.4f; L.tall = H > W * 1.25f; L.small = H < 100.0f || W < 240.0f;
        L.horizon = r.getY() + std::round (H * (L.strip ? 0.66f : (L.tall ? 0.56f : 0.55f)));
        L.top = r.getY();
        L.rise = H * (L.strip ? 0.45f : (L.tall ? 0.34f : 0.39f));
        L.ground = r.getY() + H * (L.strip || ! L.tall ? 0.93f : 0.90f);
        L.metre = L.strip ? juce::jmin (H * 0.295f, W * 0.052f) : juce::jmin (H * 0.166f, W * 0.275f);
        if (bg) { L.metre *= 0.85f; L.ground = r.getY() + H * 0.95f; }
        L.roverX = r.getX() + W * (L.strip ? 0.30f : (L.tall ? 0.46f : 0.56f));
        L.step = W * 0.95f / 24.0f;
        L.left = r.getX() + W * 0.025f;
        if (L.strip && ! bg)
        {
            // a low window: the rover would stand before the giants, and hide how high they are.  It has the left end to itself
            L.roverX = r.getX() + L.metre * 1.70f + W * 0.008f;
            L.left = L.roverX + L.metre * 1.75f;
            L.step = (r.getX() + W * 0.985f - L.left) / 24.0f;
        }
        L.giant = juce::jmin (L.step, L.rise * 0.46f);
        {
            const float sky = L.horizon - r.getY(), first = L.strip ? L.left : r.getX(), middle = L.strip ? L.left + 12.0f * L.step : r.getX() + W * 0.5f, side = juce::jmin (middle - first, r.getRight() - middle);
            const float U = juce::jmin (sky * (L.strip ? 0.78f : 0.72f), side / 1.42f);           // (room for their shoulders, also when they lean back: the lamps are there)
            L.reach = U * 0.55f;
            L.gate = { middle, L.horizon - 0.60f * U };
        }
        L.unit = juce::jmin (W, H * 1.6f) * 0.62f;
        L.sun = { L.strip && ! bg ? L.left + L.step * 0.6f : r.getX() + W * (L.strip ? 0.10f : (L.tall ? 0.24f : 0.21f)), L.horizon - juce::jmin (L.unit * (L.strip ? 0.40f : 0.50f), (L.horizon - r.getY()) * 0.62f) };
        return L;
    }

    // the light of the day's end: what is far away turns into it
    const Colour marsHaze (0xffc98a5e), marsNight (0xff2c2230);

    /** Its ground from above, five metres that repeat, lit from the left: ripples of sand, pebbles; with smaller copies. */
    struct MarsGround
    {
        static constexpr int size = 512, levels = 8;                    // (level 0 is twice as fine, for large windows)
        static constexpr float metres = 5.12f;
        std::array<std::vector<std::array<uint8_t, 4>>, (size_t) levels> level;
        MarsGround()
        {
            std::vector<float> h ((size_t) (size * size)), stony ((size_t) (size * size), 0.0f);
            auto at = [] (int x, int y) { return (size_t) (((y & (size - 1)) * size) + (x & (size - 1))); };
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float) x * 0.5f, v = (float) y * 0.5f;             // (rough() repeats every 256)
                    const float bend = rough (u, v) * 1.4f + rough (u * 3.0f + 40.0f, v * 3.0f) * 0.30f;
                    // ripples across the wind, sharper on one side; in places the sand is flat
                    const float ph = (float) (x * 14 + y * 5) / (float) size + bend * 2.6f, f = ph - std::floor (ph), wave = f < 0.68f ? f / 0.68f : (1.0f - f) / 0.32f;
                    const float where = juce::jlimit (0.0f, 1.0f, (rough (u + 90.0f, v + 20.0f) - 0.40f) * 5.0f);
                    h[at (x, y)] = wave * wave * 2.6f * where + rough (u * 2.0f, v * 2.0f) * 4.5f + rough (u * 6.0f, v * 6.0f) * 1.7f;
                }
            juce::Random rng (77);
            for (int i = 0; i < 620; ++i)
            {
                const float R = 1.3f + 7.0f * std::pow (rng.nextFloat(), 6.0f);
                const int cx = rng.nextInt (size), cy = rng.nextInt (size), n = (int) std::ceil (R);
                const float flat = 0.75f + 0.5f * rng.nextFloat();
                for (int y = -n; y <= n; ++y)
                    for (int x = -n; x <= n; ++x)
                        if (const float q = 1.0f - ((float) (x * x) * flat + (float) (y * y) / flat) / (R * R); q > 0.0f)
                        {
                            h[at (cx + x, cy + y)] += std::sqrt (q) * R * 1.1f;
                            stony[at (cx + x, cy + y)] = 0.55f + 0.45f * hash (i * 7 + 3);
                        }
            }
            level[1].resize ((size_t) (size * size));
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const float dx = h[at (x + 1, y)] - h[at (x - 1, y)], dy = h[at (x, y + 1)] - h[at (x, y - 1)];
                    float light = 0.80f + 0.21f * dx - 0.10f * dy;
                    float shade = 0.0f;                                                 // of what stands to the left
                    for (int k = 2; k <= 14; k += 2) shade = juce::jmax (shade, (h[at (x - k, y - k / 3)] - h[at (x, y)] - (float) k * 0.42f) * 0.30f);
                    light = juce::jlimit (0.42f, 1.38f, light) * (1.0f - 0.42f * juce::jlimit (0.0f, 1.0f, shade));
                    const float tone = rough ((float) x * 0.5f + 150.0f, (float) y * 0.5f + 60.0f), grain = 0.90f + 0.20f * hash (x * 3 + y * 1511);
                    const float k = stony[at (x, y)];
                    const float base[3] = { 176.0f + 26.0f * tone, 96.0f + 24.0f * tone, 56.0f + 18.0f * tone }, rock[3] = { 122.0f * k + 14.0f, 70.0f * k + 8.0f, 48.0f * k + 8.0f };
                    for (size_t c = 0; c < 3; ++c) level[1][at (x, y)][c] = (uint8_t) juce::jlimit (0.0f, 255.0f, (k > 0.0f ? rock[c] * 1.25f : base[c]) * light * grain);
                }
            level[0].resize ((size_t) (size * size * 4));
            for (int y = 0; y < size * 2; ++y)
                for (int x = 0; x < size * 2; ++x)
                {
                    // between four of them, nearer to one; and a grain of its own
                    const int x0 = (x - 1) >> 1, y0 = (y - 1) >> 1, wx = (x & 1) != 0 ? 1 : 3, wy = (y & 1) != 0 ? 1 : 3;
                    const float grain = 0.95f + 0.10f * hash (x * 7 + y * 3089);
                    for (size_t c = 0; c < 3; ++c)
                    {
                        const int v = (level[1][at (x0, y0)][c] * (4 - wx) + level[1][at (x0 + 1, y0)][c] * wx) * (4 - wy) + (level[1][at (x0, y0 + 1)][c] * (4 - wx) + level[1][at (x0 + 1, y0 + 1)][c] * wx) * wy;
                        level[0][(size_t) (y * size * 2 + x)][c] = (uint8_t) juce::jlimit (0.0f, 255.0f, (float) v / 16.0f * grain);
                    }
                }
            for (int l = 2; l < levels; ++l)
            {
                const int n = (size * 2) >> l, m = n * 2;
                level[(size_t) l].resize ((size_t) (n * n));
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x)
                        for (size_t c = 0; c < 3; ++c)
                        {
                            const auto& up = level[(size_t) (l - 1)];
                            level[(size_t) l][(size_t) (y * n + x)][c] = (uint8_t) ((up[(size_t) (2 * y * m + 2 * x)][c] + up[(size_t) (2 * y * m + 2 * x + 1)][c] + up[(size_t) ((2 * y + 1) * m + 2 * x)][c] + up[(size_t) ((2 * y + 1) * m + 2 * x + 1)][c] + 2) / 4);
                        }
            }
        }
    };

    /** The plain, row by row in perspective, into `into`: `from` its rows from the horizon down, in the scene's units. */
    void marsPlain (juce::Image& into, Rectangle<float> r, const MarsLook& L, const State& st, float light, float night)
    {
        static const MarsGround ground;
        const juce::Image::BitmapData d (into, juce::Image::BitmapData::writeOnly);
        const int W = d.width, rows = d.height;
        const float sx = r.getWidth() / (float) W, sy = r.getHeight() / (float) rows, eye = L.eyeHeight(), f = L.focal();
        const double perMetre = (double) MarsGround::size / (double) MarsGround::metres;
        const auto far = marsHaze.interpolatedWith (marsNight, night);
        const float day = juce::jmap (night, 0.86f + 0.20f * light, 0.0f), dim[3] = { day + 0.22f * night, day + 0.27f * night, day + 0.46f * night };
        draw::byRows (W, rows, st.helper, [&] (int first, int last)
        {
            std::vector<int> patches ((size_t) (W / 16 + 3));
            for (int y = first; y < last; ++y)
            {
                const float down = juce::jmax (0.2f, ((float) y + 0.5f) * sy), z = juce::jmin (900.0f, f * eye / down), across = z / f * sx;          // metres away, metres a point
                const double x0 = (double) ((r.getX() + 0.5f * sx - L.roverX) * z / f) + st.mars.goneX, z0 = (double) (z - mars::eyeAway) + st.mars.goneZ;
                const float texels = across * (float) perMetre, deep = z / juce::jmax (1.0f, down) * sy * (float) perMetre;
                const int l = juce::jlimit (0, MarsGround::levels - 1, 1 + (int) std::floor (std::log2 (juce::jmax (0.30f, juce::jmax (texels, deep * 0.62f))) + 0.50f)), n = (MarsGround::size * 2) >> l;
                const double per = perMetre * 2.0 / (double) (1 << l);
                auto wrapped = [n] (double v) { v = std::fmod (v, (double) n); return (juce::uint32) ((v < 0.0 ? v + (double) n : v) * 65536.0); };
                juce::uint32 u = wrapped (x0 * per);
                const auto du = (juce::uint32) ((double) across * per * 65536.0), v = wrapped (z0 * per), mask = (juce::uint32) n - 1u;
                const auto* tex = ground.level[(size_t) l].data();
                const auto* line = tex + ((v >> 16) & mask) * (juce::uint32) n;
                // wide patches of darker and lighter sand, so that the five metres do not show (gone where they would lie closer
                // than they are looked up: there they only flickered)
                const float shows = juce::jlimit (0.0f, 1.0f, 2.0f - across * 16.0f);
                if (shows <= 0.0f) std::fill (patches.begin(), patches.end(), 256);
                else
                {
                    const size_t every = across * 32.0f < 0.8f ? 2 : 1;
                    const float wx = std::fmod ((float) x0, 2560.0f), wz = std::fmod ((float) z0, 2560.0f) * 0.9f;
                    for (size_t k = 0; k < patches.size() + every - 1; k += every)
                    {
                        const int here = juce::roundToInt (256.0f * (1.0f + shows * (juce::jlimit (0.62f, 1.22f, 0.62f + 0.76f * rough ((wx + (float) k * 16.0f * across) * 0.9f, wz)) - 1.0f)));
                        if (k < patches.size()) patches[k] = here;
                        if (every == 2 && k > 0) patches[k - 1] = (patches[k - 2] + here) / 2;
                    }
                }
                const float hazy = 1.0f - std::exp (-juce::jmax (0.0f, z - 6.0f) * 0.026f);
                const int keep = juce::roundToInt (256.0f * (1.0f - hazy));
                const int kr = juce::roundToInt ((float) keep * dim[0]), kg = juce::roundToInt ((float) keep * dim[1]), kb = juce::roundToInt ((float) keep * dim[2]);
                const int ar = juce::roundToInt ((float) far.getRed() * hazy * 256.0f), ag = juce::roundToInt ((float) far.getGreen() * hazy * 256.0f), ab = juce::roundToInt ((float) far.getBlue() * hazy * 256.0f);
                auto* o = reinterpret_cast<juce::PixelRGB*> (d.getLinePointer (y));
                const bool near_ = texels < 0.30f;                    // (the grains would show as squares: between four of them)
                const auto* line2 = tex + (((v >> 16) + 1u) & mask) * (juce::uint32) n;
                const int fv = (int) ((v >> 8) & 255u);
                auto word = [] (const std::array<uint8_t, 4>& t) { juce::uint32 v; std::memcpy (&v, t.data(), 4); return v; };
                constexpr juce::uint32 lanes = 0x00ff00ffu;
                for (int x = 0, k = 0; x < W; ++k)
                {
                    // (how light each colour is here, and how much more a point further on: sixteen points between two patches)
                    const int a = patches[(size_t) k], b = patches[(size_t) k + 1], end = juce::jmin (W, x + 16);
                    int fr = a * kr, fg = a * kg, fb = a * kb;
                    const int dr = (b - a) * kr >> 4, dg = (b - a) * kg >> 4, db = (b - a) * kb >> 4;
                    for (; x < end; ++x, u += du, fr += dr, fg += dg, fb += db)
                    {
                        juce::uint32 c02, c1;                                   // red and blue; green
                        if (near_)
                        {
                            const auto i0 = (u >> 16) & mask, i1 = (i0 + 1u) & mask;
                            const auto fu = (u >> 8) & 255u, w11 = fu * (juce::uint32) fv >> 8, w10 = fu - w11, w01 = (juce::uint32) fv - w11, w00 = 256u - fu - w01;
                            const auto t00 = word (line[i0]), t10 = word (line[i1]), t01 = word (line2[i0]), t11 = word (line2[i1]);
                            c02 = (((t00 & lanes) * w00 + (t10 & lanes) * w10 + (t01 & lanes) * w01 + (t11 & lanes) * w11) >> 8) & lanes;
                            c1 = (((t00 >> 8) & 255u) * w00 + ((t10 >> 8) & 255u) * w10 + ((t01 >> 8) & 255u) * w01 + ((t11 >> 8) & 255u) * w11) >> 8;
                        }
                        else { const auto t = word (line[(u >> 16) & mask]); c02 = t & lanes; c1 = (t >> 8) & 255u; }
                        o[x].setARGB (255, (uint8_t) juce::jmin (255, ((int) (c02 & 255u) * (fr >> 8) + ar) >> 8), (uint8_t) juce::jmin (255, ((int) c1 * (fg >> 8) + ag) >> 8), (uint8_t) juce::jmin (255, ((int) (c02 >> 16) * (fb >> 8) + ab) >> 8));
                    }
                }
            }
        });
    }

    /** The sky down to the horizon and the hills on it: at the end of the day (blue only around the sun), and by night. */
    juce::Image marsSky (int w, int h, float unit, Point<float> sun, bool night, const Theme& t)
    {
        juce::Image img (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        const juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
        const float U = unit;
        struct Tone { float r, g, b; };
        auto mix = [] (Tone a, Tone b, float k) { k = juce::jlimit (0.0f, 1.0f, k); return Tone { a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k }; };
        const auto alt = t[Role::beamAlt];
        const Tone blue { 0.55f * 200.0f + 0.45f * (float) alt.getRed(), 0.55f * 226.0f + 0.45f * (float) alt.getGreen(), 0.55f * 240.0f + 0.45f * (float) alt.getBlue() };
        struct Glow { float wide, wider, core, blue; };
        std::array<Glow, 1025> glows;                                   // by how far from the sun, up to four units
        for (size_t i = 0; i < glows.size(); ++i) { const float q = (float) i / 256.0f; glows[i] = { std::exp (-q * 4.6f), std::exp (-q * 1.5f), std::exp (-q * 26.0f), std::exp (-q * 2.6f) }; }
        std::vector<float> hill1 ((size_t) w), hill2 ((size_t) w);
        for (int x = 0; x < w; ++x)
        {
            const float u = (float) x / U;
            // far away: low hills, one of them the rim of a crater; nearer: a broken ridge
            auto ridge = [] (float v, float seed) { return rough (v * 5.0f + seed, seed) * 0.62f + rough (v * 17.0f + seed, seed * 2.0f) * 0.26f + rough (v * 55.0f, seed * 3.0f) * 0.12f; };
            hill1[(size_t) x] = U * (0.015f + 0.30f * std::pow (ridge (u, 31.0f), 2.2f));
            hill2[(size_t) x] = U * (-0.020f + 0.23f * std::pow (ridge (u * 1.7f, 87.0f), 2.8f));
        }
        juce::Random rng (5);
        for (int y = 0; y < h; ++y)
        {
            auto* o = reinterpret_cast<juce::PixelRGB*> (d.getLinePointer (y));
            const float up = ((float) h - (float) y - 0.5f), v = up / (float) h, e = up / U;               // 0 at the horizon
            const Tone bare = night ? mix ({ 62.0f, 40.0f, 40.0f }, { 15.0f, 14.0f, 26.0f }, std::pow (v, 0.6f) * 1.2f)
                                    : mix (mix ({ 214.0f, 150.0f, 104.0f }, { 146.0f, 88.0f, 62.0f }, std::pow (v, 0.75f) * 1.25f), { 66.0f, 40.0f, 38.0f }, (v - 0.35f) * 1.35f);
            const float shows = juce::jlimit (0.0f, 1.0f, e * 3.0f);
            for (int x = 0; x < w; ++x)
            {
                Tone c;
                const float dx = ((float) x + 0.5f - sun.x) / U, dy = ((float) y + 0.5f - sun.y) / U, away = std::sqrt (dx * dx * 0.62f + dy * dy);
                const auto& glow = glows[(size_t) juce::jmin (1024.0f, away * 256.0f)];
                // thin clouds of ice, drawn out by the wind
                const float veil = rough ((float) x / U * 11.0f + e * 9.0f, e * 62.0f + 12.0f) * 0.7f + rough ((float) x / U * 31.0f, e * 150.0f) * 0.3f;
                const float cloud = juce::jlimit (0.0f, 1.0f, (veil - 0.50f) * 4.0f) * shows;
                if (! night)
                {
                    c = mix (bare, blue, 0.92f * glow.wide + 0.10f * glow.wider);
                    c = mix (c, { 250.0f, 250.0f, 246.0f }, 0.85f * glow.core);
                    if (cloud > 0.0f) c = mix (c, mix ({ 226.0f, 172.0f, 134.0f }, blue, glow.blue), cloud * 0.30f);
                    if (away < 0.030f) c = mix (c, { 255.0f, 255.0f, 255.0f }, (0.030f - away) * 160.0f);
                }
                else
                {
                    c = mix (bare, { 60.0f, 78.0f, 104.0f }, 0.42f * glow.blue);
                    c = mix (c, { 70.0f, 60.0f, 74.0f }, cloud * 0.16f);
                }
                const float grain = rng.nextFloat() - 0.5f;
                if (const float over = hill1[(size_t) x] - up; over > 0.0f) c = mix (c, night ? Tone { 45.0f, 34.0f, 42.0f } : mix ({ 176.0f, 112.0f, 78.0f }, blue, 0.35f * std::exp (-std::abs (dx) * 5.0f)), over * 1.2f);
                if (const float over = hill2[(size_t) x] - up; over > 0.0f) c = mix (c, night ? Tone { 34.0f, 25.0f, 33.0f } : Tone { 148.0f, 84.0f, 56.0f }, over * 1.2f);
                o[x].setARGB (255, (uint8_t) juce::jlimit (0.0f, 255.0f, c.r + grain * 2.0f), (uint8_t) juce::jlimit (0.0f, 255.0f, c.g + grain * 2.0f), (uint8_t) juce::jlimit (0.0f, 255.0f, c.b + grain * 2.0f));
            }
        }
        if (night)
        {
            Canvas canvas (img); auto& g = canvas.g;
            const int many = juce::jlimit (40, 420, (int) ((float) (w * h) / (U * U) * 210.0f));
            for (int i = 0; i < many; ++i)
            {
                const float x = hash (i * 5 + 1) * (float) w, y = std::pow (hash (i * 5 + 2), 1.3f) * (float) h * 0.90f, b = std::pow (hash (i * 5 + 3), 7.0f), R = U * (0.0011f + 0.0030f * b);
                if ((float) h - y < hill1[(size_t) juce::jlimit (0, w - 1, (int) x)] + 2.0f) continue;
                g.setColour ((hash (i * 5 + 4) > 0.8f ? Colour (0xffffd9b0) : Colour (0xffdfe8ff)).withAlpha (0.22f + 0.40f * hash (i * 5 + 9) + 0.38f * b));
                g.fillEllipse (Rectangle<float> (juce::jmax (1.0f, R * 2.0f), juce::jmax (1.0f, R * 2.0f)).withCentre ({ x, y }));
            }
            // two moons, no rounder than potatoes; and the evening star, which is where we live
            Path moon;
            const Point<float> m (sun.x + ((float) w - sun.x) * 0.62f, (float) h * 0.26f);
            for (int i = 0; i < 26; ++i)
            {
                const float a = (float) i / 26.0f * 2.0f * pi, R = U * 0.034f * (0.84f + 0.30f * rough ((float) i * 9.7f, 3.0f)), q = R * (1.0f + 0.22f * std::cos (a * 2.0f));
                const Point<float> p = m + Point<float> (std::cos (a), std::sin (a)) * q;
                if (i == 0) moon.startNewSubPath (p); else moon.lineTo (p);
            }
            moon.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0xffd9cbb8), m.translated (-U * 0.03f, U * 0.01f), Colour (0xff4a4044), m.translated (U * 0.035f, -U * 0.01f), false));
            g.fillPath (moon);
            const Point<float> home (sun.x + ((float) w - sun.x) * 0.20f, (float) h * 0.42f);
            g.setGradientFill (juce::ColourGradient (Colour (0xff9fd0ff).withAlpha (0.65f), home, Colour (0x009fd0ff), home.translated (U * 0.030f, 0.0f), true));
            g.fillEllipse (Rectangle<float> (U * 0.06f, U * 0.06f).withCentre (home));
            g.setColour (Colour (0xffeaf6ff));
            g.fillEllipse (Rectangle<float> (juce::jmax (1.6f, U * 0.011f), juce::jmax (1.6f, U * 0.011f)).withCentre (home));
        }
        return img;
    }

    /** The portal: its shape is that of the X-Y figure (the lengths drawn together, as the dB scale of such a screen does,
        so that a narrow mix opens it too), its size how loud it is; and the two who hold it. */
    void gateMoves (const Input& in, State& st)
    {
        auto& q = st.mars.gate;
        constexpr int N = State::Mars::Gate::size;
        const float dt = st.dt, clock = draw::animClock (in.seconds);
        const float level = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.level), beat = in.silent ? 0.0f : in.beat;
        const bool on = ! in.silent && level > 0.015f;
        auto drawn = [] (Point<float> p) { const float r = p.getDistanceFromOrigin(); return r < 1.0e-5f ? p : p * std::pow (r / 0.9f, -0.30f) / 0.9f; };
        if (q.trace.empty()) q.trace.assign ((size_t) (N * N), 0.0f);
        const float fade = std::exp (-dt / 0.075f);
        for (auto& v : q.trace) v *= fade;
        if (on)
        {
            // M up, S across, L to the left: as on the X-Y monitor
            std::array<Point<float>, 128> p;
            float xx = 0.0f, xy = 0.0f, yy = 0.0f;
            for (size_t i = 0; i < p.size(); ++i) { p[i] = { 0.5f * (in.right[i] - in.left[i]), 0.5f * (in.left[i] + in.right[i]) }; xx += p[i].x * p[i].x; xy += p[i].x * p[i].y; yy += p[i].y * p[i].y; }
            const float k = 1.0f - std::exp (-dt / 0.22f);
            q.xx += (xx / 128.0f - q.xx) * k; q.xy += (xy / 128.0f - q.xy) * k; q.yy += (yy / 128.0f - q.yy) * k;
            if (q.xx + q.yy > 1.0e-7f)
            {
                const float a = 0.5f * std::atan2 (2.0f * q.xy, q.yy - q.xx);
                q.axis = { std::sin (a), std::cos (a) };
            }
            float far = 0.0f, wide = 0.0f;
            for (const auto& v : p) { far = juce::jmax (far, std::abs (v.x * q.axis.x + v.y * q.axis.y)); wide = juce::jmax (wide, std::abs (v.x * q.axis.y - v.y * q.axis.x)); }
            q.longest = smooth (q.longest, far, dt, far > q.longest ? 45.0f : 420.0f);
            q.widest = smooth (q.widest, wide, dt, wide > q.widest ? 45.0f : 420.0f);
            // the figure's own line, brighter where it is slow
            const float scale = (float) N * 0.5f / State::Mars::Gate::reach;
            auto last = drawn (p[0]);
            for (size_t i = 1; i < p.size(); ++i)
            {
                const auto next = drawn (p[i]);
                const auto a = Point<float> (last.x, last.y) * scale + Point<float> ((float) N * 0.5f - 0.5f, (float) N * 0.5f - 0.5f), b = Point<float> (next.x, next.y) * scale + Point<float> ((float) N * 0.5f - 0.5f, (float) N * 0.5f - 0.5f);
                const int steps = juce::jlimit (1, 80, (int) std::ceil (a.getDistanceFrom (b) * 1.2f));
                const float each = 4.2f * (dt / 0.0167f) / (float) steps;
                for (int j = 0; j < steps; ++j)
                {
                    const auto c = a + (b - a) * (((float) j + 0.5f) / (float) steps);
                    const int x = (int) std::floor (c.x), y = (int) std::floor (c.y);
                    if (x < 0 || y < 0 || x >= N - 1 || y >= N - 1) continue;
                    const float fx = c.x - (float) x, fy = c.y - (float) y;
                    auto* t = q.trace.data() + (size_t) (y * N + x);
                    t[0] += each * (1.0f - fx) * (1.0f - fy); t[1] += each * fx * (1.0f - fy); t[N] += each * (1.0f - fx) * fy; t[N + 1] += each * fx * fy;
                }
                last = next;
            }
        }
        // they wake, reach for it and pull it apart; in silence they let it shut
        q.hold = smooth (q.hold, on ? 1.0f : 0.0f, dt, on ? 260.0f : (q.open > 0.05f ? 1500.0f : 700.0f));
        const float to = on && q.hold > 0.45f ? 0.26f + 0.74f * level : 0.0f;
        q.open = smooth (q.open, to, dt, on ? (to > q.open ? 150.0f : 240.0f) : 380.0f);
        if (q.open < 0.004f) q.open = 0.0f;
        const float size = std::pow (q.open, 0.72f) * (1.0f + 0.045f * beat), narrow = on ? 1.0f : juce::jlimit (0.0f, 1.0f, q.open * 2.2f);
        auto length = [] (float v) { return std::pow (juce::jlimit (0.0f, 1.0f, v / 0.9f), 0.70f); };
        q.drawn = size;
        q.figure = { q.axis.x, q.axis.y, juce::jmin (1.0f, length (q.longest) * size), juce::jmin (1.0f, juce::jmax (0.055f, length (q.widest)) * size * narrow) };
        const float flash = (q.open - 0.07f) / 0.05f;                                          // (as it opens, and as it shuts)
        q.light = juce::jmin (1.6f, juce::jmin (1.0f, q.open * 3.0f) * (0.50f + 0.40f * level + 0.55f * beat) + 0.9f * std::exp (-flash * flash) * (q.open > 0.0f ? 1.0f : 0.0f));
        // how high it is, and how high the place is that is still inside it right above its middle (wherever its axis points: that
        // of a nearly round figure is anywhere)
        const float high = std::sqrt (juce::square (q.figure[2] * q.axis.y) + juce::square (q.figure[3] * q.axis.x));
        float inside = 0.0f;
        for (float y = 1.2f; y > 0.0f; y -= 0.02f) if (gateEdge ({ 0.0f, y }, q.figure) <= 0.0f) { inside = y; break; }
        q.over = smooth (q.over, high, dt, 160.0f);
        q.inside = smooth (q.inside, inside, dt, 160.0f);
        namespace K = mars::keeper;
        const float ease = q.hold * q.hold * (3.0f - 2.0f * q.hold);
        for (int who = 0; who < 2; ++who)
        {
            const float side = who == 0 ? -1.0f : 1.0f, vu = who == 0 ? in.vuL : in.vuR, n = (float) who;
            const int lit = q.lamps[(size_t) who] = in.silent ? 0 : juce::jlimit (0, 7, (int) std::floor ((vu + 18.0f) / 3.0f) + 1);
            // where the four hands take hold of the edge
            auto edgeAt = [&] (float y) { for (float x = 1.2f; x > 0.0f; x -= 0.03f) if (gateEdge ({ side * x, y }, q.figure) <= 0.0f) return x; return 0.0f; };
            const std::array<float, 2> holdAt { high * -0.36f, high * 0.46f }, edge { edgeAt (holdAt[0]), edgeAt (holdAt[1]) };
            // it pulls with its whole weight: further back the wider the portal is, and with a jerk on the beat; asleep it hangs forward
            const float breath = std::sin (clock * (1.5f + 0.2f * n) + 1.7f * n);
            const float back = q.hold > 0.3f ? 0.02f + 0.20f * juce::jmin (1.0f, juce::jmax (edge[0], edge[1])) + 0.055f * beat + 0.010f * breath : -0.13f + 0.008f * breath;
            const float before = q.lean[(size_t) who];
            const float now = q.lean[(size_t) who] = smooth (before, back, dt, back > before && on ? 90.0f : 260.0f);
            auto onBody = [now] (float x, float y) { y -= K::hip; const float c = std::cos (now), s = std::sin (now); return Point<float> (c * x - s * y, s * x + c * y + K::hip); };
            for (int hand = 0; hand < 2; ++hand)                  // the near one low, the far one high
            {
                const auto shoulder = onBody ((hand == 0 ? -1.0f : 1.0f) * K::shoulderX, K::shoulderY);
                const Point<float> rest = hand == 0 ? Point<float> (0.10f, 0.13f) : Point<float> (0.56f, 0.13f), grip (K::aside - edge[(size_t) hand] * 0.55f - 0.035f, 0.60f + holdAt[(size_t) hand] * 0.55f);
                auto to_ = rest + (grip - rest) * ease - shoulder;
                const float d = juce::jlimit (0.12f, (K::upper + K::lower) * 0.995f, to_.getDistanceFromOrigin());
                to_ = to_ * (d / juce::jmax (1.0e-4f, to_.getDistanceFromOrigin()));
                // an arm that has little way to go comes towards us as well: it is seen shorter, not folded up over its head
                const float seen = juce::jlimit (0.52f, 1.0f, d / (0.86f * (K::upper + K::lower))), a_ = K::upper * seen, b_ = K::lower * seen;
                const float bend = std::acos (juce::jlimit (-1.0f, 1.0f, (a_ * a_ + d * d - b_ * b_) / (2.0f * a_ * d))), a = std::atan2 (to_.y, to_.x) + (hand == 0 || q.hold < 0.3f ? -bend : bend);
                auto& arms = q.arms[(size_t) who];
                const auto elbow = shoulder + Point<float> (std::cos (a), std::sin (a)) * a_;
                // (between asleep and awake an elbow changes sides: it swings there)
                arms[(size_t) hand * 2] = arms[(size_t) hand * 2].isOrigin() ? elbow : arms[(size_t) hand * 2] + (elbow - arms[(size_t) hand * 2]) * (1.0f - std::exp (-dt / 0.085f));
                arms[(size_t) hand * 2 + 1] = shoulder + to_;
            }
            const float blink = std::fmod (clock * (0.21f + 0.05f * n) + 0.4f * n, 1.0f);
            const float look = 0.02f + 0.06f * std::sin (clock * (0.60f + 0.17f * n) + 2.0f * n) - 0.10f * beat + 0.35f * now;
            q.tilt[(size_t) who] = smooth (q.tilt[(size_t) who], q.hold > 0.35f ? look : -0.44f - 0.02f * breath, dt, 130.0f);
            q.eyes[(size_t) who] = juce::jlimit (0.0f, 1.0f, (q.hold - 0.12f) * 2.0f) * (blink < 0.030f ? 0.0f : 0.85f + 0.55f * (float) lit / 7.0f);
            // sand runs off its shoulders and elbows when it heaves
            if (dt > 0.0f && now - before > 0.0035f && q.sand.size() < 40 && st.rng.nextFloat() < 0.75f)
            {
                const int from = st.rng.nextInt (3);
                const auto at = from == 0 ? q.arms[(size_t) who][0] : (from == 1 ? q.arms[(size_t) who][2] : onBody (-0.40f + 0.25f * st.rng.nextFloat(), 0.74f));
                q.sand.push_back ({ side * (K::aside - at.x), at.y - 0.04f, side * 0.05f * (st.rng.nextFloat() - 0.5f), 0.0f, 0.0f, 0.5f + st.rng.nextFloat() });
            }
        }
        for (auto& p : q.sand) { p.age += dt; p.vy -= 0.75f * dt; p.vy *= 1.0f - 0.9f * dt; p.x += p.vx * dt; p.y += p.vy * dt; }
        std::erase_if (q.sand, [] (const auto& p) { return p.y < 0.02f || p.age > 2.5f; });
    }

    /** What the music does on Mars; the graphics card shows the same. */
    void marsMoves (const Input& in, State& st, const MarsLook& L)
    {
        auto& m = st.mars;
        const float dt = st.dt;
        const float level = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.level), beat = in.silent ? 0.0f : in.beat;
        m.night = smooth (m.night, in.silent ? 1.0f : 0.0f, dt, in.silent ? 2600.0f : 700.0f);
        if (m.night < 0.004f) m.night = 0.0f;
        m.light = smooth (m.light, level, dt, 260.0f);
        m.speed = smooth (m.speed, in.silent ? 0.0f : 0.45f + 1.7f * in.mid + 0.6f * level, dt, in.silent ? 900.0f : 500.0f);
        const double on = (double) (m.speed * dt);
        m.goneX = std::fmod (m.goneX + on * std::cos ((double) mars::heading), 40960.0);
        m.goneZ = std::fmod (m.goneZ - on * std::sin ((double) mars::heading), 40960.0);
        m.way = std::fmod (m.way + on, 4096.0);
        for (size_t b = 0; b < 24; ++b)
        {
            const float to = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.bands[b]);
            m.bands[b] = smooth (m.bands[b], to, dt, to > m.bands[b] ? 45.0f : 190.0f);
        }
        m.loudest.follow (in, dt);

        // the giants look to where it is loudest, each in its own time; the loudest one looks at us
        {
            const float clock = draw::animClock (in.seconds);
            for (int b = 0; b < 24; ++b)
            {
                const float idle = 0.24f * std::sin (clock * (0.21f + 0.23f * hash (b * 5 + 901)) + 6.28f * hash (b * 5 + 902));
                const float to = in.silent || m.loudest.band == b ? 0.0f : (m.loudest.band < 0 ? 2.0f * idle : juce::jlimit (-1.0f, 1.0f, (float) (m.loudest.band - b) * 0.19f + idle));
                auto& g = m.gaze[(size_t) b];
                g = m.met ? smooth (g, to, dt, 150.0f + 260.0f * hash (b * 5 + 903)) : to;
                // (its picture changes once it has clearly turned: it does not tremble between two)
                const int was = m.shown[(size_t) b] % mars::looks - mars::looks / 2, now = juce::jlimit (-mars::looks / 2, mars::looks / 2, juce::roundToInt (g / mars::lookStep));
                const bool turned = ! m.met || std::abs (g / mars::lookStep - (float) was) > 0.62f;
                m.shown[(size_t) b] = marsGiants[(size_t) b] * mars::looks + mars::looks / 2 + (turned ? now : was);
            }
            m.met = true;
            const float hard = in.silent ? 0.0f : beat * (0.35f + 0.65f * in.low);
            for (int b = 0; b < 24; ++b)
            {
                const float to = ((m.kicks + b) % 2 == 0 ? 1.0f : -1.0f) * hard * (0.05f + 0.05f * hash (b * 5 + 905));
                m.sway[(size_t) b] = smooth (m.sway[(size_t) b], to, dt, std::abs (to) > std::abs (m.sway[(size_t) b]) ? 60.0f : 150.0f);
            }
        }

        // the wheels climb over the stones in their way, each at its own moment
        for (int side = 0; side < 2; ++side)
            for (int k = 0; k < 3; ++k)
            {
                const float hub = k == 0 ? 0.80f : (k == 1 ? -0.10f : -0.80f), x = (float) std::fmod (m.way, 4096.0) + hub, row = side == 0 ? 11.0f : 77.0f;
                float up = 0.0f;
                const int here = (int) std::floor (x / mars::stretch);
                for (int i = here - 1; i <= here + 1; ++i)
                {
                    const auto stone = mars::bump (side, i);
                    up = juce::jmax (up, mars::climbed (x - (float) i * mars::stretch - stone.at, stone.high));
                }
                m.feet[(size_t) side][(size_t) k] = up + 0.030f * (rough (x * 3.0f, row + 50.0f) - 0.5f);
            }
        // ...and the body rides on its springs above them: the beat pushes it down and it swings back, to one side, then the
        // other; the more bass there is, the deeper it sits; it leans to the side the sound comes from
        {
            const auto& f = m.feet;
            const bool struck = beat > 0.70f && m.wasBeat <= 0.70f;
            m.wasBeat = beat;
            const float bass = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.low);
            if (struck)
            {
                const float hard = 0.45f + 0.75f * bass, way = (++m.kicks & 1) != 0 ? 1.0f : -1.0f;
                m.liftV -= 1.15f * hard;
                m.noseV += way * 0.95f * hard;
                m.leanV += ((m.kicks & 2) != 0 ? 1.0f : -1.0f) * 0.70f * hard;
                m.due += 3.0f + 3.0f * bass;                                      // (dust)
            }
            float stand = 0.0f, up = 0.0f, over = 0.0f;
            for (size_t i = 0; i < 2; ++i)
            {
                stand += 0.5f * (0.36f * f[i][0] + 0.32f * (f[i][1] + f[i][2]));
                up += 0.5f * 0.62f * (f[i][0] - 0.5f * (f[i][1] + f[i][2])) / 1.25f;
                over += (i == 0 ? -1.0f : 1.0f) * 0.35f * (0.4f * f[i][0] + 0.3f * (f[i][1] + f[i][2])) / 1.36f;
            }
            stand -= 0.035f * bass * level;
            up -= 0.045f * juce::jlimit (-1.0f, 1.0f, in.silent ? 0.0f : in.balance * 2.0f);          // (it drives to the right)
            constexpr float quick = 14.5f, damped = 0.27f;                       // 2.3 swings a second, gone after three
            const int steps = juce::jlimit (1, 24, (int) std::ceil (dt / 0.006f));
            const float h = dt / (float) steps;
            auto swing = [&] (float& at, float& v, float to, float most)
            {
                for (int i = 0; i < steps; ++i) { v += ((to - at) * quick * quick - 2.0f * damped * quick * v) * h; at += v * h; }
                if (std::abs (at) > most) { at = juce::jlimit (-most, most, at); v = 0.0f; }
            };
            swing (m.lift, m.liftV, stand, 0.125f);
            swing (m.nose, m.noseV, up, 0.13f);
            swing (m.lean, m.leanV, over, 0.10f);
        }

        // the head: mostly it looks at us, now and then around; to the side the sound comes from
        // clipping raises a storm, which lasts as long as it goes on
        if (in.clip) m.lastClip = in.seconds;
        const bool clips = in.seconds - m.lastClip < 1.3 && in.seconds >= m.lastClip;
        if (clips && m.storm < 0.04f) m.stormWay = 0.0f;
        m.storm = smooth (m.storm, clips ? 1.0f : 0.0f, dt, clips ? 220.0f : 800.0f);
        if (m.storm < 0.01f) m.storm = 0.0f;
        m.stormWay = std::fmod (m.stormWay + dt * 0.62f, 64.0f);
        const float t = draw::animClock (in.seconds);
        const float around = std::sin (t * 0.37f) * 0.35f + std::sin (t * 0.83f + 1.0f) * 0.22f + (std::sin (t * 0.19f + 2.0f) > 0.72f ? -0.75f : 0.0f);
        float turn = 0.95f + around * (0.6f + 0.6f * level) + 0.65f * juce::jlimit (-1.0f, 1.0f, -in.balance * 2.0f);
        m.mood = m.storm > 0.25f ? 2 : (m.mood == 1 ? (m.light > 0.52f ? 1 : 0) : (m.light > 0.62f ? 1 : 0));
        if (m.mood == 2) turn = 1.05f + 0.22f * std::sin (t * 13.0f) * m.storm;
        m.turn = smooth (m.turn, juce::jlimit (mars::firstTurn, mars::firstTurn + mars::turnStep * (float) (mars::turns - 1), turn), dt, m.mood == 2 ? 30.0f : 230.0f);
        m.nod = smooth (m.nod, beat * (0.4f + 0.6f * level), dt, beat > m.nod ? 30.0f : 120.0f);

        // the helicopter: over the loudest giant; asleep on the ground beside the rover when there is nothing to hear
        if (st.byCard) gateMoves (in, st);
        const bool portal = st.byCard && st.world.isValid();
        const auto rest = L.onGround (L.strip ? 3.0f : 1.95f, L.strip ? 1.0f : 1.6f);
        const float size = L.metre * 0.5f;
        Point<float> to = rest;
        const bool up = portal ? m.gate.open > 0.03f : ! in.silent && m.loudest.band >= 0;
        if (up && portal)
        {
            // over the tear, which it measures: its lamp looks into it.  Where there is no room above, beside its upper end
            const float size_ = L.droneSize (true), U = L.keeper();
            m.aim = L.gate.translated (0.0f, -m.gate.inside * 0.45f * L.reach);
            to = { L.gate.x + U * (L.strip ? 0.30f : 0.14f) + std::sin (t * 0.9f) * U * (L.strip ? 0.03f : 0.07f), L.gate.y - m.gate.over * L.reach - size_ * 0.62f - U * 0.04f + std::sin (t * 2.1f) * L.reach * 0.02f };
            to.y = juce::jmax (to.y, L.top + size_ * 0.435f + 3.0f);
        }
        else if (up)
        {
            const float top = L.horizon - L.rise * m.loudest.level[(size_t) m.loudest.band];
            m.aim = { L.left + L.step * ((float) m.loudest.band + 0.5f), top };
            to = { L.left + L.step * ((float) m.loudest.band + 0.5f) + std::sin (t * 1.3f) * L.step * 0.25f, top - size * 0.55f - L.rise * 0.10f + std::sin (t * 2.1f) * L.rise * 0.018f };
            to.y = juce::jmax (to.y, L.top + L.metre * 0.27f + 3.0f);              // (its rotors stay in the picture)
        }
        if (m.drone.x < -1.0e8f) { m.drone = to; m.droneV = {}; }
        const auto pull = (to - m.drone) * 9.0f - m.droneV * 5.2f;
        m.droneV += pull * dt;
        m.drone += m.droneV * dt;
        m.flying = smooth (m.flying, up || m.drone.getDistanceFrom (rest) > size * 0.12f ? 1.0f : 0.0f, dt, 300.0f);
        m.rotor = std::fmod (m.rotor + dt * 21.0f * m.flying, 2.0f * pi);

        // dust: behind the wheels, more of it the faster it goes and on every kick
        for (auto& p : m.puffs) { p.age += dt; p.x += (p.vx - m.speed * 0.87f) * dt; p.z += m.speed * 0.5f * dt; p.y += p.vy * dt; p.vx *= 1.0f - 1.4f * dt; p.vy *= 1.0f - 1.6f * dt; }
        m.puffs.erase (std::remove_if (m.puffs.begin(), m.puffs.end(), [] (const auto& p) { return p.age > p.life; }), m.puffs.end());
        m.due += dt * (m.speed * 5.0f + 7.0f * in.low * level);
        while (m.due >= 1.0f)
        {
            m.due -= 1.0f;
            if (m.puffs.size() >= 26) continue;
            const int wheel = st.rng.nextInt (6);
            const float lx = wheel % 3 == 0 ? 0.70f : (wheel % 3 == 1 ? -0.20f : -0.95f), lz = wheel < 3 ? -0.68f : 0.68f, c = std::cos (mars::heading), s = std::sin (mars::heading);
            m.puffs.push_back ({ c * lx + s * lz, 0.05f, c * lz - s * lx, -0.25f - 0.35f * st.rng.nextFloat(), 0.10f + 0.32f * st.rng.nextFloat() + 0.25f * beat, 0.0f, 0.9f + 1.0f * st.rng.nextFloat(), 0.16f + 0.16f * st.rng.nextFloat() });
        }
    }

    /** A picture out of the file, `to` times as large: made when it is first wanted at a size, and kept. */
    const juce::Image& marsPart (juce::Image& kept, const mars::Shot& s, float to, int col = 0, int row = 0, float drawnOut = 1.0f, float hazy = 0.0f)
    {
        if (! kept.isValid()) kept = resized (marsShots(), { s.x + col * s.w, s.y + row * s.h, s.w, s.h }, juce::roundToInt ((float) s.w * to), juce::roundToInt ((float) s.h * to * drawnOut), marsHaze, hazy);
        return kept;
    }

    /** What has to be made for a size: the sky and the larger pictures at the target's own points. */
    void marsMake (State& st, Rectangle<float> r, const MarsLook& L, const Theme& t)
    {
        auto& m = st.mars;
        const auto key = Baked::keyFor (st, r);
        if (m.madeFor == key && m.body.isValid()) return;
        m.madeFor = key;
        m.scale = key.getWidth() / juce::jmax (1.0f, r.getWidth());
        const float k = m.scale, U = L.unit * k;
        const int w = juce::jmax (1, (int) key.getWidth()), sky = juce::jmax (1, juce::roundToInt ((L.horizon - r.getY()) * k) + 1);
        const auto sun = (L.sun - r.getPosition()) * k;
        st.sky = marsSky (w, sky, U, sun, false, t);
        st.skyNight = {};                                              // (made when it gets dark)
        auto part = [&] (const mars::Shot& s, float to) { juce::Image p; return marsPart (p, s, to); };
        const float rover = L.metre * k / mars::perMetre;
        m.body = part (mars::body, rover);
        {
            const juce::Image::BitmapData px (m.body, juce::Image::BitmapData::readOnly);
            m.bodyFrom.assign ((size_t) px.height, { px.width, -1 });
            for (int y = 0; y < px.height; ++y)
                for (int x = 0; x < px.width; ++x)
                    if (reinterpret_cast<const juce::PixelARGB*> (px.getPixelPointer (x, y))->getAlpha() > 0) { auto& q = m.bodyFrom[(size_t) y]; q[0] = juce::jmin (q[0], x); q[1] = x; }
        }
        m.shadow = part (mars::shadow, L.metre * k / mars::shadowMetre);
        m.asleep = {};
        m.heads.assign ((size_t) (mars::moods * mars::turns), {}); m.wheels.assign ((size_t) mars::wheelSteps, {}); m.wheelsFar = m.wheels; m.rocks.assign ((size_t) (mars::stones * 7), {});
        m.giants.assign ((size_t) (mars::giants * mars::looks * 5), {}); m.hatches = {}; m.necks.assign ((size_t) (mars::pieces * mars::neckKinds), {});
        m.drone_ = part (mars::drone, L.metre * k * 0.62f / mars::perMetre);
        // dust that hangs over the horizon
        const int deep = juce::jmax (2, juce::roundToInt (L.rise * k * 0.20f));
        m.mist = juce::Image (juce::Image::ARGB, w, deep, true, juce::SoftwareImageType());
        {
            const juce::Image::BitmapData d (m.mist, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < deep; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const float v = (float) (y + 1) / (float) deep, a = juce::jlimit (0.0f, 1.0f, std::pow (v, 1.9f) * (0.80f + 0.55f * (rough ((float) x / U * 14.0f, v * 7.0f) - 0.5f)));
                    juce::PixelARGB p ((uint8_t) juce::roundToInt (a * 255.0f), marsHaze.getRed(), marsHaze.getGreen(), marsHaze.getBlue());
                    p.premultiply();
                    reinterpret_cast<juce::PixelARGB*> (d.getLinePointer (y))[x] = p;
                }
        }
    }

    /** The stones that lie about, the furthest first (metres from the rover): always the same ones, that come round again far off
        to the side; and those in its way. */
    struct MarsStone { float x, z, size; int pic; bool climbed = false; float ahead = 0.0f, beside = 0.0f; };       // (climbed: it lies where the wheels go, there)
    std::vector<MarsStone> marsStones (Rectangle<float> r, const MarsLook& L, const State& st)
    {
        std::vector<MarsStone> lying;
        const float wideOf = juce::jmax (14.0f, r.getWidth() / L.metre * 1.5f), deepOf = 26.0f, c = std::cos (mars::heading), s = std::sin (mars::heading);
        const float nearest = mars::eyeAway * ((L.ground - L.horizon) / juce::jmax (1.0f, r.getBottom() - L.horizon) - 1.0f) - 1.4f;
        const int many = juce::jlimit (14, 40, (int) (wideOf * 1.25f));
        for (int i = 0; i < many; ++i)
        {
            auto round = [] (double v, float period) { const double q = std::fmod (v, (double) period); return (float) (q < 0.0 ? q + (double) period : q); };
            const float x = round ((double) (hash (i * 3 + 501) * wideOf) - st.mars.goneX, wideOf) - wideOf * 0.5f, z = nearest + round ((double) (hash (i * 3 + 502) * deepOf) - st.mars.goneZ, deepOf);
            const float beside = c * z + s * x, along = c * x - s * z;
            if (std::abs (beside) < 1.25f && along > -9.0f) continue;                  // (in its way)
            lying.push_back ({ x, z, (0.22f + 0.75f * std::pow (hash (i * 3 + 503), 3.0f)) * (z < -1.0f ? 0.6f : 1.0f), i % mars::stones });
        }
        // ...and those the wheels climb over
        const float way = (float) std::fmod (st.mars.way, 4096.0);
        for (int side = 0; side < 2; ++side)
            for (int i = (int) std::floor ((way - 9.0f) / mars::stretch); (float) i * mars::stretch < way + 6.0f; ++i)
                if (const auto stone = mars::bump (side, i); stone.high > 0.0f)
                {
                    const float ahead = (float) i * mars::stretch + stone.at - way, beside = side == 0 ? -0.68f : 0.68f;
                    lying.push_back ({ c * ahead + s * beside, c * beside - s * ahead, stone.high / mars::stoneTop, ((i % mars::stones) + mars::stones) % mars::stones, true, ahead, beside });
                }
        std::sort (lying.begin(), lying.end(), [] (const auto& a, const auto& b) { return a.z > b.z; });
        return lying;
    }

    juce::String shortHertz (float hz)
    {
        if (hz < 999.5f) return juce::String (juce::roundToInt (hz)) + " Hz";
        return hz < 9995.0f ? juce::String (std::round (hz / 10.0f) / 100.0f, 2) + " kHz" : juce::String (std::round (hz / 100.0f) / 10.0f, 1) + " kHz";
    }

    void paintMars (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg, bool characters)
    {
        const auto L = marsLook (r, bg);
        auto& m = st.mars;
        marsMoves (in, st, L);
        const bool card = ! bg && st.world.isValid();
        const float night = m.night, day = 1.0f - night, k = m.scale;
        const float storm = m.storm;
        const auto sand = marsHaze.interpolatedWith (marsNight, night * 0.85f);
        const float beat = in.silent ? 0.0f : in.beat;
        const auto alt = t[Role::beamAlt];
        m.read.found = m.read.clock = {}; m.read.figures.clear(); m.read.beam = 0.0f;

        // the frequencies along the horizon (none where the rover would hide a part of it)
        const auto ink = Colour (0xfffff0de), plate = Colour (0xff2a130b).withAlpha (0.62f);
        const auto font = mono (juce::jlimit (9.0f, 13.0f, r.getHeight() * (L.strip ? 0.075f : 0.026f)), true);
        const auto clockAt = r.reduced (10.0f, L.strip ? 4.0f : 8.0f).removeFromBottom (font.getHeight()).removeFromRight (r.getWidth() * 0.42f);
        auto marks = [&]
        {
            // (in a low window there is little room between the giants' feet and the clock)
            const float high = font.getHeight(), rowY = juce::jmin (L.horizon + juce::jmax (high * 0.35f, L.giant * 0.46f), clockAt.getY() - high - 5.0f);
            if (bg || card || L.small || r.getBottom() - rowY < high * 1.6f) return;
            // (setting a line of text took as long as the whole row of giants: they are drawn once for a size, and then only laid down)
            const float fine = st.target != nullptr ? std::abs (st.targetXf.mat00) : 0.0f;
            if (! juce::exactlyEqual (m.figuresFor, high) || ! juce::exactlyEqual (m.figuresScale, fine))
            {
                m.figuresFor = high; m.figuresScale = fine;
                for (size_t i = 0; i < m.figures.size(); ++i)
                {
                    const auto* text = Bands::marks[i].text;
                    const float w = m.figureWide[i] = textWidth (font, text) + 2.0f;
                    m.figures[i] = {};
                    if (fine <= 0.0f) continue;
                    m.figures[i] = juce::Image (juce::Image::ARGB, (int) std::ceil ((w + 6.0f) * fine), (int) std::ceil ((high + 2.0f) * fine), true, juce::SoftwareImageType());
                    Canvas canvas (m.figures[i]);
                    canvas.g.addTransform (juce::AffineTransform::scale (fine));
                    sceneText (canvas.g, { text }, { 3.0f, 1.0f, w, high }, font, ink.withAlpha (0.92f), juce::Justification::centred, plate);
                }
            }
            if (L.step * 5.0f < m.figureWide[3] + 4.0f) return;
            const auto hull = Rectangle<float> (L.at (-1.25f, 1.45f, 0.0f), L.at (1.25f, 0.0f, 0.0f)), mast = Rectangle<float> (L.metre * 0.48f, L.metre * 1.4f).withCentre (L.at (0.57f, 1.60f, -0.06f)), dish = Rectangle<float> (L.metre * 0.36f, L.metre * 0.62f).withCentre (L.at (-0.53f, 1.58f, 0.1f));
            for (size_t i = 0; i < m.figures.size(); ++i)
            {
                const auto& mark = Bands::marks[i];
                const float x = L.left + L.step * Bands::place (mark.hz);
                auto box = Rectangle<float> (m.figureWide[i], high).withCentre ({ x, rowY + high * 0.5f });
                box.setX (juce::jlimit (r.getX() + 5.0f, r.getRight() - box.getWidth() - 5.0f, box.getX()));
                const auto room = box.expanded (3.0f, 1.0f);
                if (hull.intersects (room) || mast.intersects (room) || dish.intersects (room)) continue;
                m.read.figures.push_back (room);
                if (! m.figures[i].isValid()) { sceneText (g, { mark.text }, box, font, ink.withAlpha (0.92f), juce::Justification::centred, plate); continue; }
                const auto at = room.getPosition().transformedBy (st.targetXf).roundToInt();
                if (directTarget (st)) blendARGB (*st.target, m.figures[i], at);
                else { g.setOpacity (1.0f); g.drawImageTransformed (m.figures[i], juce::AffineTransform::translation (at.toFloat()).followedBy (st.targetXf.inverted())); }
            }
        };

        if (card) showWorld (g, r, st);
        else
        {
            marsMake (st, r, L, t);
            const float scale = m.scale;
            const auto key = m.madeFor;
            // the sky
            const auto skyArea = Rectangle<float> (r.getX(), r.getY(), r.getWidth(), (float) st.sky.getHeight() / scale);
            const auto skyKey = key == r && ! juce::exactlyEqual (scale, 1.0f) ? skyArea : key.withHeight ((float) st.sky.getHeight());
            if (night < 0.996f) showOpaque (g, st, st.sky, skyArea, skyKey == skyArea ? skyArea : skyKey);
            if (night > 0.004f && ! st.skyNight.isValid()) st.skyNight = marsSky (st.sky.getWidth(), st.sky.getHeight(), L.unit * scale, (L.sun - r.getPosition()) * scale, true, t);
            if (night > 0.004f) { g.setOpacity (juce::jmin (1.0f, night)); g.drawImage (st.skyNight, skyArea); g.setOpacity (1.0f); }
            // the sun burns brighter the louder it is
            if (day > 0.05f) softGlow (g, st, L.sun, L.unit * (0.12f + 0.20f * m.light + 0.05f * beat), alt.interpolatedWith (juce::Colours::white, 0.72f).withAlpha (day * (0.16f + 0.42f * m.light)));

            if (night < 0.98f)
            {
                const auto at = Rectangle<float> (r.getX(), L.horizon - (float) m.mist.getHeight() / scale + 1.0f, r.getWidth(), (float) m.mist.getHeight() / scale);
                if (directTarget (st)) blendARGB (*st.target, m.mist, at.getPosition().transformedBy (st.targetXf).roundToInt(), (juce::uint32) juce::roundToInt (256.0f * day));
                else { g.setOpacity (day); g.drawImage (m.mist, at); g.setOpacity (1.0f); }
            }

            // the plain
            {
                const float top = L.horizon, tall = r.getBottom() - top;
                const int w = juce::jmax (1, (int) key.getWidth()), h = juce::jmax (1, juce::roundToInt (tall * scale));
                if (st.layer.getWidth() != w || st.layer.getHeight() != h || st.layer.getFormat() != juce::Image::RGB) st.layer = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
                const auto area = Rectangle<float> (r.getX(), top, r.getWidth(), tall);
                marsPlain (st.layer, area, L, st, m.light, night);
                const auto at = directTarget (st) ? Rectangle<float> (key.getX(), (float) juce::roundToInt (Point<float> (r.getX(), top).transformedBy (st.targetXf).y), (float) w, (float) h) : area;
                showOpaque (g, st, st.layer, area, at);
            }

            // the giants: each skull as high as its band is loud.  The further ones first
            {
                const float G = L.giant, to = G * scale / mars::giantStep, piece = L.rise / (float) mars::pieces, drawnOut = juce::jmax (1.0f, piece / G / 4.7f), lit = 1.0f - 0.9f * night, sunk = 0.075f * G;
                const float tall = juce::jmin (r.getBottom() - L.horizon, L.rise * 0.8f);
                // their shadows on the sand, away from the sun and as long as they are high
                if (day > 0.05f)
                {
                    const float dark = day * (0.13f + 0.16f * m.light), y0 = L.horizon + 0.16f * G;
                    static const auto soft = [] { std::array<int, 33> v {}; for (int i = 0; i <= 32; ++i) { const float q = juce::jlimit (0.0f, 1.0f, ((float) i / 32.0f - 0.30f) / 0.70f); v[(size_t) i] = juce::roundToInt (256.0f * (1.0f - q * q * (3.0f - 2.0f * q))); } return v; }();
                    const bool straight = directTarget (st);
                    std::optional<juce::Image::BitmapData> px;
                    if (straight) px.emplace (*st.target, juce::Image::BitmapData::readWrite);
                    for (int b = 0; b < 24; ++b)
                    {
                        const float x = L.left + L.step * ((float) b + 0.5f), long_ = 0.12f + 0.62f * m.bands[(size_t) b], w = 0.32f * G, on = (x - L.sun.x) * 0.62f * long_, w2 = w * (1.0f + 0.9f * long_), len = tall * 0.34f * long_ + 0.2f * G;
                        if (! straight)
                        {
                            Path p; p.addQuadrilateral (x - w * 0.7f, y0, x + w * 0.7f, y0, x + on + w2 * 0.7f, y0 + len, x + on - w2 * 0.7f, y0 + len);
                            g.setColour (Colour (0xff3a170c).withAlpha (dark)); g.fillPath (p);
                            continue;
                        }
                        const auto from = Point<float> (x, y0).transformedBy (st.targetXf);
                        const int rows = juce::jmax (1, (int) (len * scale));
                        for (int j = 0; j < rows; ++j)
                        {
                            const int y = (int) from.y + j;
                            if (y < 0 || y >= px->height) continue;
                            const float f = (float) j / (float) rows, mid = from.x + on * scale * f, half = juce::jmax (1.0f, (w + (w2 - w) * f) * scale), per = 32.0f / half;
                            const int a = juce::roundToInt (256.0f * dark * (1.0f - 0.75f * f) * juce::jmin (1.0f, 6.0f * (1.0f - f)));
                            const int left = juce::jmax (0, (int) std::ceil (mid - half)), right = juce::jmin (px->width - 1, (int) std::floor (mid + half));
                            auto* o = reinterpret_cast<juce::PixelRGB*> (px->getLinePointer (y));
                            for (int i = left; i <= right; ++i)
                            {
                                const int k_ = 256 - (a * soft[(size_t) juce::jmin (32, (int) (std::abs ((float) i - mid) * per))] >> 8);
                                o[i].setARGB (255, (uint8_t) (o[i].getRed() * k_ >> 8), (uint8_t) (o[i].getGreen() * k_ >> 8), (uint8_t) (o[i].getBlue() * k_ >> 8));
                            }
                        }
                    }
                }
                // the hatches they come out of: they stand still, so a row of them is one picture (the further ones first)
                if (! m.hatches[0].isValid())
                {
                    const int hw = juce::roundToInt ((float) mars::hatch.w * to), hh = juce::jmax (1, juce::roundToInt ((float) mars::hatch.h * to));
                    const float first = L.left - r.getX() + L.step * 0.5f + mars::hatch.left * G;
                    m.hatchesAt = { (int) std::floor (first * scale), juce::roundToInt ((L.horizon - r.getY() - mars::hatch.top * G) * scale) };
                    for (int front = 0; front < 2; ++front)
                    {
                        auto& row = m.hatches[(size_t) front];
                        row = juce::Image (juce::Image::ARGB, juce::roundToInt (L.step * 23.0f * scale) + hw + 3, hh, true, juce::SoftwareImageType());
                        juce::Graphics into (row);
                        for (int pass = 1; pass >= 0; --pass)
                            for (int b = pass; b < 24; b += 2)
                            {
                                juce::Image one;
                                marsPart (one, mars::hatch, to, (b * 7 + b / 5) % 3, front, 1.0f, pass == 0 ? 0.10f : 0.22f);
                                into.drawImageAt (one, juce::roundToInt ((first + L.step * (float) b) * scale) - m.hatchesAt.x, 0);
                            }
                    }
                    // (what the row before it covers need not be laid down twice)
                    const juce::Image::BitmapData whole (m.hatches[0], juce::Image::BitmapData::readWrite), before (m.hatches[1], juce::Image::BitmapData::readOnly);
                    for (int y = 0; y < whole.height; ++y)
                        for (int x = 0; x < whole.width; ++x)
                            if (before.getPixelColour (x, y).getAlpha() == 255) std::memset (whole.getPixelPointer (x, y), 0, (size_t) whole.pixelStride);
                }
                auto hatches = [&] (int front) { stamp (g, st, m.hatches[(size_t) front], r.getPosition() + m.hatchesAt.toFloat() / scale, scale, lit); };
                hatches (0);
                for (int pass = 1; pass >= 0; --pass)
                {
                    for (int b = pass; b < 24; b += 2)
                    {
                        const int cell = m.shown[(size_t) b], which = cell / mars::looks, kind = which % mars::neckKinds;
                        const float up = L.rise * m.bands[(size_t) b], x = L.left + L.step * ((float) b + 0.5f), neck = up - mars::chin[(size_t) which] * G, hazy = pass == 0 ? 0.08f : 0.20f;
                        // the neck, from the chin down: each piece as far out of the one below as it goes, the lowest out of its hatch
                        for (int n = mars::pieces - 1; n >= 0; --n)
                        {
                            const float from = n == 0 ? -sunk : piece * (float) n, top = juce::jmin (neck, piece * (float) (n + 1));
                            if (top <= from) continue;
                            const auto& pic = marsPart (m.necks[(size_t) (n + mars::pieces * kind)], mars::neck, to, n + mars::pieces * kind, 0, drawnOut, hazy);
                            stamp (g, st, pic, { x + mars::neck.left * G, L.horizon - top }, scale, lit, 0, juce::jmin (pic.getHeight(), juce::roundToInt ((top - from) * scale) + 1));
                        }
                        // the head leans to the beat, about its chin
                        const int lean = juce::jlimit (-2, 2, juce::roundToInt (m.sway[(size_t) b] / 0.045f));
                        auto& head = m.giants[(size_t) (cell * 5 + lean + 2)];
                        if (! head.isValid())
                        {
                            juce::Image upright;
                            marsPart (upright, mars::giant, to, cell % mars::looksInRow, cell / mars::looksInRow, 1.0f, hazy);
                            if (lean == 0) head = upright;
                            else
                            {
                                head = juce::Image (juce::Image::ARGB, upright.getWidth(), upright.getHeight(), true, juce::SoftwareImageType());
                                juce::Graphics h (head);
                                h.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                                h.drawImageTransformed (upright, juce::AffineTransform::rotation ((float) lean * 0.045f, -mars::giant.left * G * scale, (mars::giant.top + mars::chin[(size_t) which]) * G * scale));
                            }
                        }
                        stamp (g, st, head, { x + mars::giant.left * G, L.horizon - up - mars::giant.top * G }, scale, lit, 0, juce::jmin (head.getHeight(), juce::roundToInt ((up + sunk + mars::giant.top * G) * scale)));
                        // its eyes: brighter the louder its band is; now and then it blinks
                        if (day > 0.1f && G > 7.0f)
                        {
                            const float turned = mars::lookStep * (float) (cell % mars::looks - mars::looks / 2), c = std::cos (turned), s_ = std::sin (turned), ls = std::sin ((float) lean * 0.045f);
                            const float every = 3.4f + 4.0f * hash (b * 13 + 41), at = std::fmod ((float) std::fmod (in.seconds, 4096.0) + 9.0f * hash (b * 13 + 42), every);
                            const bool shut = at < 0.14f && m.loudest.band != b;
                            const float bright = m.bands[(size_t) b] * m.bands[(size_t) b] * (0.30f + 0.35f * beat) + (m.loudest.band == b ? 0.22f + 0.25f * beat : 0.0f);
                            for (const auto& eye : mars::eyes[(size_t) which])
                            {
                                const float facing = std::cos (turned + eye.turned);
                                if (eye.r <= 0.0f || facing < 0.25f || up + eye.y * G < 0.06f * G) continue;
                                const Point<float> on (x + G * (c * eye.x - s_ * eye.z + ls * (eye.y + mars::chin[(size_t) which])), L.horizon - up - eye.y * G);
                                if (shut)
                                {
                                    const auto lid = Rectangle<float> (eye.r * 2.1f * facing * G, eye.r * 2.1f * G).withCentre (on);
                                    g.setColour (Colour (0xffb0622c).interpolatedWith (marsHaze, hazy).withMultipliedBrightness (lit)); g.fillEllipse (lid);
                                    g.setColour (Colour (0xff4c2010).interpolatedWith (marsHaze, hazy)); g.fillRect (lid.withSizeKeepingCentre (lid.getWidth() * 0.9f, juce::jmax (1.0f, 0.03f * G)));
                                }
                                else if (bright > 0.05f) softGlow (g, st, on, eye.r * G * (1.9f + 0.9f * bright), Colour (0xff9ff2ff).withAlpha (juce::jmin (0.62f, bright) * day));
                            }
                        }
                    }
                }
                hatches (1);
            }

            // the tracks it leaves
            const float lightOn = 1.0f - 0.68f * night;
            if (characters || ! bg)
            {
                Path tracks;
                constexpr std::array<float, 8> along { 0.75f, -0.8f, -1.3f, -1.9f, -2.5f, -3.1f, -3.7f, -60.0f };
                for (const float side : { -0.68f, 0.68f })
                {
                    for (size_t i = 0; i < along.size(); ++i) { const auto p = L.onTrack (along[i], side - 0.105f); if (i == 0) tracks.startNewSubPath (p); else tracks.lineTo (p); }
                    for (size_t i = along.size(); i-- > 0;) tracks.lineTo (L.onTrack (along[i], side + 0.105f));
                    tracks.closeSubPath();
                }
                g.setColour (Colour (0xff2a120a).withAlpha (0.30f));
                g.fillPath (tracks);
                std::vector<juce::Line<float>> cleats;
                const float every = 0.165f, off = (float) std::fmod (m.way, (double) every);
                for (int i = 0; i < 46; ++i)
                {
                    const float x = -0.9f - off - (float) i * every * (1.0f + (float) (i / 16));
                    for (const float side : { -0.68f, 0.68f })
                        cleats.push_back ({ L.onTrack (x, side - 0.10f), L.onTrack (x, side + 0.10f) });
                }
                g.setColour (Colour (0xff1c0c07).withAlpha (0.30f));
                fillSegments (g, cleats, juce::jmax (0.8f, L.metre * 0.016f));
            }

            // stones that go by: always the same ones, coming round again far off to the side; none in the rover's way
            const auto lying = marsStones (r, L, st);
            enum Which { behind, climbed, before };
            auto stones = [&] (Which which)
            {
                for (const auto& q : lying)
                {
                    if ((q.climbed ? climbed : (q.z < -0.9f ? before : behind)) != which) continue;
                    const float seenAs = q.size / 0.42f * mars::eyeAway / (mars::eyeAway + q.z);
                    const int size = juce::jlimit (0, 6, (int) std::ceil (std::log (juce::jmax (0.05f, seenAs) / 0.30f) / std::log (1.33f)));
                    const float to = L.metre * 0.30f * std::pow (1.33f, (float) size);                 // (pictures of seven sizes, each a third larger than the one before; laid down at any size between them, or a stone would jump from one to the next)
                    const auto& pic = marsPart (m.rocks[(size_t) (q.pic * 7 + size)], mars::stone, to * scale / mars::stoneMetre, q.pic % 3, q.pic / 3);
                    stampTurned (g, st, pic, Point<float> (-mars::stone.left, mars::stone.top) * (to * scale), q.climbed ? L.onTrack (q.ahead, q.beside) : L.onGround (q.x, q.z), 0.0f, scale, lightOn, nullptr, L.metre * seenAs / to);
                }
            };
            stones (behind);
            marks();

            // the rover
            if (characters || ! bg)
            {
                const Point<float> origin (L.roverX, L.ground);
                auto put = [&] (const juce::Image& pic, const mars::Shot& s, Point<float> at) { stamp (g, st, pic, at + Point<float> (s.left, -s.top) * L.metre, scale, lightOn); };
                put (m.shadow, mars::shadow, origin);
                stones (climbed);
                const auto steel = Colour (0xff6b5b51).interpolatedWith (Colour (0xff14121c), night * 0.85f), shine = Colour (0xffc9ad97).interpolatedWith (Colour (0xff3a3a4a), night * 0.85f);
                const auto joint_ = Colour (0xffdd6a2a).interpolatedWith (Colour (0xff2c1a18), night * 0.85f);
                // the body is one picture, which swings about its middle; what is fixed to it swings along
                const auto middle = L.at (0.0f, 0.8f, 0.0f), swung = middle.translated (0.0f, -m.lift * L.metre);
                const float angle = -m.nose * std::cos (mars::heading), ca = std::cos (angle), sa = std::sin (angle);
                auto onBody = [&] (float x, float y, float z) { const auto p = L.at (x, y, z) - middle; return swung + Point<float> (ca * p.x - sa * p.y, sa * p.x + ca * p.y); };
                auto side = [&] (int which)
                {
                    const float z = which == 0 ? -1.0f : 1.0f, w = L.metre * 0.064f;
                    // (seen from the side its leaning does not show)
                    const auto l = mars::legs (m.feet[(size_t) which], m.lift, m.nose, 0.0f, z);
                    auto see = [&] (Point<float> p, float away) { return L.at (p.x, p.y, away * z); };
                    const auto pivot = see (l.pivot, 0.515f), joint = see (l.joint, 0.545f), knee = see (l.knee, 0.535f), front = see (l.front, 0.565f), mid = see (l.middle, 0.565f), back = see (l.back, 0.565f);
                    auto spring = [&] (Point<float> a, Point<float> b)
                    {
                        const auto d = b - a;
                        const float len = juce::jmax (1.0f, d.getDistanceFromOrigin()), R = L.metre * 0.050f, thick = juce::jmax (0.8f, L.metre * 0.027f);
                        const auto u = d / len, n = Point<float> (-u.y, u.x) * R;
                        g.setColour (steel.darker (0.6f));                g.drawLine ({ a, b }, juce::jmax (1.0f, L.metre * 0.030f));
                        g.setColour (shine.brighter (0.25f));             g.drawLine ({ a, a + d * 0.60f }, juce::jmax (1.0f, L.metre * 0.045f));
                        std::vector<juce::Line<float>> behind, before;
                        for (int i = 0; i < 5; ++i)
                        {
                            auto coil = [&] (float t, float s_) { return a + d * (0.10f + 0.80f * t / 5.0f) + n * s_; };
                            before.push_back ({ coil ((float) i, -1.0f), coil ((float) i + 0.5f, 1.0f) });
                            behind.push_back ({ coil ((float) i + 0.5f, 1.0f), coil ((float) i + 1.0f, -1.0f) });
                        }
                        g.setColour (joint_.darker (0.9f));               fillSegments (g, behind, thick);
                        g.setColour (joint_.brighter (0.10f));            fillSegments (g, before, thick);
                        g.setColour (steel.darker (0.2f));                fillSegments (g, { { a + d * 0.08f - n * 1.25f, a + d * 0.08f + n * 1.25f }, { a + d * 0.92f - n * 1.25f, a + d * 0.92f + n * 1.25f } }, thick);
                    };
                    auto beams = [&]
                    {
                        if (which == 0) for (size_t i = 0; i < 2; ++i) spring (onBody (i == 0 ? 0.42f : -0.285f, 0.985f, -0.53f), see (l.springFoot[i], 0.53f));
                        Path legs_;
                        legs_.startNewSubPath (front); legs_.lineTo (knee); legs_.lineTo (pivot); legs_.lineTo (joint);
                        legs_.startNewSubPath (mid); legs_.lineTo (joint); legs_.lineTo (back);
                        g.setColour (steel.darker (which == 0 ? 0.35f : 0.9f));
                        g.strokePath (legs_, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                        g.setColour (which == 0 ? steel.brighter (0.15f) : steel.darker (0.5f));
                        g.strokePath (legs_, juce::PathStrokeType (w * 0.62f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (-w * 0.10f, -w * 0.12f));
                        if (which == 0)
                        {
                            g.setColour (shine.withAlpha (0.75f));
                            g.strokePath (legs_, juce::PathStrokeType (juce::jmax (0.7f, w * 0.16f)), juce::AffineTransform::translation (-w * 0.16f, -w * 0.28f));
                            struct Pin { Point<float> at; float R; Colour colour; };
                            for (const auto& pin : { Pin { pivot, 0.078f, joint_ }, Pin { joint, 0.052f, joint_ }, Pin { knee, 0.046f, shine } })
                            {
                                g.setColour (pin.colour.darker (0.5f)); g.fillEllipse (Rectangle<float> (pin.R * 2.0f * L.metre, pin.R * 2.0f * L.metre).withCentre (pin.at));
                                g.setColour (pin.colour);               g.fillEllipse (Rectangle<float> (pin.R * 1.7f * L.metre, pin.R * 1.7f * L.metre).withCentre (pin.at.translated (-L.metre * 0.008f, -L.metre * 0.010f)));
                            }
                        }
                    };
                    auto roll = [&]
                    {
                        auto& pics = which == 0 ? m.wheels : m.wheelsFar;
                        const double turned_ = m.way / (double) mars::wheelR / ((double) pi * 2.0 / 5.0);          // in fifths of a turn
                        const int step = (int) ((turned_ - std::floor (turned_)) * mars::wheelSteps) % mars::wheelSteps;
                        const auto& pic = marsPart (pics[(size_t) step], mars::wheel, L.metre * scale / mars::perMetre * (which == 0 ? 1.06f : 0.93f), step);
                        for (const auto& hub : { l.front, l.middle, l.back })
                            stampTurned (g, st, pic, Point<float> ((float) pic.getWidth(), (float) pic.getHeight()) * 0.5f, L.at (hub.x, hub.y, 0.68f * z), 0.0f, scale, lightOn * (which == 0 ? 1.0f : 0.80f));
                    };
                    if (which == 0) { beams(); roll(); } else { roll(); beams(); }
                };
                auto fixed = [&] (const juce::Image& pic, const mars::Shot& s, Point<float> about, Point<float> to, const std::vector<std::array<int, 2>>* spans = nullptr) { stampTurned (g, st, pic, Point<float> (about.x - s.left, s.top - about.y) * (L.metre * scale), to, angle, scale, lightOn, spans); };
                // dust behind the wheels: behind them while it is among them, before everything once it lies behind the last one
                auto dust = [&] (bool before)
                {
                    const float c = std::cos (mars::heading), s = std::sin (mars::heading);
                    for (const auto& p : m.puffs)
                    {
                        const float age = p.age / p.life, size = p.size * (0.7f + 1.9f * age), near_ = mars::eyeAway / juce::jmax (2.0f, mars::eyeAway + p.z);
                        const float past = juce::jlimit (-1.0f, 1.0f, (-1.10f - (c * p.x - s * p.z)) / 0.25f), part = (before ? past : -past) * (1.0f - age) * juce::jmin (1.0f, age * 8.0f);       // (a moment thinner as it comes out from behind them)
                        if (part > 0.05f) softGlow (g, st, L.onGround (p.x, p.z).translated (0.0f, -(p.y + size * 0.35f) * L.metre * near_), size * L.metre * near_, sand.brighter (0.12f).withAlpha (0.44f * part * lightOn));
                    }
                };
                dust (false);
                side (1);
                fixed (m.body, mars::body, mars::seen (0.0f, 0.8f, 0.0f), swung, &m.bodyFrom);
                {
                    // a pennant in the wind; the side of it that turns away is darker
                    const auto mast = onBody (-0.752f, 2.08f, 0.36f);
                    const float clock = draw::animClock (in.seconds), wind = 0.35f + 0.65f * juce::jmin (1.0f, m.light + storm);
                    auto at = [&] (float q, float half) { return mast + Point<float> (0.44f * q * (0.75f + 0.25f * wind), half + 0.12f * q * (1.0f - wind) + 0.045f * q * std::sin (q * 6.0f - clock * (4.0f + 7.0f * wind))) * L.metre; };
                    Path flag, fold;
                    for (int way = 0; way < 2; ++way)
                        for (int i = 0; i <= 8; ++i)
                        {
                            const float q = (float) (way == 0 ? i : 8 - i) / 8.0f, half = 0.085f * (1.0f - q);
                            const auto p = at (q, way == 0 ? -half : half), n = at (q, way == 0 ? half * 0.15f : half);
                            if (way == 0 && i == 0) { flag.startNewSubPath (p); fold.startNewSubPath (n); } else { flag.lineTo (p); fold.lineTo (n); }
                        }
                    flag.closeSubPath(); fold.closeSubPath();
                    g.setColour (joint_);                  g.fillPath (flag);
                    g.setColour (joint_.darker (0.35f));   g.fillPath (fold);
                }
                side (0);
                // the head; asleep when there is nothing to hear
                const auto neck = onBody (mars::neckX, mars::neckY, mars::neckZ) + Point<float> (0.0f, m.nod * L.metre * 0.050f);
                const bool sleeps = night > 0.72f;
                const int turn = juce::jlimit (0, mars::turns - 1, juce::roundToInt ((m.turn - mars::firstTurn) / mars::turnStep));
                const float headTo = L.metre * scale / mars::headMetre;
                fixed (sleeps ? marsPart (m.asleep, mars::asleep, headTo) : marsPart (m.heads[(size_t) (m.mood * mars::turns + turn)], mars::head, headTo, turn, m.mood), sleeps ? mars::asleep : mars::head, {}, neck);
                // its lamps come on in the dusk; asleep, only a small red one tells that it is well
                const float lamps = juce::jlimit (0.0f, 1.0f, night * 2.2f) * (sleeps ? 0.0f : 1.0f);
                if (lamps > 0.02f) for (const float z : { -0.34f, 0.34f }) softGlow (g, st, onBody (0.80f, 1.02f, z), L.metre * 0.34f, Colour (0xffffe0ad).withAlpha (0.65f * lamps));
                if (sleeps)
                {
                    const float blink = juce::jmax (0.0f, std::sin (draw::animClock (in.seconds) * 2.1f));
                    softGlow (g, st, onBody (0.53f, 1.62f, -0.11f), L.metre * 0.22f, t[Role::accent].withAlpha (0.75f * blink));
                }
                dust (true);
            }
            else stones (climbed);
            stones (before);
        }

        // asleep, each has a lamp on its aerial that blinks in its own time: the giants (nothing else of them shows), or the two at the portal
        if (night > 0.35f && L.step > 6.0f)
        {
            auto lamp = [&] (Point<float> tip, float unit, int who)
            {
                const float blink = std::pow (juce::jmax (0.0f, std::sin (draw::animClock (in.seconds) * (0.9f + 0.7f * hash (who * 9 + 77)) + 6.28f * hash (who * 9 + 78))), 5.0f);
                const float shows = juce::jlimit (0.0f, 1.0f, (night - 0.35f) * 2.0f), R = juce::jmax (1.6f, unit * 0.075f);
                softGlow (g, st, tip, R * (2.0f + 3.0f * blink), Colour (0xffff4a30).withAlpha (shows * (0.10f + 0.45f * blink)));
                softGlow (g, st, tip, R, Colour (0xffff8a6a).withAlpha (shows * (0.35f + 0.65f * blink)));
            };
            if (card)
                for (int who = 0; who < 2; ++who)
                {
                    namespace K = mars::keeper;
                    const auto foot = mars::lamp[(size_t) K::heads[(size_t) who]];
                    const float U = L.keeper(), a = m.gate.tilt[(size_t) who], x = (std::cos (K::yaw) * foot.x - std::sin (K::yaw) * foot.y) * K::headUnit, y = (mars::chin[(size_t) K::heads[(size_t) who]] + mars::lampUp) * K::headUnit;
                    const float back = m.gate.lean[(size_t) who], up = K::neckY - K::hip;
                    const Point<float> on (std::cos (back) * K::neckX - std::sin (back) * up + std::cos (a) * x - std::sin (a) * y, K::hip + std::sin (back) * K::neckX + std::cos (back) * up + std::sin (a) * x + std::cos (a) * y);
                    lamp ({ L.gate.x + (who == 0 ? -1.0f : 1.0f) * (K::aside - on.x) * U, L.horizon - on.y * U }, U * 0.35f, who + 40);
                }
            else
                for (int b = 0; b < 24; ++b)
                {
                    const int cell = m.shown[(size_t) b];
                    const auto foot = mars::lamp[(size_t) (cell / mars::looks)];
                    const float a = mars::lookStep * (float) (cell % mars::looks - mars::looks / 2);
                    lamp ({ L.left + L.step * ((float) b + 0.5f) + L.giant * (std::cos (a) * foot.x - std::sin (a) * foot.y), L.horizon - L.rise * m.bands[(size_t) b] - mars::lampUp * L.giant }, L.giant, b);
                }
        }

        // the helicopter over the loudest giant, or over the portal, and what it found there
        const bool there = m.drone.getDistanceFrom (m.aim) < L.keeper() * 0.75f;
        if (characters || ! bg)
        {
            const auto d = m.drone;
            const float size = L.droneSize (card), lightOn = 1.0f - 0.80f * night;
            // it leans into its flight
            const float bank = juce::jlimit (-0.32f, 0.32f, m.droneV.x / juce::jmax (1.0f, size * 9.0f)), cb = std::cos (bank), sb = std::sin (bank);
            auto onIt = [&] (float x, float y) { return d + Point<float> (cb * x - sb * y, sb * x + cb * y) * size; };
            const bool shines = card ? m.gate.open > 0.03f && there : m.loudest.band >= 0 && ! in.silent;
            if (shines)
            {
                // a lamp under its belly, which looks its find over: a beam in the dust, and the light where it falls
                const auto white = alt.interpolatedWith (juce::Colours::white, 0.62f);
                const float clock = draw::animClock (in.seconds), wide = card ? L.keeper() * 0.10f : L.step * 0.46f;
                const auto aim = (card ? m.aim : Point<float> (m.aim.x, L.horizon - L.rise * m.bands[(size_t) m.loudest.band])).translated (std::sin (clock * 1.9f) * wide * 0.30f, 0.0f), from = onIt (0.0f, 0.13f);
                if (aim.y > from.y + 3.0f)
                {
                    m.read.beam = from.getDistanceFrom (aim);
                    lightBeam (g, st, from, aim.translated (0.0f, wide * 0.12f), size * 0.05f, wide, white.withAlpha ((card ? 0.62f : 0.50f) + 0.30f * beat), (float) std::fmod (clock, 64.0f));
                    softGlow (g, st, from, size * (0.17f + 0.06f * beat), white.withAlpha (0.95f));
                }
                if (! card) softGlow (g, st, aim.translated (0.0f, wide * 0.10f), wide * 0.80f, white.withAlpha (0.46f + 0.26f * beat));
            }
            if (! card)
            {
                stampTurned (g, st, m.drone_, Point<float> (-mars::drone.left, mars::drone.top - 0.36f) * (size * k), d, bank, k, lightOn);
                // two rotors, one against the other: seen from the side, too fast for the eye
                for (int i = 0; i < 2; ++i)
                {
                    const auto hub = onIt (0.0f, -(0.250f + 0.075f * (float) i));
                    const float R = 0.62f * size, swing = std::cos (m.rotor * (i == 0 ? 1.0f : -1.13f) + (float) i * 1.2f);
                    if (m.flying > 0.05f) { g.setColour (Colour (0xfff2dcc8).withAlpha (0.20f * m.flying * lightOn)); Path blur; blur.addEllipse (Rectangle<float> (R * 2.0f, R * 0.26f).withCentre (hub)); g.fillPath (blur, juce::AffineTransform::rotation (bank, hub.x, hub.y)); }
                    g.setColour (Colour (0xff2a211e).withAlpha (0.45f + 0.45f * (1.0f - m.flying)));
                    const Point<float> blade (R * swing, R * (0.10f * (i == 0 ? 1.0f : -1.0f) + sb) * swing);
                    g.drawLine ({ hub - blade, hub + blade }, juce::jmax (0.9f, size * 0.035f));
                }
            }
        }

        // sand that runs off the two when they heave
        if (card && ! bg && ! m.gate.sand.empty())
        {
            const float U = L.keeper();
            for (const auto& p : m.gate.sand)
            {
                const float fade = juce::jlimit (0.0f, 1.0f, juce::jmin (p.age * 8.0f, (p.y - 0.02f) * 9.0f)), R = U * (0.010f + 0.030f * p.age) * p.size;
                softGlow (g, st, { L.gate.x + p.x * U, L.horizon - p.y * U }, juce::jmax (1.5f, R * 1.6f), Colour (0xffe0a070).withAlpha (0.55f * fade * (1.0f - 0.8f * night)));
            }
        }

        // sand in the wind: the highs
        const float grains = in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.high);
        if (const int many = juce::roundToInt ((float) (bg ? 24 : 46) * juce::jmin (1.0f, grains * 1.3f + storm)); many > 0)
        {
            std::vector<juce::Line<float>> blown;
            const float clock = draw::animClock (in.seconds);
            for (int i = 0; i < many; ++i)
            {
                const float pace = 0.55f + 1.1f * hash (i * 11 + 5) + 1.2f * storm, y = L.horizon + (r.getBottom() - L.horizon) * (0.06f + 0.92f * hash (i * 11 + 7)), at = clock * pace * 0.55f + hash (i * 11 + 9), way = at - std::floor (at);
                const float x = r.getX() + r.getWidth() * (way * 1.2f - 0.1f), len = L.metre * (0.12f + 0.30f * hash (i * 11 + 13)) * pace;
                const float dip = std::sin (at * 9.0f + (float) i) * r.getHeight() * 0.012f;
                blown.push_back ({ { x, y + dip }, { x + len, y + dip - len * 0.05f } });
            }
            g.setColour (Colour (0xfff0c49a).withAlpha (juce::jlimit (0.0f, 0.55f, 0.10f + 0.32f * grains + 0.25f * storm)));
            fillSegments (g, blown, juce::jmax (0.8f, L.metre * 0.011f));
        }
        // clipping: a wall of dust goes over it all
        if (storm > 0.01f)
        {
            g.setColour (Colour (0xffb5532a).withAlpha (0.42f * storm));
            g.fillRect (r);
            // its clouds, one after the other from the left
            for (int i = 0; i < 9; ++i)
            {
                const float pace = 0.8f + 0.5f * hash (i + 51), way = m.stormWay * pace - 0.55f * hash (i + 91), at = way - std::floor (juce::jmax (0.0f, way));
                const float y = r.getY() + r.getHeight() * ((float) i + 0.5f) / 9.0f, R = juce::jmax (r.getHeight() * 0.32f, L.metre * 1.2f) * (0.8f + 0.5f * hash (i + 71));
                if (at > 0.0f) softGlow (g, st, { r.getX() - R + (r.getWidth() + 2.0f * R) * at, y }, R, Colour (0xffd98a52).withAlpha (0.60f * storm));
            }
        }
        if (bg) return;

        // what else there is to read: the loudest frequency beside the helicopter, the time there
        if (card) marks();
        if (const bool tells = card ? in.width >= 0.0f && m.gate.open > 0.05f && there : m.loudest.band >= 0; tells && ! in.silent && night < 0.3f)
        {
            const auto text = card ? "WIDTH " + juce::String (juce::roundToInt (in.width * 100.0f)) + " %" : shortHertz (m.loudest.hz);
            const float w = textWidth (font, text) + 4.0f, off = card ? L.droneSize (true) * 0.71f : L.metre * 0.44f;
            auto beside = [&] (bool right) { return Rectangle<float> (right ? m.drone.x + off : m.drone.x - off - w, m.drone.y - font.getHeight() * 0.7f, w, font.getHeight()); };
            Rectangle<float> box;
            if (card)
            {
                // beside it, above it, on the sand below the portal or beyond the right-hand machine: the first of these places where
                // it hides neither a face, nor the lamps, nor the rover, nor the sun.  It stays where it is while it can
                namespace K = mars::keeper;
                const float U = L.keeper(), glare = L.unit * 0.07f;
                std::array<Rectangle<float>, 8> taken;
                size_t many = 0;
                for (const float side : { -1.0f, 1.0f })
                {
                    taken[many++] = Rectangle<float> (0.44f * U, 0.42f * U).withCentre ({ L.gate.x + side * (K::aside - 0.02f) * U, L.horizon - 1.02f * U });
                    const float back = m.gate.lean[side < 0.0f ? 0 : 1], x = -std::cos (back) * K::shoulderX - std::sin (back) * (K::shoulderY - K::hip), y = K::hip - std::sin (back) * K::shoulderX + std::cos (back) * (K::shoulderY - K::hip);
                    taken[many++] = Rectangle<float> (0.44f * U, 0.44f * U).withCentre ({ L.gate.x + side * (K::aside - x) * U, L.horizon - y * U });
                }
                if (! L.small) taken[many++] = clockAt.withLeft (clockAt.getRight() - textWidth (font, "MARS TIME 00:00"));
                const size_t always = many;                    // (in a tiny window it may be before the sun or the rover, never before what can be read)
                taken[many++] = Rectangle<float> (glare * 2.0f, glare * 2.0f).withCentre (L.sun);
                taken[many++] = Rectangle<float> (L.at (-1.25f, 2.2f, 0.0f), L.at (1.25f, 0.0f, 0.0f));
                const float high = font.getHeight();
                const std::array<Rectangle<float>, 5> places { beside (true), beside (false), Rectangle<float> (w, high).withCentre ({ m.drone.x, m.drone.y - L.droneSize (true) * 0.44f - high * 0.8f }),
                                                               Rectangle<float> (w, high).withCentre ({ L.gate.x, L.horizon + high * 1.1f }), Rectangle<float> (w, high).withCentre ({ L.gate.x + 1.50f * U + w * 0.5f, L.horizon - 0.62f * U }) };
                auto free = [&] (int i, float margin, bool strict)
                {
                    const auto b = places[(size_t) i].expanded (3.0f + margin, 1.0f + margin);
                    if (! r.reduced (2.0f).contains (b)) return false;
                    for (size_t k = 0; k < (strict ? many : always); ++k) if (taken[k].intersects (b)) return false;
                    return true;
                };
                int best = 0;
                while (best < 10 && ! free (best % 5, best < 5 ? 3.0f : 1.0f, best < 5)) ++best;
                m.foundFree = best < m.foundAt ? m.foundFree + st.dt : 0.0f;
                if (m.foundAt > 9 || ! free (m.foundAt % 5, 0.0f, m.foundAt < 5) || m.foundFree > 2.0f) { m.foundAt = best; m.foundFree = 0.0f; }
                if (m.foundAt < 10) box = places[(size_t) (m.foundAt % 5)];            // (no room at all: not there, rather than over something)
            }
            else
            {
                // to the right of it, unless that is outside, or before the sun and there is room to the left
                const float glare = L.unit * 0.07f;
                const bool before = beside (true).expanded (2.0f).intersects (Rectangle<float> (glare * 2.0f, glare * 2.0f).withCentre (L.sun));
                box = beside (beside (true).getRight() < r.getRight() - 6.0f && ! (before && beside (false).getX() > r.getX() + 6.0f));
            }
            if (! box.isEmpty())
            {
            box.setX (juce::jlimit (r.getX() + 6.0f, juce::jmax (r.getX() + 6.0f, r.getRight() - w - 6.0f), box.getX()));
            box.setY (juce::jlimit (r.getY() + 4.0f, r.getBottom() - box.getHeight() - 4.0f, box.getY()));
            sceneText (g, { text }, box, font, alt.interpolatedWith (juce::Colours::white, 0.55f), juce::Justification::centred, plate);
            m.read.found = box.expanded (1.0f);
            }
        }
        const auto corner = clockAt;
        const auto now = marsClock (juce::Time::currentTimeMillis());
        if (! L.small) m.read.clock = corner.withLeft (corner.getRight() - textWidth (font, "MARS TIME " + now)).expanded (3.0f, 1.0f);
        if (! L.small) sceneText (g, { "MARS TIME " + now, "MARS " + now }, corner, font, ink.withAlpha (0.85f), juce::Justification::centredRight, plate);
    }

    //==========================================================================
    //  10  ISOMETRIC SPECTRUM (Lab Cream / Carbon / Signal): the last few
    //  seconds of the spectrum as a field of 3D blocks, clean and graphic,
    //  the newest row in front, older rows marching back and fading
    //==========================================================================
    /** Lab Cream's data card: the energy of the lows, mids and highs, and where the loudest band is. */
    template <typename Heat>
    void labCreamCard (juce::Graphics& g, Rectangle<float> card, const Theme& t, const Input& in, Heat&& heat)
    {
        const auto ink = t[Role::screenText], paper = t[Role::screen];
        g.setColour (paper.brighter (0.08f).withAlpha (0.9f));
        g.fillRoundedRectangle (card, 4.0f);
        g.setColour (ink.withAlpha (0.25f));
        g.drawRoundedRectangle (card, 4.0f, 1.0f);
        auto inner = card.reduced (juce::jmin (8.0f, card.getWidth() * 0.06f), juce::jmin (6.0f, card.getHeight() * 0.07f));
        const auto font = labelFont (juce::jlimit (8.5f, 11.0f, inner.getHeight() * 0.18f));
        // the loudest band, as the frequency in its middle
        int top = 0;
        for (int b = 1; b < 24; ++b) if (in.bands[(size_t) b] > in.bands[(size_t) top]) top = b;
        const float f = Bands::frequency ((float) top + 0.5f);
        const auto value = in.silent ? juce::String ("--") : "~" + (f >= 1000.0f ? juce::String (f / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz");
        sceneText (g, { "PEAK BAND  " + value, "PEAK " + value, value }, inner.removeFromTop (inner.getHeight() * 0.28f), font, ink.withAlpha (0.75f), juce::Justification::centredLeft);
        const char* names[] = { "LOW", "MID", "HIGH" };
        const float vals[] = { in.low, in.mid, in.high };
        const float nameW = juce::jmax (inner.getWidth() * 0.24f, textWidth (font, "HIGH") + 6.0f);
        g.setFont (font);
        for (int i = 0; i < 3; ++i)
        {
            auto row = inner.removeFromTop (inner.getHeight() / (float) (3 - i));
            g.setColour (ink.withAlpha (0.6f));
            g.drawText (names[i], row.removeFromLeft (nameW), juce::Justification::centredLeft, false);
            auto bar = row.reduced (0.0f, row.getHeight() * 0.28f);
            g.setColour (ink.withAlpha (0.1f));
            g.fillRect (bar);
            g.setColour (heat (vals[i]));
            g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, vals[i])));
        }
    }

    /** Lab Cream's axis legend: FREQ, TIME and dB drawn along the chart's own axes (as the blocks are laid out
        in this view), so it reads as a key to the chart; the dB arrow breathes with the level.  (It used to
        spin forever about the dB axis, telling nothing about the chart.)  Directions are on screen; TIME
        points back into the history. */
    template <typename Heat>
    void labCreamGizmo (juce::Graphics& g, Rectangle<float> bounds, Point<float> c, float len, const Theme& t, const Input& in,
                        Point<float> dFreq, Point<float> dTime, Point<float> dDb, Heat&& heat)
    {
        const auto ink = t[Role::screenText];
        auto unit = [] (Point<float> d) { const float l = std::hypot (d.x, d.y); return l > 0.0f ? d / l : d; };
        const Colour cols[] = { heat (0.15f), heat (0.55f), heat (0.95f) };
        const char* labels[] = { "FREQ", "TIME", "dB" };
        const Point<float> dirs[] = { unit (dFreq), unit (dTime), unit (dDb) };
        g.setColour (ink.withAlpha (0.12f));
        g.fillEllipse (Rectangle<float> (len * 2.6f, len * 1.0f).withCentre (c.translated (0.0f, len * 0.15f)));
        const auto font = labelFont (juce::jlimit (9.5f, 12.0f, len * 0.22f));
        for (int i = 0; i < 3; ++i)
        {
            const float grow = i == 2 ? 0.6f + 0.6f * juce::jlimit (0.0f, 1.0f, in.level) : 1.0f;
            const auto e = c + dirs[i] * (len * grow);
            g.setColour (cols[i]);
            g.drawArrow ({ c, e }, juce::jmin (2.0f, len * 0.05f + 0.8f), juce::jmin (7.0f, len * 0.2f + 2.0f), juce::jmin (7.0f, len * 0.2f + 2.0f));
            // beside the arrow's tip, always whole inside the window
            const float w = textWidth (font, labels[i]) + 2.0f, h = font.getHeight();
            const auto at = c + Point<float> (dirs[i].x * (len * grow + 5.0f + w * 0.5f), dirs[i].y * (len * grow + 4.0f + h * 0.5f));
            sceneText (g, { labels[i] }, Rectangle<float> (w, h).withCentre (at).constrainedWithin (bounds.reduced (2.0f)), font, t.caption(), juce::Justification::centred);
        }
        g.setColour (ink);
        g.fillEllipse (Rectangle<float> (5.0f, 5.0f).withCentre (c));
    }

    /** Lab Cream's side panels, in the empty corners above the field (a squarish window). */
    template <typename Heat>
    void labCreamSides (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, float slope, Heat&& heat)
    {
        const float u = juce::jmin (r.getWidth(), r.getHeight());
        labCreamCard (g, Rectangle<float> (u * 0.36f, u * 0.25f).withPosition (r.getX() + 12.0f, r.getY() + 28.0f), t, in, heat);
        // the iso field: bands run right-down, the history goes back right-up, the level stands up
        labCreamGizmo (g, r, { r.getRight() - u * 0.16f, r.getY() + u * 0.2f }, u * 0.1f, t, in,
                       { 1.0f, slope }, { 1.0f, -slope }, { 0.0f, -1.0f }, heat);
    }

    /** Lab Cream's field.  The rows stay in fixed places: nothing slides (a field gliding back a fraction
        of a block every frame read as shaking).  The newest row follows the music, quick up and calmer
        down; `rate` times a second it is kept and every row takes the place of the one in front, its
        blocks easing to their new heights in about a tenth of a second, so the history ripples back. */
    static void stepIsoRows (State& st, const Input& in, int depth, float rate)
    {
        constexpr int bands = 24;
        if ((int) st.rows.size() != depth || st.rowsShown.size() != st.rows.size())
        {
            keepNewest (st.rows, (size_t) depth);
            keepNewest (st.rowsShown, (size_t) depth);
        }
        const float dt = juce::jlimit (0.0f, 0.1f, st.dt);
        const float up = 1.0f - std::exp (-dt * 30.0f), down = 1.0f - std::exp (-dt * 9.0f);
        const float fade = std::exp (-dt * 5.0f);
        auto& live = st.rows.back();
        for (int b = 0; b < bands; ++b)
        {
            auto& v = live[(size_t) b];
            if (in.silent) { v *= fade; continue; }
            const float target = juce::jlimit (0.0f, 1.0f, in.bands[(size_t) b]);
            v += (target - v) * (target > v ? up : down);
        }
        st.scroll += dt * rate;
        if (st.scroll >= 1.0f)
        {
            st.scroll = std::fmod (st.scroll, 1.0f);
            st.rows.erase (st.rows.begin());
            st.rows.push_back (st.rows.back());
        }
        const float ease = 1.0f - std::exp (-dt * 16.0f);
        for (size_t j = 0; j < st.rows.size(); ++j)
        {
            auto& shown = st.rowsShown[j];
            const auto& target = st.rows[j];
            if (j + 1 == st.rows.size()) { shown = target; continue; }      // the newest row is already smoothed
            for (int b = 0; b < bands; ++b)
                shown[(size_t) b] += (target[(size_t) b] - shown[(size_t) b]) * ease;
        }
    }

    /** Where Lab Cream's field lies in a window, the same for the processor and for the graphics card: a block stands at
        at + band x along + moments back x back, and grows by level x up. */
    struct IsoLook
    {
        enum Kind { field, tall, wide } kind = field;
        Point<float> at, along, back, up;
        int depth = 18;
        float gap = 0.12f;
        float headH = 0.0f;                     // tall: room for the data card on top
        bool sides = false;                     // wide: a card and a gizmo at the ends
        Rectangle<float> cardArea, gizmoArea;
        float cellW = 0.0f, slope = 0.5f;       // field
        Point<float> operator() (float band, float level, float moment) const   { return at + along * band + back * moment + up * level; }
    };

    IsoLook isoLook (Rectangle<float> r, bool bg)
    {
        constexpr int bands = 24;
        IsoLook L;
        const float W = r.getWidth(), H = r.getHeight(), aspect = W / juce::jmax (1.0f, H);
        if (aspect < 0.8f)
        {
            L.kind = IsoLook::tall;
            L.depth = 7; L.gap = 0.1f;
            // the data card and the gizmo sit at the top, above the field, when there is room
            L.headH = ! bg && W > 150.0f && H > 340.0f ? juce::jmin (W * 0.5f, H * 0.2f) : 0.0f;
            const float top = r.getY() + H * 0.07f + L.headH, bottom = r.getBottom() - H * 0.04f;
            const float rowH = (bottom - top) / ((float) bands + (float) L.depth * 0.45f), dX = W * 0.028f;
            const float x0 = r.getX() + W * 0.15f, len = r.getRight() - W * 0.04f - x0 - dX * (float) L.depth;
            L.at = { x0, bottom }; L.along = { 0.0f, -rowH }; L.back = { dX, -rowH * 0.45f }; L.up = { len, 0.0f };
            return L;
        }
        if (aspect > 3.2f)
        {
            L.kind = IsoLook::wide;
            L.depth = 6; L.gap = 0.09f;
            // the side panels take their share when the strip is long enough
            auto field = r.reduced (8.0f, 0.0f);
            L.sides = ! bg && W > 480.0f && H > 70.0f;
            if (L.sides)
            {
                L.cardArea = field.removeFromLeft (juce::jmin (field.getWidth() * 0.2f, H * 1.9f)).reduced (0.0f, H * 0.16f);
                field.removeFromLeft (10.0f);
                L.gizmoArea = field.removeFromRight (juce::jmin (field.getWidth() * 0.13f, H * 1.1f));
                field.removeFromRight (6.0f);
            }
            const float bottom = r.getBottom() - H * 0.14f, topY = r.getY() + H * 0.2f;
            const float dX = field.getWidth() * 0.012f, dY = (bottom - topY) * 0.05f;
            L.at = { field.getX(), bottom }; L.along = { (field.getWidth() - dX * (float) L.depth) / (float) bands, 0.0f };
            L.back = { dX, -dY }; L.up = { 0.0f, -((bottom - topY) - dY * (float) L.depth) };
            return L;
        }
        // isometric layout that fits the area: bands run right-down, time comes left-down towards us
        // (a wide, low one gets a flatter view with fewer rows, so the blocks stay big)
        const bool strip = aspect > 2.2f;
        L.depth = strip ? 10 : 18;
        L.slope = strip ? 0.16f : 0.5f;
        const float maxH = H * (strip ? 0.5f : 0.3f);
        L.cellW = juce::jmin (W * 0.98f / (float) (bands + L.depth), (H * 0.92f - maxH) / ((float) (bands + L.depth) * L.slope));
        const float cellH = L.cellW * L.slope;
        const auto origin = Point<float> (r.getCentreX() - (float) (bands - L.depth) * L.cellW * 0.5f, r.getBottom() - H * 0.05f - (float) (bands + L.depth) * cellH);
        L.at = origin + Point<float> (-L.cellW, cellH) * (float) L.depth;
        L.along = { L.cellW, cellH }; L.back = { L.cellW, -cellH }; L.up = { 0.0f, -maxH };
        return L;
    }

    /** The isometric spectrum in a tall window: the bands stacked from the bass (bottom) to the
        highs (top), each a 3D block growing to the right with its level; the last moments stand
        behind, stepping up and to the right, fading into the paper. */
    void paintIsoTall (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto paper = t[Role::screen], ink = t[Role::screenText];     // text on the screen, not on the body
        constexpr int bands = 24;
        const auto L = isoLook (r, bg);
        const int depth = L.depth;
        stepIsoRows (st, in, depth, 5.0f);
        const float W = r.getWidth(), headH = L.headH, x0 = L.at.x, dX = L.back.x, dY = -L.back.y;
        const bool header = headH > 0.0f;
        auto P = [&] (float x, float b, float d) { return L (b, x, d); };

        const auto c0 = t[Role::meterLow], c1 = t[Role::meterMid], c2 = t[Role::meterHigh];
        auto heat = [&] (float v) { return v < 0.5f ? c0.interpolatedWith (c1, v * 2.0f) : c1.interpolatedWith (c2, (v - 0.5f) * 2.0f); };

        // the back wall: faint level lines
        const bool card = ! bg && st.world.isValid();
        {
            Path grid;
            for (int k = 0; k <= 4 && ! card; ++k)
            {
                const float x = (float) k * 0.25f;
                grid.startNewSubPath (P (x, 0.0f, 0.0f));
                grid.lineTo (P (x, (float) bands, 0.0f));
            }
            g.setColour (ink.withAlpha (0.1f));
            g.strokePath (grid, juce::PathStrokeType (0.8f));
        }

        const float gap = L.gap * 2.0f;
        auto quad = [] (Point<float> a, Point<float> b, Point<float> c, Point<float> d) { Path p; p.addQuadrilateral (a.x, a.y, b.x, b.y, c.x, c.y, d.x, d.y); return p; };
        for (int j = 0; j < depth && ! card; ++j)            // oldest (at the back) first
        {
            const auto& row = st.rowsShown[(size_t) j];
            const float age = 1.0f - (float) j / (float) (depth - 1);
            const float d0 = (float) (depth - 1 - j), d1 = d0 + 0.75f;
            for (int b = 0; b < bands; ++b)                  // bass first: each band covers the top of the one below
            {
                const float v = juce::jlimit (0.0f, 1.0f, row[(size_t) b]);
                const float x1 = juce::jmax (0.015f, v);
                const float b0 = (float) b + gap * 0.5f, b1 = (float) b + 1.0f - gap * 0.5f;
                const auto col = heat (v).interpolatedWith (paper, 0.7f * age);
                g.setColour (col.darker (0.4f));
                g.fillPath (quad (P (x1, b0, d0), P (x1, b0, d1), P (x1, b1, d1), P (x1, b1, d0)));        // end cap
                g.setColour (col.brighter (0.2f));
                g.fillPath (quad (P (0, b1, d0), P (x1, b1, d0), P (x1, b1, d1), P (0, b1, d1)));          // top
                g.setColour (col);
                g.fillPath (quad (P (0, b0, d0), P (x1, b0, d0), P (x1, b1, d0), P (0, b1, d0)));          // front
            }
        }
        // the newest spectrum as a clean line along the tips, flashing on the beat
        {
            const auto& row = st.rowsShown.back();
            Path tips;
            for (int b = 0; b < bands; ++b)
            {
                const auto p = P (juce::jmax (0.015f, juce::jlimit (0.0f, 1.0f, row[(size_t) b])), (float) b + 0.5f, 0.0f);
                if (b == 0) tips.startNewSubPath (p); else tips.lineTo (p);
            }
            g.setColour (t[Role::accent].withAlpha (0.45f + 0.55f * in.beat));
            g.strokePath (tips, juce::PathStrokeType (1.2f + 1.8f * in.beat, juce::PathStrokeType::curved));
        }
        if (bg) return;
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (labelFont (juce::jlimit (9.5f, 11.0f, W * 0.05f)));
        for (int k = 0; k < 5; ++k)
        {
            const auto p = P (0.0f, Bands::place (Bands::marks[(size_t) k].hz), 0.0f);
            g.drawText (Bands::marks[(size_t) k].text, Rectangle<float> (x0 - r.getX() - 4.0f, 12.0f).withPosition (r.getX() + 2.0f, p.y - 6.0f), juce::Justification::centredRight, false);
        }
        g.drawText ("SPECTRUM", r.reduced (8.0f, 6.0f).removeFromTop (14.0f), juce::Justification::centredLeft, false);
        if (header)
        {
            auto head = Rectangle<float> (r.getX() + 8.0f, r.getY() + 24.0f, W - 16.0f, headH - 4.0f);
            labCreamCard (g, head.removeFromLeft (head.getWidth() * 0.62f), t, in, heat);
            const float gl = juce::jmin (head.getWidth() * 0.3f, head.getHeight() * 0.3f);
            // the tall field: bands stack up, the level grows to the right, the history steps back up-right
            labCreamGizmo (g, r, head.getCentre().translated (-gl * 0.2f, gl * 0.35f), gl, t, in, { 0.0f, -1.0f }, { dX, -dY }, { 1.0f, 0.0f }, heat);
        }
    }

    /** A very wide, low strip: the spectrum seen from the front, bars along the whole width, the last
        moments stepping back behind them; the data card on the left and the gizmo on the right. */
    void paintIsoWide (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto paper = t[Role::screen], ink = t[Role::screenText];
        constexpr int bands = 24;
        const auto L = isoLook (r, bg);
        const int depth = L.depth;
        stepIsoRows (st, in, depth, 5.0f);
        const float H = r.getHeight(), dX = L.back.x, dY = -L.back.y;
        const auto cardArea = L.cardArea, gizmoArea = L.gizmoArea;
        const bool sides = L.sides, byCard = ! bg && st.world.isValid();
        auto P = [&] (float b, float y, float d) { return L (b, y, d); };

        const auto c0 = t[Role::meterLow], c1 = t[Role::meterMid], c2 = t[Role::meterHigh];
        auto heat = [&] (float v) { return v < 0.5f ? c0.interpolatedWith (c1, v * 2.0f) : c1.interpolatedWith (c2, (v - 0.5f) * 2.0f); };

        auto quad = [] (Point<float> a, Point<float> b, Point<float> c, Point<float> d) { Path p; p.addQuadrilateral (a.x, a.y, b.x, b.y, c.x, c.y, d.x, d.y); return p; };

        // the floor line and faint level lines on the back wall
        if (! byCard)
        {
            Path grid;
            for (int k = 1; k <= 3; ++k)
            {
                grid.startNewSubPath (P (0.0f, (float) k * 0.25f, (float) depth));
                grid.lineTo (P ((float) bands, (float) k * 0.25f, (float) depth));
            }
            g.setColour (ink.withAlpha (0.1f));
            g.strokePath (grid, juce::PathStrokeType (0.8f));
            g.setColour (ink.withAlpha (0.25f));
            g.drawLine ({ P (0.0f, 0.0f, 0.0f), P ((float) bands, 0.0f, 0.0f) }, 1.0f);
        }
        const float gap = L.gap * 2.0f;
        for (int j = 0; j < depth && ! byCard; ++j)          // oldest (at the back) first
        {
            const auto& row = st.rowsShown[(size_t) j];
            const float age = 1.0f - (float) j / (float) (depth - 1);
            const float d0 = (float) (depth - 1 - j), d1 = d0 + 0.7f;
            for (int b = bands - 1; b >= 0; --b)             // right to left: each bar's side shows to the right
            {
                const float v = juce::jlimit (0.0f, 1.0f, row[(size_t) b]);
                const float y1 = juce::jmax (0.012f, v);
                const float b0 = (float) b + gap * 0.5f, b1 = (float) b + 1.0f - gap * 0.5f;
                const auto col = heat (v).interpolatedWith (paper, 0.72f * age);
                g.setColour (col.darker (0.45f));
                g.fillPath (quad (P (b1, 0, d0), P (b1, 0, d1), P (b1, y1, d1), P (b1, y1, d0)));        // side
                g.setColour (col.brighter (0.2f));
                g.fillPath (quad (P (b0, y1, d0), P (b1, y1, d0), P (b1, y1, d1), P (b0, y1, d1)));      // top
                g.setColour (col);
                g.fillPath (quad (P (b0, 0, d0), P (b1, 0, d0), P (b1, y1, d0), P (b0, y1, d0)));        // front
            }
        }
        // the newest spectrum as a line along the tops, flashing on the beat
        {
            const auto& row = st.rowsShown.back();
            Path tips;
            for (int b = 0; b < bands; ++b)
            {
                const auto p = P ((float) b + 0.5f, juce::jmax (0.012f, juce::jlimit (0.0f, 1.0f, row[(size_t) b])), 0.0f);
                if (b == 0) tips.startNewSubPath (p); else tips.lineTo (p);
            }
            g.setColour (t[Role::accent].withAlpha (0.45f + 0.55f * in.beat));
            g.strokePath (tips, juce::PathStrokeType (1.2f + 1.8f * in.beat, juce::PathStrokeType::curved));
        }
        if (bg) return;
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (labelFont (juce::jlimit (9.5f, 11.0f, H * 0.075f)));
        for (int k = 0; k < 5; ++k)
        {
            const auto p = P (Bands::place (Bands::marks[(size_t) k].hz), 0.0f, 0.0f);
            g.drawText (Bands::marks[(size_t) k].text, Rectangle<float> (36.0f, 11.0f).withCentre (p.translated (0.0f, H * 0.07f)), juce::Justification::centred, false);
        }
        if (sides)
        {
            labCreamCard (g, cardArea, t, in, heat);
            const float len = juce::jmin (gizmoArea.getWidth() * 0.32f, gizmoArea.getHeight() * 0.3f);
            // the strip seen from the front: bands to the right, the level up, the history back up-right
            labCreamGizmo (g, r, gizmoArea.getCentre().translated (-len * 0.3f, len * 0.35f), len, t, in, { 1.0f, 0.0f }, { dX, -dY }, { 0.0f, -1.0f }, heat);
        }
    }

    void paintIsoSpectrum (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto paper = t[Role::screen], ink = t[Role::screenText];     // text on the screen, not on the body
        const bool card = ! bg && st.world.isValid();
        if (card) showWorld (g, r, st);
        else
        {
            if (skyNeedsUpdate (st, r))
                st.sky = gradientImage (st, r.toNearestInt(), paper.brighter (0.06f), paper.darker (0.12f), 1.0f);
            g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        }

        const auto L = isoLook (r, bg);
        if (L.kind == IsoLook::tall) { paintIsoTall (g, r, t, in, st, bg); return; }    // a tall window: its own layout
        if (L.kind == IsoLook::wide) { paintIsoWide (g, r, t, in, st, bg); return; }    // a long strip: seen from the front
        constexpr int bands = 24;
        const int depth = L.depth;
        stepIsoRows (st, in, depth, 6.0f);
        const float slope = L.slope, maxH = -L.up.y, cellW = L.cellW;
        const bool strip = depth < 18;
        auto iso = [&] (float i, float j, float hgt) { return L (i, 0.0f, (float) depth - j).translated (0.0f, -hgt); };

        const auto c0 = t[Role::meterLow], c1 = t[Role::meterMid], c2 = t[Role::meterHigh];
        auto heat = [&] (float v) { return v < 0.5f ? c0.interpolatedWith (c1, v * 2.0f) : c1.interpolatedWith (c2, (v - 0.5f) * 2.0f); };

        // floor grid: it never moves, so it goes into the backdrop picture once (stroked every frame it was
        // a fifth of the scene's cost); this first frame draws it too
        if (! card && st.gridBakedFor != st.skyFor)
        {
            std::vector<juce::Line<float>> grid;
            for (int b = 0; b <= bands; ++b) grid.push_back ({ iso ((float) b, 0, 0), iso ((float) b, (float) depth, 0) });
            for (int j = 0; j <= depth; ++j) grid.push_back ({ iso (0, (float) j, 0), iso ((float) bands, (float) j, 0) });
            g.setColour (ink.withAlpha (0.12f));
            fillSegments (g, grid, 0.8f);
            Canvas sgCanvas (st.sky); auto& sg = sgCanvas.g;
            sg.addTransform (juce::AffineTransform::translation (-r.getX(), -r.getY()));
            sg.setColour (ink.withAlpha (0.12f));
            fillSegments (sg, grid, 0.8f);
            st.gridBakedFor = st.skyFor;
        }
        // blocks, back to front (j = 0 is the oldest row, at the back)
        const float gap = L.gap;
        for (int j = 0; j < depth && ! card; ++j)
        {
            const auto& row = st.rowsShown[(size_t) j];
            const float age = 1.0f - (float) j / (float) (depth - 1);        // 0 newest .. 1 oldest
            const float jj = (float) j;                                        // fixed places: nothing slides
            for (int b = 0; b < bands; ++b)          // left to right: each block covers the one behind it
            {
                const float v = juce::jlimit (0.0f, 1.0f, row[(size_t) b]);
                const float hgt = juce::jmax (1.5f, v * maxH);
                const float i0 = (float) b + gap, i1 = (float) b + 1.0f - gap;
                const float j0 = jj + gap, j1 = jj + 1.0f - gap;
                auto top = heat (v).interpolatedWith (paper, 0.65f * age);
                const auto left = top.darker (0.35f), right = top.darker (0.6f);
                Path tp, lp, rp;
                tp.addQuadrilateral (iso (i0, j0, hgt).x, iso (i0, j0, hgt).y, iso (i1, j0, hgt).x, iso (i1, j0, hgt).y,
                                     iso (i1, j1, hgt).x, iso (i1, j1, hgt).y, iso (i0, j1, hgt).x, iso (i0, j1, hgt).y);
                lp.addQuadrilateral (iso (i0, j1, hgt).x, iso (i0, j1, hgt).y, iso (i1, j1, hgt).x, iso (i1, j1, hgt).y,
                                     iso (i1, j1, 0).x, iso (i1, j1, 0).y, iso (i0, j1, 0).x, iso (i0, j1, 0).y);
                rp.addQuadrilateral (iso (i1, j0, hgt).x, iso (i1, j0, hgt).y, iso (i1, j1, hgt).x, iso (i1, j1, hgt).y,
                                     iso (i1, j1, 0).x, iso (i1, j1, 0).y, iso (i1, j0, 0).x, iso (i1, j0, 0).y);
                if (hgt > 2.5f)            // a block barely off the floor: its sides are slivers the top covers
                {
                    g.setColour (left);  g.fillPath (lp);
                    g.setColour (right); g.fillPath (rp);
                }
                g.setColour (top);   g.fillPath (tp);
            }
        }
        // the newest row: a clean outline that flashes on the beat
        {
            const float jj = (float) (depth - 1);
            Path front;
            front.startNewSubPath (iso (0, jj + 1.0f, 0));
            front.lineTo (iso ((float) bands, jj + 1.0f, 0));
            g.setColour (t[Role::accent].withAlpha (0.5f + 0.5f * in.beat));
            g.strokePath (front, juce::PathStrokeType (1.5f + 2.0f * in.beat));
        }
        if (bg) return;
        // labels: a clean information-design touch
        g.setColour (ink.withAlpha (0.7f));
        g.setFont (labelFont (juce::jlimit (9.5f, 13.0f, r.getHeight() * 0.03f)));
        for (int k = 0; k < 5; ++k)
        {
            const auto p = iso (Bands::place (Bands::marks[(size_t) k].hz), (float) depth + 0.3f, 0.0f);
            if (cellW < 6.0f) break;
            // (whole inside the picture: a "40" cut by the edge read "0")
            g.drawText (Bands::marks[(size_t) k].text, Rectangle<float> (textWidth (g.getCurrentFont(), Bands::marks[(size_t) k].text) + 2.0f, 12.0f).withCentre (p.translated (-6.0f, 8.0f)).constrainedWithin (r.reduced (7.0f, 2.0f)),
                        juce::Justification::centred, false);
        }
        g.drawText ("SPECTRUM / TIME", r.reduced (10.0f, 8.0f).removeFromTop (14.0f), juce::Justification::centredLeft, false);
        if (! strip && r.getWidth() > 380.0f && r.getHeight() > 260.0f)
            labCreamSides (g, r, t, in, slope, heat);
    }

    //==========================================================================
    //  11  TUNNEL (Dusk): neon rings rushing at you, swelling with the spectrum
    //==========================================================================
    constexpr float tunnelLength = 3120.0f;
    void paintTunnel (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        // (after a quarter of an hour it begins again where it began: every figure of it fits into this length)
        st.tunnelZ = std::fmod (st.tunnelZ + st.dt * (0.6f + 2.5f * in.level + 2.0f * in.beat), tunnelLength);
        st.spin = std::fmod (st.spin + st.dt * (0.15f + 0.5f * in.mid), 2.0f * pi);
        // a beat sends a wave of light down the tunnel
        if (in.beat > 0.8f && st.hwBeat <= 0.8f && ! in.silent) st.wave = { 0.0f, in.beat };
        st.hwBeat = in.beat;
        st.wave.x += st.dt * 24.0f;
        st.wave.y *= std::exp (-st.dt * 1.6f);
        if (! bg && st.world.isValid()) { showWorld (g, r, st); return; }
        g.setColour (t[Role::screen].darker (0.5f));
        g.fillRect (r);
        const auto c = r.getCentre().translated (std::sin (draw::animClock (in.seconds) * 0.5f) * r.getWidth() * 0.05f, std::cos (draw::animClock (in.seconds) * 0.4f) * r.getHeight() * 0.05f);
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
                const float a = (float) i / (float) sides * 2.0f * pi + st.spin + (float) idx * (2.0f * pi / 52.0f);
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

    //------------------------------------------------------------------ the traffic
    // z of a car is its rear bumper, in metres ahead of the driver's eyes; it reaches forward from there
    bool  isLorry (const State::Car& c)      { return c.seed % 5 == 2; }
    float carLength (const State::Car& c)    { return isLorry (c) ? 11.8f : 4.5f; }
    float carHalf (const State::Car& c)      { return isLorry (c) ? 1.30f : 1.0f; }
    constexpr float ourFront = 1.9f, ourRear = -2.4f, ourHalf = 0.95f;

    /** The fastest one may go and still stop behind whatever is `gap` metres ahead and does `itsSpeed`. */
    float speedBehind (float itsSpeed, float gap, float brakes)
    {
        return itsSpeed + (gap > 0.0f ? std::sqrt (2.0f * brakes * gap) : gap * 3.0f);
    }

    /** One short step: everybody keeps a distance from which they can still stop, so nobody ever drives through anybody. */
    void driveOn (const Input& in, State& st, float dt, bool hit)
    {
        constexpr float ourBrakes = 20.0f, theirBrakes = 7.0f, ourRoom = 4.0f, theirRoom = 3.5f, side = 0.45f;
        // who is in the way of our car while it is anywhere between `from` and `to`
        auto between = [&] (const State::Car& c, float from, float to)
        {
            const float room = carHalf (c) + ourHalf + side;
            return c.x > juce::jmin (from, to) - room && c.x < juce::jmax (from, to) + room;
        };
        auto isAhead = [] (const State::Car& c) { return c.z + 0.5f * carLength (c) > 0.5f * (ourFront + ourRear); };

        const float wantV = in.silent ? 19.0f : 25.0f + 38.0f * in.level + 8.0f * in.low;   // m/s: 70 .. 250 km/h
        // the nearest one ahead in a lane, and the seconds until we would have to brake for it
        struct Ahead { float gap = 400.0f, v = 100.0f, time = 60.0f; };
        auto aheadIn = [&] (float from, float to)
        {
            Ahead n;
            for (auto& c : st.cars)
                if (isAhead (c) && between (c, from, to))
                {
                    const float gap = c.z - ourFront - ourRoom;
                    if (gap < n.gap) { n.gap = gap; n.v = c.v; }
                    const float closing = juce::jmax (wantV, st.speed) - c.v;
                    if (closing > 0.5f) n.time = juce::jmin (n.time, (gap - closing * closing / (2.0f * ourBrakes)) / closing);
                }
            return n;
        };
        // a lane is free if nobody is beside us there, now or before we have arrived, nobody comes up from behind
        // faster than they can brake, and we need not brake hard for the next one
        auto laneFree = [&] (int lane)
        {
            const float x = laneX (lane), arrive = 0.9f;
            for (auto& c : st.cars)
            {
                if (! between (c, st.camX, x) || c.lane == st.myLane) continue;
                const float closing = st.speed - c.v;
                if (isAhead (c))
                {
                    const float gap = c.z - ourFront - ourRoom;
                    if (gap < 1.0f || (closing > 0.0f && closing * closing / (2.0f * ourBrakes) > gap - 1.0f)) return false;
                }
                else
                {
                    const float gap = ourRear - theirRoom - (c.z + carLength (c));
                    if (gap < 0.5f || gap + closing * arrive < 0.5f) return false;
                    if (closing < 0.0f && closing * closing / (2.0f * theirBrakes) > gap) return false;
                }
            }
            return true;
        };

        // cutting up: out of the lane when someone is in the way, and on the beats just because
        const auto here = aheadIn (st.camX, laneX (st.myLane));
        const bool blocked = here.time < 0.9f || (here.gap < 25.0f && here.v < wantV - 2.0f);
        const bool settled = std::abs (st.camX - laneX (st.myLane)) < 0.5f;
        if (settled && in.seconds - st.lastLane > 0.6 && (blocked || (hit && ! st.cars.empty() && st.rng.nextFloat() < 0.45f)))
        {
            int best = -1;
            float bestTime = blocked ? here.time + 0.25f : 1.2f;
            for (int l : { st.myLane - 1, st.myLane + 1 })
                if (l >= 0 && l < 4 && laneFree (l))
                {
                    const float time = juce::jmin (12.0f, aheadIn (laneX (l), laneX (l)).time);
                    if (time > bestTime || (best >= 0 && std::abs (time - bestTime) < 0.01f && st.rng.nextBool())) { best = l; bestTime = time; }
                }
            if (best >= 0) { st.myLane = best; st.lastLane = in.seconds; }
        }

        // our pace: what the music asks for, never more than still lets us stop behind the next one
        const auto next = aheadIn (st.camX, laneX (st.myLane));
        st.speed += juce::jlimit (-14.0f * dt, 28.0f * dt, smooth (st.speed, wantV, dt, wantV < st.speed ? 700.0f : 1500.0f) - st.speed);
        if (next.gap < 399.0f) st.speed = juce::jmin (st.speed, speedBehind (next.v, next.gap, ourBrakes));
        st.speed = juce::jmax (0.0f, st.speed);
        st.travelled += st.speed * dt;

        // theirs: each keeps its own pace until it comes up behind another, or behind us
        for (auto& c : st.cars)
        {
            float most = c.want;
            for (auto& o : st.cars)
                if (&o != &c && o.lane == c.lane && (o.z > c.z || (juce::exactlyEqual (o.z, c.z) && o.seed < c.seed)))
                    most = juce::jmin (most, speedBehind (o.v, o.z - (c.z + carLength (c)) - theirRoom, theirBrakes));
            if (! isAhead (c) && between (c, st.camX, laneX (st.myLane)))
                most = juce::jmin (most, speedBehind (st.speed, ourRear - (c.z + carLength (c)) - theirRoom, theirBrakes));
            c.v = juce::jmax (0.0f, juce::jmin (most, c.v + 3.0f * dt));
        }
        for (auto& c : st.cars)
        {
            c.z -= (st.speed - c.v) * dt;
            // the ones we are closing in on light up their brakes
            c.brake = smooth (c.brake, c.lane == st.myLane && c.z > 0.0f && c.z < 28.0f ? 1.0f : 0.0f, dt, 150.0f);
        }
        // gone once all of it is behind us, or lost in the haze far ahead
        st.cars.erase (std::remove_if (st.cars.begin(), st.cars.end(), [] (const State::Car& c) { return c.z + carLength (c) < -14.0f || c.z > 260.0f; }), st.cars.end());

        // the car swings into its lane: off gently, there gently
        constexpr float w = 7.5f;
        st.sideV += (w * w * (laneX (st.myLane) - st.camX) - 2.0f * w * st.sideV) * dt;
        st.camX += st.sideV * dt;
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
            c.z = 200.0f + 40.0f * st.rng.nextFloat();
            c.v = 13.0f + 10.0f * st.rng.nextFloat();
            c.seed = st.carSeed++;
            if (isLorry (c)) c.v -= 4.0f;          // trucks are slower
            c.want = c.v;
            bool free = true;
            for (auto& o : st.cars)
                if (o.lane == c.lane && o.z < c.z + carLength (c) + 32.0f && c.z < o.z + carLength (o) + 32.0f) free = false;
            if (free) st.cars.push_back (c);
        }

        // (a picture that comes late is several short steps, not one long leap)
        const int steps = juce::jmax (1, (int) std::ceil (dt * 120.0f));
        for (int i = 0; i < steps; ++i) driveOn (in, st, dt / (float) steps, hit && i == 0);

        // it leans into the move; the wheel turns
        st.steer = smooth (st.steer, juce::jlimit (-1.0f, 1.0f, st.sideV / 9.0f), dt, 80.0f);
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
        Canvas gCanvas (img); auto& g = gCanvas.g;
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

    /** 0..1: how low a window is (150 high still 0.4, 110 and less 1): there the dashboard comes closer, or it is a stripe. */
    float lowWindow (Rectangle<float> r)
    {
        return r.getWidth() > r.getHeight() * 1.25f ? juce::jlimit (0.0f, 1.0f, (180.0f - r.getHeight()) / 70.0f) : 0.0f;
    }

    /** How far the picture leans in the turns: the ends of a long strip would swing far up and down with the same angle. */
    float leanIn (Rectangle<float> r, const State& st)
    {
        return st.lean * juce::jmin (1.0f, 2.4f * r.getHeight() / juce::jmax (1.0f, r.getWidth()));
    }

    struct RoadLens { bool tallView; float horizon, f, cx; };
    RoadLens roadLens (Rectangle<float> r, bool bg)
    {
        // a tall window: the lens follows the width (by the height it zoomed into a wall of asphalt),
        // the horizon a little lower, so the road runs off into the distance under a big night sky
        const bool tallView = ! bg && r.getHeight() > r.getWidth() * 1.3f;
        return { tallView,
                 r.getY() + r.getHeight() * (bg ? 0.46f : (tallView ? 0.5f : 0.43f - 0.085f * lowWindow (r))),
                 tallView ? juce::jmin (r.getHeight() * 0.95f, r.getWidth() * 1.45f) : r.getHeight() * (bg ? 0.8f : 0.95f),
                 r.getCentreX() + (bg ? 0.0f : -r.getWidth() * 0.06f) };           // we sit on the left (LHD)
    }

    void paintHighway (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        stepTraffic (in, st);
        if (! bg && st.world.isValid()) { showWorld (g, r, st); return; }
        const auto [tallView, horizon, f, cx] = roadLens (r, bg);
        const float camH = 1.25f;
        const float nearZ = tallView ? 0.55f : 1.3f, farZ = 300.0f;     // a tall view sees the road right up to the bonnet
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
        for (int i = 0; i < (tallView ? 110 : 40); ++i)
        {
            const float tw = 0.7f + 0.3f * std::sin (draw::animClock (in.seconds) * (1.0f + hash (i)) + (float) i);
            g.setColour (juce::Colours::white.withAlpha ((0.15f + 0.4f * hash (i * 5)) * tw));
            g.fillRect (r.getX() + hash (i * 13) * r.getWidth(), r.getY() + hash (i * 17) * (horizon - r.getY()) * 0.8f, 1.3f, 1.3f);
        }
        if (tallView)
        {
            // the moon, with a soft halo, high in the tall sky
            const float mr = r.getWidth() * 0.075f;
            const auto mc = Point<float> (r.getX() + r.getWidth() * 0.7f, r.getY() + (horizon - r.getY()) * 0.22f);
            g.setColour (Colour (0x18f3ecd2));
            g.fillEllipse (Rectangle<float> (mr * 5.0f, mr * 5.0f).withCentre (mc));
            g.setColour (Colour (0x28f3ecd2));
            g.fillEllipse (Rectangle<float> (mr * 2.8f, mr * 2.8f).withCentre (mc));
            g.setColour (Colour (0xfff3ecd2));
            g.fillEllipse (Rectangle<float> (mr * 2.0f, mr * 2.0f).withCentre (mc));
            g.setColour (Colour (0x30a49a80));
            g.fillEllipse (Rectangle<float> (mr * 0.5f, mr * 0.45f).withCentre (mc.translated (-mr * 0.3f, -mr * 0.2f)));
            g.fillEllipse (Rectangle<float> (mr * 0.35f, mr * 0.3f).withCentre (mc.translated (mr * 0.35f, mr * 0.3f)));
        }

        juce::Graphics::ScopedSaveState world (g);
        g.reduceClipRegion (r.toNearestInt());
        g.addTransform (juce::AffineTransform::rotation (leanIn (r, st), cx, horizon + r.getHeight() * 0.3f));
        // No linear gradients in the leaning world: JUCE's software renderer gets a gradient that is *almost*
        // vertical on screen wrong (it collapses to one colour - the road flashed darker as the car leaned).
        // Surfaces that fade into the haze are drawn as slices of solid colour instead.
        auto quad = [&] (float xa, float xb, float yh, float za, float zb)
        {
            Path p;
            p.startNewSubPath (P (xa, yh, za)); p.lineTo (P (xb, yh, za));
            p.lineTo (P (xb, yh, zb)); p.lineTo (P (xa, yh, zb)); p.closeSubPath();
            return p;
        };
        auto wall = [&] (float x, float y0, float y1, float za, float zb)
        {
            Path p;
            p.startNewSubPath (P (x, y0, za)); p.lineTo (P (x, y0, zb));
            p.lineTo (P (x, y1, zb)); p.lineTo (P (x, y1, za)); p.closeSubPath();
            return p;
        };
        constexpr int slices = 18;
        auto sliceZ = [&] (int i) { return nearZ * std::pow (farZ / nearZ, (float) i / (float) slices); };
        const auto wide = r.expanded (r.getWidth() * 0.2f, r.getHeight() * 0.2f);

        // the city: a silhouette band sliding a little as we change lanes
        {
            const int sh = juce::jmax (8, (int) (juce::jmin (r.getHeight(), r.getWidth() * 1.3f) * 0.15f));
            const int sw = (int) (r.getWidth() * 1.4f);
            if (! st.skyline.isValid() || st.skyline.getWidth() != sw || st.skyline.getHeight() != sh)
                st.skyline = makeSkyline (st, sw, sh, Colour (0xff0b0a12), t[Role::beam].interpolatedWith (Colour (0xffffd9a0), 0.5f));
            g.drawImageAt (st.skyline, (int) (r.getX() - r.getWidth() * 0.2f - st.camX * 2.0f), (int) horizon - sh + 1);
        }

        // ground and road
        // (the land beside it: the city's haze lies over what is far, the near is dark)
        g.setColour (Colour (0xff07080a));
        g.fillRect (wide.withTop (horizon));
        for (float z : { 260.0f, 130.0f, 80.0f, 52.0f, 34.0f, 22.0f })
        {
            const float y = horizon + camH * f / z, next = z > 200.0f ? horizon : horizon + camH * f / (z * (z > 100.0f ? 2.0f : 1.6f));
            g.setColour (Colour (0xff07080a).interpolatedWith (fogC, juce::jlimit (0.0f, 0.75f, 0.10f + z / 260.0f)));
            g.fillRect (wide.withTop (next).withBottom (y + 0.6f));
        }
        for (int i = 0; i < slices; ++i)
        {
            const float za = sliceZ (i), zb = sliceZ (i + 1) * 1.004f;          // a hair of overlap: no seams
            g.setColour (fogged (Colour (0xff17181c), std::sqrt (za * zb)));
            g.fillPath (quad (-7.6f, 7.9f, 0.0f, za, zb));
        }
        // our headlights on the road (a tall view sees the road right up to the bonnet: the beams start
        // there, or the stretch just in front of us was left in the dark)
        for (int i = tallView ? -2 : 0; i < 10; ++i)
        {
            const float za = i < 0 ? (i == -2 ? nearZ : 0.5f * (nearZ + 2.0f)) : 2.0f + 4.0f * (float) i;
            const float zb = i < 0 ? (i == -2 ? 0.5f * (nearZ + 2.0f) : 2.0f) : za + 4.0f;
            auto halfW = [] (float z) { return 1.6f + 2.9f * (z - 2.0f) / 40.0f; };
            const float wa = halfW (za), wb = halfW (zb);
            Path beam;
            beam.startNewSubPath (P (st.camX - wa, 0, za)); beam.lineTo (P (st.camX + wa, 0, za));
            beam.lineTo (P (st.camX + wb, 0, zb)); beam.lineTo (P (st.camX - wb, 0, zb)); beam.closeSubPath();
            g.setColour (Colour (0xfffff3d6).withAlpha (0.19f * (1.0f - (float) juce::jmax (0, i) / 10.0f)));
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
            for (int i = 0; i < slices; ++i)
            {
                const float za = sliceZ (i), zb = sliceZ (i + 1) * 1.004f;
                g.setColour (paint.withAlpha (0.9f - 0.7f * (float) i / (float) slices));
                for (float ex : { -7.2f, 7.4f })
                    g.fillPath (quad (ex - 0.1f, ex + 0.1f, 0.0f, za, zb));
            }
        }
        // the median barrier (left) and the guard rail (right), reflectors flicking by
        {
            for (int i = 0; i < slices; ++i)
            {
                const float za = sliceZ (i), zb = sliceZ (i + 1) * 1.004f;
                g.setColour (fogged (Colour (0xff3a3b40), std::sqrt (za * zb)));
                g.fillPath (wall (-7.9f, 0.0f, 0.85f, za, zb));
            }
            for (int i = 0; i < slices; ++i)                  // two waves of steel, the upper one catching the light
            {
                const float za = sliceZ (i), zb = sliceZ (i + 1) * 1.004f, zm = std::sqrt (za * zb);
                g.setColour (fogged (Colour (0xff2e3036), zm));
                g.fillPath (wall (8.3f, 0.50f, 0.66f, za, zb));
                g.setColour (fogged (Colour (0xff5b5e65), zm));
                g.fillPath (wall (8.3f, 0.66f, 0.82f, za, zb));
            }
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
            // (and the lanes from the outside in: the long side of one we pass is behind whoever is between it and us)
            auto away = [&] (const State::Car* c) { return std::abs (laneX (c->lane) - st.camX); };
            std::sort (order.begin(), order.end(), [&] (auto* a, auto* b) { return a->lane != b->lane ? away (a) > away (b) : a->z > b->z; });
            constexpr float level = 0.4f;           // what is nearer than this has left by the side of the glass
            for (auto* c : order)
            {
                const float z = c->z;
                const bool truck = isLorry (*c);
                const float end = z + carLength (*c);
                if (end < level + 0.1f) continue;
                {
                    // off the glass altogether (the lean moves its edges a little)
                    const float w = carHalf (*c) + 0.3f, near_ = juce::jmax (z, level), room = r.getWidth() * 0.06f + r.getHeight() * 0.1f;
                    const float left = juce::jmin (P (c->x - w, 0.0f, near_).x, P (c->x - w, 0.0f, end).x), right = juce::jmax (P (c->x + w, 0.0f, near_).x, P (c->x + w, 0.0f, end).x);
                    if (right < r.getX() - room || left > r.getRight() + room) continue;
                }
                const float lit = 0.6f + 0.4f * c->brake;
                juce::Graphics::ScopedSaveState s (g);

                // the side we see of it: flat pieces, cut where they come level with us
                struct Corner { float x, y, z; };
                auto piece = [&] (std::initializer_list<Corner> corners)
                {
                    Path p;
                    bool begun = false;
                    auto add = [&] (float x, float y, float zz) { if (! std::exchange (begun, true)) p.startNewSubPath (P (x, y, zz)); else p.lineTo (P (x, y, zz)); };
                    auto last = *(corners.end() - 1);
                    for (auto q : corners)
                    {
                        if ((q.z < level) != (last.z < level))
                        {
                            const float k = (level - last.z) / (q.z - last.z);
                            add (last.x + (q.x - last.x) * k, last.y + (q.y - last.y) * k, level);
                        }
                        if (q.z >= level) add (q.x, q.y, q.z);
                        last = q;
                    }
                    if (begun) p.closeSubPath();
                    return p;
                };
                const float us = st.camX < c->x ? -1.0f : 1.0f, half = truck ? 1.25f : 0.92f, sx = c->x + us * half;
                const bool sideOn = (st.camX - sx) * us > 0.05f && z < 45.0f;
                if (sideOn)
                {
                    const float mid = juce::jmax (1.0f, 0.5f * (z + end));
                    g.setColour (Colour (0x90000000));
                    g.fillPath (piece ({ { c->x - half - 0.2f, 0.0f, z }, { c->x + half + 0.2f, 0.0f, z }, { c->x + half + 0.2f, 0.0f, end }, { c->x - half - 0.2f, 0.0f, end } }));
                    auto wheel = [&] (float at, float radius)
                    {
                        if (z + at - radius < level) return;
                        Path p;
                        for (int i = 0; i < 12; ++i)
                        {
                            const float a = juce::MathConstants<float>::twoPi * (float) i / 12.0f;
                            const auto q = P (sx, radius + radius * std::sin (a), z + at + radius * std::cos (a));
                            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
                        }
                        p.closeSubPath();
                        g.setColour (Colour (0xff0d0d0f));
                        g.fillPath (p);
                    };
                    if (truck)
                    {
                        const auto bodyC = fogged (Colour (0xffb9bcc0).darker (0.25f * hash (c->seed)), mid);
                        g.setColour (Colour (0xff101114));
                        g.fillPath (piece ({ { sx, 0.95f, z + 0.3f }, { sx, 0.95f, end - 0.2f }, { sx, 0.45f, end - 0.2f }, { sx, 0.45f, z + 0.3f } }));
                        g.setColour (bodyC.darker (0.75f));
                        g.fillPath (piece ({ { sx, 3.0f, end - 2.1f }, { sx, 2.9f, end - 0.5f }, { sx, 1.9f, end }, { sx, 0.6f, end }, { sx, 0.6f, end - 2.1f } }));
                        g.setColour (bodyC.darker (0.55f));
                        g.fillPath (piece ({ { sx, 3.7f, z }, { sx, 3.7f, end - 2.4f }, { sx, 0.85f, end - 2.4f }, { sx, 0.85f, z } }));
                        g.setColour (fogged (Colour (0xffd08a2a), mid).withAlpha (0.9f));        // the lamps along its foot
                        for (float at : { 1.5f, 4.0f, 6.5f, 9.0f })
                            g.fillPath (piece ({ { sx, 1.02f, z + at }, { sx, 1.02f, z + at + 0.2f }, { sx, 0.92f, z + at + 0.2f }, { sx, 0.92f, z + at } }));
                        for (float at : { 1.3f, 2.5f, 10.4f }) wheel (at, 0.5f);
                    }
                    else
                    {
                        const auto body = fogged (carColour (c->seed), mid);
                        const float top = c->x + us * 0.66f, roof = c->x + us * 0.86f;          // the cabin leans in
                        g.setColour (body.darker (0.55f));
                        g.fillPath (piece ({ { sx, 0.95f, z }, { sx, 0.93f, end - 1.3f }, { sx, 0.76f, end - 0.1f }, { sx, 0.30f, end }, { sx, 0.25f, z } }));
                        g.setColour (body.darker (0.40f));
                        g.fillPath (piece ({ { roof, 0.95f, z }, { top, 1.42f, z }, { top, 1.42f, z + 2.1f }, { sx, 0.94f, z + 3.1f } }));
                        g.setColour (fogged (Colour (0xff10131a), mid));
                        const float low = top + (sx - top) * 0.85f, high = top + (sx - top) * 0.12f;
                        for (auto [a0, a1, b0, b1] : { std::array<float, 4> { 0.35f, 1.42f, 0.35f, 1.42f }, std::array<float, 4> { 1.52f, 2.72f, 1.52f, 2.06f } })
                            g.fillPath (piece ({ { low, 1.0f, z + a0 }, { high, 1.36f, z + b0 }, { high, 1.36f, z + b1 }, { low, 1.0f, z + a1 } }));
                        g.setColour (body.brighter (0.15f));
                        g.fillPath (piece ({ { sx, 0.93f, z + 0.1f }, { sx, 0.91f, end - 1.3f }, { sx, 0.88f, end - 1.3f }, { sx, 0.89f, z + 0.1f } }));
                        for (float at : { 0.85f, 3.55f }) wheel (at, 0.33f);
                    }
                }
                if (! truck && z + 2.7f > level)
                {
                    // the mirrors, by the front doors
                    const float at = z + 2.7f;
                    g.setColour (Colour (0xff0d0d0f));
                    for (float side : { -1.0f, 1.0f })
                        if (! sideOn || juce::exactlyEqual (side, us))          // (the other one is behind the car)
                            g.fillRect (Rectangle<float> (P (c->x + side * 0.88f, 1.07f, at), P (c->x + side * 1.06f, 0.92f, at)));
                }
                if (z < level + 0.1f) continue;                         // its back has gone past already
                const float sc = f / z;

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
                    for (int k2 = 0; k2 < 3; ++k2)          // fading downwards, in three steps (no gradient: see above)
                    {
                        g.setColour (Colour (0xffff2a1a).withAlpha (0.22f * lit * (1.0f - (float) k2 / 3.0f)));
                        g.fillRect (refl.withTrimmedTop (refl.getHeight() * (float) k2 / 3.0f).withHeight (refl.getHeight() / 3.0f));
                    }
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
                const float ph = std::fmod (draw::animClock (in.seconds) * 2.2f + hash (i) , 1.0f);
                const float z = 40.0f * (1.0f - ph) + 2.0f;
                const auto a = P (st.camX + side * (9.0f + 4.0f * hash (i + 3)), 0.5f + 4.0f * hash (i + 7), z);
                const auto b = P (st.camX + side * (9.0f + 4.0f * hash (i + 3)), 0.5f + 4.0f * hash (i + 7), z + 6.0f);
                g.setColour (juce::Colours::white.withAlpha (0.12f * k * ph));
                g.drawLine ({ a, b }, 1.2f);
            }
        }
        juce::ignoreUnused (wide);
    }

    /** Where everything inside the car stands: one place, for what the graphics card draws and for what is drawn
        here, so that the needles, the figures and the spectrum fall exactly on it either way.  In pixels; `y01` and
        friends of the dashboard are in heights of its own picture (`dash`). */
    struct Cabin
    {
        Rectangle<float> dash;                  // a tall window: wider than the window, the radio side runs off it
        Point<float> dials[2], wheel;
        float dial = 0.0f, rim = 0.0f;          // radii
        bool inside = false;                    // dials big enough to hold a figure
        bool beside = false;                    // smaller ones: it stands on a little display beside them, if there is room for one
        Rectangle<float> figures[2], radio, mirror;
        Rectangle<float> vents[2];              // left and right of the radio (empty: no room for one)
        Point<float> hang, die[2];              // the dice: where they hang from, and each one's middle
        float dieAngle[2] {}, dieSize = 0.0f;
        bool bonnet = false;
        Point<float> crown; float rise = 0.0f;  // the bonnet's front edge, and how far down to the dashboard
        float lip = 0.0f;                       // the dashboard's lip in its middle
    };

    Cabin cabinOf (Rectangle<float> r, const State& st)
    {
        const float W = r.getWidth(), H = r.getHeight();
        Cabin c;
        c.dash = r;
        c.bonnet = H > W * 0.8f;
        if (c.bonnet)
        {
            // a tall window: the dashboard keeps its landscape shape, drawn wider than the window and centred on the
            // dials and the wheel, so that they stay big enough to read
            const float Wv = W / juce::jlimit (0.34f, 0.6f, 0.34f + (W / H - 0.2f) * 0.6f), Hv = Wv * 0.62f;
            c.dash = { r.getX() + W * 0.5f - Wv * 0.34f, r.getBottom() - Hv, Wv, Hv };
        }
        const float low = lowWindow (r);
        if (low > 0.0f)
        {
            // a low one: we sit closer, so that dials, wheel and radio keep a size one can read
            const float Hv = H * (1.0f + 0.42f * low * juce::jlimit (0.0f, 1.0f, (W / H - 1.4f) / 0.8f));
            c.dash = { r.getX(), r.getBottom() - Hv, W, Hv };
        }
        const auto& d = c.dash;
        const float h = d.getHeight(), wide = d.getWidth() / h;
        auto at = [&] (float x, float y) { return Point<float> (d.getX() + x * h, d.getY() + y * h); };
        const float apart = juce::jmin (0.1f * wide, 0.215f);
        c.dial = 0.095f * h;
        c.inside = c.dial >= 28.0f;
        // the wheel in front of us: in a wide strip never far from where the road runs to
        const float us = juce::jmax (0.34f * wide, 0.44f * wide - 0.28f);
        float radio = 0.72f * wide;
        // the little displays need room between the window's edge, the dials and the radio's vent (which may move over a little): all of it, or no figures
        if (! c.inside && us - 1.08f > 0.052f * wide + 0.08f)
        {
            const float over = juce::jmax (radio, us + 1.30f + 0.1f * wide);
            c.beside = over + 0.1f * wide + 0.19f < 0.950f * wide - 0.08f;
            if (c.beside) radio = over;
        }
        for (int i = 0; i < 2; ++i)
        {
            const float side = i == 0 ? -1.0f : 1.0f;
            c.dials[i] = at (us + side * apart, 0.860f);
            c.figures[i] = Rectangle<float> (0.44f * h, 0.112f * h).withCentre (at (us + side * 0.86f, 0.860f));
        }
        // the console, from the hood over the dials (or the little display) to the round vent at its end: the radio, and
        // beside it the vents that there is room for, as wide as there is room for
        {
            constexpr float rim = 0.012f, gap = 0.015f, full = 0.064f, least = 0.030f;
            const float from = us + (c.beside ? 0.86f + 0.22f + rim * 2.0f : apart + 0.095f + 0.075f + rim), to = 0.950f * wide - 0.067f - rim;
            const float body = 0.1f * wide + 0.017f, room = to - from - 2.0f * body;
            auto takes = [&] (float half) { return half > 0.0f ? gap + 2.0f * (half + rim) : 0.0f; };
            float half[2];
            half[0] = half[1] = juce::jmin (full, (room * 0.5f - gap) * 0.5f - rim);
            if (c.bonnet)                               // (the radio's side runs off the window: a vent fills what is seen of it)
            {
                half[0] = full; half[1] = 0.0f;
            }
            else if (half[0] < least)
            {
                // only one: on the left, behind the wheel, and the radio in full view
                half[1] = 0.0f;
                half[0] = juce::jmin (full, (room - gap - 0.008f) * 0.5f - rim);
                if (half[0] < least) half[0] = 0.0f;
            }
            const float first = from + takes (half[0]) + body, last = juce::jmax (first, to - takes (half[1]) - body);
            radio = half[1] > 0.0f || c.bonnet ? juce::jlimit (first, last, radio) : (half[0] > 0.0f ? last : (first + last) * 0.5f);
            for (int i = 0; i < 2; ++i)
                if (half[i] > 0.0f)
                    c.vents[i] = Rectangle<float> (2.0f * half[i] * h, 0.108f * h).withCentre (at (radio + (i == 0 ? -1.0f : 1.0f) * (body + gap + rim + half[i]), 0.868f));
        }
        c.radio = Rectangle<float> (0.2f * wide * h, 0.11f * h).withCentre (at (radio, 0.868f));
        c.wheel = at (us, 1.262f);
        c.rim = 0.587f * h;
        c.lip = at (0.0f, 0.750f).y;
        // the mirror and the dice: sizes from a landscape height, so a tall window gets normal ones
        const float Hs = juce::jmin (H, W * 0.75f);
        const float mirrorH = Hs * (0.075f + 0.035f * low);
        c.mirror = Rectangle<float> (juce::jmin (W * 0.2f, mirrorH * 6.0f), mirrorH).withCentre ({ r.getX() + W * 0.44f + juce::jmin (W * 0.12f, H * 0.62f), r.getY() + H * 0.05f + mirrorH * 0.67f });
        c.hang = { c.mirror.getCentreX() - c.mirror.getWidth() * 0.3f, c.mirror.getBottom() };
        // in a tall window they hang lower and bigger, down into the view, instead of hiding at the top
        const bool tall = H > W * 1.3f;
        const float len = tall ? W * 0.34f : Hs * (0.12f + 0.03f * low);
        c.dieSize = tall ? W * 0.1f : Hs * (0.045f + 0.030f * low);
        for (int i = 0; i < 2; ++i)
        {
            const float a = st.dice * (1.0f + 0.25f * (float) i) + (i == 0 ? -0.08f : 0.1f);
            c.dieAngle[i] = a;
            c.die[i] = c.hang + Point<float> (std::sin (a), std::cos (a)) * (len * (i == 0 ? 1.0f : 0.8f) + c.dieSize * 0.5f);
        }
        c.rise = juce::jmax (h * 0.07f, (H - h) * 0.17f);
        c.crown = { r.getX() + W * 0.56f, at (0.0f, 0.7f).y - c.rise };
        return c;
    }

    /** The shift lights flash at the limit. */
    bool shiftFlash (const Input& in, const State& st)  { return (st.rpm > 6.4f || in.clip) && std::fmod (draw::animClock (in.seconds) * 10.0f, 1.0f) < 0.5f; }
    /** How near the car behind us is, 0..1. */
    float carBehind (const Input& in)                   { return 0.5f + 0.5f * std::sin (draw::animClock (in.seconds) * 0.3f); }

    void paintDashboard (juce::Graphics&, Rectangle<float>, const Cabin&, const Theme&, const Input&, State&, bool card);

    /** The cockpit around the windscreen: pillars, mirror, dice, dashboard, gauges, wheel, radio.  When the graphics
        card drew the picture (`st.world`), everything solid is in it already: only the instruments are drawn here. */
    void paintCockpit (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st)
    {
        const auto cab = cabinOf (r, st);
        if (st.world.isValid())
        {
            paintDashboard (g, r, cab, t, in, st, true);
            return;
        }
        const float W = r.getWidth(), H = r.getHeight(), X = r.getX(), Y = r.getY();
        const auto trim = Colour (0xff0b0c0f), trimHi = Colour (0xff23252b);

        // roof and A-pillars
        {
            // (down to the dashboard, which begins lower in a tall window)
            const float in0 = W * 0.112f, in1 = W * 0.022f, foot = juce::jmax (Y + H * 0.66f, juce::jmin (cab.lip + H * 0.02f, Y + H)), top = Y + H * 0.05f, round_ = juce::jmin (W, H) * 0.05f;
            Path glass;                 // the windscreen's opening; what is around it is the trim
            glass.startNewSubPath (X + in1, foot);
            glass.lineTo (X + in0 - (in0 - in1) * 0.10f, top + (foot - top) * 0.10f);
            glass.quadraticTo (X + in0, top, X + in0 + round_, top);
            glass.lineTo (X + W - in0 - round_, top);
            glass.quadraticTo (X + W - in0, top, X + W - in0 + (in0 - in1) * 0.10f, top + (foot - top) * 0.10f);
            glass.lineTo (X + W - in1, foot);
            Path frame (glass);
            frame.lineTo (X + W, foot); frame.lineTo (X + W, Y); frame.lineTo (X, Y); frame.lineTo (X, foot);
            frame.closeSubPath();
            g.setColour (trim);
            g.fillPath (frame);
            // the edge: soft, catching the lamps as they pass over
            const float lamp = 0.5f + 0.5f * std::cos (st.travelled / 42.0f * juce::MathConstants<float>::twoPi);
            g.setColour (trimHi.interpolatedWith (Colour (0xffc87a30), 0.10f + 0.25f * lamp * lamp * lamp));
            g.strokePath (glass, juce::PathStrokeType (1.4f));
        }

        // rear-view mirror: the road behind, with a car's headlights following us
        {
            const auto& mirror = cab.mirror;
            const float mh = mirror.getHeight();
            g.setColour (trim);
            g.fillRect (Rectangle<float> (W * 0.012f, mirror.getY() - Y).withPosition (mirror.getCentreX() - W * 0.006f, Y));
            g.fillRoundedRectangle (mirror.expanded (3.0f), mh * 0.4f);
            {
                juce::Graphics::ScopedSaveState s (g);
                g.reduceClipRegion (mirror.toNearestInt());
                g.setGradientFill (juce::ColourGradient (Colour (0xff141020), 0.0f, mirror.getY(), Colour (0xff050507), 0.0f, mirror.getBottom(), false));
                g.fillRect (mirror);
                const float follow = carBehind (in);
                for (float side : { -1.0f, 1.0f })
                {
                    const auto p = Point<float> (mirror.getCentreX() + side * mirror.getWidth() * 0.07f * (0.6f + follow) + st.steer * 6.0f, mirror.getCentreY() + mh * 0.15f);
                    const float rr = mh * (0.12f + 0.1f * follow);
                    g.setGradientFill (juce::ColourGradient (Colour (0xfffff6e0), p, Colour (0x00fff6e0), p.translated (rr * 2.5f, 0.0f), true));
                    g.fillEllipse (Rectangle<float> (rr * 5.0f, rr * 5.0f).withCentre (p));
                }
            }
            g.setColour (trimHi);
            g.drawRoundedRectangle (mirror.expanded (3.0f), mh * 0.4f, 1.2f);
        }

        // the dice hanging from it
        for (int i = 0; i < 2; ++i)
        {
            const float a = cab.dieAngle[i], d = cab.dieSize;
            const auto top = cab.die[i] - Point<float> (std::sin (a), std::cos (a)) * (d * 0.5f);
            g.setColour (Colour (0xff111111));
            g.drawLine ({ cab.hang, top }, 1.0f);
            juce::Graphics::ScopedSaveState s (g);
            g.addTransform (juce::AffineTransform::rotation (-a * 0.7f + (float) i * 0.5f, cab.die[i].x, cab.die[i].y));
            const auto die = Rectangle<float> (d, d).withCentre (cab.die[i]);
            const auto fur = i == 0 ? t[Role::accent] : juce::Colour (0xfff2f2ee);
            g.setColour (fur);
            g.fillRoundedRectangle (die, d * 0.25f);
            g.setColour (fur.darker (0.4f));
            g.drawRoundedRectangle (die, d * 0.25f, 1.0f);
            g.setColour (i == 0 ? juce::Colours::white : juce::Colours::black);
            const float pr = d * 0.14f;
            for (auto q : { Point<float> (0.25f, 0.25f), Point<float> (0.5f, 0.5f), Point<float> (0.75f, 0.75f), Point<float> (0.75f, 0.25f), Point<float> (0.25f, 0.75f) })
                if (i == 0 || juce::exactlyEqual (q.x, q.y))
                    g.fillEllipse (Rectangle<float> (pr, pr).withCentre ({ die.getX() + q.x * d, die.getY() + q.y * d }));
        }

        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (r.toNearestInt());
        if (cab.bonnet)
        {
            // the bonnet, between the road and the dash: wide and nearly flat, its front edge a gentle
            // curve, two ridges running to it, the street lights sliding over it towards us
            const float rise = cab.rise, crownX = cab.crown.x, crownY = cab.crown.y, dashTop = crownY + rise, sideY = crownY + rise * 0.22f;
            Path edge;
            edge.startNewSubPath (X - 2.0f, sideY);
            edge.quadraticTo (crownX, crownY - rise * 0.2f, X + W + 2.0f, sideY);
            Path bon (edge);
            bon.lineTo (X + W + 2.0f, Y + H);
            bon.lineTo (X - 2.0f, Y + H);
            bon.closeSubPath();
            g.setColour (Colour (0xff0d0e13));
            g.fillPath (bon);
            juce::Graphics::ScopedSaveState sb (g);
            g.reduceClipRegion (bon);
            // the sky in the paint: a pale band just behind the front edge, fading down in steps
            for (int k = 0; k < 4; ++k)
            {
                g.setColour (Colour (0xff272a36).withAlpha (0.55f - 0.12f * (float) k));
                g.strokePath (edge, juce::PathStrokeType (rise * 0.08f + 1.0f), juce::AffineTransform::translation (0.0f, rise * (0.05f + 0.08f * (float) k)));
            }
            // two ridges from the windscreen to the front edge
            for (float side : { -1.0f, 1.0f })
            {
                Path ridge;
                ridge.startNewSubPath (crownX + side * W * 0.34f, Y + H);
                ridge.quadraticTo (crownX + side * W * 0.2f, dashTop - rise * 0.3f, crownX + side * W * 0.14f, crownY - rise * 0.02f);
                g.setColour (Colour (0x22c8d0e6));
                g.strokePath (ridge, juce::PathStrokeType (1.0f));
            }
            // street lights: an orange streak sliding from the front edge down to the windscreen
            for (int k = 0; k < 2; ++k)
            {
                const float ph = std::fmod (st.travelled / 32.0f + 0.5f * (float) k, 1.0f);
                const float y = crownY + rise * (0.1f + 1.0f * ph);
                const float a = std::sin (ph * juce::MathConstants<float>::pi) * 0.13f;
                g.setColour (Colour (0xffffb45a).withAlpha (a));
                g.fillRect (Rectangle<float> (W * (0.3f + 0.5f * ph), juce::jmax (1.0f, rise * 0.03f)).withCentre ({ crownX - st.steer * W * 0.05f, y }));
            }
            // the front edge catching our own headlights
            g.setColour (Colour (0x48d8dcea));
            g.strokePath (edge, juce::PathStrokeType (1.2f));
        }
        paintDashboard (g, r, cab, t, in, st, false);
    }

    constexpr float vuFrom = pi * 0.8f, vuTo = pi * 2.2f;
    float vuAngle (float vu)            // a real VU scale is linear in voltage
    {
        const float g0 = std::pow (10.0f, -20.0f / 20.0f), g1 = std::pow (10.0f, 3.0f / 20.0f);
        return vuFrom + (vuTo - vuFrom) * juce::jlimit (-0.03f, 1.03f, (std::pow (10.0f, vu / 20.0f) - g0) / (g1 - g0));
    }

    /** The scale of one dial: the red arc over 0 .. +3, the ticks and the numbers. */
    void paintDialScale (juce::Graphics& g, Point<float> c, float gr, Colour ink, bool left)
    {
        const Colour hot (0xffff3a30);
        Path red;
        red.addCentredArc (c.x, c.y, gr * 0.9f, gr * 0.9f, 0.0f, vuAngle (0.0f) + pi * 0.5f, vuAngle (3.0f) + pi * 0.5f, true);
        g.setColour (hot.withAlpha (0.85f));
        g.strokePath (red, juce::PathStrokeType (gr * 0.07f));
        g.setFont (sans (juce::jmax (6.5f, gr * 0.16f), false));
        for (int m : { -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 })
        {
            const float a = vuAngle ((float) m);
            const auto dir = Point<float> (std::cos (a), std::sin (a));
            const bool major = m == -20 || m == -10 || m == -5 || m == 0 || m == 3;
            g.setColour ((m > 0 ? hot : ink).withAlpha (major ? 0.95f : 0.6f));
            g.drawLine ({ c + dir * (gr * (major ? 0.74f : 0.82f)), c + dir * (gr * 0.95f) }, major ? 1.5f : 1.0f);
            if (major && gr > 22.0f)
                g.drawText (m > 0 ? "+" + juce::String (m) : juce::String (m), Rectangle<float> (gr * 0.44f, gr * 0.22f).withCentre (c + dir * (gr * 0.56f)), juce::Justification::centred, false);
        }
        // its name, between the two ends of the scale when they are written too
        const auto font = sans (juce::jmax (7.0f, gr * 0.18f), false);
        const float ends = std::abs (std::cos (vuAngle (-20.0f))) * gr * 0.56f - suite::textWidth (sans (juce::jmax (6.5f, gr * 0.16f), false), "-20") * 0.5f;
        const juce::String side = left ? "L" : "R", name = gr <= 20.0f ? juce::String() : draw::fitting (font, { "VU " + side, side }, gr > 22.0f ? ends * 2.0f - 5.0f : gr * 1.2f);
        g.setColour (ink.withAlpha (0.8f));
        g.setFont (font);
        g.drawText (name, Rectangle<float> (gr * 1.4f, gr * 0.3f).withCentre (c.translated (0.0f, gr * 0.3f)), juce::Justification::centred, false);
    }

    /** Leather and soft plastic: every point a little lighter or darker than its neighbour, only where something is drawn. */
    void addGrain (juce::Image& img, float amount)
    {
        juce::Image::BitmapData px (img, juce::Image::BitmapData::readWrite);
        for (int y = 0; y < px.height; ++y)
        {
            auto* p = reinterpret_cast<juce::PixelARGB*> (px.getLinePointer (y));
            for (int x = 0; x < px.width; ++x, ++p)
            {
                if (p->getAlpha() == 0) continue;
                const float k = 1.0f + amount * (hash (x * 7919 + y * 104729) - 0.5f + 0.7f * (hash ((x / 2) * 6151 + (y / 2) * 24593) - 0.5f));
                const auto a = p->getAlpha();
                auto part = [&] (juce::uint8 v) { return (juce::uint8) juce::jlimit (0, (int) a, juce::roundToInt ((float) v * k)); };
                p->setARGB (a, part (p->getRed()), part (p->getGreen()), part (p->getBlue()));
            }
        }
    }

    /** The dashboard's solid parts, drawn once per size: the leather pad with its stitched lip, the metal strip with a
        line of light under it, the hood over the dials, the console with its vents and knobs. */
    void bakeDashboard (juce::Graphics& g, const Cabin& cab, Colour light)
    {
        const auto& d = cab.dash;
        const float h = d.getHeight(), X = d.getX(), Y = d.getY(), W = d.getWidth(), wide = W / h;
        auto at = [&] (float x, float y) { return Point<float> (X + x * h, Y + y * h); };
        auto lipLine = [&] (float down)
        {
            Path p;
            for (int i = 0; i <= 24; ++i)
            {
                const float u = (float) i / 24.0f, q = at (u * wide, 0.750f + 0.045f * (u - 0.5f) * (u - 0.5f) + down).y;
                if (i == 0) p.startNewSubPath (X - 2.0f, q); else p.lineTo (X + W * u + (i == 24 ? 2.0f : 0.0f), q);
            }
            return p;
        };
        auto below = [&] (Path p) { p.lineTo (X + W + 2.0f, Y + h + 2.0f); p.lineTo (X - 2.0f, Y + h + 2.0f); p.closeSubPath(); return p; };
        auto fade = [&] (Colour a, float ya, Colour b, float yb) { g.setGradientFill (juce::ColourGradient (a, 0.0f, Y + ya * h, b, 0.0f, Y + yb * h, false)); };
        const float line = juce::jmax (1.0f, h * 0.003f);

        // the pad: lit from the windscreen, darker towards us, its lip rounding down
        g.saveState();
        {
            Path pad;
            pad.addRectangle (X - 2.0f, Y + 0.688f * h, W + 4.0f, 0.4f * h);
            fade (Colour (0xff2c282c), 0.688f, Colour (0xff17151a), 0.752f);
            g.fillPath (pad);
            // the slot along the windscreen that keeps it clear
            g.setColour (Colour (0xff050506));
            g.fillRoundedRectangle (X + W * 0.06f, Y + 0.6985f * h, W * 0.88f, juce::jmax (1.0f, 0.005f * h), 1.0f);
            fade (Colour (0xff26232a), 0.752f, Colour (0xff0a090c), 0.800f);
            g.fillPath (below (lipLine (0.006f)));
            g.setColour (Colour (0x30d8c8d8));
            g.strokePath (lipLine (0.006f), juce::PathStrokeType (line));
        }
        // two rows of stitches along it
        for (float down : { 0.0150f, 0.0235f })
        {
            if (h < 230.0f && down < 0.02f) continue;        // small: one row, or they run into each other
            Path dashes;
            const float on = juce::jmax (2.0f, 0.0105f * h), off = juce::jmax (1.5f, 0.0055f * h);
            const float steps[] = { on, off };
            juce::PathStrokeType (juce::jmax (1.0f, 0.0028f * h)).createDashedStroke (dashes, lipLine (down), steps, 2);
            g.setColour (Colour (0xffc8b8b0).interpolatedWith (light, 0.45f).withAlpha (0.55f));
            g.fillPath (dashes);
        }
        g.restoreState();

        // the strip of brushed metal, the line of light, and the soft front below it
        fade (Colour (0xff3a3c42), 0.782f, Colour (0xff17181c), 0.856f);
        g.fillPath (below (lipLine (0.032f)));
        g.setColour (Colour (0xff050506));
        g.strokePath (lipLine (0.032f), juce::PathStrokeType (line * 1.6f));
        for (int k = 0; k < 5; ++k)
        {
            g.setColour (light.withAlpha (k == 4 ? 0.85f : 0.055f));
            g.strokePath (lipLine (0.0655f), juce::PathStrokeType (k == 4 ? line : 0.030f * h * (float) (4 - k) * 0.55f + line));
        }
        fade (Colour (0xff131418), 0.852f, Colour (0xff050507), 1.0f);
        g.fillPath (below (lipLine (0.100f)));
        g.setColour (Colour (0xff000000));
        g.strokePath (lipLine (0.100f), juce::PathStrokeType (line));

        auto ring = [&] (Point<float> c, float r0, float thick)          // brushed metal: light from above
        {
            Path p; p.addEllipse (Rectangle<float> (r0 * 2.0f, r0 * 2.0f).withCentre (c));
            g.setGradientFill (juce::ColourGradient (Colour (0xff8a8d96), c.x, c.y - r0, Colour (0xff24252a), c.x, c.y + r0, false));
            g.strokePath (p, juce::PathStrokeType (thick));
        };
        auto frame = [&] (Rectangle<float> r, float corner, Colour inside)
        {
            g.setGradientFill (juce::ColourGradient (Colour (0xff4a4c54), 0.0f, r.getY() - 0.012f * h, Colour (0xff141519), 0.0f, r.getBottom() + 0.012f * h, false));
            g.fillRoundedRectangle (r.expanded (0.012f * h), corner + 0.010f * h);
            g.setColour (inside);
            g.fillRoundedRectangle (r, corner);
        };

        // the console: vents on both sides of the radio, a round one at each end, two knobs
        for (float side : { -1.0f, 1.0f })
        {
            const auto vent = cab.vents[side < 0.0f ? 0 : 1];
            if (! vent.isEmpty()) frame (vent, 0.016f * h, Colour (0xff030304));
            for (int i = 1; i < 5 && ! vent.isEmpty(); ++i)
            {
                const float y = vent.getY() + vent.getHeight() * (float) i / 5.0f;
                g.setGradientFill (juce::ColourGradient (Colour (0xff3c3e46), 0.0f, y - 0.004f * h, Colour (0xff101114), 0.0f, y + 0.006f * h, false));
                g.fillRect (vent.getX() + 0.004f * h, y - 0.004f * h, vent.getWidth() - 0.008f * h, juce::jmax (1.5f, 0.010f * h));
            }
            const auto c = at ((side < 0.0f ? 0.048f : 0.950f) * wide, 0.872f);
            g.setColour (Colour (0xff030304));
            g.fillEllipse (Rectangle<float> (0.11f * h, 0.11f * h).withCentre (c));
            for (int i = 0; i < 12; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / 12.0f;
                const auto dir = Point<float> (std::cos (a), std::sin (a));
                g.setColour (Colour (0xff202228).interpolatedWith (Colour (0xff4a4d56), 0.5f - 0.5f * dir.y));
                g.drawLine ({ c + dir * (0.012f * h), c + dir * (0.050f * h) }, line * 1.2f);
            }
            ring (c, 0.057f * h, 0.010f * h);
            g.setGradientFill (juce::ColourGradient (Colour (0xff5a5d66), c.x, c.y - 0.014f * h, Colour (0xff131418), c.x, c.y + 0.014f * h, false));
            g.fillEllipse (Rectangle<float> (0.028f * h, 0.028f * h).withCentre (c));

            const auto knob = Point<float> (cab.radio.getCentreX() + side * W * 0.065f, Y + 0.968f * h);
            g.setGradientFill (juce::ColourGradient (Colour (0xff6e717b), knob.x, knob.y - 0.026f * h, Colour (0xff1a1b20), knob.x, knob.y + 0.026f * h, false));
            g.fillEllipse (Rectangle<float> (0.052f * h, 0.052f * h).withCentre (knob));
            g.setGradientFill (juce::ColourGradient (Colour (0xff24262c), knob.x, knob.y - 0.020f * h, Colour (0xff3c3e46), knob.x, knob.y + 0.020f * h, false));
            g.fillEllipse (Rectangle<float> (0.040f * h, 0.040f * h).withCentre (knob));
        }
        frame (cab.radio, 0.012f * h, Colour (0xff030406));

        // the hood over the dials: a leather lip around a deep, dark plate
        {
            const float cx = (cab.dials[0].x + cab.dials[1].x) * 0.5f, half = (cab.dials[1].x - cab.dials[0].x) * 0.5f + cab.dial + 0.055f * h;
            const auto mouth = Rectangle<float> (half * 2.0f, 0.330f * h).withCentre ({ cx, Y + 0.862f * h });
            for (int k = 5; k > 0; --k)                         // its shadow on the dash
            {
                g.setColour (Colour (0x20000000));
                g.fillRoundedRectangle (mouth.expanded ((0.020f + 0.007f * (float) k) * h), (0.125f + 0.027f * (float) k) * h);
            }
            g.setGradientFill (juce::ColourGradient (Colour (0xff3a343a), 0.0f, mouth.getY() - 0.022f * h, Colour (0xff100e12), 0.0f, mouth.getY() + 0.20f * h, false));
            g.fillRoundedRectangle (mouth.expanded (0.022f * h), 0.145f * h);
            g.setColour (Colour (0x38e8d8e8));
            g.drawRoundedRectangle (mouth.expanded (0.020f * h), 0.143f * h, line);
            g.setGradientFill (juce::ColourGradient (Colour (0xff010102), 0.0f, mouth.getY(), Colour (0xff101116), 0.0f, mouth.getBottom(), false));
            g.fillRoundedRectangle (mouth, 0.125f * h);
        }
        for (auto c : cab.dials)
        {
            const float gr = cab.dial;
            g.setGradientFill (juce::ColourGradient (light.withAlpha (0.24f), c, light.withAlpha (0.0f), c.translated (gr * 1.62f, 0.0f), true));
            g.fillEllipse (Rectangle<float> (gr * 3.2f, gr * 3.2f).withCentre (c));
            g.setGradientFill (juce::ColourGradient (Colour (0xff030304), c, light.interpolatedWith (Colour (0xff030304), 0.90f), c.translated (gr * 1.08f, 0.0f), true));
            g.fillEllipse (Rectangle<float> (gr * 2.16f, gr * 2.16f).withCentre (c));
            ring (c, gr * 1.16f, gr * 0.10f);
            g.setColour (light.withAlpha (0.9f));
            g.drawEllipse (Rectangle<float> (gr * 2.11f, gr * 2.11f).withCentre (c), juce::jmax (1.0f, gr * 0.035f));
        }
        if (cab.beside)
            for (const auto& f : cab.figures) frame (f, 0.020f * h, Colour (0xff030406));
    }

    void paintDashboard (juce::Graphics& g, Rectangle<float> view, const Cabin& cab, const Theme& t, const Input& in, State& st, bool card)
    {
        const auto& d = cab.dash;
        const float H = d.getHeight(), X = d.getX(), Y = d.getY(), W = d.getWidth(), gr = cab.dial;
        const auto glowC = t[Role::beam], needleC = t[Role::accent], tickC = t[Role::screenText];

        // the still parts are made once per size and colours, at the pixels they are shown at; with the card,
        // only the dials' scales are left for here
        {
            auto area = Rectangle<float> (X, Y + H * 0.66f, W, H * 0.34f).getIntersection (view.expanded (2.0f));
            // (with the card only the two scales are in it: no more of the window than they take, or a screen full of nothing is laid over it)
            if (card) area = area.getIntersection (Rectangle<float> (cab.dials[0], cab.dials[1]).expanded (gr * 1.3f));
            const auto key = Baked::keyFor (st, area);
            const auto ink = glowC.interpolatedWith (tickC, 0.5f).withMultipliedAlpha (card ? 0.99f : 1.0f);
            if (! st.dashImg.isValid() || st.dashFor != key || st.dashC != ink)
            {
                st.dashFor = key;
                st.dashC = ink;
                st.dashImg = Baked::make (st, key);
                auto part = [&] (auto&& paint)
                {
                    Canvas canvas (st.dashImg);
                    Baked::prepare (canvas.g, st, area, key, false);      // (the cockpit is never drawn in the background layer)
                    paint (canvas.g);
                };
                if (! card)
                {
                    part ([&] (juce::Graphics& bk) { bakeDashboard (bk, cab, glowC); });
                    addGrain (st.dashImg, 0.30f);
                }
                part ([&] (juce::Graphics& bk) { for (int i = 0; i < 2; ++i) paintDialScale (bk, cab.dials[i], gr, tickC, i == 0); });
            }
            Baked::draw (g, st, st.dashImg, area, key);
        }

        if (! card)
        {
            // the street lamps pass over: their light slides across the pad towards us
            for (int k = 0; k < 2; ++k)
            {
                const float ph = std::fmod (st.travelled / 42.0f + 0.5f * (float) k, 1.0f), a = std::sin (ph * pi);
                const auto spot = Rectangle<float> (H * (0.5f + 0.7f * ph), H * 0.030f).withCentre ({ X + W * (0.30f + 0.45f * (float) k), Y + H * (0.695f + 0.060f * ph) });
                g.setGradientFill (juce::ColourGradient (Colour (0xffffa040).withAlpha (0.15f * a * a), spot.getCentre(), Colour (0x00ffa040), { spot.getX(), spot.getCentreY() }, true));
                g.fillRect (spot);
            }
            // the climate knobs' marks follow the lows and the highs
            for (float side : { -1.0f, 1.0f })
            {
                const auto knob = Point<float> (cab.radio.getCentreX() + side * W * 0.065f, Y + H * 0.968f);
                const float ka = -2.2f + 1.6f * (side < 0 ? in.low : in.high) + 0.8f;
                g.setColour (side < 0 ? Colour (0xff4fa8ff) : Colour (0xffff6a3a));
                g.drawLine ({ knob, knob + Point<float> (std::sin (ka), -std::cos (ka)) * (H * 0.022f) }, 1.5f);
            }
        }

        // the dials, seen through the wheel: their two needles are a stereo VU meter (VU ballistics, 0 VU = the
        // reference of the VU monitor); speed and gear stay digital
        st.needleL = smooth (st.needleL, juce::jlimit (-22.0f, 4.0f, in.vuL), st.dt, 300.0f);
        st.needleR = smooth (st.needleR, juce::jlimit (-22.0f, 4.0f, in.vuR), st.dt, 300.0f);
        const juce::String figures[] = { juce::String (juce::roundToInt (st.speed * 3.6f)) + " km/h", "D" + juce::String (st.carGear) };
        for (int i = 0; i < 2; ++i)
        {
            const auto c = cab.dials[i];
            const float a = vuAngle (i == 0 ? st.needleL : st.needleR), vu = i == 0 ? in.vuL : in.vuR;
            const auto dir = Point<float> (std::cos (a), std::sin (a));
            const float thick = juce::jmax (1.6f, gr * 0.040f);
            g.setColour (Colour (0x90000000));                                  // its shadow on the face
            g.drawLine ({ c.translated (0.0f, gr * 0.05f), c + dir * (gr * 0.90f) + Point<float> (0.0f, gr * 0.05f) }, thick * 1.2f);
            g.setColour (needleC.withAlpha (0.30f));
            g.drawLine ({ c, c + dir * (gr * 0.92f) }, thick * 2.4f);
            g.setColour (needleC);
            g.drawLine ({ c, c + dir * (gr * 0.92f) }, thick);
            const auto hub = Rectangle<float> (gr * 0.26f, gr * 0.26f).withCentre (c);
            g.setGradientFill (juce::ColourGradient (Colour (0xff5c5f69), c.x, hub.getY(), Colour (0xff121317), c.x, hub.getBottom(), false));
            g.fillEllipse (hub);
            // peak lamp
            g.setColour (vu > 2.0f ? Colour (0xffff3030) : Colour (0xff3a1010));
            g.fillEllipse (Rectangle<float> (gr * 0.12f, gr * 0.12f).withCentre (c.translated (gr * 0.45f, -gr * 0.45f)));
            // the figure in the dial, or on the little display beside it where the dial is too small to hold it
            if (cab.inside)
                sceneText (g, { figures[i], figures[i].upToFirstOccurrenceOf (" ", false, false) }, Rectangle<float> (gr * 1.5f, gr * 0.36f).withCentre (c.translated (0.0f, gr * 0.62f)),
                           sans (juce::jmax (8.0f, gr * 0.26f)), glowC, juce::Justification::centred);
            else if (cab.beside)
                sceneText (g, { figures[i] }, cab.figures[i], sans (juce::jlimit (11.0f, 18.0f, cab.figures[i].getHeight() * 0.78f)), glowC, juce::Justification::centred);
        }

        // car radio: the music on its little screen (whole, or not at all: a slice of it at the window's edge said nothing)
        if (cab.radio.getRight() < view.getRight() + 1.0f)
        {
            juce::Graphics::ScopedSaveState behindTheWheel (g);
            // (the card drew the wheel already: nothing of the screen over its rim, where the rim passes there at all)
            const float rimEnd = cab.rim + 0.027f * cab.dash.getHeight() + 2.0f;
            if (card && cab.radio.getConstrainedPoint (cab.wheel).getDistanceSquaredFrom (cab.wheel) < rimEnd * rimEnd)
            {
                Path seenPast;
                seenPast.setUsingNonZeroWinding (false);
                seenPast.addRectangle (cab.radio.expanded (2.0f));
                const float dashH = cab.dash.getHeight();
                for (float edge : { 0.027f, -0.027f }) seenPast.addEllipse (Rectangle<float> (2.0f * (cab.rim + edge * dashH), 2.0f * (cab.rim + edge * dashH)).withCentre (cab.wheel));
                g.reduceClipRegion (cab.radio.expanded (2.0f).getSmallestIntegerContainer());        // (first: the circles are worked out only as far as the radio)
                g.reduceClipRegion (seenPast);
            }
            const auto screen = cab.radio.reduced (H * 0.008f, H * 0.006f);
            const float bw = screen.getWidth() / 24.0f, gap = juce::jlimit (0.6f, 2.0f, bw * 0.22f);
            // the station over the bars, never on them; on a very low screen only the bars
            const float nameH = screen.getHeight() < 14.0f ? 0.0f : juce::jmax (9.0f, H * 0.032f);
            const float most = juce::jmin (screen.getHeight() * 0.68f, screen.getHeight() - nameH);
            for (size_t b = 0; b < in.bands.size(); ++b)
            {
                const float h = most * juce::jlimit (0.02f, 1.0f, in.bands[b]);
                g.setColour (t[Role::beamAlt].interpolatedWith (glowC, (float) b / 24.0f).withAlpha (0.9f));
                g.fillRect (screen.getX() + (float) b * bw + gap * 0.5f, screen.getBottom() - h, bw - gap, h);
            }
            // (what the wheel hides of the screen is no place for it)
            const float fromHub = cab.wheel.y - (screen.getY() + nameH * 0.5f), outer = cab.rim * 1.05f;
            const float seen = juce::jlimit (screen.getX(), screen.getRight(), fromHub < outer ? cab.wheel.x + std::sqrt (juce::jmax (0.0f, outer * outer - fromHub * fromHub)) + 3.0f : screen.getX());
            if (nameH > 0.0f)
                sceneText (g, { in.silent ? "RADIO  --.-" : "RADIO  98.4 FM", in.silent ? "--.-" : "98.4 FM" }, screen.withLeft (seen).withHeight (nameH), sans (juce::jmax (8.0f, H * 0.028f)), tickC.withAlpha (0.9f), juce::Justification::centred);
        }
        if (card) return;

        // steering wheel (we drive on the left), turning with the lane changes; its rim passes above the dials,
        // which are seen through it
        const auto c = cab.wheel;
        const float R = cab.rim, th = H * 0.043f;
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::rotation (st.steer * 0.9f, c.x, c.y));
        auto arc = [&] (float radius, float from, float to) { Path p; p.addCentredArc (c.x, c.y, radius, radius, 0.0f, from, to, true); return p; };
        auto stroke = [&] (const Path& p, Colour col, float w) { g.setColour (col); g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::butt)); };
        // the pad in its middle and the spokes, below the horizontal: they never pass over the dials
        {
            const auto pad = Rectangle<float> (H * 0.33f, H * 0.636f).withCentre (c.translated (0.0f, H * 0.02f));
            g.setGradientFill (juce::ColourGradient (Colour (0xff2b272c), 0.0f, pad.getY(), Colour (0xff0c0b0e), 0.0f, pad.getY() + H * 0.12f, false));
            g.fillRoundedRectangle (pad, H * 0.12f);
            g.setColour (needleC.withAlpha (0.8f));
            g.drawEllipse (Rectangle<float> (H * 0.060f, H * 0.050f).withCentre (c.translated (0.0f, -H * 0.215f)), juce::jmax (1.2f, H * 0.004f));
        }
        const auto rimPath = arc (R, -pi * 0.62f, pi * 0.62f);
        stroke (rimPath, Colour (0xff060607), th * 1.12f);
        stroke (rimPath, Colour (0xff17151a), th * 0.92f);
        for (float side : { -1.0f, 1.0f })                                       // thicker where the hands go
            stroke (arc (R, side * 0.95f - 0.34f, side * 0.95f + 0.34f), Colour (0xff1c191f), th * 1.18f);
        stroke (arc (R + th * 0.24f, -pi * 0.55f, pi * 0.55f), Colour (0xff3a353c), th * 0.20f);
        stroke (arc (R + th * 0.32f, -pi * 0.45f, pi * 0.45f), Colour (0xff6a626c).withAlpha (0.8f), juce::jmax (0.8f, th * 0.05f));
        // shift lights in the top of the rim: they fill with the revs and flash at the limit
        const bool flash = shiftFlash (in, st);
        const float size = juce::jmax (2.5f, H * 0.017f);
        for (int i = 0; i < 7; ++i)
        {
            const float on = juce::jlimit (0.0f, 1.0f, (st.rpm - 2.5f - (float) i * 0.55f) * 2.0f);
            const auto col = i < 3 ? Colour (0xff35ff6a) : (i < 5 ? Colour (0xffffc21a) : Colour (0xffff2a2a));
            const float a = ((float) i - 3.0f) * 0.065f, bright = flash ? 1.0f : on;
            const auto p = c + Point<float> (std::sin (a), -std::cos (a)) * R;
            g.setColour (Colour (0xff030304));
            g.fillEllipse (Rectangle<float> (size * 1.5f, size * 1.5f).withCentre (p));
            if (bright > 0.05f)
            {
                g.setColour (col.withAlpha (0.18f * bright));
                g.fillEllipse (Rectangle<float> (size * 2.4f, size * 2.4f).withCentre (p));
            }
            g.setColour (col.withAlpha (0.14f + 0.86f * bright));
            g.fillEllipse (Rectangle<float> (size, size).withCentre (p));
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

    /** The ways down.  Each leads to a tiny copy of the whole set: its middle, how many times smaller it is, and how far
        it is turned.  At the bottom the picture is the one the dive began with (the copy fills it exactly as the whole
        did), and the next dive goes on from there: the zoom never ends, turns back or looks for its way. */
    struct Way { double x, y, size, turn; };
    constexpr Way ways[] = {
        { -0.743223601944222301, 0.132115075568084750, 4.360548e-11,  0.996036 },       // the valley of the seahorses
        { -0.101096136542209904, 0.956284306529936964, 7.155943e-12, -1.278474 },       // branches like lightning
        {  0.325449965901704220, 0.048157033622608119, 2.704787e-10, -1.740832 },       // the valley of the elephants
        { -0.089287937920873400, 0.654307384005485158, 5.009595e-11, -0.381564 },       // spirals of three arms
        { -0.045240741141325578, 0.986816220411137007, 1.034647e-10, -2.553691 },       // wheels in the branches
        { -0.722340277631625511, 0.245662019430364922, 4.355515e-10, -1.149883 },
        { -0.235434068722268499, 0.826880600998751231, 5.629512e-11, -0.065025 },
        { -0.745751836943900079, 0.113027315704823239, 1.113095e-10,  1.095116 } };
    constexpr int numWays = (int) (sizeof (ways) / sizeof (ways[0]));
    constexpr double wholeX = -0.6, wholeHalf = 1.3;            // the view a dive begins with

    /** The view `depth` (a logarithm) into a way: always towards the same point, which comes to the middle within the first
        moments and leaves it at the very end, for the copy to take the place of the whole. */
    FractalDive::View viewInto (const Way& w, double depth)
    {
        using Complex = std::complex<double>;
        const double s = juce::jlimit (0.0, 1.0, depth / -std::log (w.size));
        const auto scale = std::polar (std::exp (-depth), w.turn * s);
        const auto fixed = Complex (w.x, w.y) / (1.0 - std::polar (w.size, w.turn));
        auto ease = [] (double v) { v = juce::jlimit (0.0, 1.0, v); return v * v * v * (v * (v * 6.0 - 15.0) + 10.0); };
        const double off = ease (1.0 - s / 0.16) + ease ((s - 0.90) / 0.10);
        const auto middle = fixed + scale * (Complex (wholeX, 0.0) - fixed) * off;
        FractalDive::View v;
        v.cx = middle.real(); v.cy = middle.imag(); v.halfH = wholeHalf * std::abs (scale); v.rot = std::arg (scale);
        return v;
    }

    //==========================================================================
    //  THE JET'S INSTRUMENT PANEL: what lives (screens, needles, lamps) is drawn first; over it goes the plate, made once
    //  per size, with holes where the glass is - so nothing has to be cut to shape, and the plate can be as rich as it likes
    //==========================================================================
    struct JetPanel
    {
        enum What { ball, bands, radar, map, vuLeft, vuRight, lamps, scope, stereo };
        struct Item { What what; Rectangle<float> box, glass; bool round; };
        std::vector<Item> items;
        Rectangle<float> face;              // the whole panel, up to the shield's lowest edge
        float unit = 0.0f;                  // the height of a row
        float top = 0.0f;                   // where the rows begin
        std::vector<Rectangle<float>> spare;    // what is left over at the sides: switches

        explicit JetPanel (Rectangle<float> r)
        {
            const float W = r.getWidth(), H = r.getHeight() * fighterPanel (r);
            face = r.withTop (r.getBottom() - H);
            top = r.getBottom() - H * 0.68f;
            const float high = r.getBottom() - H * 0.05f - top;
            const bool two = high > 0.30f * W;
            const float gap = juce::jmax (2.5f, H * 0.035f);
            unit = two ? (high - gap) * 0.5f : high;
            auto wide = [] (What w) { return w == bands || w == scope ? 1.36f : w == radar || w == map || w == stereo ? 1.20f : w == lamps ? 0.86f : 0.98f; };
            // from the middle outwards, as many as there is room for
            auto row = [&] (std::vector<std::vector<What>> pairs, float y)
            {
                std::vector<What> order;
                float used = 0.0f;
                for (auto& p : pairs)
                {
                    float more = 0.0f;
                    for (auto w : p) more += wide (w) * unit + gap;
                    if (used + more > W * 0.985f) break;
                    used += more;
                    if (p.size() > 1) { order.insert (order.begin(), p[0]); order.push_back (p[1]); } else order.push_back (p[0]);
                }
                float x = r.getCentreX() - (used - gap) * 0.5f;
                const float from = x - gap;
                for (auto w : order)
                {
                    const auto box = Rectangle<float> (wide (w) * unit, unit).withPosition (x, y);
                    const bool round = w == ball || w == vuLeft || w == vuRight;
                    items.push_back ({ w, box, round ? box.withSizeKeepingCentre (unit * 0.86f, unit * 0.86f) : box.reduced (unit * (w == lamps ? 0.05f : 0.115f), unit * (w == lamps ? 0.05f : 0.10f)), round });
                    x += box.getWidth() + gap;
                }
                for (auto side : { Rectangle<float> (r.getX() + gap, y, from - r.getX() - gap, unit), Rectangle<float> (x, y, r.getRight() - gap - x, unit) })
                    if (side.getWidth() > unit * 0.30f) spare.push_back (side);
            };
            if (two)
            {
                row ({ { ball }, { bands, radar } }, top);
                row ({ { map }, { vuLeft, vuRight } }, top + unit + gap);
            }
            else row ({ { ball }, { bands, radar }, { vuLeft, vuRight }, { map, lamps }, { scope, stereo } }, top);
        }
    };

    /** A toggle switch, a turning knob or a guarded switch, seen from the front. */
    void jetSwitch (juce::Graphics& g, Point<float> c, float s, int kind, Colour lit)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (Rectangle<float> (s, s).withCentre (c.translated (s * 0.05f, s * 0.10f)));
        if (kind == 0)          // a knob with its white line
        {
            g.setGradientFill (juce::ColourGradient (Colour (0xff4a5150), c.x - s * 0.4f, c.y - s * 0.4f, Colour (0xff0d0f0f), c.x + s * 0.4f, c.y + s * 0.4f, false));
            g.fillEllipse (Rectangle<float> (s * 0.92f, s * 0.92f).withCentre (c));
            g.setColour (Colour (0xff1c2020));
            g.fillEllipse (Rectangle<float> (s * 0.62f, s * 0.62f).withCentre (c));
            g.setColour (Colour (0xffd8dcd4));
            g.drawLine ({ c.translated (-s * 0.03f, -s * 0.08f), c.translated (-s * 0.16f, -s * 0.40f) }, juce::jmax (1.0f, s * 0.09f));
            return;
        }
        // the nut, and the lever pointing up or down
        const bool up = kind != 2;
        g.setGradientFill (juce::ColourGradient (Colour (0xff8d9590), c.x, c.y - s * 0.3f, Colour (0xff303634), c.x, c.y + s * 0.3f, false));
        g.fillEllipse (Rectangle<float> (s * 0.56f, s * 0.56f).withCentre (c));
        const auto tip = c.translated (0.0f, up ? -s * 0.42f : s * 0.42f);
        g.setColour (Colour (0xff141716));
        g.drawLine ({ c, tip }, s * 0.26f);
        g.setGradientFill (juce::ColourGradient (Colour (0xfff2f4ee), tip.x - s * 0.1f, tip.y - s * 0.1f, Colour (0xff7d857f), tip.x + s * 0.12f, tip.y + s * 0.12f, false));
        g.drawLine ({ c, tip }, s * 0.17f);
        g.fillEllipse (Rectangle<float> (s * 0.25f, s * 0.25f).withCentre (tip));
        if (kind == 3)          // under a red guard
        {
            const auto guard = Rectangle<float> (s * 0.62f, s * 0.98f).withCentre (c.translated (0.0f, -s * 0.12f));
            g.setGradientFill (juce::ColourGradient (Colour (0xffd23a2a), guard.getX(), guard.getY(), Colour (0xff6d120c), guard.getRight(), guard.getBottom(), false));
            g.fillRoundedRectangle (guard, s * 0.10f);
            g.setColour (juce::Colours::white.withAlpha (0.35f));
            g.drawLine (guard.getX() + s * 0.12f, guard.getY() + s * 0.12f, guard.getRight() - s * 0.12f, guard.getY() + s * 0.12f, juce::jmax (0.8f, s * 0.05f));
        }
        g.setColour (lit);
        g.fillEllipse (Rectangle<float> (s * 0.14f, s * 0.14f).withCentre (c.translated (0.0f, up ? s * 0.50f : -s * 0.50f)));
    }

    /** The plate itself: painted metal with its seams, frames, buttons, fasteners and engraving, the shield above it, the glass. */
    void bakeJetPlate (juce::Graphics& g, Rectangle<float> r, const JetPanel& P, const Theme& t)
    {
        const auto glow = t[Role::beam], alt = t[Role::beamAlt];
        const Colour sun (0xffff9a48);
        const float u = P.unit, X = r.getX(), R = r.getRight(), B = r.getBottom();
        const auto paint = t[Role::chassis].interpolatedWith (Colour (0xff4e7a74), 0.42f);          // (the grey-green such cockpits are painted in)
        const auto ink = t[Role::label].withAlpha (0.78f);
        const auto small = labelFont (juce::jlimit (7.5f, 11.0f, u * 0.115f));
        // the panel, with holes for all glass
        Path plate;
        plate.setUsingNonZeroWinding (false);
        plate.addRectangle (Rectangle<float>::leftTopRightBottom (X - 2.0f, P.top - u * 0.07f, R + 2.0f, B + 2.0f));
        for (auto& i : P.items) { if (i.round) plate.addEllipse (i.glass); else plate.addRoundedRectangle (i.glass, u * (i.what == JetPanel::lamps ? 0.02f : 0.045f)); }
        {
            juce::ColourGradient metal (paint.withMultipliedBrightness (0.80f), 0.0f, P.top - u * 0.1f, paint.withMultipliedBrightness (0.34f), 0.0f, B, false);
            metal.addColour (0.35, paint.withMultipliedBrightness (0.62f));
            g.setGradientFill (metal);
            g.fillPath (plate);
            // what is left of the sun comes in from the left
            g.setGradientFill (juce::ColourGradient (sun.withAlpha (0.24f), X, P.top, sun.withAlpha (0.0f), X + r.getWidth() * 0.62f, B, false));
            g.fillPath (plate);
        }
        // seams between the units, their fasteners, a little wear along the edges
        juce::Random rnd (0x4a45);
        auto fastener = [&] (Point<float> c)
        {
            const float s = juce::jmax (2.0f, u * 0.075f);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillEllipse (Rectangle<float> (s, s).withCentre (c.translated (0.3f, 0.6f)));
            g.setColour (paint.brighter (0.75f));
            g.fillEllipse (Rectangle<float> (s * 0.86f, s * 0.86f).withCentre (c));
            if (s < 3.0f) return;
            const float a = rnd.nextFloat() * pi;
            const auto d = Point<float> (std::cos (a), std::sin (a)) * (s * 0.32f);
            g.setColour (juce::Colours::black.withAlpha (0.7f));
            g.drawLine ({ c - d, c + d }, juce::jmax (0.7f, s * 0.16f));
        };
        auto unitFrame = [&] (Rectangle<float> b)
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.drawRoundedRectangle (b.expanded (0.5f), u * 0.05f, 1.2f);
            g.setColour (juce::Colours::white.withAlpha (0.11f));
            g.drawLine (b.getX() + u * 0.05f, b.getY() + 1.3f, b.getRight() - u * 0.05f, b.getY() + 1.3f, 0.9f);
            for (int k = 0; k < (int) (b.getWidth() * 0.12f); ++k)          // chipped paint
            {
                const bool upper = rnd.nextBool();
                const float x = b.getX() + b.getWidth() * rnd.nextFloat(), w = 0.6f + 2.4f * rnd.nextFloat();
                g.setColour (Colour (0xffc9cfc6).withAlpha (0.10f + 0.22f * rnd.nextFloat()));
                g.fillRect (x, upper ? b.getY() + 0.4f : b.getBottom() - 1.2f, w, 0.8f);
            }
        };
        for (auto& i : P.items)
        {
            unitFrame (i.box);
            const auto& f = i.glass;
            const float deep = juce::jmax (1.2f, u * 0.045f);
            if (i.round)
            {
                // a black ring round the glass, bright where the light falls on it
                const auto c = f.getCentre();
                const float q = f.getWidth() * 0.5f;
                g.setGradientFill (juce::ColourGradient (Colour (0xff59615e), c.x - q, c.y - q, Colour (0xff050606), c.x + q * 0.7f, c.y + q * 0.7f, false));
                g.drawEllipse (f.expanded (deep * 0.5f), deep);
                g.setColour (sun.withAlpha (0.50f));
                Path rim; rim.addCentredArc (c.x, c.y, q + deep * 0.8f, q + deep * 0.8f, 0.0f, -pi * 0.62f, -pi * 0.12f, true);
                g.strokePath (rim, juce::PathStrokeType (juce::jmax (0.8f, deep * 0.28f)));
                for (float a : { 0.785f, 2.356f, 3.927f, 5.498f }) fastener (c + Point<float> (std::cos (a), std::sin (a)) * (u * 0.585f));
            }
            else if (i.what != JetPanel::lamps)
            {
                // a screen's frame with its keys along both sides
                Path frame; frame.setUsingNonZeroWinding (false);
                const auto outer = i.box.reduced (u * 0.02f);
                frame.addRoundedRectangle (outer, u * 0.06f); frame.addRoundedRectangle (f, u * 0.045f);
                g.setGradientFill (juce::ColourGradient (Colour (0xff343a39), 0.0f, outer.getY(), Colour (0xff0c0e0e), 0.0f, outer.getBottom(), false));
                g.fillPath (frame);
                g.setColour (sun.withAlpha (0.34f));
                g.drawLine (outer.getX() + u * 0.06f, outer.getY() + 0.7f, outer.getRight() - u * 0.06f, outer.getY() + 0.7f, juce::jmax (0.8f, u * 0.014f));
                const int keys = 5;
                const float kh = f.getHeight() / (float) keys;
                for (int side = 0; side < 2; ++side)
                    for (int k = 0; k < keys; ++k)
                    {
                        const auto key = Rectangle<float> (u * 0.062f, kh * 0.52f).withCentre ({ side == 0 ? (outer.getX() + f.getX()) * 0.5f : (outer.getRight() + f.getRight()) * 0.5f, f.getY() + kh * ((float) k + 0.5f) });
                        g.setColour (Colour (0xff59615d));
                        g.fillRoundedRectangle (key, u * 0.012f);
                        g.setColour (Colour (0xff1b1f1e));
                        g.fillRoundedRectangle (key.withTrimmedTop (key.getHeight() * 0.35f), u * 0.012f);
                    }
                g.setColour (juce::Colours::black.withAlpha (0.8f));
                g.drawRoundedRectangle (f, u * 0.045f, juce::jmax (1.0f, u * 0.02f));
            }
        }
        // the instruments' own marks, on the glass
        auto line = [&] (Point<float> a, Point<float> b, float w) { g.drawLine ({ a, b }, w); };
        for (auto& i : P.items)
        {
            const auto& f = i.glass;
            const auto c = f.getCentre();
            const float q = f.getHeight() * 0.5f, hair = juce::jmax (0.7f, u * 0.011f);
            if (i.what == JetPanel::vuLeft || i.what == JetPanel::vuRight)
            {
                paintDialScale (g, c, q * 0.97f, t[Role::screenText], i.what == JetPanel::vuLeft);
                g.setGradientFill (juce::ColourGradient (Colour (0xff4a504e), c.x - q * 0.12f, c.y - q * 0.12f, Colour (0xff0a0b0b), c.x + q * 0.14f, c.y + q * 0.14f, false));
                g.fillEllipse (Rectangle<float> (q * 0.30f, q * 0.30f).withCentre (c));
            }
            else if (i.what == JetPanel::ball)
            {
                g.setColour (alt);
                for (float s : { -1.0f, 1.0f }) { line (c.translated (s * q * 0.62f, 0.0f), c.translated (s * q * 0.24f, 0.0f), hair * 2.4f); line (c.translated (s * q * 0.24f, 0.0f), c.translated (s * q * 0.24f, q * 0.13f), hair * 2.4f); }
                g.fillEllipse (Rectangle<float> (q * 0.09f, q * 0.09f).withCentre (c));
                g.setColour (juce::Colours::white.withAlpha (0.75f));
                for (int k = -3; k <= 3; ++k) { const float a = (float) k * pi / 9.0f - pi * 0.5f; const Point<float> d (std::cos (a), std::sin (a)); line (c + d * (q * 0.97f), c + d * (q * (k == 0 ? 0.78f : 0.87f)), hair * 1.3f); }
            }
            else if (i.what == JetPanel::bands)
            {
                g.setColour (glow.withAlpha (0.16f));
                for (int k = 1; k < 4; ++k) g.fillRect (f.getX(), f.getY() + f.getHeight() * (float) k / 4.0f, f.getWidth(), 0.8f);
                if (u > 62.0f) { g.setColour (glow.withAlpha (0.85f)); g.setFont (small); g.drawText ("SPECTRUM", f.reduced (u * 0.05f, u * 0.03f), juce::Justification::topLeft, false); }
            }
            else if (i.what == JetPanel::radar)
            {
                const Point<float> foot (c.x, f.getBottom() - f.getHeight() * 0.06f);
                g.setColour (glow.withAlpha (0.38f));
                for (int k = 1; k <= 3; ++k) { Path arc; const float rr = f.getHeight() * 0.86f * (float) k / 3.0f; arc.addCentredArc (foot.x, foot.y, rr, rr, 0.0f, -0.95f, 0.95f, true); g.strokePath (arc, juce::PathStrokeType (hair)); }
                for (float a : { -0.95f, -0.475f, 0.0f, 0.475f, 0.95f }) line (foot, foot + Point<float> (std::sin (a), -std::cos (a)) * (f.getHeight() * 0.86f), hair * 0.8f);
            }
            else if (i.what == JetPanel::scope || i.what == JetPanel::stereo)
            {
                g.setColour (glow.withAlpha (0.20f));
                g.fillRect (f.getX(), c.y, f.getWidth(), hair); g.fillRect (c.x, f.getY(), hair, f.getHeight());
            }
            // the glass: a streak of sky across it
            Path streak;
            if (i.round) streak.addPieSegment (f.reduced (q * 0.07f), -1.35f, -0.35f, 0.72f);
            else if (i.what != JetPanel::lamps) { streak.startNewSubPath (f.getX() + 1.0f, f.getY() + 1.0f); streak.lineTo (f.getX() + f.getWidth() * 0.44f, f.getY() + 1.0f); streak.lineTo (f.getX() + f.getWidth() * 0.16f, f.getBottom() - 1.0f); streak.lineTo (f.getX() + 1.0f, f.getBottom() - 1.0f); streak.closeSubPath(); }
            g.setColour (juce::Colours::white.withAlpha (i.round ? 0.075f : 0.035f));
            g.fillPath (streak);
        }
        // the sides: a handle with yellow and black stripes, cooling slots, switches, engraved plates - never twice the same in a row
        auto handle = [&] (Rectangle<float> b)
        {
            const auto h = b.withSizeKeepingCentre (juce::jmin (b.getWidth() * 0.66f, u * 0.34f), b.getHeight() * 0.78f);
            g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (h.translated (u * 0.02f, u * 0.035f), u * 0.05f);
            juce::Graphics::ScopedSaveState ss (g);
            Path shape; shape.addRoundedRectangle (h, u * 0.05f);
            g.reduceClipRegion (shape);
            g.setColour (Colour (0xffe0a81c)); g.fillRect (h);
            g.setColour (Colour (0xff15130c));
            Path bars; const float step = u * 0.17f;
            for (float y = h.getY() - h.getWidth(); y < h.getBottom() + step; y += step) bars.addQuadrilateral (h.getX(), y + h.getWidth(), h.getRight(), y, h.getRight(), y + step * 0.5f, h.getX(), y + h.getWidth() + step * 0.5f);
            g.fillPath (bars);
            g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.28f), h.getX(), 0.0f, juce::Colours::black.withAlpha (0.45f), h.getRight(), 0.0f, false));
            g.fillRect (h);
        };
        auto switches = [&] (Rectangle<float> b)
        {
            const float s = juce::jlimit (6.0f, 26.0f, u * 0.27f);
            const int rows = u > 40.0f ? 3 : 2, cols = juce::jmax (1, (int) (b.getWidth() / (s * 1.6f)));
            for (int y = 0; y < rows; ++y)
                for (int x = 0; x < cols; ++x)
                {
                    const Point<float> at (b.getX() + b.getWidth() * ((float) x + 0.5f) / (float) cols, b.getY() + b.getHeight() * ((float) y + 0.55f) / (float) rows);
                    const int kind = rnd.nextInt (12);
                    jetSwitch (g, at, s, kind < 3 ? 0 : (kind < 7 ? 1 : (kind < 11 ? 2 : 3)), (rnd.nextInt (3) == 0 ? glow : alt).withAlpha (0.8f));
                }
        };
        auto slots = [&] (Rectangle<float> b)
        {
            const auto in_ = b.reduced (u * 0.13f, u * 0.14f);
            const int n = juce::jmax (3, (int) (in_.getHeight() / juce::jmax (3.0f, u * 0.13f)));
            for (int k = 0; k < n; ++k)
            {
                const auto slot = in_.withHeight (in_.getHeight() / (float) n * 0.52f).withY (in_.getY() + in_.getHeight() * (float) k / (float) n);
                g.setColour (Colour (0xff060808)); g.fillRoundedRectangle (slot, slot.getHeight() * 0.4f);
                g.setColour (paint.brighter (0.35f).withAlpha (0.7f)); g.fillRect (slot.getX() + 1.0f, slot.getBottom(), slot.getWidth() - 2.0f, juce::jmax (0.7f, u * 0.012f));
            }
        };
        auto dial = [&] (Rectangle<float> b)          // one large selector with its positions
        {
            const auto c = b.getCentre();
            const float q = juce::jmin (b.getWidth(), b.getHeight()) * 0.30f;
            g.setColour (ink);
            for (int k = 0; k < 7; ++k) { const float a = -2.2f + 4.4f * (float) k / 6.0f; const Point<float> d (std::sin (a), -std::cos (a)); g.drawLine ({ c + d * (q * 1.20f), c + d * (q * 1.42f) }, juce::jmax (0.8f, u * 0.018f)); }
            jetSwitch (g, c, q * 2.1f, 0, glow);
        };
        auto engraved = [&] (Rectangle<float> b)
        {
            const auto card = b.reduced (u * 0.12f, u * 0.16f);
            g.setColour (juce::Colours::black.withAlpha (0.42f)); g.fillRoundedRectangle (card, u * 0.03f);
            g.setColour (ink.withAlpha (0.55f));
            const int lines = juce::jmax (3, (int) (card.getHeight() / juce::jmax (3.2f, u * 0.13f)));
            for (int k = 0; k < lines; ++k)
                g.fillRect (card.getX() + u * 0.06f, card.getY() + card.getHeight() * ((float) k + 0.6f) / (float) (lines + 0.4f), (card.getWidth() - u * 0.12f) * (k == 0 ? 0.62f : 0.55f + 0.45f * hash (k * 7 + (int) b.getX())), juce::jmax (0.7f, u * (k == 0 ? 0.028f : 0.016f)));
        };
        for (auto b : P.spare)
        {
            const bool left = b.getCentreX() < r.getCentreX();
            const float gap = juce::jmax (2.0f, u * 0.06f);
            // from the outer edge inwards; what is left at the end goes to the last one
            const float wants[] = { 0.55f, 1.25f, 1.55f, 0.95f, 1.60f, 1.10f, 1.25f, 1.60f, 0.95f };
            for (int k = 0; b.getWidth() > u * 0.30f; ++k)
            {
                float w = b.getWidth() < u * 1.3f && k == 0 ? b.getWidth() : u * wants[k % 9];
                if (b.getWidth() - w - gap < u * 0.62f) w = b.getWidth();
                const auto cell = left ? b.removeFromLeft (w) : b.removeFromRight (w);
                if (left) b.removeFromLeft (gap); else b.removeFromRight (gap);
                unitFrame (cell);
                const int what = (k + (left ? 0 : 3) * (k > 0 ? 1 : 0)) % 9;
                if (k == 0 && cell.getWidth() < u * 0.80f && cell.getWidth() > u * 0.40f) handle (cell);
                else if (cell.getWidth() < u * 0.62f || what == 2 || what == 4 || what == 7 || what == 0) switches (cell);
                else if (what == 1 || what == 6) slots (cell);
                else if (what == 5) engraved (cell);
                else dial (cell);
                if (u > 26.0f) for (auto at : { cell.getTopLeft(), cell.getBottomRight() }) fastener (at + (cell.getCentre() - at) * (u * 0.09f / juce::jmax (1.0f, cell.getHeight() * 0.5f)));
            }
        }
        // the shade the shield throws on it all, the light of its own screens under it
        {
            const float from = P.top - u * 0.10f;
            g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.62f), 0.0f, from, juce::Colours::black.withAlpha (0.0f), 0.0f, from + u * 0.55f, false));
            g.fillPath (plate);
        }
        // the shield: black, stitched, its edge against the last light
        {
            Path edge, shield;
            const int n = juce::jmax (24, (int) (r.getWidth() / 5.0f));
            for (int k = 0; k <= n; ++k)
            {
                const float x = X - 2.0f + (r.getWidth() + 4.0f) * (float) k / (float) n;
                const Point<float> p (x, fighterShield (r, x));
                if (k == 0) edge.startNewSubPath (p); else edge.lineTo (p);
            }
            shield = edge;
            const float under = P.top - u * 0.055f;
            shield.lineTo (R + 2.0f, under); shield.lineTo (X - 2.0f, under); shield.closeSubPath();
            g.setGradientFill (juce::ColourGradient (Colour (0xff232726), 0.0f, P.face.getY(), Colour (0xff070808), 0.0f, under, false));
            g.fillPath (shield);
            const float thick = under - fighterShield (r, X + r.getWidth() * 0.25f);
            juce::ColourGradient rim (sun.withAlpha (0.95f), X, 0.0f, sun.withAlpha (0.30f), R, 0.0f, false);
            rim.addColour (0.45, sun.withAlpha (0.62f));
            g.setGradientFill (rim);
            g.strokePath (edge, juce::PathStrokeType (juce::jmax (1.2f, thick * 0.10f)), juce::AffineTransform::translation (0.0f, juce::jmax (0.6f, thick * 0.05f)));
            g.setColour (Colour (0xffb8b09a).withAlpha (0.55f));
            Path seam;
            const float dash[] = { juce::jmax (2.5f, u * 0.06f), juce::jmax (1.8f, u * 0.040f) };
            juce::PathStrokeType (juce::jmax (0.8f, u * 0.012f)).createDashedStroke (seam, edge, dash, 2);
            g.fillPath (seam, juce::AffineTransform::translation (0.0f, juce::jmax (3.0f, thick * 0.30f)));
            // its lower lip, and the green the screens throw up at it
            g.setColour (juce::Colours::black);
            g.fillRect (X - 2.0f, under - 1.0f, r.getWidth() + 4.0f, juce::jmax (1.5f, u * 0.035f));
            g.setColour (glow.withAlpha (0.20f));
            g.fillRect (X - 2.0f, under + juce::jmax (0.5f, u * 0.035f) - 1.0f, r.getWidth() + 4.0f, juce::jmax (0.8f, u * 0.012f));
            // the lens of the head-up display, on the hump
            const float cx = r.getCentreX(), hump = fighterShield (r, cx), lens = juce::jmin (0.13f * r.getHeight(), 0.16f * r.getWidth());
            const auto eye = Rectangle<float> (lens * 1.5f, juce::jmax (3.0f, (under - hump) * 0.34f)).withCentre ({ cx, hump + (under - hump) * 0.50f });
            g.setColour (Colour (0xff030504)); g.fillRoundedRectangle (eye, eye.getHeight() * 0.3f);
            g.setGradientFill (juce::ColourGradient (glow.withAlpha (0.60f), cx, eye.getCentreY(), glow.withAlpha (0.0f), eye.getRight(), eye.getCentreY(), true));
            g.fillRoundedRectangle (eye.reduced (1.5f), eye.getHeight() * 0.25f);
            g.setColour (Colour (0xff4b524f)); g.drawRoundedRectangle (eye, eye.getHeight() * 0.3f, juce::jmax (0.8f, u * 0.014f));
        }
    }

    void paintJetPanel (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st)
    {
        const JetPanel P (r);
        const auto glow = t[Role::beam], alt = t[Role::beamAlt], bad = t[Role::bad];
        const float u = P.unit, hair = juce::jmax (1.0f, u * 0.016f);
        const bool clipping = in.clip || in.seconds - st.lastClip < 0.9;
        const auto dark = Colour (0xff040a07).interpolatedWith (glow, 0.05f);
        draw::DotBatch flat;            // (everything that is a rectangle: one order per colour)
        for (auto& i : P.items) if (! i.round && i.what != JetPanel::lamps) flat.add (i.glass.expanded (0.5f), dark);
        for (auto& i : P.items)
        {
            const auto& f = i.glass;
            const auto c = f.getCentre();
            const float q = f.getHeight() * 0.5f;
            switch (i.what)
            {
                case JetPanel::bands:
                {
                    const float n = 24.0f, w = f.getWidth() * 0.94f / n, foot = f.getBottom() - f.getHeight() * 0.05f, high = f.getHeight() * 0.86f, x0 = f.getX() + f.getWidth() * 0.03f;
                    for (int b = 0; b < 24; ++b)
                    {
                        const float v = juce::jlimit (0.0f, 1.0f, in.bands[(size_t) b]) * high, x = x0 + w * ((float) b + 0.12f), low = juce::jmin (v, high * 0.62f);
                        flat.add (Rectangle<float> (w * 0.76f, juce::jmax (0.8f, low)).withPosition (x, foot - juce::jmax (0.8f, low)), glow.withAlpha (0.88f));
                        if (v > low) flat.add (Rectangle<float> (w * 0.76f, v - low).withPosition (x, foot - v), alt);
                    }
                    break;
                }
                case JetPanel::radar:
                {
                    // each band an echo at a bearing of its own: it lights up as the beam goes over it
                    const Point<float> foot (c.x, f.getBottom() - f.getHeight() * 0.06f);
                    const float reach = f.getHeight() * 0.86f, way = draw::animClock (in.seconds) * 0.55f, ph = way - std::floor (way), beam = (ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph) * 0.95f, dir = ph < 0.5f ? 1.0f : -1.0f;
                    for (int k = 0; k < 3; ++k)
                    {
                        const float a = beam - dir * (0.09f + 0.16f * (float) k), b = a + dir * 0.17f;
                        Path wedge; wedge.addPieSegment (Rectangle<float> (reach * 2.0f, reach * 2.0f).withCentre (foot), juce::jlimit (-0.95f, 0.95f, juce::jmin (a, b)), juce::jlimit (-0.95f, 0.95f, juce::jmax (a, b)), 0.0f);
                        if (k == 0) { flat.flush (g); }
                        g.setColour (glow.withAlpha (0.22f - 0.065f * (float) k));
                        g.fillPath (wedge);
                    }
                    g.setColour (glow);
                    g.drawLine ({ foot, foot + Point<float> (std::sin (beam), -std::cos (beam)) * reach }, hair);
                    for (int b = 0; b < 24; ++b)
                    {
                        const float at = -0.88f + 1.76f * (float) b / 23.0f, far = 0.30f + 0.62f * hash (b * 37 + 11), since = dir * (beam - at) >= 0.0f ? std::abs (beam - at) : 1.9f + 0.95f * 2.0f - std::abs (beam - at);
                        const float v = juce::jlimit (0.0f, 1.0f, in.bands[(size_t) b]) * std::exp (-since * 0.9f), d = u * (0.035f + 0.055f * in.bands[(size_t) b]);
                        if (v > 0.06f) flat.add (foot + Point<float> (std::sin (at), -std::cos (at)) * (reach * far), d, glow.brighter (0.4f).withAlpha (0.1f * (float) juce::jlimit (1, 10, (int) (v * 14.0f))));
                    }
                    break;
                }
                case JetPanel::map:
                {
                    // the land under us, from above: the last seconds of the spectrum
                    constexpr int rows = 26;
                    juce::Image land (juce::Image::ARGB, terrainCols, rows, true, juce::SoftwareImageType());
                    {
                        juce::Image::BitmapData px (land, juce::Image::BitmapData::writeOnly);
                        for (int y = 0; y < rows; ++y)
                            for (int x = 0; x < terrainCols; ++x)
                            {
                                const float h = y < (int) st.rows.size() ? juce::jlimit (0.0f, 1.0f, st.rows[(size_t) y][(size_t) x] / 5.0f) : 0.0f;
                                const auto col = h < 0.6f ? dark.interpolatedWith (glow, h * 1.25f) : glow.interpolatedWith (alt, (h - 0.6f) * 2.5f);
                                px.setPixelColour (x, rows - 1 - y, col.withAlpha (1.0f));
                            }
                    }
                    flat.flush (g);
                    g.setOpacity (1.0f);
                    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
                    g.drawImage (land, f);
                    g.setColour (juce::Colours::white);
                    Path us; us.addTriangle (c.x, f.getBottom() - q * 0.34f, c.x - q * 0.10f, f.getBottom() - q * 0.08f, c.x + q * 0.10f, f.getBottom() - q * 0.08f);
                    g.fillPath (us);
                    break;
                }
                case JetPanel::ball:
                {
                    // sky and land lean and rise as the world outside does
                    const auto mid = c.translated (0.0f, juce::jlimit (-0.5f, 0.5f, st.pitch * 6.0f) * q);
                    const auto lean = juce::AffineTransform::rotation (st.roll, c.x, c.y);
                    g.setColour (Colour (0xff6b4a22).interpolatedWith (alt, 0.20f).withMultipliedBrightness (0.80f)); g.fillRect (f);
                    Path sky; sky.addRectangle (Rectangle<float>::leftTopRightBottom (c.x - q * 2.4f, c.y - q * 2.6f, c.x + q * 2.4f, mid.y)); sky.applyTransform (lean);
                    g.setColour (Colour (0xff2c6f94).interpolatedWith (glow, 0.12f));
                    g.saveState(); g.reduceClipRegion (f.getSmallestIntegerContainer()); g.fillPath (sky);
                    g.setColour (juce::Colours::white.withAlpha (0.90f));
                    auto rung = [&] (float dy, float half, float w) { g.drawLine (juce::Line<float> (Point<float> (c.x - half, mid.y + dy).transformedBy (lean), Point<float> (c.x + half, mid.y + dy).transformedBy (lean)), w); };
                    rung (0.0f, q * 1.5f, hair * 1.4f);
                    for (int k = 1; k <= 3; ++k) for (float s : { -1.0f, 1.0f }) rung (s * q * 0.24f * (float) k, q * (k == 2 ? 0.34f : 0.18f), hair * 0.8f);
                    g.restoreState();
                    break;
                }
                case JetPanel::vuLeft:
                case JetPanel::vuRight:
                {
                    auto& needle = i.what == JetPanel::vuLeft ? st.needleL : st.needleR;
                    const float to = vuAngle (i.what == JetPanel::vuLeft ? in.vuL : in.vuR);
                    needle = std::abs (needle) < 1.0e-6f ? to : smooth (needle, to, st.dt, 45.0f);
                    g.setColour (Colour (0xff0a0d0c)); g.fillEllipse (f.expanded (0.5f));
                    const Point<float> d (std::cos (needle), std::sin (needle)), side (-d.y, d.x);
                    Path hand; hand.startNewSubPath (c - side * (q * 0.055f)); hand.lineTo (c + d * (q * 0.84f)); hand.lineTo (c + side * (q * 0.055f)); hand.closeSubPath();
                    g.setColour (alt.interpolatedWith (juce::Colours::white, 0.25f)); g.fillPath (hand);
                    break;
                }
                case JetPanel::scope:
                {
                    flat.flush (g);
                    Path wave;
                    for (size_t k = 0; k < in.wave.size(); ++k)
                    {
                        const Point<float> p (f.getX() + f.getWidth() * (float) k / (float) (in.wave.size() - 1), c.y - in.wave[k] * q * 0.86f);
                        if (k == 0) wave.startNewSubPath (p); else wave.lineTo (p);
                    }
                    g.setColour (glow);
                    g.strokePath (wave, juce::PathStrokeType (hair));
                    break;
                }
                case JetPanel::stereo:
                {
                    // left against right, turned so that the middle stands upright
                    flat.flush (g);
                    Path figure;
                    for (size_t k = 0; k < in.left.size(); k += 2)
                    {
                        const Point<float> p = c + Point<float> (in.right[k] - in.left[k], -(in.left[k] + in.right[k])) * (q * 0.62f);
                        if (k == 0) figure.startNewSubPath (p); else figure.lineTo (p);
                    }
                    g.setColour (alt);
                    g.strokePath (figure, juce::PathStrokeType (hair));
                    break;
                }
                case JetPanel::lamps: break;
                default: break;
            }
        }
        flat.flush (g);
        // the plate over it all
        const auto area = P.face.withTop (P.face.getY() - 2.0f).getIntersection (r.expanded (2.0f));
        const auto key = Baked::keyFor (st, area);
        if (! st.dashImg.isValid() || st.dashFor != key || st.dashC != glow)
        {
            st.dashFor = key; st.dashC = glow;
            st.dashImg = Baked::make (st, key);
            {
                Canvas canvas (st.dashImg);
                Baked::prepare (canvas.g, st, area, key, false);
                bakeJetPlate (canvas.g, r, P, t);
            }
            addGrain (st.dashImg, 0.22f);
        }
        Baked::draw (g, st, st.dashImg, area, key);
        // warning lamps: what is true now
        for (auto& i : P.items)
        {
            if (i.what != JetPanel::lamps) continue;
            struct Lamp { const char* name; bool on; Colour c; };
            const bool blink = std::fmod (in.seconds * 4.0, 1.0) < 0.6;
            const float bass = *std::max_element (in.bands.begin(), in.bands.begin() + 7), highs = *std::max_element (in.bands.begin() + 17, in.bands.end());        // (up to 230 Hz; from 2.8 kHz)
            const Lamp lamps[] = { { "CLIP", clipping && blink, bad }, { "HOT", ! in.silent && juce::jmax (in.vuL, in.vuR) > 0.0f, alt }, { "BASS", ! in.silent && bass > 0.62f, glow }, { "HIGH", ! in.silent && highs > 0.50f, glow }, { "BEAT", in.beat > 0.5f, alt }, { "STBY", in.silent, alt } };
            const float cw = i.glass.getWidth() * 0.5f, ch = i.glass.getHeight() / 3.0f;
            const auto font = labelFont (juce::jlimit (6.5f, 12.0f, ch * 0.46f));
            const bool named = suite::textWidth (font, "BEAT") < cw * 0.94f && ch > 13.0f;
            g.setColour (Colour (0xff060807)); g.fillRect (i.glass);
            for (int k = 0; k < 6; ++k)
            {
                const auto cell = Rectangle<float> (cw, ch).withPosition (i.glass.getX() + cw * (float) (k % 2), i.glass.getY() + ch * (float) (k / 2)).reduced (juce::jmax (0.8f, u * 0.018f));
                const auto& l = lamps[k];
                g.setColour (l.on ? l.c : l.c.withMultipliedBrightness (0.20f)); g.fillRect (cell);
                if (named) { g.setColour (l.on ? juce::Colours::black : l.c.withMultipliedBrightness (0.62f)); g.setFont (font); g.drawText (l.name, cell, juce::Justification::centred, false); }
            }
        }
        // the sun through the canopy's frame wanders over the panel as we bank; with an overload the panel reddens
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (Rectangle<float>::leftTopRightBottom (r.getX(), P.top, r.getRight(), r.getBottom()).getSmallestIntegerContainer());
            const float x = r.getX() + r.getWidth() * (0.30f - 0.55f * st.roll), w = juce::jmin (r.getWidth() * 0.16f, r.getHeight() * 0.5f), slant = r.getBottom() - P.top;
            Path patch;
            for (float k : { 0.0f, 1.25f }) patch.addQuadrilateral (x + w * k, P.top, x + w * (k + 1.0f), P.top, x + w * (k + 1.0f) + slant, r.getBottom(), x + w * k + slant, r.getBottom());
            g.setColour (Colour (0xffffa050).withAlpha (0.085f));
            g.fillPath (patch);
            if (clipping) { g.setColour (bad.withAlpha (0.14f)); g.fillRect (r.withTop (P.top)); }
        }
    }


    void paintFractal (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        buildPalette (t, st);
        if (st.dive == nullptr) st.dive = std::make_shared<FractalDive>();
        auto& frame = st.dive->shown;
        auto& last = st.dive->last;

        // the dive: deeper all the time at an even pace, faster with the music; a beat is a gentle push, not a jolt
        const float dt = st.dt;
        st.diveSpeed = smooth (st.diveSpeed, in.silent ? 0.14f : 0.34f + 0.60f * in.level, dt, 700.0f);
        st.diveKick = smooth (st.diveKick, in.silent ? 0.0f : in.beat, dt, 110.0f);
        st.diveLog += (double) (dt * (st.diveSpeed + 0.55f * st.diveKick) * (bg ? 0.7f : 1.0f));
        st.fracHue += dt * (in.silent ? 3.0f : 5.0f + 20.0f * in.level + 10.0f * st.diveKick);

        // at the bottom: the copy is the whole set again, and another way begins in it
        if (const double depth = -std::log (ways[st.diveWay].size); st.diveLog >= depth)
        {
            st.diveLog -= depth;
            st.diveLast = st.diveWay;
            st.diveWay = (st.diveWay + 1 + st.rng.nextInt (numWays - 1)) % numWays;
            last = std::move (frame);
            frame = {};
        }
        const auto here = viewInto (ways[st.diveWay], st.diveLog);

        // a picture, moved / zoomed / turned to where the view is now: smooth at any frame rate
        auto drawFrame = [&] (const FractalDive::Frame& f, const FractalDive::View& now, float alpha)
        {
            if (! f.image.isValid() || alpha <= 0.0f) return;
            const auto& fv = f.view;
            const double m = (double) r.getHeight() * 0.5 / now.halfH;           // screen px per unit, now
            const double k = 2.0 * fv.halfH / (double) fv.h;                      // units per image px
            const double dx = fv.cx - now.cx, dy = fv.cy - now.cy;
            const double cr = std::cos (-now.rot), sr = std::sin (-now.rot);
            const auto offset = Point<float> ((float) ((dx * cr - dy * sr) * m), (float) ((dx * sr + dy * cr) * m));
            const auto xf = juce::AffineTransform::translation ((float) (-fv.w * 0.5), (float) (-fv.h * 0.5))
                                .rotated ((float) (fv.rot - now.rot))
                                .scaled ((float) (m * k))
                                .translated (r.getCentre() + offset);
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (r.toNearestInt());
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.setOpacity (alpha);
            g.drawImageTransformed (f.image, xf);
        };

        // ask the renderer for the current view (a margin around it, so moves never show an edge)
        const double margin = 1.18;
        auto v = here;
        v.way = st.diveWay;
        v.halfH *= margin;
        const float div = bg ? juce::jmax (5.0f, st.diveDiv) : st.diveDiv;
        v.w = juce::jmax (8, (int) std::ceil (r.getWidth() * (float) margin / div));
        v.h = juce::jmax (8, (int) std::ceil (r.getHeight() * (float) margin / div));
        v.maxIter = juce::jlimit (80, bg ? 600 : 1400, (int) (90.0 + 34.0 * st.diveLog / std::log (2.0)));
        st.dive->request (v, st.palette, (int) st.fracHue, t[Role::screen].darker (0.5f).getPixelARGB(),
                          juce::Colours::white.interpolatedWith (t[Role::beam], 0.25f).getPixelARGB());
        if (st.dive->fetch (frame))
        {
            if (frame.view.way != st.diveWay) frame = {};            // (still from the way that has ended)
            // keep the renderer around 25 ms a picture: finer when it is quick, coarser when deep and slow
            else if (! bg && frame.renderMs > 34.0) st.diveDiv = juce::jmin (4.0f, st.diveDiv + 0.25f);
            else if (! bg && frame.renderMs < 20.0) st.diveDiv = juce::jmax (1.0f, st.diveDiv - 0.25f);
        }

        g.setColour (t[Role::screen].darker (0.5f));
        g.fillRect (r);
        drawFrame (frame, here, 1.0f);
        // the end of the last dive over the beginning of this one, the copy exactly on the whole, and fading
        if (st.diveLast >= 0 && last.image.isValid())
        {
            const auto& w = ways[st.diveLast];
            const auto turned = std::polar (w.size, w.turn), middle = std::complex<double> (w.x, w.y) + turned * std::complex<double> (here.cx, here.cy);
            FractalDive::View over;
            over.cx = middle.real(); over.cy = middle.imag(); over.halfH = w.size * here.halfH; over.rot = here.rot + w.turn;
            const float gone = frame.image.isValid() ? juce::jlimit (0.0f, 1.0f, (float) (st.diveLog - 0.15) / 1.1f) : 0.0f;
            drawFrame (last, over, 1.0f - gone * gone * (3.0f - 2.0f * gone));
            if (gone >= 1.0f) last = {};
        }
        if (bg)
        {
            g.setColour (t[Role::screen].darker (0.6f).withAlpha (0.4f));      // calmer behind the panels
            g.fillRect (r);
        }

        // a gentle glow of the accent on the hits
        if (in.beat > 0.05f && ! in.silent)
        {
            const auto centre = r.getCentre();
            const float R = juce::jmin (r.getWidth(), r.getHeight()) * (0.25f + 0.3f * in.beat);
            g.setGradientFill (juce::ColourGradient (t[Role::accent].withAlpha (0.16f * in.beat), centre, t[Role::accent].withAlpha (0.0f), centre.translated (R, 0.0f), true));
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (centre));
        }
    }

    //==========================================================================
    //  14  NEON ALLEY (Grime): walking down a rainy back street at night; the
    //  neon signs on the walls pulse with the spectrum, their light smears on
    //  the wet ground, rain thickens with the level, steam from the drains, a
    //  flying car crossing overhead on the big hits
    //==========================================================================
    void paintAlley (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const float W = r.getWidth(), H = r.getHeight();
        const auto vp = Point<float> (r.getCentreX(), r.getY() + H * 0.46f);
        const float f = juce::jmin (W, H * 1.6f) * 0.55f;
        const float eyeY = 1.7f;
        auto P = [&] (float x, float y, float z) { return Point<float> (vp.x + x * f / z, vp.y - (y - eyeY) * f / z); };
        const auto smog = t[Role::screen].interpolatedWith (Colour (0xff1a1020), 0.5f);
        auto fogged = [&] (Colour c, float z) { return c.interpolatedWith (smog, juce::jlimit (0.0f, 0.85f, z / 70.0f)); };

        if (skyNeedsUpdate (st, r))
            st.sky = gradientImage (st, r.toNearestInt(), Colour (0xff07060c), smog.brighter (0.25f), 0.46f);
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());
        // the street and the far glow of the city at its end
        g.setColour (Colour (0xff0b0a0f));
        g.fillRect (r.withTop (vp.y));
        {
            const float gr = H * 0.35f;
            g.setGradientFill (juce::ColourGradient (t[Role::accent].withAlpha (0.18f + 0.2f * in.level), vp, t[Role::accent].withAlpha (0.0f), vp.translated (gr, 0.0f), true));
            g.fillEllipse (Rectangle<float> (gr * 2.0f, gr * 1.2f).withCentre (vp));
        }

        st.alleyZ += st.dt * (1.2f + 3.0f * in.level);
        const float seg = 6.0f, zNear = 1.2f, zFar = 70.0f;
        const float offset = std::fmod (st.alleyZ, seg);
        const int firstIdx = (int) std::floor (st.alleyZ / seg);
        const Colour neon[] = { t[Role::accent], t[Role::beam], t[Role::beamAlt], t[Role::warn] };
        struct Glow { Point<float> p; float size; Colour c; float z; };
        std::vector<Glow> glows;

        // walls, far to near, both sides
        for (int k = (int) (zFar / seg); k >= 0; --k)
        {
            const float z0 = (float) k * seg - offset + zNear, z1 = z0 + seg;
            if (z1 <= zNear) continue;
            const int id = firstIdx + k;
            for (int side = -1; side <= 1; side += 2)
            {
                const int sid = id * 2 + (side > 0 ? 1 : 0);
                const float x = (float) side * 4.0f;
                const float height = 7.0f + 14.0f * hash (sid * 3 + 1);
                const float za = juce::jmax (zNear, z0), zb = z1 - 0.3f;
                Path wall;
                wall.startNewSubPath (P (x, 0.0f, za)); wall.lineTo (P (x, height, za));
                wall.lineTo (P (x, height, zb)); wall.lineTo (P (x, 0.0f, zb)); wall.closeSubPath();
                g.setColour (fogged (Colour (0xff16141c).brighter (0.15f * hash (sid)), za));
                g.fillPath (wall);
                // lit windows
                for (int wy = 0; wy < 4; ++wy)
                    for (int wz = 0; wz < 2; ++wz)
                    {
                        if (hash (sid * 31 + wy * 7 + wz) < 0.55f) continue;
                        const float y0 = 5.0f + (float) wy * 3.0f, zz = za + 1.0f + (float) wz * 2.4f;
                        if (y0 + 1.4f > height || zz + 1.2f > zb) continue;
                        Path win;
                        win.startNewSubPath (P (x, y0, zz)); win.lineTo (P (x, y0 + 1.4f, zz));
                        win.lineTo (P (x, y0 + 1.4f, zz + 1.2f)); win.lineTo (P (x, y0, zz + 1.2f)); win.closeSubPath();
                        g.setColour (fogged (Colour (0xffd8b070).withAlpha (0.55f), zz));
                        g.fillPath (win);
                    }
                // a neon sign on most buildings: it pulses with "its" band
                if (hash (sid * 17 + 5) > 0.3f)
                {
                    const auto col = neon[(size_t) (sid & 3)];
                    const int band = juce::jlimit (0, 23, (int) (hash (sid * 13) * 24.0f));
                    const bool flicker = hash ((int) (in.seconds * 12.0) + sid) > 0.97f;
                    const float on = flicker ? 0.15f : 0.35f + 0.65f * in.bands[(size_t) band];
                    const float y0 = 2.4f + 1.6f * hash (sid + 3), y1 = y0 + 1.3f + 1.2f * hash (sid + 9);
                    const float s0 = za + 0.6f, s1 = s0 + 2.4f + 2.6f * hash (sid + 21);
                    if (s1 < zb)
                    {
                        Path sign;
                        sign.startNewSubPath (P (x * 0.98f, y0, s0)); sign.lineTo (P (x * 0.98f, y1, s0));
                        sign.lineTo (P (x * 0.98f, y1, s1)); sign.lineTo (P (x * 0.98f, y0, s1)); sign.closeSubPath();
                        const float zc = (s0 + s1) * 0.5f;
                        g.setColour (fogged (col.withAlpha (0.35f * on), zc));
                        g.fillPath (sign);
                        g.setColour (fogged (col, zc).withAlpha (0.3f * on));
                        g.strokePath (sign, juce::PathStrokeType (juce::jmax (2.0f, 6.0f * f / zc / 60.0f)));
                        g.setColour (fogged (juce::Colours::white.interpolatedWith (col, 0.4f), zc).withAlpha (on));
                        g.strokePath (sign, juce::PathStrokeType (juce::jmax (0.8f, 1.6f * f / zc / 60.0f)));
                        // "letters": a few bars inside
                        for (int li = 0; li < 4; ++li)
                        {
                            const float lz = s0 + (s1 - s0) * (0.15f + 0.2f * (float) li);
                            g.drawLine ({ P (x * 0.98f, y0 + 0.25f, lz), P (x * 0.98f, y1 - 0.25f, lz) }, juce::jmax (0.8f, 1.2f * f / zc / 60.0f));
                        }
                        glows.push_back ({ P (x, (y0 + y1) * 0.5f, zc), (y1 - y0) * f / zc, col.withAlpha (on), zc });
                    }
                }
            }
            // cables across the street
            if (hash (id * 5) > 0.5f && z0 > zNear)
            {
                Path cable;
                const auto a = P (-4.0f, 9.0f, z0), b = P (4.0f, 9.5f, z0);
                cable.startNewSubPath (a);
                cable.quadraticTo ((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f + 1.2f * f / z0, b.x, b.y);
                g.setColour (fogged (Colour (0xff050508), z0));
                g.strokePath (cable, juce::PathStrokeType (juce::jmax (0.8f, 0.06f * f / z0)));
            }
        }
        // glows of the signs + their smear on the wet street
        for (auto& gl : glows)
        {
            const float R = gl.size * 2.6f;
            g.setGradientFill (juce::ColourGradient (gl.c.withMultipliedAlpha (0.45f), gl.p, gl.c.withAlpha (0.0f), gl.p.translated (R, 0.0f), true));
            g.fillEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (gl.p));
            const float mirrorY = vp.y + (vp.y - gl.p.y) * 0.9f;
            const auto refl = Rectangle<float> (gl.size * 0.8f, (vp.y - gl.p.y) * 1.6f + 4.0f).withCentre ({ gl.p.x * 0.7f + vp.x * 0.3f, mirrorY });
            g.setGradientFill (juce::ColourGradient (gl.c.withMultipliedAlpha (0.3f), refl.getCentreX(), refl.getY(), gl.c.withAlpha (0.0f), refl.getCentreX(), refl.getBottom(), false));
            g.fillRect (refl);
        }
        // steam from the drains
        for (int i = 0; i < 4; ++i)
        {
            const float z = 4.0f + 8.0f * (float) i - std::fmod (st.alleyZ, 8.0f);
            if (z < zNear + 0.5f) continue;
            const auto base = P ((i % 2 == 0 ? -1.5f : 1.8f), 0.0f, z);
            for (int k = 0; k < 4; ++k)
            {
                const float ph = std::fmod (draw::animClock (in.seconds) * 0.3f + (float) k * 0.25f + (float) i * 0.37f, 1.0f);
                const float sz = (0.6f + 1.6f * ph) * f / z;
                g.setColour (juce::Colours::white.withAlpha (0.05f * (1.0f - ph)));
                g.fillEllipse (Rectangle<float> (sz * 1.4f, sz).withCentre (base.translated (std::sin (ph * 4.0f + (float) i) * sz * 0.3f, -ph * 2.2f * f / z)));
            }
        }
        // a flying car across the sky on the big hits
        if (in.beat > 0.95f && st.farmBeat <= 0.95f && in.level > 0.5f && in.seconds - st.lastFlight > 5.0) st.lastFlight = in.seconds;
        st.farmBeat = in.beat;
        if (in.seconds - st.lastFlight < 1.6)
        {
            const float u = (float) (in.seconds - st.lastFlight) / 1.6f;
            const auto p = Point<float> (r.getX() - W * 0.1f + u * W * 1.2f, r.getY() + H * 0.14f + std::sin (u * pi) * H * 0.03f);
            g.setColour (Colour (0xff0c0c12));
            g.fillRoundedRectangle (Rectangle<float> (W * 0.05f, H * 0.018f).withCentre (p), 3.0f);
            g.setColour (Colour (0xffff3a2a));
            g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (p.translated (-W * 0.026f, 0.0f)));
            g.setColour (Colour (0x60ff3a2a));
            g.drawLine (p.x - W * 0.026f, p.y, p.x - W * 0.12f, p.y, 2.0f);
            g.setColour (Colour (0xffeaf4ff));
            g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (p.translated (W * 0.026f, 0.0f)));
        }
        // rain: thicker with the level
        const int drops = bg ? 80 : 140 + (int) (220.0f * in.level);
        for (int i = 0; i < drops; ++i)
        {
            const float speed = 0.9f + 0.6f * hash (i * 3);
            const float ph = std::fmod (draw::animClock (in.seconds) * speed + hash (i), 1.0f);
            const float x = r.getX() + W * hash (i * 7 + 1) - ph * W * 0.06f;
            const float y = r.getY() + ph * H * 1.1f - H * 0.05f;
            const float len = H * (0.025f + 0.025f * hash (i + 5));
            g.setColour (Colour (0xffc8d4ff).withAlpha (0.12f + 0.12f * hash (i + 2)));
            g.drawLine (x, y, x - len * 0.25f, y - len, 1.0f);
        }
        // splashes on the street on the beats
        if (in.beat > 0.3f)
            for (int i = 0; i < 18; ++i)
            {
                const auto p = Point<float> (r.getX() + W * hash (i * 9 + (int) (in.seconds * 3.0)), vp.y + (r.getBottom() - vp.y) * (0.2f + 0.8f * hash (i * 5 + 1)));
                g.setColour (juce::Colours::white.withAlpha (0.25f * in.beat));
                g.drawEllipse (Rectangle<float> (8.0f * in.beat + 2.0f, 2.0f).withCentre (p), 0.8f);
            }
        juce::ignoreUnused (zFar);
    }

    //==========================================================================
    //  15  SPECTRAL SPHERE (Carbon): a globe of points, each latitude carried
    //  by a band of the spectrum (bass at the south pole, highs at the north),
    //  turning slowly, breathing on the beats
    //==========================================================================
    bool turbineLies (Rectangle<float> r)       { return r.getWidth() > r.getHeight() * 0.95f; }    // the card's version: its axis lies, but in tall windows

    /** Carbon (GpuTurbine.h): how the engine stands in a window: lying along a wide one, its fan turned to us in a shorter
        one; in a tall one it stands on its flame, nose up and leaning a little towards us, and rises with the music.  One
        place for the card and for the figures that are written along it. */
    struct TurbineLook
    {
        bool lying;
        float aspect, half, focal, away, high, ground, horizon, centre;       // (centre, horizon: / the height)
        r3d::V3 axis, side;
        /** Where a place on the picture is: `along` the axis (-1 the fan .. 1 the turbine), so far below it. */
        Point<float> seen (Rectangle<float> r, float along, float below) const
        {
            const r3d::V3 eye { 0.0f, high, -away };
            const float len = std::hypot (eye.y, eye.z);
            const r3d::V3 front { 0.0f, -eye.y / len, -eye.z / len }, up { 0.0f, front.z, -front.y };
            const float s = along * half, x = axis.x * s - eye.x, y = axis.y * s - eye.y - below, z = axis.z * s - eye.z, deep = y * front.y + z * front.z;
            const float H = r.getHeight();
            return { r.getX() + (centre + x / deep * focal) * H, r.getY() + (horizon - (y * up.y + z * up.z) / deep * focal) * H };
        }
    };
    TurbineLook turbineLook (Rectangle<float> r, const Input& in)
    {
        TurbineLook L;
        const float s = draw::animClock (in.seconds);
        L.aspect = r.getWidth() / juce::jmax (1.0f, r.getHeight());
        L.lying = turbineLies (r);
        const float corner = juce::jlimit (0.0f, 1.0f, (3.6f - L.aspect) / 1.8f);                   // a shorter window: seen from a corner, the fan towards us
        const float turned = L.lying ? corner * (0.62f + 0.07f * std::sin (s * 0.17f)) : 0.0f;
        const float size = L.lying ? 0.280f - 0.045f * corner : juce::jmin (0.25f, 0.292f * L.aspect);       // of a radius of 1 on the picture
        L.half = L.lying ? (0.350f + 0.050f * corner) * L.aspect / size - 0.62f : juce::jlimit (0.8f, 2.6f, 0.335f / size - 0.60f);
        // how hard it works: it shakes on the bass, is pushed back by its flame, and upright it leaves the floor
        const float loud = in.silent ? 0.0f : in.level, shake = in.silent ? 0.0f : 0.0035f * in.low * in.low * (0.4f + in.beat);
        const float lift = L.lying ? 0.0f : 0.42f * loud + 0.14f * (in.silent ? 0.0f : in.beat);
        L.focal = juce::jmax (1.7f, L.aspect * 0.62f);
        L.away = L.focal / size;
        L.high = L.lying ? 0.9f + 0.9f * corner : 1.35f;
        L.ground = L.lying ? -1.60f : -(L.half + 1.25f + lift);
        L.horizon = (L.lying ? 0.485f : 0.480f - (lift - 0.18f) * size) + shake * std::sin (s * 61.0f);
        L.centre = L.aspect * (L.lying ? 0.485f : 0.455f) + shake * std::sin (s * 47.0f + 1.0f) - (L.lying ? 0.10f * size * loud * (0.4f + (in.silent ? 0.0f : in.beat)) : 0.0f);      // (upright: room for the scale on its right)
        const r3d::V3 a = L.lying ? r3d::V3 { std::cos (turned), 0.0f, std::sin (turned) } : r3d::V3 { 0.07f * std::sin (s * 0.21f), -1.0f, 0.20f + 0.05f * std::sin (s * 0.13f) };
        const float len = std::sqrt (a.x * a.x + a.y * a.y + a.z * a.z);
        L.axis = { a.x / len, a.y / len, a.z / len };
        // (any direction across it)
        const float flat = std::hypot (L.axis.x, L.axis.y);
        L.side = L.lying ? r3d::V3 { 0.0f, 1.0f, 0.0f } : r3d::V3 { L.axis.y / flat, -L.axis.x / flat, 0.0f };
        return L;
    }


    /** Sparks out of the engine's nozzle: the highs throw them, they fall and go out. */
    void turbineSparks (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st)
    {
        const auto L = turbineLook (r, in);
        const float size = L.focal / L.away * r.getHeight();                       // of a radius of 1 on the picture
        const auto mouth = L.seen (r, 1.0f + 0.62f / L.half, 0.0f), before = L.seen (r, 1.0f, 0.0f);
        auto way = mouth - before;
        way = way / juce::jmax (1.0f, way.getDistanceFromOrigin());
        if (! in.silent && st.sparks.size() < 26 && st.rng.nextFloat() < st.dt * (2.0f + 46.0f * in.high * in.high + 22.0f * in.beat * in.level))
        {
            const float aside = 2.0f * st.rng.nextFloat() - 1.0f, fast = size * (2.2f + 3.6f * st.rng.nextFloat());
            const auto v = way * fast + Point<float> (-way.y, way.x) * (aside * size * 1.1f);
            st.sparks.push_back ({ mouth.x - way.y * aside * size * 0.25f, mouth.y + way.x * aside * size * 0.25f, v.x, v.y, in.seconds });
        }
        const float floor_ = L.lying ? r.getBottom() + 50.0f : L.seen (r, 0.0f, -L.ground).y;
        for (auto& p : st.sparks)
        {
            p.vy += size * 5.5f * st.dt;
            p.x += p.vx * st.dt; p.y += p.vy * st.dt;
            if (p.y > floor_ && p.vy > 0.0f) { p.y = floor_; p.vy *= -0.38f; p.vx *= 1.25f; }
            const float left = 1.0f - (float) (in.seconds - p.start) / 0.9f;
            if (left <= 0.0f) continue;
            const float w = juce::jlimit (0.8f, 2.4f, size * 0.022f);
            g.setColour (Colour (0xffffb65c).interpolatedWith (Colour (0xffff4a18), 1.0f - left).withAlpha (juce::jmin (1.0f, left * 1.8f)));
            g.drawLine (p.x, p.y, p.x - p.vx * 0.022f, p.y - p.vy * 0.022f, w);
        }
        st.sparks.erase (std::remove_if (st.sparks.begin(), st.sparks.end(), [&] (const State::Spark& p) { return in.seconds - p.start > 0.9 || in.seconds < p.start; }), st.sparks.end());
        juce::ignoreUnused (t);
    }

    void paintSphere (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        if (! bg && st.world.isValid())
        {
            // (ten whole turns: the discs that turn against it, at 0.6 of its pace, have then gone six)
            st.spin = std::fmod (st.spin + st.dt * (0.35f + 1.5f * in.level), 20.0f * pi);
            showWorld (g, r, st);
            if (in.clip && in.seconds - st.lastClip > 1.4) st.lastClip = in.seconds;           // (it coughs once, not all through an overload)
            turbineSparks (g, r, t, in, st);
            const auto f = labelFont (juce::jlimit (10.5f, 15.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.03f));
            auto rows = r.reduced (10.0f, 8.0f);
            const bool lying = turbineLies (r);
            const auto line = rows.removeFromTop (f.getHeight() * 1.2f);
            sceneText (g, { lying ? "SPECTRAL TURBINE  /  BASS LEFT - HIGHS RIGHT" : "SPECTRAL TURBINE  /  BASS TOP - HIGHS FOOT", "SPECTRAL TURBINE" }, line, f,
                       draw::readable (t.caption(), Colour (0xff3a3a3f)), juce::Justification::centredLeft);        // (the hall is dark in every theme)
            // the scale along the engine: under it, or beside one that stands (five marks, three where they would touch)
            const auto small = labelFont (juce::jlimit (9.5f, 13.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.026f));
            const auto L = turbineLook (r, in);
            auto place = [&] (int k)
            {
                const float place_ = Bands::place (Bands::marks[(size_t) k].hz), along = place_ / 12.0f - 1.0f, u = juce::jlimit (0.0f, 1.0f, (place_ - 0.5f) / 23.0f), w = 1.0f - juce::jmin (u / 0.55f, 1.0f), rise = juce::jlimit (0.0f, 1.0f, (u - 0.55f) / 0.30f);
                const float around = 1.29f * (0.60f + 0.40f * w * std::sqrt (w) + 0.20f * rise * rise * (3.0f - 2.0f * rise)) + 0.05f;       // (ballOf and caseOf there)
                if (lying) return L.seen (r, along, around + 0.13f);
                return Point<float> (r.getRight() - 54.0f, L.seen (r, along, 0.0f).y);         // (one under the other, at the picture's edge)
            };
            const float height = small.getHeight() * 1.1f, apart = lying ? place (0).getDistanceFrom (place (1)) - textWidth (small, "2.5k") : place (0).getDistanceFrom (place (1)) - height;
            // (a narrow one that stands leaves no room beside it: no scale rather than one across the engine)
            const bool room = lying || r.getX() + L.centre * r.getHeight() + 1.34f * L.focal / L.away * r.getHeight() < r.getRight() - 36.0f;
            if (r.getHeight() > 100.0f && room)
                for (int k = 0; k < 5; k += apart > 14.0f ? 1 : 2)
                {
                    const auto p = place (k);
                    const auto box = lying ? Rectangle<float> (46.0f, height).withCentre (p.translated (0.0f, height * 0.5f)) : Rectangle<float> (46.0f, height).withPosition (p.x + 4.0f, p.y - height * 0.5f);
                    if (r.reduced (2.0f).contains (box)) sceneText (g, { Bands::marks[(size_t) k].text }, box, small, draw::readable (t.caption(), Colour (0xff2a2a2e)), lying ? juce::Justification::centred : juce::Justification::centredRight, Colour (0xb0101013));
                }
            return;
        }
        const auto base = t[Role::screen];
        if (skyNeedsUpdate (st, r))
        {
            st.sky = gradientImage (st, r.toNearestInt(), base.brighter (0.05f), base.darker (0.3f), 1.0f);
            // carbon weave, faint
            Canvas sgCanvas (st.sky); auto& sg = sgCanvas.g;
            sg.setColour (juce::Colours::white.withAlpha (0.025f));
            for (int x = -st.sky.getHeight(); x < st.sky.getWidth(); x += 6)
                sg.drawLine ((float) x, (float) st.sky.getHeight(), (float) (x + st.sky.getHeight()), 0.0f, 1.0f);
        }
        g.drawImageAt (st.sky, (int) r.getX(), (int) r.getY());

        st.spin = std::fmod (st.spin + st.dt * (0.15f + 0.4f * in.level), 2.0f * pi);
        const auto c = r.getCentre();
        const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.36f * (1.0f + 0.08f * in.beat);
        const int n = bg ? 420 : 720;
        const float golden = pi * (3.0f - std::sqrt (5.0f));
        const float tilt = 0.35f + 0.1f * std::sin (draw::animClock (in.seconds) * 0.2f);
        struct Pt { Point<float> p; float z, lvl; };
        std::vector<Pt> pts;
        pts.reserve ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const float y = 1.0f - 2.0f * ((float) i + 0.5f) / (float) n;        // +1 north .. -1 south
            const float rad = std::sqrt (juce::jmax (0.0f, 1.0f - y * y));
            const float a = golden * (float) i;
            const int band = juce::jlimit (0, 23, (int) ((1.0f - (y + 1.0f) * 0.5f) * 23.99f));
            const float lvl = in.bands[(size_t) (23 - band)];
            const float push = 1.0f + 0.45f * lvl;
            r3d::V3 v { std::cos (a) * rad * push, y * push, std::sin (a) * rad * push };
            v = v.rotatedY (st.spin).rotatedX (tilt);
            const float persp = 1.0f / (1.0f + v.z * 0.25f);
            pts.push_back ({ { c.x + v.x * R * persp, c.y - v.y * R * persp }, v.z, lvl });
        }
        std::sort (pts.begin(), pts.end(), [] (const Pt& a, const Pt& b) { return a.z > b.z; });
        const auto c0 = t[Role::meterLow], c1 = t[Role::meterMid], c2 = t[Role::meterHigh];
        for (auto& p : pts)
        {
            const float front = juce::jlimit (0.0f, 1.0f, 0.5f - p.z * 0.5f);   // 1 = facing us
            const auto col = (p.lvl < 0.5f ? c0.interpolatedWith (c1, p.lvl * 2.0f) : c1.interpolatedWith (c2, (p.lvl - 0.5f) * 2.0f));
            const float sz = (2.0f + 3.6f * p.lvl) * (0.55f + 0.65f * front) * juce::jmax (1.0f, R / 140.0f);
            const auto lit = col.interpolatedWith (juce::Colours::white, 0.25f * front);
            g.setColour (lit.withAlpha (0.3f + 0.7f * front));
            g.fillEllipse (Rectangle<float> (sz, sz).withCentre (p.p));
        }
        // the equator
        g.setColour (t[Role::label].withAlpha (0.12f));
        g.drawEllipse (Rectangle<float> (R * 2.0f, R * 2.0f * std::sin (tilt) + 1.0f).withCentre (c), 1.0f);
        if (bg) return;
        const auto f = labelFont (juce::jlimit (10.5f, 15.0f, juce::jmin (r.getWidth(), r.getHeight()) * 0.03f));
        auto rows = r.reduced (10.0f, 8.0f);
        // a low window: the sphere reaches the caption's lines, so they end where it begins
        const float still = juce::jmin (r.getWidth(), r.getHeight()) * 0.36f;       // (its radius without the beat)
        if (rows.getY() + f.getHeight() * 1.2f > c.y - still * 1.6f) rows.setRight (juce::jmax (rows.getX(), c.x - still * 1.6f));
        const auto line = rows.removeFromTop (f.getHeight() * 1.2f);
        const juce::String full = "SPECTRAL SPHERE  /  BASS S - HIGHS N";
        sceneText (g, { full, "SPECTRAL SPHERE" }, line, f, t.caption(), juce::Justification::centredLeft);
        if (textWidth (f, full) > line.getWidth())          // a narrow window: the key on a line of its own
            sceneText (g, { "BASS S - HIGHS N" }, rows.removeFromTop (f.getHeight() * 1.2f), f, t.axis(), juce::Justification::centredLeft);
    }

    //==========================================================================
    //  16  TEST CARD (Signal): a broadcast test card that is also a meter - the
    //  colour bars rise and fall with the spectrum, the beats tear the picture
    //  sideways like a lost sync, silence turns it into snow and NO SIGNAL
    //==========================================================================
    void paintTestCard (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const float W = r.getWidth(), H = r.getHeight();
        g.setColour (Colour (0xff101010));
        g.fillRect (r);
        // the picture is drawn in horizontal strips; on a beat some strips slip sideways
        const int strips = 24;
        const float sh = H / (float) strips;
        const Colour bars[] = { Colour (0xffc0c0c0), Colour (0xffc0c000), Colour (0xff00c0c0), Colour (0xff00c000),
                                Colour (0xffc000c0), Colour (0xffc00000), Colour (0xff0000c0) };
        const float bw = W / 7.0f;
        const float tear = in.beat * in.beat;
        for (int s = 0; s < strips; ++s)
        {
            const float y0 = r.getY() + (float) s * sh;
            const float jitter = (hash (s * 7 + (int) (in.seconds * 20.0)) - 0.5f) * W * 0.12f * tear
                               + std::sin (draw::animClock (in.seconds) * 40.0f + (float) s) * 2.0f * in.high;
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (Rectangle<float> (r.getX(), y0, W, sh + 1.0f).toNearestInt());
            g.addTransform (juce::AffineTransform::translation (jitter, 0.0f));
            const float u = (float) s / (float) strips;
            if (u < 0.66f)
            {
                // the 7 bars: each a column of the spectrum - lit up to its level
                for (int b = 0; b < 7; ++b)
                {
                    const float lvl = juce::jlimit (0.0f, 1.0f, 0.25f * (in.bands[(size_t) (b * 3)] + in.bands[(size_t) (b * 3 + 1)] + in.bands[(size_t) (b * 3 + 2)]) * 1.5f + (in.silent ? 0.0f : 0.1f));
                    const float litFrom = 0.66f * (1.0f - lvl);       // the bar fills from its foot
                    const bool lit = u >= litFrom;
                    g.setColour (lit ? bars[b] : bars[b].withMultipliedBrightness (0.22f));
                    g.fillRect (r.getX() + (float) b * bw, y0, bw + 1.0f, sh + 1.0f);
                    for (int wrap = -1; wrap <= 1; wrap += 2)              // wrapped copy for the slip
                    {
                        g.setColour (lit ? bars[b] : bars[b].withMultipliedBrightness (0.22f));
                        g.fillRect (r.getX() + (float) b * bw + (float) wrap * W, y0, bw + 1.0f, sh + 1.0f);
                    }
                }
            }
            else if (u < 0.75f)
            {
                // the reversed castellations
                const Colour rev[] = { Colour (0xff0000c0), Colour (0xff131313), Colour (0xffc000c0), Colour (0xff131313),
                                       Colour (0xff00c0c0), Colour (0xff131313), Colour (0xffc0c0c0) };
                for (int b = 0; b < 7; ++b) { g.setColour (rev[b]); g.fillRect (r.getX() + (float) b * bw, y0, bw + 1.0f, sh + 1.0f); }
            }
            else
            {
                // the bottom: the waveform as a white trace on black, plus the grey steps
                g.setColour (Colour (0xff050505));
                g.fillRect (r.getX(), y0, W, sh + 1.0f);
                for (int k = 0; k < 6; ++k)
                {
                    g.setColour (Colour::greyLevel ((float) k / 5.0f * 0.85f));
                    g.fillRect (r.getX() + W * 0.62f + (float) k * W * 0.063f, y0, W * 0.063f + 1.0f, sh + 1.0f);
                }
            }
        }
        // the waveform monitor in the black band
        {
            Path wave;
            const auto band = Rectangle<float> (r.getX() + W * 0.03f, r.getY() + H * 0.77f, W * 0.56f, H * 0.2f);
            for (size_t k = 0; k < in.wave.size(); ++k)
            {
                const float x = band.getX() + band.getWidth() * (float) k / (float) (in.wave.size() - 1);
                const float y = band.getCentreY() - in.wave[k] * band.getHeight() * 0.45f;
                if (k == 0) wave.startNewSubPath (x, y); else wave.lineTo (x, y);
            }
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.strokePath (wave, juce::PathStrokeType (1.4f));
        }
        // the circle and the cross of the test card
        {
            const auto c = Point<float> (r.getCentreX(), r.getY() + H * 0.4f);
            const float R = H * 0.33f;
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.drawEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c), 2.0f);
            g.drawLine (c.x - R, c.y, c.x + R, c.y, 1.0f);
            g.drawLine (c.x, c.y - R, c.x, c.y + R, 1.0f);
            const auto box = Rectangle<float> (R * 1.1f, R * 0.32f).withCentre (c);
            g.setColour (Colour (0xff101010));
            g.fillRect (box);
            g.setColour (juce::Colours::white);
            g.drawRect (box, 1.0f);
            g.setFont (titleFont (box.getHeight() * 0.62f));
            g.drawText ("VISUALHZR", box, juce::Justification::centred, false);
        }
        // scanlines + snow; silence: snow and NO SIGNAL
        if (in.silent || in.level < 0.05f)
        {
            const int nw = 96, nh = juce::jmax (8, (int) (96.0f * H / juce::jmax (1.0f, W)));
            if (! st.noise.isValid() || st.noise.getWidth() != nw || st.noise.getHeight() != nh)
                st.noise = juce::Image (juce::Image::ARGB, nw, nh, true, juce::SoftwareImageType());
            {
                juce::Image::BitmapData bd (st.noise, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < nh; ++y)
                    for (int x = 0; x < nw; ++x)
                    {
                        const auto v = (juce::uint8) st.rng.nextInt (256);
                        bd.setPixelColour (x, y, Colour (v, v, v, (juce::uint8) 235));
                    }
            }
            juce::Graphics::ScopedSaveState ss (g);
            g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
            g.drawImage (st.noise, r);
            const auto box = Rectangle<float> (juce::jmin (W * 0.5f, 240.0f), H * 0.14f).withCentre (r.getCentre());
            g.setColour (Colour (0xcc000000));
            g.fillRect (box);
            g.setColour (t[Role::accent]);
            g.setFont (labelFont (box.getHeight() * 0.42f));
            g.drawText ("NO SIGNAL", box, juce::Justification::centred, false);
        }
        crtDarken (g, st, r, 3, 0x22, 0);
        juce::ignoreUnused (bg, W);
    }

    //==========================================================================
    //  17  TERMINAL (Phosphor): a green-screen terminal printing what it hears -
    //  hex dumps of the bands, beat events with the tempo, the level as block
    //  bars - with an ASCII spectrum on the right and a blinking cursor
    //==========================================================================
    void paintTerminal (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto phos = t[Role::beam];
        g.setColour (t[Role::screen].darker (0.4f));
        g.fillRect (r);
        const float fs = juce::jlimit (11.0f, 15.0f, r.getHeight() / 22.0f);
        const auto font = mono (fs);
        const float lineH = fs * 1.25f;
        const float charW = textWidth (font, "M");

        // the log and the spectrum side by side; in a wide strip the spectrum takes the room the log does not
        // need, in a tall window it goes underneath, so the log's lines are never cut
        const auto screen = r.reduced (juce::jmax (8.0f, juce::jmin (r.getWidth() * 0.03f, 18.0f)), juce::jmax (6.0f, juce::jmin (r.getHeight() * 0.04f, 16.0f)));
        auto textArea = screen;
        Rectangle<float> ascii;
        if (! bg)
        {
            const float log = charW * 44.0f;
            if (r.getHeight() > r.getWidth())             ascii = textArea.removeFromBottom (screen.getHeight() * 0.34f);
            else if (screen.getWidth() > log * 1.6f)      ascii = textArea.removeFromRight (screen.getWidth() - log);
            else                                          ascii = textArea.removeFromRight (screen.getWidth() * 0.32f);
        }
        const int cols = juce::jmax (10, (int) (textArea.getWidth() / charW));

        const bool hit = in.beat > 0.95f && st.hwBeat <= 0.95f;
        st.hwBeat = in.beat;
        // new lines: faster when it is loud; a beat prints an event
        st.termAcc += st.dt * (in.silent ? 0.6f : 3.0f + 14.0f * in.level);
        auto hex2 = [] (int v) { return juce::String::toHexString (juce::jlimit (0, 255, v)).paddedLeft ('0', 2).toUpperCase(); };
        auto addLine = [&] (const juce::String& l)
        {
            st.termLines.add (l);
            while (st.termLines.size() > 60) st.termLines.remove (0);
        };
        // the longest of the wordings that fits the window's width
        auto fitted = [cols] (std::initializer_list<juce::String> wordings)
        {
            juce::String best;
            for (auto& w : wordings) { best = w; if (w.length() <= cols) break; }
            return best;
        };
        if (hit && ! in.silent)
        {
            // the tempo only if it has been measured (the BPM & Key monitor, or the DAW's own): the gaps between
            // hits, printed here before, jumped between wrong figures
            const auto at = juce::String (in.seconds - std::floor (in.seconds / 1000.0) * 1000.0, 2) + "s";
            const auto tempo = in.bpm > 0.0f ? juce::String (in.bpm, 1) + " BPM" : juce::String();
            addLine (tempo.isEmpty() ? fitted ({ "[BEAT] kick @ " + at + "   low " + juce::String (in.low, 2), "[BEAT] kick @ " + at })
                                     : fitted ({ "[BEAT] kick @ " + at + "   tempo " + tempo, "[BEAT] " + at + "  " + tempo, "[BEAT] " + tempo }));
        }
        if (in.clip) addLine (fitted ({ "!! CLIP  -- signal at 0 dBFS --", "!! CLIP at 0 dBFS" }));
        while (st.termAcc >= 1.0f)
        {
            st.termAcc -= 1.0f;
            ++st.termCount;
            if (in.silent) { addLine ("... waiting for signal"); continue; }
            switch (st.termCount % 4)
            {
                case 0:
                {
                    juce::String l = juce::String::toHexString (st.termCount * 16).paddedLeft ('0', 4).toUpperCase() + ": ";
                    const int n = juce::jlimit (4, 12, (cols - 5) / 3);
                    for (int b = 0; b < n; ++b) l << hex2 ((int) (in.bands[(size_t) (b * 24 / n)] * 255.0f)) << " ";
                    addLine (l.trimEnd());
                    break;
                }
                case 1:
                {
                    juce::String bar;
                    const int len = juce::jlimit (6, 24, cols - 10);
                    const int nBar = juce::roundToInt (in.level * (float) len);
                    for (int k = 0; k < len; ++k) bar << (k < nBar ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\x88")) : juce::String ("."));
                    addLine ("lvl " + bar + "  " + juce::String (juce::roundToInt (in.level * 100.0f)) + "%");
                    break;
                }
                case 2:
                    addLine (fitted ({ "lo " + juce::String (in.low, 2) + "  mid " + juce::String (in.mid, 2) + "  hi " + juce::String (in.high, 2)
                                           + "  bal " + juce::String (in.balance, 2),
                                       "lo " + juce::String (in.low, 2) + "  mid " + juce::String (in.mid, 2) + "  hi " + juce::String (in.high, 2) }));
                    break;
                default:
                    addLine ("> analyze --band " + juce::String (st.termCount % 24).paddedLeft ('0', 2) + "  ok  "
                             + juce::String (juce::roundToInt (in.bands[(size_t) (st.termCount % 24)] * 100.0f)) + "%");
                    break;
            }
        }

        g.setFont (font);
        // the log, newest at the bottom above the prompt
        const int rows = juce::jmax (1, (int) (textArea.getHeight() / lineH) - 1);
        const int firstLine = juce::jmax (0, st.termLines.size() - rows);
        for (int i = firstLine, row = 0; i < st.termLines.size(); ++i, ++row)
        {
            const auto l = st.termLines[i].substring (0, cols);        // (lines from before the window got narrower)
            const bool event = l.startsWith ("[BEAT]") || l.startsWith ("!!");
            const auto pos = Rectangle<float> (textArea.getX(), textArea.getY() + (float) row * lineH, textArea.getWidth(), lineH);
            g.setColour (phos.withAlpha (0.25f));
            g.drawText (l, pos.translated (0.6f, 0.0f), juce::Justification::centredLeft, false);     // phosphor bloom
            g.setColour ((event ? (l.startsWith ("!!") ? t[Role::bad] : juce::Colours::white.interpolatedWith (phos, 0.3f)) : phos).withAlpha (0.9f));
            g.drawText (l, pos, juce::Justification::centredLeft, false);
        }
        // the prompt with the blinking cursor
        {
            const auto pos = Rectangle<float> (textArea.getX(), textArea.getY() + (float) rows * lineH, textArea.getWidth(), lineH);
            const juce::String prompt = "visualhzr@phosphor:~$ ";
            g.setColour (phos);
            g.drawText (prompt, pos, juce::Justification::centredLeft, false);
            if (std::fmod (draw::animClock (in.seconds), 1.0f) < 0.55f)
                g.fillRect (pos.getX() + textWidth (font, prompt), pos.getY() + 2.0f, charW, lineH - 4.0f);
        }
        // the ASCII spectrum: columns of characters
        if (! ascii.isEmpty())
        {
            g.setColour (phos.withAlpha (0.35f));
            g.drawRect (ascii.reduced (2.0f), 1.0f);
            const int colsN = juce::jmax (4, (int) ((ascii.getWidth() - 8.0f) / charW));
            const int rowsN = juce::jmax (3, (int) ((ascii.getHeight() - 8.0f) / lineH));
            for (int c = 0; c < colsN; ++c)
            {
                const int b = juce::jlimit (0, 23, c * 24 / colsN);
                const int hgt = juce::roundToInt (in.bands[(size_t) b] * (float) rowsN);
                for (int row = 0; row < hgt; ++row)
                {
                    const float x = ascii.getX() + 4.0f + (float) c * charW;
                    const float y = ascii.getBottom() - 4.0f - (float) (row + 1) * lineH;
                    const char* ch = row == hgt - 1 ? "=" : (row > rowsN * 2 / 3 ? "#" : "|");
                    g.setColour (phos.withAlpha (row > rowsN * 2 / 3 ? 1.0f : 0.75f));
                    g.drawText (ch, Rectangle<float> (x, y, charW, lineH), juce::Justification::centred, false);
                }
            }
        }
        // CRT: scanlines and a vignette
        crtDarken (g, st, r, 3, 0x30, 0x90);
    }

    //==========================================================================
    //  18  RADAR (Amber): a ship's console with amber tubes.  The beam turns and leaves its echoes in the phosphor,
    //  which fades until it comes round again: the coast we sail along, the sea's clutter with the bass, and every
    //  band of the spectrum as a contact on its own bearing (low on the right, high on the left; the louder, the
    //  nearer).  Beside it the same spectrum on two more tubes: its last six seconds, and as a trace.
    //==========================================================================
    /** Smooth unevenness in the plane, 0..1. */
    float coast (float x, float y)
    {
        auto at = [] (int ix, int iy) { return hash (ix * 7919 + iy * 104729); };
        float sum = 0.0f, part = 0.5f;
        for (int o = 0; o < 4; ++o, x *= 2.03f, y *= 2.03f, part *= 0.5f)
        {
            const float fx = std::floor (x), fy = std::floor (y);
            float u = x - fx, v = y - fy;
            const int ix = (int) fx, iy = (int) fy;
            u = u * u * (3.0f - 2.0f * u); v = v * v * (3.0f - 2.0f * v);
            sum += part * ((at (ix, iy) * (1.0f - u) + at (ix + 1, iy) * u) * (1.0f - v) + (at (ix, iy + 1) * (1.0f - u) + at (ix + 1, iy + 1) * u) * v);
        }
        return sum / 0.9375f;
    }

    void paintRadar (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        using Tube = State::Radar;
        auto& tube = st.radar;
        const auto amber = t[Role::beam], dark = t[Role::screen].darker (0.5f);
        // the phosphor's colours, from nothing over a deep glow to nearly white
        auto phosphor = [&] (float v)
        {
            v = juce::jlimit (0.0f, 1.0f, v);
            const auto deep = dark.interpolatedWith (amber.withMultipliedSaturation (1.1f), 0.42f);
            if (v < 0.35f) return dark.interpolatedWith (deep, v / 0.35f);
            if (v < 0.80f) return deep.interpolatedWith (amber, (v - 0.35f) / 0.45f);
            return amber.interpolatedWith (juce::Colours::white, (v - 0.80f) * 2.2f);
        };
        std::array<juce::PixelRGB, 256> shades;
        for (size_t i = 0; i < shades.size(); ++i) { const auto c = phosphor ((float) i / 255.0f).getPixelARGB(); shades[i].set (c); }
        g.setColour (dark);
        g.fillRect (r);

        //---- where everything is: the round tube, then the other two in what is left beside or under it
        const float W = r.getWidth(), H = r.getHeight();
        const auto numbers = mono (juce::jlimit (9.0f, 14.0f, juce::jmin (W, H) * 0.03f));
        const float numW = textWidth (numbers, "000"), numH = numbers.getHeight();
        const auto f = mono (juce::jlimit (10.0f, 14.0f, juce::jmin (W, H) * 0.033f));
        const float fh = f.getHeight() * 1.25f;
        Point<float> c;
        float R;
        Rectangle<float> fallBox, traceBox, head;
        const bool below = H > W * 1.25f;
        if (bg)
        {
            c = r.getCentre();
            R = juce::jmax (W * 0.40f, H * 0.46f);
        }
        else if (below)
        {
            R = juce::jmin (W * 0.5f - numW - 5.0f, H * 0.34f);
            head = r.reduced (8.0f, 6.0f).withHeight (fh);
            c = { r.getCentreX(), head.getBottom() + numH + R + 4.0f };
            const auto rest = r.withTop (c.y + R + numH + 8.0f).reduced (8.0f, 0.0f).withTrimmedBottom (8.0f);
            fallBox = rest.withTrimmedBottom (rest.getHeight() * 0.42f);
            traceBox = rest.withTop (fallBox.getBottom() + 6.0f);
        }
        else
        {
            R = juce::jmax (20.0f, juce::jmin (H * 0.5f - numH - 3.0f, W * 0.36f));
            c = { r.getX() + 6.0f + numW + R, r.getCentreY() };
            auto rest = r.withLeft (c.x + R + numW + 14.0f).reduced (0.0f, 8.0f).withTrimmedRight (9.0f);
            if (rest.getWidth() > 60.0f)
            {
                // (a narrow column: a line for each figure; a very narrow one has no room for them)
                if (rest.getWidth() > 96.0f) head = rest.removeFromTop (rest.getWidth() < textWidth (f, "RANGE 40 NM   CONTACTS 24   SWEEP 41.1 RPM") ? fh * 3.0f : fh);
                rest.removeFromTop (3.0f);
                fallBox = rest.withTrimmedBottom (rest.getHeight() * 0.46f);
                traceBox = rest.withTop (fallBox.getBottom() + 5.0f);
            }
            else c.x = r.getCentreX();
        }

        //---- the beam goes round (about 3 s, faster with the music) and paints what is out there
        const float prev = st.sweep;
        const float turning = 1.8f + 2.5f * in.level;
        st.sweep = std::fmod (st.sweep + st.dt * turning, 2.0f * pi);
        if (tube.glow.empty()) tube.glow.assign ((size_t) (Tube::bearings * Tube::ranges), 0.0f);
        const float fade = std::exp (-st.dt * turning / (2.0f * pi) * 1.7f);
        for (auto& v : tube.glow) v *= fade;
        tube.ship += Point<float> (0.35f, 1.0f) * (st.dt * (0.006f + 0.02f * in.level));
        const float step = 2.0f * pi / (float) Tube::bearings;
        const int first = (int) (prev / step) + 1, steps = juce::jlimit (0, Tube::bearings, (int) ((prev + st.dt * turning) / step) - first + 1);
        for (int k = 0; k < steps; ++k)
        {
            const int bearing = (first + k) % Tube::bearings;
            const float a = (float) bearing * step, dx = std::sin (a), dy = -std::cos (a);
            auto* line = tube.glow.data() + bearing * Tube::ranges;
            for (int i = 2; i < Tube::ranges; ++i)
            {
                const float far = (float) i / (float) Tube::ranges;
                // land: its shore answers strongest, what lies behind it less and less
                const float land = coast ((dx * far + tube.ship.x) * 2.6f + 40.0f, (dy * far - tube.ship.y) * 2.6f + 40.0f) - 0.56f;
                float v = land > 0.0f ? juce::jmin (1.0f, land * 60.0f) * (0.26f + 0.46f * std::exp (-land * 26.0f)) * (0.75f + 0.25f * hash (bearing * 131 + i)) : 0.0f;
                v += in.low * 0.55f * std::exp (-far * 9.0f) * st.rng.nextFloat() + 0.09f;     // the sea around us, and the tube's own glow
                line[i] = juce::jmax (line[i], v);
            }
            if (! in.silent)
                for (int b = 0; b < 24; ++b)
                {
                    const float lvl = in.bands[(size_t) b], off = std::remainder (a - ((float) b / 24.0f * 2.0f * pi + 0.13f), 2.0f * pi);
                    if (lvl < 0.15f || std::abs (off) > 0.075f) continue;
                    const float across = 1.0f - off * off / (0.075f * 0.075f), at = (0.15f + 0.8f * (1.0f - lvl)) * (float) Tube::ranges;
                    for (int i = juce::jmax (0, (int) at - 5); i < juce::jmin ((int) Tube::ranges, (int) at + 6); ++i)
                        line[i] = juce::jmax (line[i], (0.75f + 0.25f * lvl) * across * std::exp (-((float) i - at) * ((float) i - at) * 0.16f));
                }
        }
        // the contacts themselves, for their number and for the marks of the strongest
        auto crossed = [&] (float a) { return std::fmod (a - prev + 4.0f * pi, 2.0f * pi) <= std::fmod (st.sweep - prev + 4.0f * pi, 2.0f * pi); };
        if (! in.silent)
            for (int b = 0; b < 24; ++b)
            {
                const float a = (float) b / 24.0f * 2.0f * pi + 0.13f, lvl = in.bands[(size_t) b];
                if (! crossed (a) || lvl < 0.15f) continue;
                // (a band is one contact: the one from the last turn, a little older or younger than this one, goes)
                st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [&] (const State::Note& n) { return juce::exactlyEqual (n.x, a); }), st.notes.end());
                State::Note blip;                   // x = bearing, y = range, kind = target?
                blip.x = a; blip.y = 0.15f + 0.8f * (1.0f - lvl); blip.drift = lvl; blip.start = in.seconds;
                blip.kind = (in.beat > 0.6f && lvl > 0.6f) ? 1 : 0;
                st.notes.push_back (blip);
            }
        const float persist = 2.0f * pi / turning;                  // one turn
        st.notes.erase (std::remove_if (st.notes.begin(), st.notes.end(), [&] (const State::Note& n) { return (float) (in.seconds - n.start) > persist; }), st.notes.end());

        //---- the round tube
        {
            const int size = juce::jlimit (24, 420, juce::roundToInt (R * 2.0f));
            if (! tube.tube.isValid() || tube.tube.getWidth() != size)
            {
                tube.tube = juce::Image (juce::Image::RGB, size, size, false, juce::SoftwareImageType());
                tube.look.resize ((size_t) (size * size));
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x)
                    {
                        const float px = ((float) x + 0.5f) / (float) size * 2.0f - 1.0f, py = ((float) y + 0.5f) / (float) size * 2.0f - 1.0f;
                        const float far = std::sqrt (px * px + py * py), at = std::fmod (std::atan2 (px, -py) + 2.0f * pi, 2.0f * pi) / step;
                        const int whole = (int) at;
                        tube.look[(size_t) (y * size + x)] = { (uint16_t) (whole % Tube::bearings), (uint16_t) (far < 1.0f ? juce::jmin ((int) (far * Tube::ranges), Tube::ranges - 1) : 0xffff), (uint16_t) ((at - (float) whole) * 256.0f) };
                    }
            }
            {
                juce::Image::BitmapData px (tube.tube, juce::Image::BitmapData::writeOnly);
                const auto outside = shades[0];
                for (int y = 0; y < size; ++y)
                {
                    auto* d = reinterpret_cast<juce::PixelRGB*> (px.getLinePointer (y));
                    const auto* l = tube.look.data() + y * size;
                    for (int x = 0; x < size; ++x)
                    {
                        const auto [bearing, range, share] = l[x];
                        if (range == 0xffff) { d[x] = outside; continue; }
                        const auto* v = tube.glow.data() + bearing * Tube::ranges + range;
                        const float next = bearing + 1 < Tube::bearings ? v[Tube::ranges] : v[-(Tube::bearings - 1) * Tube::ranges];
                        const float shown = v[0] + (next - v[0]) * (float) share * (1.0f / 256.0f) + 0.035f;         // (never quite dark)
                        d[x] = shades[(size_t) juce::jmin (255, (int) (shown * 255.0f))];
                    }
                }
            }
            g.setOpacity (1.0f);
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImage (tube.tube, Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c));

            // rings, bearing ticks and numbers
            g.setColour (amber.withAlpha (0.22f));
            for (int k = 1; k <= 3; ++k) g.drawEllipse (Rectangle<float> (R * 0.5f * (float) k, R * 0.5f * (float) k).withCentre (c), 1.0f);
            g.fillRect (c.x - R, c.y - 0.5f, R * 2.0f, 1.0f);
            g.fillRect (c.x - 0.5f, c.y - R, 1.0f, R * 2.0f);
            g.setColour (amber.withAlpha (0.65f));
            g.drawEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c), 1.3f);
            g.setFont (numbers);
            const int numberStep = R > 90.0f ? 30 : 90;             // a small scope: only the four main bearings
            for (int deg = 0; deg < 360; deg += R > 60.0f ? 5 : 10)
            {
                const float a = (float) deg / 180.0f * pi, len = deg % 30 == 0 ? 0.075f : (deg % 10 == 0 ? 0.045f : 0.022f);
                const auto d = Point<float> (std::sin (a), -std::cos (a));
                g.setColour (amber.withAlpha (deg % 30 == 0 ? 0.8f : 0.4f));
                g.drawLine ({ c + d * (R * (1.0f - len)), c + d * R }, 1.0f);
                if (deg % numberStep == 0 && ! bg)
                {
                    g.setColour (amber.withAlpha (0.85f));
                    g.drawText (juce::String (deg).paddedLeft ('0', 3),
                                Rectangle<float> (numW + 2.0f, numH).withCentre (c + Point<float> (d.x * (R + 2.0f + numW * 0.55f), d.y * (R + 1.0f + numH * 0.5f))), juce::Justification::centred, false);
                }
            }
            // the beam itself
            const auto tip = c + Point<float> (std::sin (st.sweep), -std::cos (st.sweep)) * (R - 1.0f);
            g.setColour (amber.withAlpha (0.25f));
            g.drawLine ({ c, tip }, 4.5f);
            g.setColour (amber.interpolatedWith (juce::Colours::white, 0.45f));
            g.drawLine ({ c, tip }, 1.5f);
        }
        if (! bg)
            for (auto& n : st.notes)
                if (n.kind == 1)
                {
                    const float a = 1.0f - (float) (in.seconds - n.start) / persist, sz = juce::jmax (9.0f, R * 0.09f);
                    const auto at = c + Point<float> (std::sin (n.x), -std::cos (n.x)) * (R * n.y);
                    draw::brackets (g, Rectangle<float> (sz * 1.7f, sz * 1.7f).withCentre (at), amber.interpolatedWith (juce::Colours::white, 0.3f).withAlpha (a), sz * 0.45f, 1.0f);
                    if (R > 90.0f)
                        sceneText (g, { "TGT " + juce::String ((int) (n.x / (2.0f * pi) * 24.0f) % 24 + 1).paddedLeft ('0', 2) },
                                   Rectangle<float> (80.0f, numH).withPosition (at.translated (sz * 1.05f, -sz * 0.9f)), numbers, amber.withAlpha (a), juce::Justification::centredLeft);
                }

        //---- the spectrum's last six seconds, newest at the top, and the spectrum now
        for (size_t b = 0; b < 24; ++b) tube.trace[b] = smooth (tube.trace[b], in.silent ? 0.0f : in.bands[b], st.dt, 45.0f);
        constexpr int across = 120;
        if (! tube.fall.isValid())
        {
            tube.fall = juce::Image (juce::Image::RGB, across, Tube::rows, true, juce::SoftwareImageType());
            juce::Graphics fg (tube.fall);
            fg.fillAll (dark);
        }
        constexpr double period = 6.0 / Tube::rows;
        if (in.seconds >= tube.nextRow)
        {
            tube.nextRow = in.seconds - tube.nextRow > 1.0 || tube.nextRow - in.seconds > 1.0 ? in.seconds + period : tube.nextRow + period;
            juce::Image::BitmapData px (tube.fall, juce::Image::BitmapData::readWrite);
            for (int y = px.height - 1; y > 0; --y) std::memcpy (px.getLinePointer (y), px.getLinePointer (y - 1), (size_t) (across * px.pixelStride));
            auto* d = reinterpret_cast<juce::PixelRGB*> (px.getLinePointer (0));
            for (int x = 0; x < across; ++x)
            {
                const float at = juce::jlimit (0.0f, 22.999f, ((float) x + 0.5f) / (float) across * 24.0f - 0.5f);
                const auto i = (size_t) at;
                const float v = in.silent ? 0.0f : in.bands[i] + (in.bands[i + 1] - in.bands[i]) * (at - (float) i);
                d[x] = shades[(size_t) juce::jlimit (0, 255, (int) (std::pow (v, 1.35f) * 250.0f))];
            }
        }
        if (bg) return;
        const auto text = draw::readable (amber.withAlpha (0.9f), dark);       // (the scanlines still take some of it: the scale has the headings' light)
        const auto small = mono (juce::jlimit (9.0f, 12.0f, juce::jmin (W, H) * 0.028f));
        const float sh = small.getHeight() * 1.15f;
        auto frame = [&] (Rectangle<float> b)
        {
            g.setColour (amber.withAlpha (0.40f));
            g.drawRect (b, 1.0f);
        };
        if (fallBox.getHeight() > 12.0f)
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (fallBox.toNearestInt());
            g.setOpacity (1.0f);
            g.drawImage (tube.fall, fallBox);
            if (fallBox.getHeight() > sh * 2.5f)
                sceneText (g, { "SPECTRUM, LAST 6 S", "LAST 6 S" }, fallBox.reduced (5.0f, 2.0f).removeFromTop (sh), small, text, juce::Justification::centredLeft, dark.withAlpha (0.6f));
        }
        if (! fallBox.isEmpty()) frame (fallBox);
        if (traceBox.getHeight() > 12.0f)
        {
            auto plot = traceBox;
            const bool named = plot.getHeight() > sh * 3.0f;
            const auto foot = named ? plot.removeFromBottom (sh + 1.0f) : Rectangle<float>();
            g.setColour (amber.withAlpha (0.16f));
            for (int k = 1; k < 10; ++k) g.fillRect (plot.getX() + plot.getWidth() * (float) k / 10.0f, plot.getY(), 1.0f, plot.getHeight());
            for (int k = 1; k < 4; ++k)  g.fillRect (plot.getX(), plot.getY() + plot.getHeight() * (float) k / 4.0f, plot.getWidth(), 1.0f);
            auto at = [&] (int b) { return Point<float> (plot.getX() + plot.getWidth() * ((float) b + 0.5f) / 24.0f, plot.getBottom() - 1.0f - (plot.getHeight() - 4.0f) * juce::jlimit (0.0f, 1.0f, tube.trace[(size_t) b])); };
            Path line;
            line.startNewSubPath (plot.getX(), at (0).y);
            line.lineTo (at (0));
            for (int b = 1; b < 24; ++b)
            {
                const auto p = at (b - 1), q = at (b);
                const float mid = (p.x + q.x) * 0.5f;
                line.cubicTo (mid, p.y, mid, q.y, q.x, q.y);
            }
            line.lineTo (plot.getRight(), at (23).y);
            Path under (line);
            under.lineTo (plot.getBottomRight()); under.lineTo (plot.getBottomLeft()); under.closeSubPath();
            g.setGradientFill (juce::ColourGradient::vertical (amber.withAlpha (0.34f), plot.getY(), amber.withAlpha (0.04f), plot.getBottom()));
            g.fillPath (under);
            g.setColour (amber.withAlpha (0.22f));
            g.strokePath (line, juce::PathStrokeType (5.0f));
            g.setColour (amber.interpolatedWith (juce::Colours::white, 0.35f));
            g.strokePath (line, juce::PathStrokeType (1.5f));
            frame (plot);
            if (named)
            {
                g.setFont (small);
                g.setColour (text);
                // (all five where they stand clear of each other, in a narrow column the first, the middle and the last)
                const float widest = textWidth (small, "2.5k") + 4.0f, apart = plot.getWidth() * Bands::place (10000.0f) / 24.0f;
                for (int k = 0; k < 5; k += apart / 4.0f > widest + 6.0f ? 1 : (apart / 2.0f > widest ? 2 : 4))
                {
                    const auto& mark = Bands::marks[(size_t) k];
                    const float w = textWidth (small, mark.text), x = plot.getX() + plot.getWidth() * Bands::place (mark.hz) / 24.0f;
                    g.drawText (mark.text, Rectangle<float> (w + 2.0f, foot.getHeight()).withPosition (juce::jlimit (plot.getX(), plot.getRight() - w - 2.0f, x - w * 0.5f), foot.getY()), juce::Justification::centred, false);
                }
            }
        }

        //---- the figures
        const auto sweepTxt = juce::String (turning * 60.0f / (2.0f * pi), 1) + " RPM", contacts = "CONTACTS " + juce::String ((int) st.notes.size());
        const bool alarm = in.clip && std::fmod (draw::animClock (in.seconds) * 4.0f, 1.0f) < 0.5f;
        if (! head.isEmpty())
        {
            if (head.getHeight() > fh * 2.0f)
            {
                auto rows = head;
                sceneText (g, { alarm ? "OVERLOAD" : "RANGE 40 NM" }, rows.removeFromTop (fh), f, alarm ? t[Role::bad].brighter (0.2f) : text, juce::Justification::centredLeft);
                sceneText (g, { contacts }, rows.removeFromTop (fh), f, text, juce::Justification::centredLeft);
                sceneText (g, { "SWEEP " + sweepTxt, sweepTxt }, rows, f, text, juce::Justification::centredLeft);
            }
            else
            {
                sceneText (g, { alarm ? "WARNING  OVERLOAD" : "RANGE 40 NM" }, head, f, alarm ? t[Role::bad].brighter (0.2f) : text, juce::Justification::centredLeft);
                sceneText (g, { "SWEEP " + sweepTxt, sweepTxt }, head.withTrimmedLeft (textWidth (f, "WARNING  OVERLOAD") + 12.0f), f, text, juce::Justification::centredRight);
                if (head.getWidth() > textWidth (f, "WARNING  OVERLOAD") + textWidth (f, contacts) + textWidth (f, "SWEEP 41.1 RPM") + 40.0f)
                    sceneText (g, { contacts }, head, f, text, juce::Justification::centred);
            }
        }
        else if (alarm)
        {
            // (no room for the figures: the warning takes the middle of the picture beside the tube, or of the tube)
            const auto at = fallBox.getHeight() > fh ? fallBox : Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c);
            sceneText (g, { "OVERLOAD", "OVER" }, at, f, draw::readable (t[Role::bad].brighter (0.2f), dark), juce::Justification::centred, dark);
        }
        // CRT scanlines
        crtDarken (g, st, r, 3, 0x22, 0);
    }


    //==========================================================================
    //  19  THERMAL DRONE (Grime): a surveillance drone's infrared feed over a
    //  city at night - the rooftops run hot with the spectrum, traffic glows in
    //  the streets, the gimbal locks onto a target on the big hits; grain,
    //  telemetry and a reticle over it all
    //==========================================================================
    Colour ironbow (float v)
    {
        v = juce::jlimit (0.0f, 1.0f, v);
        static const juce::uint32 stops[] = { 0xff05040a, 0xff1c0b46, 0xff5a0f78, 0xffa8146b, 0xffe2471d, 0xfff79a1a, 0xfffde24a, 0xffffffe6 };
        const float p = v * 7.0f;
        const int i = juce::jmin (6, (int) p);
        return Colour (stops[i]).interpolatedWith (Colour (stops[i + 1]), p - (float) i);
    }

    /** The sensor of a thermal camera: one figure a point, how warm it is (0..255).  Everything is laid into it as flat
        shapes, which costs next to nothing, and only the finished picture gets its colours. */
    struct HeatField
    {
        int w = 0, h = 0;
        std::vector<uint8_t> v;

        void size (int width, int height)       { w = width; h = height; v.resize ((size_t) (w * h)); }
        static uint8_t byte (float heat)        { return (uint8_t) juce::jlimit (0, 255, (int) (heat * 255.0f)); }

        /** A flat shape with straight sides, none of them bent inwards. */
        void fill (const Point<float>* p, int n, float heat)
        {
            float top = p[0].y, foot = p[0].y, left = p[0].x, right = p[0].x;
            for (int i = 1; i < n; ++i) { top = juce::jmin (top, p[i].y); foot = juce::jmax (foot, p[i].y); left = juce::jmin (left, p[i].x); right = juce::jmax (right, p[i].x); }
            if (right <= 0.0f || left >= (float) w) return;
            const auto b = byte (heat);
            for (int y = juce::jmax (0, (int) std::ceil (top - 0.5f)), y1 = juce::jmin (h - 1, (int) std::floor (foot - 0.5f)); y <= y1; ++y)
            {
                const float at = (float) y + 0.5f;
                float x0 = 1e9f, x1 = -1e9f;
                for (int i = 0; i < n; ++i)
                {
                    const auto& a = p[i]; const auto& c = p[(i + 1) % n];
                    if ((a.y <= at) == (c.y <= at)) continue;
                    const float x = a.x + (c.x - a.x) * (at - a.y) / (c.y - a.y);
                    x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x);
                }
                const int from = juce::jmax (0, (int) std::ceil (x0 - 0.5f)), to = juce::jmin (w, (int) std::ceil (x1 - 0.5f));
                if (to > from) std::memset (v.data() + (size_t) (y * w + from), b, (size_t) (to - from));
            }
        }
        /** A round one, flat. */
        void disc (Point<float> c, float radius, float heat)
        {
            const auto b = byte (heat);
            for (int y = juce::jmax (0, (int) (c.y - radius)), y1 = juce::jmin (h - 1, (int) (c.y + radius)); y <= y1; ++y)
            {
                const float d = (float) y + 0.5f - c.y, half = radius * radius - d * d;
                if (half <= 0.0f) continue;
                const float s = std::sqrt (half);
                const int from = juce::jmax (0, (int) std::ceil (c.x - s - 0.5f)), to = juce::jmin (w, (int) std::ceil (c.x + s - 0.5f));
                if (to > from) std::memset (v.data() + (size_t) (y * w + from), b, (size_t) (to - from));
            }
        }
        /** Warmth added around a place, softly less outwards; with `hole`, a ring that wide. */
        void glow (Point<float> c, float radius, float heat, float hole = 0.0f)
        {
            const float gain = heat * 255.0f, inv = 1.0f / juce::jmax (0.5f, hole > 0.0f ? hole : radius);
            for (int y = juce::jmax (0, (int) (c.y - radius - hole)), y1 = juce::jmin (h - 1, (int) (c.y + radius + hole)); y <= y1; ++y)
            {
                const float dy = (float) y + 0.5f - c.y;
                auto* line = v.data() + (size_t) (y * w);
                for (int x = juce::jmax (0, (int) (c.x - radius - hole)), x1 = juce::jmin (w - 1, (int) (c.x + radius + hole)); x <= x1; ++x)
                {
                    const float dx = (float) x + 0.5f - c.x, d2 = dx * dx + dy * dy;
                    const float k = hole > 0.0f ? 1.0f - std::abs (std::sqrt (d2) - radius) * inv : 1.0f - d2 * inv * inv;
                    if (k > 0.0f) line[x] = (uint8_t) juce::jmin (255, (int) line[x] + (int) (gain * k * k));
                }
            }
        }
    };

    void paintThermal (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const float unit = juce::jmin (r.getWidth(), r.getHeight());
        st.alleyZ += st.dt * (5.0f + 8.0f * in.level);              // the drone's travel
        st.spin += st.dt * 0.02f;
        // (a low window: closer, or the city is only specks)
        const float zoom = juce::jmax (unit / 240.0f, 0.92f) * (1.0f + 0.05f * in.beat);
        constexpr float block = 40.0f, street = 12.0f, pitch = block + street;
        const auto c = r.getCentre();
        const float camX = st.alleyZ * 0.6f, camY = st.alleyZ;
        const auto toScreen = juce::AffineTransform::translation (-camX, -camY).rotated (st.spin).scaled (zoom).translated (c.x, c.y);
        // a strong beat sets a rooftop flaring (anchored to the city, so it drifts away with it)
        const bool newBeat = in.beat > 0.95f && st.hwBeat <= 0.95f && ! in.silent;
        if (newBeat)
        {
            const auto at = (c + Point<float> ((st.rng.nextFloat() - 0.5f) * unit * 0.8f, (st.rng.nextFloat() - 0.5f) * unit * 0.6f)).transformedBy (toScreen.inverted());
            st.flareAt[(size_t) st.flareNext] = at;
            st.flareT[(size_t) st.flareNext] = in.seconds;
            st.flareNext = (st.flareNext + 1) % (int) st.flareAt.size();
        }
        for (auto& w : st.heatWaves) w += st.dt * 0.85f;
        if (newBeat) *std::max_element (st.heatWaves.begin(), st.heatWaves.end()) = 0.0f;

        // the sensor: a point of it is one or two of the picture's
        const bool straight = directTarget (st);
        const float scale = straight ? st.targetXf.mat00 : 1.0f;
        const int pw = juce::jmax (2, juce::roundToInt (r.getWidth() * scale)), ph = juce::jmax (2, juce::roundToInt (r.getHeight() * (straight ? st.targetXf.mat11 : 1.0f)));
        const int coarse = pw * ph < 300000 ? 1 : 2;
        static thread_local HeatField f;
        f.size ((pw + coarse - 1) / coarse + 1, (ph + coarse - 1) / coarse + 1);
        const auto toSensor = toScreen.translated (-r.getX(), -r.getY()).scaled (scale / (float) coarse);
        const auto middle = c.transformedBy (juce::AffineTransform::translation (-r.getX(), -r.getY()).scaled (scale / (float) coarse));
        const float px = zoom * scale / (float) coarse, now = draw::animClock (in.seconds);         // points of the sensor to a metre
        std::memset (f.v.data(), HeatField::byte (0.165f), f.v.size());

        auto P = [&] (float x, float y) { return Point<float> (x, y).transformedBy (toSensor); };
        // seen from above in its middle: what stands high leans outwards
        const float far = juce::jmin ((float) f.w, (float) f.h) * 0.75f;
        auto lean = [&] (Point<float> p, float tall) { const auto d = p - middle; const float l = d.getDistanceFromOrigin(); return p + d * (tall * juce::jmin (1.0f, far / juce::jmax (1.0f, l))); };
        auto flat = [&] (Rectangle<float> b, float heat)
        {
            const Point<float> q[] = { P (b.getX(), b.getY()), P (b.getRight(), b.getY()), P (b.getRight(), b.getBottom()), P (b.getX(), b.getBottom()) };
            f.fill (q, 4, heat);
        };
        /** A house: the walls we see of it, its roof with a rim, and what stands on the roof. */
        auto house = [&] (Rectangle<float> b, float tall, float heat, int id)
        {
            const Point<float> low[] = { P (b.getX(), b.getY()), P (b.getRight(), b.getY()), P (b.getRight(), b.getBottom()), P (b.getX(), b.getBottom()) };
            Point<float> up[4];
            for (int k = 0; k < 4; ++k) up[k] = lean (low[k], tall);
            for (int k = 0; k < 4; ++k)
            {
                const auto a = low[k], e = low[(k + 1) % 4], mid = (a + e) * 0.5f;
                const Point<float> out (e.y - a.y, a.x - e.x);
                if ((mid - middle).getDotProduct (out) >= 0.0f) continue;               // (it looks away from us)
                const Point<float> wall[] = { a, e, up[(k + 1) % 4], up[k] };
                f.fill (wall, 4, 0.10f + heat * 0.42f);
                if (tall < 0.10f || px < 0.8f) continue;
                // its windows: some have somebody at home
                const int across = juce::jmax (2, (int) (a.getDistanceFrom (e) / (5.0f * juce::jmax (1.0f, px * 0.6f))));
                for (int n = 0; n < across; ++n)
                    for (int m = 0; m < 2; ++m)
                        if (hash (id * 5 + n * 17 + m * 91 + k * 7) > 0.55f)
                        {
                            const float u = ((float) n + 0.5f) / (float) across, z = 0.32f + 0.38f * (float) m;
                            const auto w = (a + (e - a) * u) + ((up[k] + (up[(k + 1) % 4] - up[k]) * u) - (a + (e - a) * u)) * z;
                            const int x = (int) w.x, y = (int) w.y;
                            if (x >= 0 && y >= 0 && x < f.w && y < f.h) f.v[(size_t) (y * f.w + x)] = HeatField::byte (0.30f + heat * 0.62f);
                        }
            }
            f.fill (up, 4, heat * 0.86f);
            const auto heart = (up[0] + up[2]) * 0.5f;
            Point<float> in4[4];
            const float rim = 1.0f - juce::jmin (0.30f, 3.0f / juce::jmin (b.getWidth(), b.getHeight()));
            for (int k = 0; k < 4; ++k) in4[k] = heart + (up[k] - heart) * rim;
            f.fill (in4, 4, heat);
            const auto along = (up[1] - up[0]) / b.getWidth(), down = (up[3] - up[0]) / b.getHeight();
            auto unitAt = [&] (float x, float y, float wx, float wy, float hot)
            {
                const auto o = up[0] + along * (x * b.getWidth()) + down * (y * b.getHeight());
                const Point<float> q[] = { o - along * wx - down * wy, o + along * wx - down * wy, o + along * wx + down * wy, o - along * wx + down * wy };
                f.fill (q, 4, hot);
            };
            const bool wide = juce::jmin (b.getWidth(), b.getHeight()) > 14.0f;
            if (hash (id + 13) > 0.35f) unitAt (0.28f + 0.44f * hash (id + 1), 0.25f + 0.20f * hash (id + 2), 2.0f, 2.0f, heat + 0.24f);
            if (wide && hash (id + 14) > 0.45f) unitAt (0.25f + 0.5f * hash (id + 4), 0.72f, 5.5f, 1.4f, heat + 0.12f);
            if (wide && hash (id + 15) > 0.60f) f.disc (up[0] + along * (0.74f * b.getWidth()) + down * (0.5f * b.getHeight()), 2.6f * px, heat - 0.12f);
        };

        const float reach = std::hypot (r.getWidth(), r.getHeight()) * 0.5f / zoom + pitch;
        const int i0 = (int) std::floor ((camX - reach) / pitch), i1 = (int) std::ceil ((camX + reach) / pitch), j0 = (int) std::floor ((camY - reach) / pitch), j1 = (int) std::ceil ((camY + reach) / pitch);
        auto river = [] (int i) { return ((i % 11) + 11) % 11 == 6; };
        struct Site { float d; int i, j; };
        static thread_local std::vector<Site> sites;
        sites.clear();
        const float skip = pitch * 0.9f * px;
        for (int i = i0; i <= i1; ++i)
            for (int j = j0; j <= j1; ++j)
            {
                const auto q = P (((float) i) * pitch + block * 0.5f, ((float) j) * pitch + block * 0.5f);
                if (q.x < -skip || q.y < -skip || q.x > (float) f.w + skip || q.y > (float) f.h + skip) continue;
                sites.push_back ({ q.getDistanceSquaredFrom (middle), i, j });
            }
        // the ground: pavements, the river and its bridges, the lines on the streets
        for (auto& s : sites)
        {
            const auto b = Rectangle<float> ((float) s.i * pitch, (float) s.j * pitch, block, block);
            if (river (s.i))
            {
                flat (b.withWidth (pitch).withHeight (pitch), 0.055f);
                const float slide = std::fmod (now * 3.0f + hash (s.j) * 40.0f, pitch);
                flat ({ b.getX() + 6.0f + 24.0f * hash (s.j + 5), b.getY() + slide, 1.2f, 9.0f }, 0.085f);
                if (((s.j % 3) + 3) % 3 == 0) { flat ({ b.getX() - street, b.getY() - street, pitch + street, street }, 0.215f); flat ({ b.getX() - street, b.getY() - street, pitch + street, 1.6f }, 0.30f); flat ({ b.getX() - street, b.getY() - 1.6f, pitch + street, 1.6f }, 0.30f); }
                continue;
            }
            flat (b.expanded (1.8f), 0.225f);
            for (float k : { 0.12f, 0.45f, 0.78f })
            {
                flat ({ b.getRight() + street * 0.5f - 0.4f, b.getY() + k * block, 0.8f, 6.0f }, 0.235f);
                flat ({ b.getX() + k * block, b.getBottom() + street * 0.5f - 0.4f, 6.0f, 0.8f }, 0.235f);
            }
        }
        // ships on the river, their engines warm, their wake behind them
        for (int i = i0; i <= i1; ++i)
            for (int k = 0; k < 2 && river (i); ++k)
            {
                constexpr float every = 330.0f;
                float y = now * (k == 0 ? 6.5f : -5.0f) + every * hash (i * 13 + k * 7);
                y -= every * std::round ((y - camY) / every);
                const float x = (float) i * pitch + (k == 0 ? 11.0f : 30.0f), way = k == 0 ? 1.0f : -1.0f;
                for (float s : { -1.0f, 1.0f }) { const Point<float> wake[] = { P (x + s * 2.6f, y - way * 10.0f), P (x + s * 3.6f, y - way * 10.0f), P (x + s * 10.5f, y - way * 52.0f), P (x + s * 9.0f, y - way * 52.0f) }; f.fill (wake, 4, 0.095f); }
                const Point<float> hull[] = { P (x - 3.4f, y - way * 13.0f), P (x + 3.4f, y - way * 13.0f), P (x + 3.6f, y + way * 9.0f), P (x, y + way * 16.0f), P (x - 3.6f, y + way * 9.0f) };
                f.fill (hull, 5, 0.27f);
                for (int n = 0; n < 4; ++n) flat (Rectangle<float> (5.0f, 3.6f).withCentre ({ x, y + way * (8.0f - 4.6f * (float) n) }), 0.33f + 0.35f * in.bands[(size_t) (n * 5 + k)]);
                flat (Rectangle<float> (5.2f, 4.0f).withCentre ({ x, y - way * 10.0f }), 0.62f);
                f.glow (P (x, y - way * 10.5f), 7.0f * px, 0.5f);
            }
        // a railway above the streets, and its trains
        auto railway = [] (int j) { return ((j % 7) + 7) % 7 == 3; };
        for (int j = j0; j <= j1; ++j)
        {
            if (! railway (j)) continue;
            const float y = (float) j * pitch - street * 0.5f, x0 = (float) i0 * pitch, x1 = (float) (i1 + 1) * pitch;
            flat (Rectangle<float>::leftTopRightBottom (x0, y - 3.4f, x1, y + 3.4f), 0.255f);
            for (float o : { -2.1f, -0.7f, 0.7f, 2.1f }) flat (Rectangle<float>::leftTopRightBottom (x0, y + o - 0.25f, x1, y + o + 0.25f), 0.345f);
            for (int k = 0; k < 2; ++k)
            {
                constexpr float every = 620.0f;
                const float way = k == 0 ? 1.0f : -1.0f, line = y + (k == 0 ? -1.5f : 1.5f);
                float head = way * now * 38.0f + every * hash (j * 29 + k * 3);
                head -= every * std::round ((head - camX) / every);
                for (int n = 0; n < 7; ++n)
                {
                    const float x = head - way * 15.5f * (float) n;
                    flat (Rectangle<float> (14.2f, 2.6f).withCentre ({ x, line }), 0.40f + 0.42f * in.bands[(size_t) (n * 3 + 1)]);
                    flat (Rectangle<float> (3.0f, 1.3f).withCentre ({ x + way * 2.5f, line }), 0.80f);
                }
                flat (Rectangle<float> (2.0f, 2.6f).withCentre ({ head + way * 6.2f, line }), 0.98f);
                f.glow (P (head + way * 13.0f, line), 11.0f * px, 0.34f);
            }
        }
        // traffic: hot engines along the streets, the exhaust behind them; more with the level
        struct Seen { Point<float> at; int id, kmh; };
        std::array<Seen, 3> followed {};
        int numFollowed = 0;
        for (int i = i0; i <= i1; ++i)
            for (int k = 0; k < 2 + (int) (3.0f * in.level); ++k)
            {
                const bool down = k % 2 == 0;
                const float len = (float) (j1 - j0) * pitch, speed = 13.0f + 10.0f * hash (i * 31 + k);
                const float y = std::fmod (hash (i * 17 + k) * len + now * speed * (down ? 1.0f : -1.0f) + len * 4000.0f - std::fmod ((float) j0 * pitch, len), len) + (float) j0 * pitch, x = (float) i * pitch - street * (down ? 0.28f : 0.72f);
                const auto q = P (x, y);
                if (q.x < -8.0f || q.y < -8.0f || q.x > (float) f.w + 8.0f || q.y > (float) f.h + 8.0f || river (i - 1)) continue;
                f.glow (q, 7.0f * px, 0.20f);
                f.glow (P (x, y + (down ? -7.0f : 7.0f)), 4.0f * px, 0.16f);
                flat (Rectangle<float> (3.6f, 7.0f).withCentre ({ x, y }), 0.52f);
                flat (Rectangle<float> (3.0f, 2.4f).withCentre ({ x, y + (down ? 2.2f : -2.2f) }), 0.95f);
                // some of them the sensor follows
                const int id = ((i * 37 + k * 11) % 97 + 97) % 97;
                if (id % 4 == 1 && numFollowed < 3 && std::abs (q.x - middle.x) < 0.42f * (float) f.w && std::abs (q.y - middle.y) < 0.34f * (float) f.h) followed[(size_t) numFollowed++] = { { x, y }, id, juce::roundToInt (speed * 3.6f) };
            }
        // the city, from the edges of the picture to its middle: what stands nearer hides what is behind it
        std::sort (sites.begin(), sites.end(), [] (const Site& a, const Site& b) { return a.d > b.d; });
        for (auto& s : sites)
        {
            if (river (s.i)) continue;
            const int id = s.i * 7919 + s.j * 104729;
            const auto b = Rectangle<float> ((float) s.i * pitch, (float) s.j * pitch, block, block);
            const float kind = hash (id + 5), base = 0.27f + 0.18f * hash (id + 3);
            const int band = (int) (hash (id) * 24.0f) % 24;
            // the last beats run over the roofs as a wave of warmth
            float wave = 0.0f;
            for (float w : st.heatWaves)
                if (w < 1.0f) { const float off = (std::sqrt (s.d) - w * 0.62f * std::hypot ((float) f.w, (float) f.h)) / (pitch * px * 0.95f); wave = juce::jmax (wave, (1.0f - w) * std::exp (-off * off)); }
            auto warm = [&] (int k) { return base + 0.52f * in.bands[(size_t) ((band + k) % 24)] * (0.6f + 0.4f * hash (id + k)) + 0.38f * wave; };      // each roof has "its" band
            if (kind < 0.024f)
            {
                // a stadium: its stands are the spectrum, bass in the lowest rows; floodlights, players on cool grass
                const auto foot = P (b.getCentreX(), b.getCentreY());
                flat (b, 0.20f);
                for (int k = 0; k < 7; ++k) f.disc (lean (foot, 0.075f - 0.011f * (float) k), (19.6f - 1.75f * (float) k) * px, k == 0 ? 0.30f : 0.24f + 0.72f * in.bands[(size_t) (23 - k * 3)] + 0.3f * wave);
                f.disc (foot, 7.6f * px, 0.11f);
                for (int k = 0; k < 8; ++k) { const float a = now * 0.25f + (float) k * 0.8f; f.disc (P (b.getCentreX() + 5.2f * std::sin (a * 1.3f + (float) k), b.getCentreY() + 5.2f * std::cos (a + 2.0f * (float) k)), juce::jmax (0.7f, 0.6f * px), 0.85f); }
                for (int k = 0; k < 4; ++k) { const auto mast = lean (P (b.getX() + (k % 2 == 0 ? 2.5f : 37.5f), b.getY() + (k / 2 == 0 ? 2.5f : 37.5f)), 0.13f); f.disc (mast, 1.8f * px, 1.0f); f.glow (mast, 12.0f * px, 0.35f + 0.30f * in.beat); }
            }
            else if (kind < 0.10f)
            {
                // a park: cool grass, trees that keep the day's warmth, a pond, people on the path
                flat (b, 0.115f);
                f.disc (P (b.getX() + 12.0f + 14.0f * hash (id + 8), b.getY() + 25.0f), 6.0f * px, 0.05f);
                for (int k = 0; k < 9; ++k) f.disc (lean (P (b.getX() + 4.0f + 32.0f * hash (id + k * 3 + 20), b.getY() + 4.0f + 32.0f * hash (id + k * 5 + 40)), 0.03f), (2.2f + 1.8f * hash (id + k)) * px, 0.20f + 0.06f * hash (id + k * 2));
                for (int k = 0; k < 3; ++k) f.disc (P (b.getX() + 20.0f + 15.0f * std::sin (now * 0.10f + (float) k * 2.1f + hash (id) * 6.0f), b.getY() + 20.0f + 15.0f * std::cos (now * 0.10f + (float) k * 2.1f + hash (id) * 6.0f)), juce::jmax (0.8f, 0.9f * px), 0.80f);
            }
            else if (kind < 0.18f)
            {
                // tanks: round, their walls cooler than their tops
                for (int k = 0; k < 4; ++k)
                {
                    const auto foot = P (b.getX() + 10.0f + 20.0f * (float) (k % 2), b.getY() + 10.0f + 20.0f * (float) (k / 2)), top = lean (foot, 0.07f);
                    const float R = 8.0f * px, heat = warm (k);
                    for (int m = 0; m < 4; ++m) f.disc (foot + (top - foot) * ((float) m / 4.0f), R, 0.10f + heat * 0.40f);
                    f.disc (top, R, heat * 0.88f); f.disc (top, R * 0.78f, heat); f.disc (top, juce::jmax (0.7f, R * 0.16f), heat + 0.22f);
                }
            }
            else if (kind < 0.25f)
            {
                // a car park: rows of them, a few just parked
                flat (b, 0.19f);
                for (int k = 0; k < 18; ++k)
                {
                    const float h1 = hash (id + k * 11);
                    if (h1 < 0.25f) continue;
                    const auto car = Rectangle<float> (3.4f, 6.6f).withCentre ({ b.getX() + 4.0f + 6.2f * (float) (k % 6), b.getY() + 7.0f + 13.0f * (float) (k / 6) });
                    flat (car, 0.24f + 0.16f * h1);
                    if (h1 > 0.80f) flat (car.withHeight (2.4f), 0.62f + 0.3f * in.level);
                }
            }
            else if (kind < 0.34f)
            {
                // a house around its yard
                const float heat = warm (0);
                flat (b, 0.14f);
                house (b.withHeight (11.0f), 0.07f, heat, id); house (b.withTop (b.getBottom() - 11.0f), 0.07f, heat * 0.95f, id + 1);
                house (b.withWidth (11.0f).reduced (0.0f, 11.0f), 0.07f, heat * 0.9f, id + 2); house (b.withLeft (b.getRight() - 11.0f).reduced (0.0f, 11.0f), 0.07f, heat, id + 3);
            }
            else if (kind < 0.43f)
            {
                // a works: a long hall with its skylights, and a chimney that smokes with the bass
                const float heat = warm (0);
                house (b.withTrimmedRight (10.0f).reduced (0.0f, 2.0f), 0.05f, heat, id);
                for (int k = 0; k < 5; ++k) { const auto q = Rectangle<float> (20.0f, 1.5f).withCentre ({ b.getX() + 15.0f, b.getY() + 6.0f + 7.0f * (float) k }); const auto shift = lean (P (q.getCentreX(), q.getCentreY()), 0.05f) - P (q.getCentreX(), q.getCentreY());
                    const Point<float> e[] = { P (q.getX(), q.getY()) + shift, P (q.getRight(), q.getY()) + shift, P (q.getRight(), q.getBottom()) + shift, P (q.getX(), q.getBottom()) + shift }; f.fill (e, 4, heat + 0.14f); }
                const auto foot = P (b.getRight() - 5.0f, b.getY() + 9.0f), top = lean (foot, 0.22f);
                for (int m = 0; m < 6; ++m) f.disc (foot + (top - foot) * ((float) m / 6.0f), (3.4f - 0.2f * (float) m) * px, 0.22f + 0.05f * (float) m);
                f.disc (top, 2.4f * px, 0.97f);
                for (int k = 0; k < 7; ++k)
                {
                    const float u = std::fmod (now * 0.16f + (float) k / 7.0f + hash (id), 1.0f);
                    f.glow (top + Point<float> (34.0f * u + 3.0f * std::sin (u * 9.0f + (float) k), -20.0f * u) * px, (3.0f + 11.0f * u) * px, (0.46f + 0.30f * in.low) * (1.0f - u) * juce::jmin (1.0f, u * 8.0f));
                }
            }
            else if (kind < 0.60f)
            {
                // a tower on its base
                const float heat = warm (0);
                house (b, 0.03f, heat * 0.72f, id);
                house (b.reduced (7.0f + 4.0f * hash (id + 6)), 0.15f + 0.10f * hash (id + 7), heat, id + 2);
            }
            else
            {
                const int parts = 1 + (int) (hash (id + 9) * 3.0f);
                const bool lying = hash (id + 10) > 0.5f;
                const float each = block / (float) parts;
                for (int k = 0; k < parts; ++k)
                {
                    const auto part = lying ? Rectangle<float> (b.getX(), b.getY() + (float) k * each, block, each) : Rectangle<float> (b.getX() + (float) k * each, b.getY(), each, block);
                    house (part.reduced (1.0f), 0.045f + 0.07f * hash (id + k * 3), warm (k), id + k * 31);
                }
            }
        }
        // the flares: a white-hot core and a heat ring spreading over the roofs
        for (size_t k = 0; k < st.flareAt.size(); ++k)
        {
            const float age = (float) (in.seconds - st.flareT[k]);
            if (age < 0.0f || age > 2.2f) continue;
            const float a = 1.0f - age / 2.2f;
            const auto p = st.flareAt[k].transformedBy (toSensor);
            f.glow (p, (8.0f + age * 46.0f) * px, 0.42f * a, (3.0f + 7.0f * a) * px);
            f.glow (p, (10.0f + 20.0f * a) * px, 1.1f * a);
        }

        // what is very hot shines into the points around it (the lens is not perfect)
        {
            static thread_local std::vector<uint16_t> soft;
            const int sw = f.w / 4 + 1, sh = f.h / 4 + 1;
            soft.assign ((size_t) (sw * sh), 0);
            for (int y = 0; y < f.h; ++y)
            {
                const auto* from = f.v.data() + (size_t) (y * f.w);
                auto* to = soft.data() + (size_t) (y / 4 * sw);
                for (int x = 0; x < f.w; ++x) to[x / 4] = (uint16_t) (to[x / 4] + juce::jmax (0, (int) from[x] - 168));
            }
            for (int pass = 0; pass < 2; ++pass)
            {
                for (int y = 0; y < sh; ++y) { auto* l = soft.data() + (size_t) (y * sw); int before = l[0]; for (int x = 0; x < sw; ++x) { const int here = l[x]; l[x] = (uint16_t) ((before + here * 2 + (x + 1 < sw ? l[x + 1] : here)) / 4); before = here; } }
                for (int x = 0; x < sw; ++x) { int before = soft[(size_t) x]; for (int y = 0; y < sh; ++y) { auto& e = soft[(size_t) (y * sw + x)]; const int here = e; e = (uint16_t) ((before + here * 2 + (y + 1 < sh ? soft[(size_t) ((y + 1) * sw + x)] : here)) / 4); before = here; } }
            }
            // ...and the sensor's own noise, from a table: another place in it for every line
            static const auto noise = [] { std::array<int8_t, 8192> n {}; juce::Random rng (77); for (auto& e : n) e = (int8_t) (rng.nextInt (16) - 7); return n; }();
            static thread_local std::vector<int16_t> halo;
            halo.resize ((size_t) sw + 2);
            for (int y = 0; y < f.h; ++y)
            {
                auto* line = f.v.data() + (size_t) (y * f.w);
                const int at = juce::jlimit (0, juce::jmax (0, sh * 16 - 17), y * 4 - 6), sy = at / 16, fy = at - sy * 16;
                const auto* a = soft.data() + (size_t) (sy * sw); const auto* b = sy + 1 < sh ? a + sw : a;
                int any = 0;
                for (int x = 0; x < sw; ++x) any |= halo[(size_t) x] = (int16_t) ((a[x] * (16 - fy) + b[x] * fy) >> 8);
                halo[(size_t) sw] = halo[(size_t) sw + 1] = halo[(size_t) sw - 1];
                const auto* grain = noise.data() + (st.rng.nextInt() & 4095);
                auto put = [&] (int x, int more) { line[x] = (uint8_t) juce::jlimit (0, 255, (int) line[x] + more + grain[x & 4095]); };
                if (any == 0) { for (int x = 0; x < f.w; ++x) put (x, 0); continue; }
                for (int x = 0; x < f.w; ++x) { const int o = x * 4 + 10, k = o / 16 - 1, u = o & 15; put (x, k < 0 ? halo[0] : (halo[(size_t) k] * (16 - u) + halo[(size_t) k + 1] * u) >> 4); }
            }
        }

        // the picture: from the sensor's points to the window's, then the colours; every second line a little darker
        {
            struct Tones { juce::PixelRGB light[256], dim[256]; };
            static const auto tones = []
            {
                Tones z;
                for (int k = 0; k < 256; ++k)
                {
                    const auto col = ironbow ((float) k / 255.0f);
                    z.light[k].set (col.getPixelARGB()); z.dim[k].set (col.withMultipliedBrightness (0.89f).getPixelARGB());
                }
                return z;
            }();
            const bool own = ! straight;
            if (own && (! st.layer.isValid() || st.layer.getWidth() != pw || st.layer.getHeight() != ph || st.layer.getFormat() != juce::Image::RGB))
                st.layer = juce::Image (juce::Image::RGB, pw, ph, false, juce::SoftwareImageType());
            auto& to = own ? st.layer : *st.target;
            const auto corner = own ? juce::Point<int>() : r.getPosition().transformedBy (st.targetXf).roundToInt();
            const auto area = juce::Rectangle<int> (corner.x, corner.y, pw, ph).getIntersection (to.getBounds());
            if (! area.isEmpty())
            {
                const juce::Image::BitmapData px8 (to, area.getX(), area.getY(), area.getWidth(), area.getHeight(), juce::Image::BitmapData::writeOnly);
                const int ox = area.getX() - corner.x, oy = area.getY() - corner.y;
                for (int y = 0; y < area.getHeight(); ++y)
                {
                    const int sy = y + oy;
                    const auto* tone = (sy & 1) != 0 ? tones.dim : tones.light;
                    auto* out = reinterpret_cast<juce::PixelRGB*> (px8.getLinePointer (y));
                    if (coarse == 1)
                    {
                        const auto* a = f.v.data() + (size_t) (sy * f.w) + ox;
                        for (int x = 0; x < area.getWidth(); ++x) out[x] = tone[a[x]];
                        continue;
                    }
                    const auto* a = f.v.data() + (size_t) (sy / 2 * f.w); const auto* b = (sy & 1) != 0 ? a + f.w : a;
                    for (int x = 0; x < area.getWidth(); ++x)
                    {
                        const int sx = x + ox, k = sx / 2, e = k + (sx & 1);
                        out[x] = tone[((int) a[k] + a[e] + b[k] + b[e] + 2) >> 2];
                    }
                }
            }
            if (own) { g.setOpacity (1.0f); g.drawImage (st.layer, r); }
        }

        // the second picture, closer and in plain black and white: what the camera has its eye on - the newest flare, else a
        // car that it follows
        Rectangle<float> close;
        const bool lowWindow = r.getWidth() > r.getHeight() * 2.2f;
        const auto font = mono (juce::jlimit (10.5f, 14.0f, unit * 0.035f));
        const float line = font.getHeight() * 1.15f;
        constexpr float closer = 2.6f;
        if (! bg && r.getWidth() > 280.0f && r.getHeight() > 110.0f)
        {
            const float high = lowWindow ? r.getHeight() - 2.0f * line - 26.0f : unit * 0.30f, wide = lowWindow ? high * 1.5f : high * 1.15f;
            close = Rectangle<float> (wide, high).withPosition (r.getRight() - wide - 9.0f, r.getBottom() - high - line - 13.0f);
            const auto k = (size_t) ((st.flareNext + (int) st.flareAt.size() - 1) % (int) st.flareAt.size());
            const bool flare = in.seconds - st.flareT[k] >= 0.0 && in.seconds - st.flareT[k] < 2.2;
            const int on = flare ? 1000 + (int) k : (numFollowed > 0 ? followed[0].id : -1);
            const auto want = flare ? st.flareAt[k] : (numFollowed > 0 ? followed[0].at : Point<float> (camX, camY));
            if (on != st.closeOn) { st.closeOn = on; st.closeAt = want; } else st.closeAt += (want - st.closeAt) * juce::jmin (1.0f, st.dt * 12.0f);
            const auto eye = st.closeAt.transformedBy (toSensor);
            const int cw = juce::jmax (2, juce::roundToInt (close.getWidth() * scale)), ch = juce::jmax (2, juce::roundToInt (close.getHeight() * scale));
            if (st.noise.getWidth() != cw || st.noise.getHeight() != ch || st.noise.getFormat() != juce::Image::RGB) st.noise = juce::Image (juce::Image::RGB, cw, ch, false, juce::SoftwareImageType());
            const juce::Image::BitmapData small (st.noise, juce::Image::BitmapData::writeOnly);
            st.closeZoom = smooth (st.closeZoom, flare ? 1.15f : closer, st.dt, 140.0f);
            const float step = 1.0f / (st.closeZoom * (float) coarse);
            const int gain = juce::roundToInt (st.closeGain * 256.0f);
            juce::int64 total = 0;
            for (int y = 0; y < ch; ++y)
            {
                const float sy = juce::jlimit (0.0f, (float) f.h - 1.01f, eye.y + ((float) y - (float) ch * 0.5f) * step);
                const int y0 = (int) sy, fy = (int) ((sy - (float) y0) * 256.0f);
                const auto* a = f.v.data() + (size_t) (y0 * f.w); const auto* b = f.v.data() + (size_t) (juce::jmin (f.h - 1, y0 + 1) * f.w);
                auto* out = small.getLinePointer (y);
                for (int x = 0; x < cw; ++x)
                {
                    const float sx = juce::jlimit (0.0f, (float) f.w - 1.01f, eye.x + ((float) x - (float) cw * 0.5f) * step);
                    const int x0 = (int) sx, fx = (int) ((sx - (float) x0) * 256.0f);
                    const int v = ((a[x0] * (256 - fx) + a[x0 + 1] * fx) * (256 - fy) + (b[x0] * (256 - fx) + b[x0 + 1] * fx) * fy) >> 16;
                    total += v;
                    const auto grey = (uint8_t) juce::jlimit (0, 255, (v * gain >> 8) - 24);
                    auto* p = out + x * small.pixelStride; p[0] = p[1] = p[2] = grey;
                }
            }
            // (like such a camera: it turns itself down when it looks into a fire)
            const float mean = (float) ((double) total / (double) (cw * ch));
            st.closeGain = smooth (st.closeGain, juce::jlimit (0.42f, 1.7f, 118.0f / juce::jmax (1.0f, mean)), st.dt, 110.0f);
        }

        // a helicopter crosses now and then: hot engine, the rotor a white-hot blur
        if (! in.silent && in.seconds - st.heliT > 16.0 && in.level > 0.3f) { st.heliT = in.seconds; st.heliSide = st.rng.nextBool() ? 1.0f : -1.0f; }
        {
            const float way = (float) (in.seconds - st.heliT) / 7.0f;
            if (way >= 0.0f && way <= 1.0f)
            {
                const float hs = unit * 0.18f;
                const float x = st.heliSide > 0.0f ? r.getX() - hs + (r.getWidth() + hs * 2.0f) * way : r.getRight() + hs - (r.getWidth() + hs * 2.0f) * way;
                const auto p = Point<float> (x, r.getY() + r.getHeight() * (0.3f + 0.15f * std::sin (way * 3.0f)));
                juce::Graphics::ScopedSaveState hs2 (g);
                g.reduceClipRegion (r.toNearestInt());
                g.addTransform (juce::AffineTransform::scale (st.heliSide, 1.0f, p.x, p.y));
                g.setColour (ironbow (0.62f));
                g.fillEllipse (Rectangle<float> (hs * 0.9f, hs * 0.42f).withCentre (p));                      // body
                g.drawLine (p.x - hs * 0.4f, p.y, p.x - hs * 1.15f, p.y - hs * 0.06f, hs * 0.1f);             // tail boom
                g.setColour (ironbow (0.97f));
                g.fillEllipse (Rectangle<float> (hs * 0.3f, hs * 0.2f).withCentre (p.translated (-hs * 0.1f, -hs * 0.05f)));   // engine
                g.setColour (ironbow (0.9f).withAlpha (0.18f));
                g.fillEllipse (Rectangle<float> (hs * 1.7f, hs * 1.7f).withCentre (p));                         // rotor disc
                const float ra = draw::animClock (in.seconds) * 31.0f;
                g.setColour (ironbow (0.95f).withAlpha (0.8f));
                for (int k = 0; k < 2; ++k)
                {
                    const float a = ra + (float) k * pi * 0.5f;
                    const auto d = Point<float> (std::cos (a), std::sin (a)) * hs * 0.85f;
                    g.drawLine ({ p - d, p + d }, 1.6f);
                }
            }
        }

        if (bg) return;

        // the reticle, the lock on the big hits, telemetry
        const auto hudC = juce::Colours::white.withAlpha (0.85f);
        g.setColour (hudC);
        const float rl = unit * 0.06f;
        g.drawLine (c.x - rl * 2.0f, c.y, c.x - rl * 0.6f, c.y, 1.2f); g.drawLine (c.x + rl * 0.6f, c.y, c.x + rl * 2.0f, c.y, 1.2f);
        g.drawLine (c.x, c.y - rl * 2.0f, c.x, c.y - rl * 0.6f, 1.2f); g.drawLine (c.x, c.y + rl * 0.6f, c.x, c.y + rl * 2.0f, 1.2f);
        for (int qx = -1; qx <= 1; qx += 2)
            for (int qy = -1; qy <= 1; qy += 2)
            {
                const auto corner = Point<float> (c.x + (float) qx * unit * 0.3f, c.y + (float) qy * unit * 0.22f);
                g.drawLine (corner.x, corner.y, corner.x - (float) qx * rl, corner.y, 1.2f);
                g.drawLine (corner.x, corner.y, corner.x, corner.y - (float) qy * rl, 1.2f);
            }
        if (! close.isEmpty())
        {
            g.setOpacity (1.0f);
            g.drawImage (st.noise, close);
            g.setColour (hudC);
            g.drawRect (close.expanded (1.0f), 1.0f);
            const auto m = close.getCentre();
            const float q = close.getHeight() * 0.10f;
            g.fillRect (m.x - q, m.y - 0.5f, q * 2.0f, 1.0f); g.fillRect (m.x - 0.5f, m.y - q, 1.0f, q * 2.0f);
            sceneText (g, { "WHT-HOT x" + juce::String (juce::roundToInt (4.0f * st.closeZoom)), "x" + juce::String (juce::roundToInt (4.0f * st.closeZoom)) }, close.reduced (4.0f, 2.0f).removeFromTop (line), mono (juce::jlimit (9.5f, 11.5f, unit * 0.028f)), juce::Colours::white, juce::Justification::centredLeft, juce::Colours::black.withAlpha (0.5f));
        }
        // the colours' scale, with a mark where the loudness is
        if (r.getWidth() > 280.0f && r.getHeight() > 110.0f)
        {
            const float high = lowWindow ? r.getHeight() - 2.0f * line - 30.0f : unit * 0.42f;
            const auto bar = Rectangle<float> (juce::jlimit (5.0f, 9.0f, unit * 0.018f), high).withPosition (r.getX() + 10.0f, r.getCentreY() - high * 0.5f);
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (bar.expanded (2.0f));
            for (int k = 0; k < 24; ++k) { g.setColour (ironbow (((float) k + 0.5f) / 24.0f)); g.fillRect (bar.getX(), bar.getBottom() - bar.getHeight() * (float) (k + 1) / 24.0f, bar.getWidth(), bar.getHeight() / 24.0f + 0.4f); }
            st.gauge = smooth (st.gauge, in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.level), st.dt, 90.0f);
            const float y = bar.getBottom() - bar.getHeight() * st.gauge;
            Path mark; mark.addTriangle (bar.getRight() + 3.0f, y, bar.getRight() + 9.0f, y - 4.0f, bar.getRight() + 9.0f, y + 4.0f);
            g.setColour (hudC); g.fillPath (mark);
        }
        // on a strong beat: lock on to the newest flare, follow it as the city drifts, lase it
        Rectangle<float> lockBox, lockText;
        if (newBeat) st.lastFlight = in.seconds;
        st.hwBeat = in.beat;
        if (in.seconds - st.lastFlight < 1.8)
        {
            const float a = 1.0f - (float) (in.seconds - st.lastFlight) / 1.8f;
            const auto target = st.flareAt[(size_t) ((st.flareNext + (int) st.flareAt.size() - 1) % (int) st.flareAt.size())].transformedBy (toScreen);
            const float box = unit * (0.05f + 0.03f * a);
            if (close.expanded (box + 4.0f).contains (target)) st.lastFlight = -10.0;        // (behind the close-up: it shows it anyway)
            else
            {
            g.setColour (t[Role::accent].withAlpha (juce::jmin (1.0f, a * 1.5f)));
            const auto tb = Rectangle<float> (box * 2.0f, box * 2.0f).withCentre (target);
            g.drawRect (tb, 1.5f);
            g.drawLine (tb.getCentreX(), tb.getY() - 4.0f, tb.getCentreX(), tb.getY() + box * 0.5f, 1.2f);
            g.drawLine (tb.getCentreX(), tb.getBottom() + 4.0f, tb.getCentreX(), tb.getBottom() - box * 0.5f, 1.2f);
            const float dash[] = { 4.0f, 3.0f };
            g.drawDashedLine ({ c, target }, dash, 2, 1.0f);           // the laser from the reticle
            const auto bold = mono (juce::jlimit (10.0f, 14.0f, unit * 0.035f), true);
            const int range = 800 + (int) (target.getDistanceFrom (c) / unit * 1400.0f);
            const auto track = "TRACK " + juce::String ((int) (st.lastFlight * 10.0) % 100).paddedLeft ('0', 2);
            // beside the box, on the side that has the room
            const float roomRight = (! close.isEmpty() && tb.getBottom() > close.getY() - 20.0f ? close.getX() : r.getRight()) - tb.getRight() - 10.0f, roomLeft = tb.getX() - r.getX() - 10.0f;
            const bool right = roomRight >= roomLeft;
            const auto row = Rectangle<float> (juce::jmax (0.0f, right ? roomRight : roomLeft), bold.getHeight() * 1.2f)
                                 .withPosition (right ? tb.getRight() + 5.0f : r.getX() + 5.0f, juce::jmax (r.getY() + 2.0f, tb.getY() - bold.getHeight() * 1.2f));
            sceneText (g, { track + "  LASE " + juce::String (range) + "M", track }, row, bold, juce::Colours::white.withAlpha (juce::jmin (1.0f, a * 1.5f)),
                       right ? juce::Justification::centredLeft : juce::Justification::centredRight, juce::Colours::black.withAlpha (0.55f * juce::jmin (1.0f, a * 1.5f)));
            lockBox = tb;
            lockText = right ? row.withWidth (juce::jmin (row.getWidth(), textWidth (bold, track + "  LASE 0000M") + 8.0f))
                             : row.withLeft (juce::jmax (row.getX(), row.getRight() - textWidth (bold, track + "  LASE 0000M") - 8.0f));
            }
        }
        // the cars that it follows: brackets round them, their number and pace; a name that the camera's lock runs into fades out,
        // and comes back when there is room
        {
            const auto tiny = mono (juce::jlimit (9.5f, 11.5f, unit * 0.028f));
            for (int k = 0; k < numFollowed; ++k)
            {
                const auto p = followed[(size_t) k].at.transformedBy (toScreen);
                const float q = juce::jlimit (6.0f, 13.0f, 7.0f * zoom);
                if (close.expanded (q + 2.0f).contains (p) || ! r.reduced (q + 4.0f, q + line + 6.0f).contains (p)) continue;
                g.setColour (hudC.withAlpha (0.9f));
                for (float sx : { -1.0f, 1.0f }) for (float sy : { -1.0f, 1.0f }) { g.fillRect (Rectangle<float>::leftTopRightBottom (juce::jmin (p.x + sx * q, p.x + sx * q * 0.45f), p.y + sy * q - 0.6f, juce::jmax (p.x + sx * q, p.x + sx * q * 0.45f), p.y + sy * q + 0.6f)); g.fillRect (Rectangle<float>::leftTopRightBottom (p.x + sx * q - 0.6f, juce::jmin (p.y + sy * q, p.y + sy * q * 0.45f), p.x + sx * q + 0.6f, juce::jmax (p.y + sy * q, p.y + sy * q * 0.45f))); }
                const auto name = "V" + juce::String (followed[(size_t) k].id).paddedLeft ('0', 2);
                const auto row = Rectangle<float> (90.0f, tiny.getHeight()).withPosition (p.x + q + 4.0f, p.y - q);
                if (! (r.getWidth() > 280.0f && row.getRight() < r.getRight() - 4.0f && ! row.intersects (close))) continue;
                // (how strong each name is, kept by the car's number: which car comes first changes as they drive on)
                auto* mine = &st.carNames[0];
                bool known = false;
                for (auto& e : st.carNames) if (e.first == followed[(size_t) k].id) { mine = &e; known = true; }
                if (! known)
                {
                    for (auto& e : st.carNames) if (std::none_of (followed.begin(), followed.begin() + numFollowed, [&] (auto& f_) { return f_.id == e.first; })) mine = &e;
                    *mine = { followed[(size_t) k].id, 0.0f };
                }
                mine->second = smooth (mine->second, row.expanded (4.0f).intersects (lockBox) || row.expanded (4.0f).intersects (lockText) ? 0.0f : 1.0f, st.dt, 160.0f);
                if (mine->second > 0.03f)
                    sceneText (g, { name + " " + juce::String (followed[(size_t) k].kmh) + "KM/H", name }, row, tiny, hudC.withMultipliedAlpha (mine->second), juce::Justification::centredLeft,
                               juce::Colours::black.withAlpha (0.45f * mine->second));
            }
        }
        {
            // telemetry in the corners, on dark plates: the picture under it is as bright as the text
            const auto info = r.reduced (9.0f, 7.0f);
            const float fh = font.getHeight() * 1.15f;
            const auto top = info.withHeight (fh), foot = info.withTop (info.getBottom() - fh);
            const auto under = juce::Colours::black.withAlpha (0.55f);
            const auto white = juce::Colours::white.withAlpha (0.95f);
            const auto alt = juce::String (1200 + juce::roundToInt (in.low * 300.0f)) + " FT";
            const float half = info.getWidth() * 0.5f - 8.0f;
            sceneText (g, { "IR  IRONBOW", "IR" }, top.withWidth (half), font, white, juce::Justification::centredLeft, under);
            sceneText (g, { "ALT " + alt, alt }, top.withLeft (top.getRight() - half), font, white, juce::Justification::centredRight, under);
            sceneText (g, { "HDG " + juce::String (juce::roundToInt (std::fmod (st.spin * 57.3f + 360.0f, 360.0f))).paddedLeft ('0', 3) },
                       foot.withWidth (half), font, white, juce::Justification::centredLeft, under);
            sceneText (g, { "ZOOM x" + juce::String (4.0f * (1.0f + 0.06f * in.beat), 1) }, foot.withLeft (foot.getRight() - half), font, white, juce::Justification::centredRight, under);
        }
    }

    //==========================================================================
    //  OP ART (Signal): a gallery of five works in black and white that take turns, each another way to see the sound:
    //  stripes over which three balls roll (bass, middle, highs); a wall of spheres that swell like the bars of an
    //  equaliser; a chequered tunnel whose wall is the spectrum; two families of circles in each other's way; a floor
    //  and a ceiling without an end, waving with the sound.  Colour only where the music puts it.
    //  Every work is two numbers per place, u and v: a point is ink where the whole parts of both add up to an even
    //  number.  They are worked out every few points and run straight between those.
    //==========================================================================
    struct OpWork
    {
        enum Name { balls, wall, tunnel, circles, floor, count };
        int act; Rectangle<float> r; const State& st; const Input& in;
        float W, H, S, t;
        struct Ball { Point<float> at; float R, push; };
        std::array<Ball, 3> ball {};
        int cols = 12, rows = 8;                        // the wall
        Point<float> eye;                               // the tunnel's end
        Point<float> pair[2];                           // the two centres
        float dense = 1.0f;

        OpWork (int a, Rectangle<float> area, const State& s, const Input& i) : act (a), r (area), st (s), in (i), W (area.getWidth()), H (area.getHeight()), S (juce::jmin (W, H)), t (draw::animClock (i.seconds))
        {
            const float strip = W / juce::jmax (1.0f, H);
            for (int k = 0; k < 3; ++k)
            {
                const float e = s.opBall[(size_t) k], w = t * (0.21f + 0.07f * (float) k) + 2.1f * (float) k + s.opTurn * 0.5f;
                ball[(size_t) k] = { { r.getCentreX() + W * (0.40f * std::sin (w) + 0.05f * std::sin (w * 2.7f)), r.getCentreY() + H * (strip > 2.4f ? 0.10f : 0.29f) * std::sin (w * 1.37f + 1.7f * (float) k) }, S * ((strip > 2.4f ? 0.30f : 0.19f) - 0.030f * (float) k + 0.13f * e), 0.35f + 0.42f * e };
            }
            cols = strip > 2.4f ? 24 : (strip < 0.8f ? 8 : 12);
            rows = juce::jlimit (3, 18, juce::roundToInt (H / (W / (float) cols)));
            eye = { r.getCentreX() + W * 0.10f * std::sin (t * 0.31f), r.getCentreY() + H * 0.10f * std::sin (t * 0.43f + 1.0f) };
            const float apart = S * (0.10f + 0.16f * s.opBall[0]);
            for (int k = 0; k < 2; ++k) { const float w = t * 0.35f + s.opTurn + pi * (float) k; pair[k] = r.getCentre() + Point<float> (std::cos (w) * apart * juce::jmin (3.0f, juce::jmax (1.0f, strip * 0.8f)), std::sin (w) * apart * 0.8f); }
            dense = juce::jmax (9.0f, S / 26.0f);        // how wide a stripe is
        }

        float band (float x01) const                    // 0..1 across the spectrum
        {
            const float p = juce::jlimit (0.0f, 22.999f, x01 * 23.0f); const auto k = (size_t) p;
            return st.opBands[k] + (st.opBands[k + 1] - st.opBands[k]) * (p - (float) k);
        }
        /** How far the sphere of the wall's field (column, row from the foot) has swollen. */
        float swollen (int c, int up) const
        {
            float v = 0.0f; const int each = 24 / cols;
            for (int k = 0; k < each; ++k) v = juce::jmax (v, st.opBands[(size_t) juce::jlimit (0, 23, c * each + k)]);
            return juce::jlimit (0.0f, 1.0f, v * 1.06f * (float) rows - (float) up);
        }

        void at (float x, float y, float& u, float& v) const
        {
            switch (act)
            {
                case balls:
                {
                    float px = x, py = y;
                    for (size_t i = 3; i-- > 0;)                // (one glass before the other: each bends what the one in front lets through)
                    {
                        const auto& b = ball[i];
                        const float dx = px - b.at.x, dy = py - b.at.y, d = (dx * dx + dy * dy) / (b.R * b.R);
                        if (d >= 1.0f) continue;
                        const float k = b.push * (1.0f - d) * (1.0f - d * 0.35f);        // a magnifier with a round edge
                        px -= dx * k; py -= dy * k;
                    }
                    const float w = (px - r.getX()) / W;
                    u = (py - r.getY()) / dense + (0.9f + 1.1f * st.opBall[1]) * std::sin (w * 6.5f * juce::jmax (1.0f, W / H * 0.45f) + st.opPhase) + 0.55f * std::sin (w * 15.0f - st.opPhase * 0.7f);
                    v = 0.5f;
                    break;
                }
                case wall:
                {
                    const float cw = W / (float) cols, ch = H / (float) rows;
                    const float fx = (x - r.getX()) / cw, fy = (y - r.getY()) / ch;
                    const int c = juce::jlimit (0, cols - 1, (int) fx), w = juce::jlimit (0, rows - 1, (int) fy);
                    float dx = fx - (float) c - 0.5f, dy = fy - (float) w - 0.5f;
                    const float d = (dx * dx + dy * dy) / (0.49f * 0.49f), big = swollen (c, rows - 1 - w);
                    if (d < 1.0f) { const float k = 0.74f * big * (1.0f - d); dx -= dx * k; dy -= dy * k; }
                    const float per = 3.0f;
                    u = ((float) c + 0.5f + dx) * per; v = ((float) w + 0.5f + dy) * per;
                    break;
                }
                case tunnel:
                {
                    const float dx = x - eye.x, dy = y - eye.y, a = std::atan2 (dy, dx) / (2.0f * pi) + 0.5f;       // 0..1 round
                    const float far = std::abs (a * 2.0f - 1.0f);                                                    // (the same on both sides: no seam)
                    const float d = std::sqrt (dx * dx + dy * dy) / (S * 0.5f) * (1.0f + 0.42f * band (far)) + 1.0e-3f;
                    u = 3.6f * std::log (d) - st.opPhase * 1.6f;
                    v = a * 24.0f + 1.1f * std::log (d) + st.opTurn * 1.3f;
                    break;
                }
                case circles:
                {
                    const float step = dense * 0.92f;
                    u = (pair[0] - Point<float> (x, y)).getDistanceFromOrigin() / step - st.opPhase * 0.8f;
                    v = (pair[1] - Point<float> (x, y)).getDistanceFromOrigin() / step - st.opPhase * 0.8f;
                    break;
                }
                default:
                {
                    // a floor and a ceiling towards one horizon; the sound's last wave runs along it
                    const float w = (x - r.getX()) / W, mid = r.getCentreY() + H * (0.07f * std::sin (w * 5.0f + st.opPhase * 0.6f) * (0.35f + st.opBall[0]) + 0.03f * std::sin (w * 11.0f - st.opPhase) * st.opBall[1]);
                    const float away = juce::jmax (0.02f, std::abs (y - mid) / (H * 0.5f)), z = 0.62f / away;
                    u = (x - r.getCentreX() - W * 0.12f * std::sin (t * 0.23f)) / (S * 0.5f) * z * 1.55f;
                    v = 1.9f * z + st.opPhase * 1.4f + (y < mid ? 1.0f : 0.0f);
                    break;
                }
            }
        }

        /** Where a row is not plain ink: calls paint (from, to, colour) in scene units; colours 1..3 of the palette. */
        template <typename Paint> void colours (float y, Paint&& paint) const
        {
            auto disc = [&] (Point<float> c, float R, int colour) { const float dy = y - c.y, q = R * R - dy * dy; if (q > 0.0f) { const float w = std::sqrt (q); paint (c.x - w, c.x + w, colour); } };
            if (act == balls) for (int k = 0; k < 3; ++k) disc (ball[(size_t) k].at, ball[(size_t) k].R, k + 1);
            else if (act == wall)
            {
                const float cw = W / (float) cols, ch = H / (float) rows;
                const int up = rows - 1 - juce::jlimit (0, rows - 1, (int) ((y - r.getY()) / ch));
                const float share = (float) up / (float) rows, cy = r.getY() + ch * ((float) (rows - 1 - up) + 0.5f);
                if (share < 0.45f) return;
                for (int c = 0; c < cols; ++c)
                    if (const float s = swollen (c, up); s > 0.10f)
                    {
                        const float dy = (y - cy) / (ch * 0.49f), q = 1.0f - dy * dy;
                        if (q <= 0.0f) continue;
                        const float w = std::sqrt (q) * cw * 0.49f, x = r.getX() + cw * ((float) c + 0.5f);
                        paint (x - w, x + w, share > 0.70f ? 3 : 1);
                    }
            }
            else if (act == tunnel || act == circles)
                for (float w : st.opWaves)
                {
                    if (w > 1.6f) continue;
                    // each beat a ring of colour, outwards
                    const auto c = act == tunnel ? eye : (pair[0] + pair[1]) * 0.5f;
                    const float out_ = S * (0.10f + 1.15f * w * w), in_ = out_ * 0.78f, dy = y - c.y, qo = out_ * out_ - dy * dy, qi = in_ * in_ - dy * dy;
                    if (qo <= 0.0f) continue;
                    const float wo = std::sqrt (qo), wi = qi > 0.0f ? std::sqrt (qi) : 0.0f;
                    if (wi > 0.0f) { paint (c.x - wo, c.x - wi, 1); paint (c.x + wi, c.x + wo, 1); } else paint (c.x - wo, c.x + wo, 1);
                }
        }
    };

    void paintOpArt (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        auto ink = t[Role::label], paper = t[Role::screen];
        if (std::abs (ink.getPerceivedBrightness() - paper.getPerceivedBrightness()) < 0.5f)
        {
            ink = juce::Colours::white;
            paper = juce::Colours::black;
        }
        if (bg) ink = ink.interpolatedWith (paper, 0.62f);     // behind the panels: the same works, softer

        // motion: a slow drift in silence, livelier with the music
        const float lvl = in.silent ? 0.0f : in.level, dt = st.dt;
        st.opPhase = std::fmod (st.opPhase + dt * (0.25f + 1.9f * lvl), 400.0f * pi);
        st.opTurn = std::fmod (st.opTurn + dt * (0.05f + 0.55f * (in.silent ? 0.0f : in.mid)), 400.0f * pi);
        const float loud[] = { in.low, in.mid, in.high };
        for (size_t k = 0; k < 3; ++k) st.opBall[k] = smooth (st.opBall[k], in.silent ? 0.0f : loud[k], dt, loud[k] > st.opBall[k] ? 50.0f : 240.0f);
        for (size_t b = 0; b < 24; ++b) st.opBands[b] = smooth (st.opBands[b], in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.bands[b]), dt, in.bands[b] > st.opBands[b] ? 35.0f : 200.0f);
        const bool hit = ! in.silent && in.beat > 0.7f && st.opWasBeat <= 0.7f;
        st.opWasBeat = in.beat;
        for (auto& w : st.opWaves) w += dt * 0.95f;
        if (hit) *std::max_element (st.opWaves.begin(), st.opWaves.end()) = 0.0f;
        // the next work: on a beat, once this one has been seen for a while
        if (st.opSince <= 0.0 || in.seconds < st.opSince) st.opSince = in.seconds;
        const double seen = in.seconds - st.opSince;
        if (st.opNext < 0 && ((hit && seen > 13.0) || seen > 32.0))
        {
            st.opNext = (st.opAct + 1 + st.rng.nextInt (OpWork::count - 2)) % OpWork::count;
            st.opWipe = 0.0f;
        }
        if (st.opNext >= 0)
        {
            st.opWipe += dt * (0.27f + 0.35f * (in.silent ? 0.0f : in.beat));          // (some three seconds, on with every beat)
            if (st.opWipe >= 1.0f) { st.opAct = st.opNext; st.opNext = -1; st.opSince = in.seconds; }
        }

        // at the pixels it is shown at
        const auto key = Baked::keyFor (st, r);
        const int w = juce::jmax (1, (int) key.getWidth()), h = juce::jmax (1, (int) key.getHeight());
        if (st.layer.getWidth() != w || st.layer.getHeight() != h || st.layer.getFormat() != juce::Image::RGB) st.layer = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        const float sx = r.getWidth() / (float) w, sy = r.getHeight() / (float) h;
        // an overload: a moment in negative, and then none for a while (as often as a hard limiter is hit it would be a strobe light)
        if (in.clip && (in.seconds - st.lastClip > 2.5 || in.seconds < st.lastClip)) st.lastClip = in.seconds;
        const bool invert = in.seconds >= st.lastClip && in.seconds - st.lastClip < 0.16;

        // ink of four colours, by how much of a point it covers
        // (while one work turns into the next, the old one's colours go first, and the new one's come last)
        const float grown = st.opNext < 0 ? 0.0f : st.opWipe * st.opWipe * (3.0f - 2.0f * st.opWipe), fresh = std::abs (1.0f - 2.0f * grown);
        // (bass, middle, highs; where the theme has one colour for the first and the last, the highs are its paler shade)
        const auto highC = t[Role::meterHigh], bassC = t[Role::accent].getSaturation() > 0.15f ? t[Role::accent] : highC;      // (a colour: where the theme's accent is none, that of what is loud)
        const Colour tints[] = { ink, bassC, t[Role::beamAlt], bassC == highC ? highC.interpolatedWith (juce::Colours::white, 0.5f) : highC };
        const float strength[] = { 0.0f, (0.15f + 0.85f * st.opBall[0]) * fresh, (0.15f + 0.85f * st.opBall[1]) * fresh, (0.15f + 0.85f * st.opBall[2]) * fresh };
        std::array<std::array<juce::PixelRGB, 256>, 4> look;
        for (size_t k = 0; k < 4; ++k)
        {
            const auto c = k == 0 ? ink : ink.interpolatedWith (tints[k], juce::jmin (1.0f, strength[k] * 1.25f) * (bg ? 0.5f : 1.0f));
            for (int i = 0; i < 256; ++i) look[k][(size_t) i].set (paper.interpolatedWith (c, (float) (invert ? 255 - i : i) / 255.0f).getPixelARGB());
        }

        // one work, one row at a time: u, v and how fast they change, between the corners of a grid
        struct Layer { OpWork work; int cell; std::vector<float> top, foot; int row = -9; std::vector<float> u, v, ku, kv, cover, field, slope; };
        auto columns = [w] (const Layer& L) { return (w + L.cell - 1) / L.cell + 1; };
        auto corners = [&] (Layer& L, int gyRow, std::vector<float>& into)
        {
            const int gx = columns (L);
            into.resize ((size_t) gx * 2);
            const float y = r.getY() + (float) (gyRow * L.cell) * sy;
            for (int i = 0; i < gx; ++i) L.work.at (r.getX() + (float) (i * L.cell) * sx, y, into[(size_t) i * 2], into[(size_t) i * 2 + 1]);
        };
        std::array<int, 4> lit { -1, -1, -1, -1 };              // the floor's rows that a beat has coloured
        for (size_t k = 0; k < 4; ++k) if (st.opWaves[k] < 1.0f) lit[k] = (int) std::floor (1.9f * 0.62f / juce::jmax (0.05f, st.opWaves[k] * st.opWaves[k] * 1.1f) + st.opPhase * 1.4f);
        auto rowOf = [&] (Layer& L, int y, bool raw, bool covers)
        {
            const int cell = L.cell, gx = columns (L), gyRow = y / cell;
            if (L.row != gyRow)
            {
                if (L.row == gyRow - 1) std::swap (L.top, L.foot); else corners (L, gyRow, L.top);
                corners (L, gyRow + 1, L.foot);
                L.row = gyRow;
            }
            const size_t wide = (size_t) (gx * cell);
            for (auto* a : { &L.u, &L.v, &L.ku, &L.kv, &L.cover, &L.field, &L.slope }) a->resize (wide);
            const float fy = ((float) (y % cell) + 0.5f) / (float) cell, each = 1.0f / (float) cell;
            for (int i = 0; i + 1 < gx; ++i)
            {
                const auto* a = &L.top[(size_t) i * 2]; const auto* b = &L.foot[(size_t) i * 2];
                const float u0 = a[0] + (b[0] - a[0]) * fy, u1 = a[2] + (b[2] - a[2]) * fy;
                float v0 = a[1] + (b[1] - a[1]) * fy, v1 = a[3] + (b[3] - a[3]) * fy, dvy = (b[1] - a[1]) * each;
                if (L.work.act == OpWork::tunnel && (std::abs (a[1] - a[3]) > 12.0f || std::abs (a[1] - b[1]) > 12.0f || std::abs (a[1] - b[3]) > 12.0f))
                {
                    // (once round: 24 fields, an even number, so that nothing shows where the count begins again)
                    auto near_ = [&] (float q) { return q - 24.0f * std::round ((q - a[1]) / 24.0f); };
                    const float b1 = near_ (b[1]), a3 = near_ (a[3]), b3 = near_ (b[3]);
                    v0 = a[1] + (b1 - a[1]) * fy; v1 = a3 + (b3 - a3) * fy; dvy = (b1 - a[1]) * each;
                }
                const float du = (u1 - u0) * each, dv = (v1 - v0) * each, duy = (b[0] - a[0]) * each;
                const float ku = juce::jmin (64.0f, 2.0f / (std::sqrt (du * du + duy * duy) + 1.0e-4f)), kv = juce::jmin (64.0f, 2.0f / (std::sqrt (dv * dv + dvy * dvy) + 1.0e-4f));
                const size_t at = (size_t) (i * cell);
                for (int x = 0; x < cell; ++x)
                {
                    const float k = (float) x + 0.5f;
                    L.u[at + (size_t) x] = u0 + du * k; L.v[at + (size_t) x] = v0 + dv * k;
                    L.ku[at + (size_t) x] = ku; L.kv[at + (size_t) x] = kv;
                }
            }
            // how far to the nearest edge, in points: the ink's share.  (Plain steps on whole rows: the compiler takes four at a time)
            const float* const u = L.u.data(); const float* const v = L.v.data(); const float* const ku = L.ku.data(); const float* const kv = L.kv.data();
            float* const out = L.cover.data();
            constexpr float big = 32768.0f;
            const bool horizon = L.work.act == OpWork::floor;             // far away it gets dark, not grey
            const float level = st.opPhase * 1.4f + 9.0f;
            auto farAt = [&] (int x)
            {
                const float least = 0.5f * (ku[x] + kv[x] - std::abs (ku[x] - kv[x])), a = (v[x] - level) * 0.15f, b = 1.45f - 0.28f * least;
                const float most = 0.5f * (a + b + std::abs (a - b));
                return 0.5f * (std::abs (most) - std::abs (most - 1.0f)) + 0.5f;         // (held between 0 and 1)
            };
            if (raw)
            {
                // for the change from one work to the next: not ink or paper yet, but how deep in the one or the other a point lies
                // (1 .. -1), and how fast that changes there
                float* const field = L.field.data(); float* const slope = L.slope.data();
                for (int x = 0; x < w; ++x)
                {
                    const float un = u[x] + (big + 0.5f), vn = v[x] + (big + 0.5f);
                    const int n = (int) un - (int) big, m = (int) vn - (int) big;
                    const float a = 2.0f * (u[x] - (float) n), b = 2.0f * (v[x] - (float) m);
                    field[x] = a * b * (float) (1 - 2 * ((n + m) & 1));
                    slope[x] = std::abs (b) * 4.0f / ku[x] + std::abs (a) * 4.0f / kv[x];
                }
                if (horizon) for (int x = 0; x < w; ++x) { const float far = farAt (x); field[x] = field[x] * (1.0f - far) - far; slope[x] = slope[x] * (1.0f - far) + 0.4f * far; }
            }
            if (! covers) return;
            for (int x = 0; x < w; ++x)
            {
                const float un = u[x] + (big + 0.5f), vn = v[x] + (big + 0.5f);
                const int n = (int) un - (int) big, m = (int) vn - (int) big;
                const float a = (u[x] - (float) n) * ku[x], b = (v[x] - (float) m) * kv[x];
                // (held between -1 and 1 without a comparison: with one the loop goes point by point)
                out[x] = 0.25f * (std::abs (a + 1.0f) - std::abs (a - 1.0f)) * (std::abs (b + 1.0f) - std::abs (b - 1.0f)) * (float) (1 - 2 * ((n + m) & 1));
            }
            if (horizon) for (int x = 0; x < w; ++x) { const float far = farAt (x); out[x] = out[x] * (1.0f - far) - far; }
        };
        std::vector<Layer> layers;
        auto layerOf = [&] (int act) { Layer L { OpWork (act, r, st, in), act == OpWork::wall ? 4 : 6, {}, {}, -9, {}, {}, {}, {}, {}, {}, {} }; return L; };
        layers.push_back (layerOf (st.opAct));
        if (st.opNext >= 0) layers.push_back (layerOf (st.opNext));
        const bool changing = layers.size() > 1;
        const size_t coloured = grown > 0.5f ? 1 : 0;                  // whose colours are on
        const float itself = 1.0f - juce::jmin (1.0f, 0.5f * (1.0f - fresh) / 0.14f);     // (1 at either end of a change, 0 from 14 % on)
        std::vector<uint8_t> tint ((size_t) w);
        {
            juce::Image::BitmapData px (st.layer, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
            {
                const float ys = r.getY() + ((float) y + 0.5f) * sy;
                for (size_t k = 0; k < layers.size(); ++k) rowOf (layers[k], y, changing, ! changing || (k == coloured && itself > 0.0f));
                auto& shown = layers[coloured];
                if (changing)
                {
                    // one work turns into the other: where the two together say ink there is ink.  The fields run into one another
                    // and part again as the others - no edge goes over the picture, no picture is laid over another.  Close to
                    // either end it is more and more that work itself: a change begins and ends without a jump
                    const float* const a = layers[0].field.data(); const float* const b = layers[1].field.data(); const float* const sa = layers[0].slope.data(); const float* const sb = layers[1].slope.data();
                    float* const out = shown.cover.data();
                    const float other = 1.0f - itself;
                    for (int x = 0; x < w; ++x)
                    {
                        const float both = a[x] * (1.0f - grown) + b[x] * grown, steep = 0.5f * (sa[x] * (1.0f - grown) + sb[x] * grown) + 0.004f, k = both / steep;
                        out[x] = out[x] * itself + 0.5f * other * (std::abs (k + 1.0f) - std::abs (k - 1.0f));
                    }
                }
                std::fill (tint.begin(), tint.end(), (uint8_t) 0);
                shown.work.colours (ys, [&] (float x0, float x1, int c)
                {
                    const int i0 = juce::jlimit (0, w, juce::roundToInt ((x0 - r.getX()) / sx)), i1 = juce::jlimit (0, w, juce::roundToInt ((x1 - r.getX()) / sx));
                    for (int i = i0; i < i1; ++i) tint[(size_t) i] = (uint8_t) c;
                });
                if (shown.work.act == OpWork::floor && lit != std::array<int, 4> { -1, -1, -1, -1 })
                {
                    const float* const v = shown.v.data();
                    uint8_t* const to = tint.data();
                    for (int x = 0; x < w; ++x) { const int row = (int) (v[x] + 1.0f) - 1; to[x] = (uint8_t) ((row == lit[0]) | (row == lit[1]) | (row == lit[2]) | (row == lit[3])); }
                }
                const auto* cover = shown.cover.data();
                auto* line = px.getLinePointer (y);
                for (int x = 0; x < w; ++x)
                    *reinterpret_cast<juce::PixelRGB*> (line + x * px.pixelStride) = look[tint[(size_t) x]][(size_t) (127.5f + 127.4f * cover[x])];
            }
        }
        showOpaque (g, st, st.layer, r, key);
    }

    //==========================================================================
    //  20  BROADCAST SCOPES (Signal): a calm studio monitor wall - an audio
    //  vectorscope with its targets, a waveform monitor with its scale, a thin
    //  strip of bars, the running timecode and the ON AIR light
    //==========================================================================
    void paintBroadcast (juce::Graphics& g, Rectangle<float> r, const Theme& t, const Input& in, State& st, bool bg)
    {
        const auto ink = t[Role::label], beam = t[Role::beam], alt = t[Role::beamAlt];
        g.setColour (t[Role::screen]);
        g.fillRect (r);
        auto area = r.reduced (juce::jmin (r.getWidth(), r.getHeight()) * 0.04f);
        // the strip of bars along the top, glowing gently with the bands
        {
            auto strip = area.removeFromTop (juce::jmax (4.0f, area.getHeight() * 0.035f));
            const Colour bars[] = { Colour (0xffc0c0c0), Colour (0xffc0c000), Colour (0xff00c0c0), Colour (0xff00c000), Colour (0xffc000c0), Colour (0xffc00000), Colour (0xff0000c0) };
            for (int b = 0; b < 7; ++b)
            {
                const float lvl = in.bands[(size_t) (b * 3 + 1)];
                g.setColour (bars[b].withMultipliedBrightness (0.35f + 0.65f * lvl));
                g.fillRect (strip.getX() + strip.getWidth() * (float) b / 7.0f, strip.getY(), strip.getWidth() / 7.0f + 1.0f, strip.getHeight());
            }
            area.removeFromTop (area.getHeight() * 0.03f);
        }
        auto footer = area.removeFromBottom (juce::jmax (14.0f, area.getHeight() * 0.09f));
        const bool tall = area.getHeight() > area.getWidth() * 1.1f;
        auto vecArea = tall ? area.removeFromTop (area.getHeight() * 0.5f) : area.removeFromLeft (area.getWidth() * 0.45f);
        auto wfmArea = area.reduced (tall ? 0.0f : 6.0f, tall ? 6.0f : 0.0f);

        // vectorscope
        {
            const float R = juce::jmin (vecArea.getWidth(), vecArea.getHeight()) * 0.46f;
            const auto c = vecArea.getCentre();
            g.setColour (ink.withAlpha (0.25f));
            g.drawEllipse (Rectangle<float> (R * 2.0f, R * 2.0f).withCentre (c), 1.0f);
            g.drawEllipse (Rectangle<float> (R * 1.5f, R * 1.5f).withCentre (c), 0.6f);
            g.drawLine (c.x - R, c.y, c.x + R, c.y, 0.6f);
            g.drawLine (c.x, c.y - R, c.x, c.y + R, 0.6f);
            const std::pair<float, const char*> targets[] = { { 103.0f, "R" }, { 61.0f, "MG" }, { 347.0f, "B" }, { 283.0f, "CY" }, { 241.0f, "G" }, { 167.0f, "YL" } };
            g.setFont (mono (juce::jmax (7.0f, R * 0.08f)));
            for (auto& [deg, name] : targets)
            {
                const float a = deg / 180.0f * pi;
                const auto p = c + Point<float> (std::cos (a), -std::sin (a)) * (R * 0.75f);
                g.setColour (ink.withAlpha (0.45f));
                g.drawRect (Rectangle<float> (R * 0.1f, R * 0.1f).withCentre (p), 1.0f);
                g.drawText (name, Rectangle<float> (R * 0.24f, R * 0.1f).withCentre (p * 1.0f + (p - c) * 0.22f), juce::Justification::centred, false);
            }
            // skin-tone line, for the look of it
            g.setColour (ink.withAlpha (0.18f));
            g.drawLine ({ c, c + Point<float> (std::cos (123.0f / 180.0f * pi), -std::sin (123.0f / 180.0f * pi)) * R }, 0.8f);
            // the stereo signal as dots (M up, S across)
            for (size_t i = 0; i < in.left.size(); ++i)
            {
                const float l = in.left[i], rr = in.right[i];
                const auto p = c + Point<float> ((rr - l) * 0.5f, -(l + rr) * 0.5f) * R;
                g.setColour (beam.withAlpha (0.65f));
                g.fillRect (p.x - 0.9f, p.y - 0.9f, 1.8f, 1.8f);
            }
        }
        // waveform monitor
        {
            const auto plot = wfmArea.reduced (0.0f, 6.0f).withTrimmedLeft (28.0f);
            g.setFont (mono (juce::jmax (7.0f, plot.getHeight() * 0.05f)));
            for (int k = 0; k <= 4; ++k)
            {
                const float y = plot.getBottom() - plot.getHeight() * (float) k / 4.0f;
                g.setColour (ink.withAlpha (k == 0 || k == 4 ? 0.35f : 0.18f));
                g.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
                g.setColour (ink.withAlpha (0.5f));
                g.drawText (juce::String (k * 25), Rectangle<float> (26.0f, 10.0f).withCentre ({ plot.getX() - 15.0f, y }), juce::Justification::centredRight, false);
            }
            Path w;
            for (size_t k = 0; k < in.wave.size(); ++k)
            {
                const float x = plot.getX() + plot.getWidth() * (float) k / (float) (in.wave.size() - 1);
                const float y = plot.getCentreY() - in.wave[k] * plot.getHeight() * 0.42f;
                if (k == 0) w.startNewSubPath (x, y); else w.lineTo (x, y);
            }
            g.setColour (alt.withAlpha (0.25f));
            g.strokePath (w, juce::PathStrokeType (4.0f));
            g.setColour (alt);
            g.strokePath (w, juce::PathStrokeType (1.3f));
        }
        if (bg) return;
        // timecode, ON AIR, two thin level bars
        {
            const double secs = in.seconds;
            const int hh = (int) (secs / 3600.0) % 24, mm = (int) (secs / 60.0) % 60, ss2 = (int) secs % 60, ff = (int) ((secs - std::floor (secs)) * 25.0);
            const auto tc = juce::String::formatted ("%02d:%02d:%02d:%02d", hh, mm, ss2, ff);
            const auto tcFont = mono (juce::jmax (7.0f, juce::jmin (footer.getHeight() * 0.7f, footer.getWidth() * 0.09f)), true);
            const bool onAir = ! in.silent;
            auto tally = footer.removeFromRight (juce::jmin (footer.getWidth() * 0.3f, 76.0f)).reduced (0.0f, 1.0f);
            g.setColour (onAir ? Colour (0xffd8231c) : Colour (0xff3a1513));
            g.fillRoundedRectangle (tally, 3.0f);
            g.setColour (onAir ? juce::Colours::white : Colour (0xff6a4040));
            g.setFont (labelFont (juce::jmax (7.0f, tally.getHeight() * 0.55f)));
            g.drawFittedText ("ON AIR", tally.toNearestInt(), juce::Justification::centred, 1, 0.6f);
            auto meters = footer.removeFromRight (juce::jmin (footer.getWidth() * 0.25f, 60.0f)).reduced (6.0f, footer.getHeight() * 0.2f);
            if (footer.getWidth() < textWidth (tcFont, tc) + 6.0f)          // narrow: the timecode gets the meters' room
            {
                footer = footer.withRight (footer.getRight() + meters.getWidth() + 12.0f);
                meters = {};
            }
            for (int k = 0; k < (meters.isEmpty() ? 0 : 2); ++k)
            {
                const auto bar = meters.withHeight (meters.getHeight() * 0.4f).translated (0.0f, (float) k * meters.getHeight() * 0.6f);
                g.setColour (ink.withAlpha (0.15f));
                g.fillRect (bar);
                const float v = juce::jlimit (0.0f, 1.0f, in.level * (k == 0 ? 1.0f - 0.2f * juce::jmax (0.0f, in.balance) : 1.0f + 0.2f * juce::jmin (0.0f, in.balance)));
                g.setColour (v > 0.9f ? t[Role::bad] : beam);
                g.fillRect (bar.withWidth (bar.getWidth() * v));
            }
            g.setFont (tcFont);
            g.setColour (ink);
            g.drawFittedText (tc, footer.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
        }
        juce::ignoreUnused (st);
    }


} // namespace

//==============================================================================
//  THE WORLDS BY THE GRAPHICS CARD: what each scene tells the card about itself
//==============================================================================
namespace
{
    /** The 24 bands, where every world expects them. */
    void bandsFrame (gpu::Frame& f, const Input& in)
    {
        for (size_t i = 0; i < in.bands.size(); ++i) f.numbers[40 + i / 4][i % 4] = in.bands[i];
    }

    /** Night Drive (GpuRoadShaders.h, GpuCabin.h). */
    void roadFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const auto lens = roadLens (r, false);
        const float H = r.getHeight();
        const float centreX = (lens.cx - r.getX()) / H, horizon = (lens.horizon - r.getY()) / H;
        const float level = in.silent ? 0.0f : in.level;
        f.world = gpu::World::road;
        f.vanish = { centreX * H / juce::jmax (1.0f, r.getWidth()), horizon };
        f.smear = st.speed / 90.0f;
        f.set (1, centreX, horizon, lens.f / H, horizon + 0.3f);
        // (every distance along the road repeats within 10920 m: 42, 12, 8, 6, 4 and 520)
        f.set (2, st.camX, leanIn (r, st), std::fmod (st.travelled, 10920.0f), st.speed);
        f.set (3, f.seconds, level);
        f.set (4, level, in.low, in.high, in.beat);
        f.light (5, t[Role::beam]);
        f.light (6, t[Role::accent]);
        bandsFrame (f, in);
        // the moon stands where the tall view always had it; in a wide one, over the right-hand side
        const float moonSize = lens.tallView ? r.getWidth() * 0.075f / lens.f : 0.036f;
        const auto moon = lens.tallView ? juce::Point<float> ((r.getX() + r.getWidth() * 0.7f - lens.cx) / lens.f, (lens.horizon - r.getY()) * 0.78f / lens.f)
                                        : juce::Point<float> (0.42f, 0.25f);
        f.set (7, moon.x, moon.y, moonSize);
        // the inside of the car (uCab .. uBonnet, as GpuCabin.h names them)
        {
            auto* cabin = f.numbers.data() + 46;
            const auto cab = cabinOf (r, st);
            const float h = cab.dash.getHeight(), wide = cab.dash.getWidth() / h;
            auto X = [&] (float x) { return (x - r.getX()) / H; };
            auto Yy = [&] (float y) { return (y - r.getY()) / H; };
            auto x01 = [&] (float x) { return (x - cab.dash.getX()) / h; };
            auto y01 = [&] (float y) { return (y - cab.dash.getY()) / h; };
            const auto dials = (cab.dials[0] + cab.dials[1]) * 0.5f;
            cabin[0] = { X (cab.dash.getX()), Yy (cab.dash.getY()), h / H, wide };
            cabin[1] = { x01 (lens.cx), y01 (lens.horizon), juce::jmax (0.95f, 0.5f * wide), st.steer * 0.9f };
            cabin[2] = { x01 (dials.x), (cab.dials[1].x - cab.dials[0].x) * 0.5f / h, cab.dial / h, cab.beside ? 1.0f : 0.0f };
            cabin[3] = { x01 (cab.radio.getCentreX()), y01 (cab.radio.getCentreY()), cab.radio.getWidth() * 0.5f / h, cab.radio.getHeight() * 0.5f / h };
            cabin[4] = { X (cab.mirror.getCentreX()), Yy (cab.mirror.getCentreY()), cab.mirror.getWidth() * 0.5f / H, cab.mirror.getHeight() * 0.5f / H };
            cabin[5] = { X (cab.hang.x), Yy (cab.hang.y), cab.dieSize / H, 0.05f };
            for (size_t i = 0; i < 2; ++i) cabin[6 + i] = { X (cab.die[i].x), Yy (cab.die[i].y), -cab.dieAngle[i], i == 0 ? -0.5f : 0.55f };
            cabin[8] = { st.rpm, shiftFlash (in, st) ? 1.0f : 0.0f, carBehind (in), in.clip ? 1.0f : 0.0f };
            // the tail lights ahead shine in: where most of that light comes from, and how much
            float side = 0.0f, red = 0.0f;
            for (auto& c : st.cars)
                if (c.z > 1.0f)
                {
                    const float e = (0.18f + 0.82f * juce::jlimit (0.0f, 1.0f, c.brake)) * 14.0f / (c.z * c.z + 14.0f) * juce::jmax (0.0f, 1.0f - std::abs (c.x - st.camX) * 0.11f);
                    side += e * juce::jlimit (-1.2f, 1.2f, (c.x - st.camX) / c.z); red += e;
                }
            side = red > 0.0001f ? side / red : 0.0f;
            const float length = std::sqrt (side * side + 0.0025f + 1.0f);
            cabin[9] = { side / length, 0.05f / length, 1.0f / length, juce::jmin (0.12f, 0.09f * red) };
            for (size_t i = 0; i < 2; ++i)
                if (const auto& vent = cab.vents[i]; ! vent.isEmpty()) { cabin[11][i * 2] = x01 (vent.getCentreX()); cabin[11][i * 2 + 1] = vent.getWidth() * 0.5f / h; }
            if (cab.bonnet) cabin[10] = { X (cab.crown.x), Yy (cab.crown.y), cab.rise / H, 0.0f };
        }
        // the nearest ones, if there are ever more than the card is told about
        std::vector<const State::Car*> order;
        for (auto& c : st.cars) order.push_back (&c);
        std::sort (order.begin(), order.end(), [] (auto* a, auto* b) { return a->z < b->z; });
        const int n = juce::jmin (16, (int) order.size());
        for (int i = 0; i < n; ++i)
        {
            const auto& c = *order[(size_t) i];
            const float seed = 1.0f + (float) (c.seed % 997);
            f.set (8 + i, c.x, c.z, c.brake, isLorry (c) ? -seed : seed);
            f.light (24 + i, carColour (c.seed));
        }
        f.numbers[0][2] = (float) n + 0.5f;
    }

    /** What all the other worlds have in common (GpuWorld.h names them). */
    void commonFrame (gpu::Frame& f, const Theme& t, const Input& in, float centreX, float horizon, float focal, float aspect)
    {
        f.vanish = { centreX / juce::jmax (0.01f, aspect), horizon };
        f.set (1, centreX, horizon, focal, horizon);
        f.set (2, in.silent ? 0.0f : in.level, in.low, in.high, in.beat);
        f.light (4, t[Role::beam]); f.light (5, t[Role::beamAlt]); f.light (6, t[Role::accent]); f.light (7, t[Role::screen]);
        f.light (46, t[Role::meterLow]); f.light (47, t[Role::meterMid]); f.light (48, t[Role::meterHigh]);
        bandsFrame (f, in);
    }

    constexpr int reliefRows = 96;

    /** The heights of the landscape as far as the card sees: the music's rows, and beyond them hills that turn into
        those rows as they come nearer. */
    std::vector<std::array<float, terrainCols>> landscape (const State& st, const TerrainLook& L, const Input& in)
    {
        std::vector<std::array<float, terrainCols>> h ((size_t) reliefRows);
        const int music = juce::jmin ((int) st.rows.size(), reliefRows);
        const float loud = 0.35f + 0.9f * (in.silent ? 0.0f : in.level);
        for (int i = 0; i < reliefRows; ++i)
        {
            const float far = juce::jlimit (0.0f, 1.0f, ((float) i - st.scroll - (float) music + 6.0f) / 5.0f);
            const float z = (float) ((st.rowCount + (juce::uint32) i) % 4096u) * 0.19f;
            const int iz = (int) z;
            const float fz = z - (float) iz, sz = fz * fz * (3.0f - 2.0f * fz);
            for (int c = 0; c < terrainCols; ++c)
            {
                auto& out = h[(size_t) i][(size_t) c];
                if (i < music) out = st.rows[(size_t) i][(size_t) c];
                if (far <= 0.0f) continue;
                const float side = std::abs ((float) c - (float) (terrainCols / 2)) / (float) (terrainCols / 2);
                const float ramp = juce::jlimit (0.0f, 1.0f, (side - L.valley) / 0.18f);
                const int k = c / 3;
                const float fx = (float) (c % 3) / 3.0f;
                auto at = [k, fx] (int row) { return hash (row * 31 + k) * (1.0f - fx) + hash (row * 31 + k + 1) * fx; };
                const float hill = L.heightScale * ramp * loud * (0.4f + 4.2f * std::pow (at (iz) * (1.0f - sz) + at (iz + 1) * sz, 1.6f) + 0.5f * hash ((int) (st.rowCount % 4096u) + i + c * 97));
                out = out * (1.0f - far) + hill * far;
            }
        }
        return h;
    }

    void terrainFrame (gpu::Frame& f, const State& st, const TerrainLook& L)
    {
        f.numbers[0][2] = (float) (terrainCols - 1); f.numbers[0][3] = (float) reliefRows;
        // (the unevenness of the ground repeats within 240)
        f.set (3, f.seconds, (float) (st.rowCount % 240u) + st.scroll, st.terrainSpeed, 0.0f);
        f.set (8, L.halfWidth, terrainZ0 - st.scroll, L.valley, L.camH);
        f.set (9, st.pulses[0], st.pulses[1], st.pulses[2], st.pulses[3]);
        f.smear = st.terrainSpeed / 110.0f;
    }

    /** Hyperdrive (GpuHyperdrive.h). */
    void hyperdriveFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float W = r.getWidth(), H = juce::jmax (1.0f, r.getHeight()), aspect = W / H, small = juce::jmin (W, H) / H;
        const float focal = juce::jmax (0.55f * aspect, 0.42f);
        f.world = gpu::World::hyperdrive;
        commonFrame (f, t, in, aspect * 0.5f, 0.5f, focal, aspect);
        TerrainLook L;
        terrainFrame (f, st, L);
        const float sway = std::sin (f.seconds * 0.31f);
        f.set (10, 0.035f * sway + 0.10f * juce::jlimit (-1.0f, 1.0f, in.balance), 0.5f * std::sin (f.seconds * 0.23f), 0.0f, 0.23f * small / focal);
        f.set (11, (aspect > 0.8f ? 0.28f * aspect : 0.24f * aspect) / focal, 0.30f / focal, 0.075f * small / focal, f.seconds * 0.4f);
        // light flying past, more of it the louder it is
        const float level = f.numbers[2][0];
        auto rises = [] (float from, float to, float v) { const float k = juce::jlimit (0.0f, 1.0f, (v - from) / (to - from)); return k * k * (3.0f - 2.0f * k); };
        for (int i = 0, n = 0; i < 18; ++i)
        {
            const float from = hash (i * 61 + 3) * 0.8f, z = 70.0f - std::fmod (hash (i * 61 + 23) * 70.0f + f.numbers[3][1] * 2.0f, 70.0f);
            const float show = rises (from, from + 0.15f, level) * 2.2f * rises (70.0f, 45.0f, z);
            if (show < 0.004f) continue;
            const float x = (hash (i * 61 + 11) > 0.5f ? 1.0f : -1.0f) * (2.4f + 13.0f * hash (i * 61 + 37)), y = 1.6f + 7.0f * hash (i * 61 + 41) * hash (i * 61 + 43);
            f.set (12 + n++, x - f.numbers[10][1], y - f.numbers[8][3], juce::jmax (0.4f, z), show);
        }
        // the four corners of every square of the ground
        const auto h = landscape (st, L, in);
        f.reliefWidth = terrainCols - 1; f.reliefHeight = reliefRows - 1;
        f.relief.resize ((size_t) (f.reliefWidth * f.reliefHeight));
        for (int i = 0; i < f.reliefHeight; ++i)
            for (int c = 0; c < f.reliefWidth; ++c)
            {
                auto at = [&] (int row, int col) { return gpu::Frame::figure (h[(size_t) row][(size_t) col] / 16.0f); };
                f.relief[(size_t) (i * f.reliefWidth + c)] = { at (i, c), at (i, c + 1), at (i + 1, c), at (i + 1, c + 1) };
            }
    }

    /** Fighter Jet (GpuFighter.h). */
    void fighterFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float W = r.getWidth(), H = juce::jmax (1.0f, r.getHeight()), aspect = W / H;
        const float horizon = fighterHorizon (r, st);
        const auto L = fighterLook (r, t, horizon, 0.0f, false);
        f.world = gpu::World::fighter;
        commonFrame (f, t, in, aspect * 0.5f, horizon, juce::jmax ((L.focalPx > 0.0f ? L.focalPx : 0.55f * W) / H, 0.42f), aspect);
        terrainFrame (f, st, L);
        f.numbers[3][3] = in.clip || in.seconds - st.lastClip < 0.9 ? 1.0f : 0.0f;
        f.set (10, st.roll, 5.0f * st.roll, st.pitch, aspect);
        // the wingman: ahead of us, a little to the side the canyon leaves free, banking with us
        const float bank = st.roll * 1.15f + 0.10f * std::sin (f.seconds * 0.47f), s = f.seconds;
        f.set (11, fighterPanel (r), std::cos (bank), std::sin (bank));
        f.light (12, t[Role::bad]);
        f.set (13, juce::jmin (0.24f * aspect / f.numbers[1][2], 0.40f) * 10.5f + 0.7f * std::sin (s * 0.37f), 0.95f + 0.45f * std::sin (s * 0.53f), 10.0f + 1.6f * std::sin (s * 0.29f) - 1.2f * in.level,
               juce::jlimit (0.0f, 1.0f, 0.12f + 0.75f * in.low + 0.35f * in.beat));
        const auto h = landscape (st, L, in);
        f.reliefWidth = terrainCols; f.reliefHeight = reliefRows;
        f.relief.resize ((size_t) (f.reliefWidth * f.reliefHeight));
        for (int i = 0; i < f.reliefHeight; ++i)
            for (int c = 0; c < f.reliefWidth; ++c)
                f.relief[(size_t) (i * f.reliefWidth + c)] = { gpu::Frame::figure (h[(size_t) i][(size_t) c] / 16.0f), 0, 0, 0 };
    }

    /** OG Towers (GpuTowers.h). */
    void towersFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float H = juce::jmax (1.0f, r.getHeight()), aspect = r.getWidth() / H;
        const auto field = towerField (r, in, st);
        const auto& cam = field.cam;
        f.world = gpu::World::towers;
        commonFrame (f, t, in, aspect * 0.5f, cam.horizon, cam.focal * aspect * 0.5f, aspect);
        f.set (3, f.seconds);
        // the camera: where it is, and which way its right, its up and its front point (Camera::toView, undone)
        f.set (8, cam.eye.x, cam.eye.y, cam.eye.z);
        const r3d::V3 axes[] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        for (int i = 0; i < 3; ++i)
        {
            const auto a = axes[i].rotatedX (cam.pitch).rotatedY (cam.yaw);
            f.set (9 + i, a.x, a.y, a.z);
        }
        // dust that catches the light, rising
        for (int i = 0, n = 0; i < 22; ++i)
        {
            const float rise = std::fmod (hash (i * 61 + 9) + f.seconds * (0.018f + 0.022f * hash (i * 61 + 2)), 1.0f);
            const r3d::V3 p { (hash (i * 61 + 31) - 0.5f) * 17.0f - cam.eye.x, rise * 9.0f - cam.eye.y, (hash (i * 61 + 57) - 0.5f) * 17.0f - cam.eye.z };
            auto along = [&] (int k) { const auto& a = f.numbers[(size_t) (9 + k)]; return p.x * a[0] + p.y * a[1] + p.z * a[2]; };
            const float z = along (2), bright = (0.65f + 0.7f * hash (i * 61 + 5)) * std::sin (rise * juce::MathConstants<float>::pi) * (0.5f + 1.6f * in.high) * std::exp (-z * 0.03f);
            if (z > 0.6f && bright > 0.004f) f.set (13 + n++, along (0) / z, along (1) / z, z, bright);
        }
        // the towers of the scene in the middle of a wider city of low ones
        constexpr int wide = 24;
        const int n = field.n, edge = (wide - n) / 2;
        f.set (12, field.spacing, field.half, (float) wide, (float) n);
        f.reliefWidth = f.reliefHeight = wide;
        f.relief.resize ((size_t) (wide * wide));
        for (int i = 0; i < wide; ++i)
            for (int j = 0; j < wide; ++j)
            {
                const float cx = ((float) i - (float) (wide - 1) * 0.5f) * field.spacing, cz = ((float) j - (float) (wide - 1) * 0.5f) * field.spacing;
                const float dist = towerDistance (cx, cz, n, field.spacing);
                const int a = i - edge, b = j - edge;
                const bool ours = a >= 0 && b >= 0 && a < n && b < n && (int) st.towerH.size() == n * n;
                const float band = in.bands[(size_t) juce::jlimit (0, 23, (int) (dist * 23.0f))];
                const float height = ours ? st.towerH[(size_t) (a * n + b)] * field.heightScale : 0.12f + 0.55f * hash (i * 57 + j) * hash (i * 13 + j * 7) + 0.25f * band;
                f.relief[(size_t) (j * wide + i)] = { gpu::Frame::figure (height / 16.0f), gpu::Frame::figure (ours ? band : 0.35f * band),
                                                       gpu::Frame::figure (dist), gpu::Frame::figure (hash (i * 7 + j * 3 + 1)) };
            }
    }

    void turbineFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const auto L = turbineLook (r, in);
        f.world = gpu::World::turbine;
        commonFrame (f, t, in, L.centre, L.horizon, L.focal, L.aspect);
        f.set (3, f.seconds);
        f.set (8, L.axis.x, L.axis.y, L.axis.z, L.half);
        f.set (9, L.side.x, L.side.y, L.side.z, st.spin);
        f.set (10, L.away, L.high, L.ground, L.lying ? 1.0f : 0.0f);
        const float loud = in.silent ? 0.0f : in.level;
        const float since = (float) (in.seconds - st.lastClip), cough = since < 0.0f || since > 0.7f ? 0.0f : std::sin (std::sqrt (since / 0.7f) * pi);
        f.set (11, (L.lying ? 0.55f + 2.9f * loud : 0.60f + 1.2f * loud) + 0.45f * in.beat, in.silent ? 0.06f : 0.25f + 0.85f * loud + 0.45f * in.beat, juce::jlimit (0.0f, 1.0f, 0.1f + 1.0f * loud + 0.2f * in.beat), cough);
    }

    /** Lab Cream (GpuBlocks.h). */
    void blocksFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float H = juce::jmax (1.0f, r.getHeight()), aspect = r.getWidth() / H;
        const auto L = isoLook (r, false);
        f.world = gpu::World::blocks;
        commonFrame (f, t, in, aspect * 0.5f, 0.5f, 1.0f, aspect);
        f.set (3, f.seconds);
        const auto at = (L.at - r.getPosition()) / H, along = L.along / H, back = L.back / H, up = L.up / H;
        f.set (8, at.x, at.y, along.x, along.y);
        f.set (9, back.x, back.y, up.x, up.y);
        const float cell = juce::jmax (std::abs (along.x), std::abs (along.y));
        f.set (10, (float) L.depth, L.gap, (L.kind == IsoLook::field ? 0.62f : 0.70f) * (1.0f - 0.65f * t[Role::screen].getPerceivedBrightness()), cell);       // (on light paper the haze is light too: less of it, or the older rows are gone)
        // the blocks as they would be measured, a band's width being 1
        const float tall = L.kind == IsoLook::field ? up.getDistanceFromOrigin() / (std::sqrt (1.0f - L.slope * L.slope) * cell * 1.4142f) : up.getDistanceFromOrigin() / cell;
        const auto lamp = L.kind == IsoLook::tall ? r3d::V3 { 0.62f, 0.55f, -0.55f } : r3d::V3 { -0.52f, 0.74f, -0.42f };
        f.set (11, lamp.x, lamp.y / tall, lamp.z);
        f.light (12, t[Role::screen].brighter (0.10f));
        f.set (13, 1.0f, tall, 1.0f);
        f.reliefWidth = 24; f.reliefHeight = L.depth;
        f.relief.assign ((size_t) (f.reliefWidth * f.reliefHeight), {});
        const int have = (int) st.rowsShown.size();
        for (int d = 0; d < juce::jmin (L.depth, have); ++d)
            for (int b = 0; b < 24; ++b)
                f.relief[(size_t) (d * 24 + b)] = { gpu::Frame::figure (st.rowsShown[(size_t) (have - 1 - d)][(size_t) b]), 0, 0, 0 };
    }

    /** Dusk (GpuTunnel.h). */
    void tunnelFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float aspect = r.getWidth() / juce::jmax (1.0f, r.getHeight());
        f.world = gpu::World::tunnel;
        commonFrame (f, t, in, aspect * 0.5f, 0.5f, juce::jmax (0.60f, aspect * 0.23f), aspect);
        f.set (3, f.seconds);
        f.smear = 0.035f + 0.05f * (in.silent ? 0.0f : in.level + in.beat);
        const double way = std::fmod ((double) st.tunnelZ, (double) tunnelLength);
        auto bend = [&] (double times) { return (float) (std::fmod (way * times / (double) tunnelLength, 1.0) * juce::MathConstants<double>::twoPi); };
        f.set (8, (float) std::fmod (way, 120.0), 0.22f * std::sin (st.spin), st.wave.x, st.wave.y);
        f.set (9, bend (78.0), bend (34.0), bend (62.0), (float) std::fmod (way * 2.2, 26.0));
    }

    /** Rust (GpuMars.h). */
    void marsFrame (gpu::Frame& f, Rectangle<float> r, const Theme& t, const Input& in, const State& st)
    {
        const float H = juce::jmax (1.0f, r.getHeight()), aspect = r.getWidth() / H;
        const auto L = marsLook (r, false);
        f.world = gpu::World::mars;
        commonFrame (f, t, in, (L.roverX - r.getX()) / H, (L.horizon - r.getY()) / H, L.focal() / H, aspect);
        f.exposure = 0.78f;
        const auto& m = st.mars;
        f.numbers[1][3] = 1000.0f + (float) std::fmod ((double) f.seconds * 9.0, (double) pi * 2.0);          // the pennant
        const float U = L.unit / H, day = 1.0f - m.night, beat = in.silent ? 0.0f : in.beat;
        auto come = [] (double v) { v = std::fmod (v, 80.0); return (float) (v < 0.0 ? v + 80.0 : v); };
        f.set (3, f.seconds, (float) std::fmod (m.way * 0.16, 64.0));
        f.set (8, come (m.goneX), come (m.goneZ), m.night, L.eyeHeight());
        const bool sleeps = m.night > 0.72f;
        f.set (9, sleeps ? 0.70f : m.turn, sleeps ? -0.42f : -0.35f * m.nod, sleeps ? 1.30f : (m.mood == 0 ? 0.12f : (m.mood == 1 ? -0.40f : 0.62f)), 1.2f * juce::jlimit (0.0f, 1.0f, m.night * 2.2f) * (sleeps ? 0.0f : 1.0f));
        f.set (10, m.lift, m.nose, m.lean, (float) std::fmod (m.way / 0.275, (double) pi * 2.0));
        f.set (11, 0.0f, (sleeps ? 0.0f : 1.0f) * (0.3f + 0.7f * beat));
        for (int side = 0; side < 2; ++side)
        {
            const auto l = mars::legs (m.feet[(size_t) side], m.lift, m.nose, m.lean, side == 0 ? -1.0f : 1.0f);
            auto set = [&] (int i, Point<float> a, Point<float> b) { f.set (55 + side * 4 + i, a.x, a.y, b.x, b.y); };
            set (0, l.pivot, l.knee); set (1, l.joint, l.front); set (2, l.middle, l.back); set (3, l.springTop[0], l.springTop[1]);
        }
        // the portal and its keepers
        {
            const auto& q = m.gate;
            constexpr int N = State::Mars::Gate::size;
            f.set (40, (L.gate.x - r.getX()) / H, (L.gate.y - r.getY()) / H, L.reach / H, q.open);
            f.set (41, q.light, q.drawn, 0.0f, q.hold);
            f.set (42, q.figure[0], q.figure[1], q.figure[2], q.figure[3]);
            for (int who = 0; who < 2; ++who)
            {
                const auto& a = q.arms[(size_t) who];
                f.set (46 + who * 3, a[0].x, a[0].y, a[1].x, a[1].y);
                f.set (47 + who * 3, a[2].x, a[2].y, a[3].x, a[3].y);
                f.set (48 + who * 3, q.tilt[(size_t) who], (float) q.lamps[(size_t) who] / 7.0f, q.eyes[(size_t) who], q.lean[(size_t) who]);
            }
            f.reliefWidth = f.reliefHeight = N;
            f.relief.assign ((size_t) (N * N), {});
            if (! q.trace.empty() && q.open > 0.0f) for (size_t i = 0; i < f.relief.size(); ++i) if (const float v = q.trace[i]; v > 0.004f) f.relief[i][0] = gpu::Frame::figure (1.0f - 1.0f / (1.0f + v * (1.0f + 0.5f * v)));
        }
        f.set (14, (L.sun.x - r.getX()) / H, (L.sun.y - r.getY()) / H, U, day * m.light);
        f.set (15, (m.drone.x - r.getX()) / H, (m.drone.y - r.getY()) / H, L.droneSize (true) / H, m.flying);
        f.set (16, m.rotor, 0.0f, juce::jlimit (0.0f, 1.0f, m.speed * 0.30f + 0.55f * in.low * beat) * day, (float) std::fmod (m.way, 1.65));
        // stones: first those near the wheels, then the nearest to us
        size_t n = 0;
        const auto lying = marsStones (r, L, st);
        for (const bool climbed : { true, false })
            for (auto q = lying.rbegin(); q != lying.rend() && n < 22; ++q)
                if (q->climbed == climbed && (! climbed || std::abs (q->x) < 5.0f)) f.set ((int) (17 + n++), q->x, q->z, q->size, (float) (q->pic + 1));
    }
} // namespace

Rectangle<float> fighterInstruments (Rectangle<float> r)    { return JetPanel (r).face; }

Rectangle<float> fighterSpectrum (Rectangle<float> r)
{
    for (auto& i : JetPanel (r).items) if (i.what == JetPanel::bands) return i.glass;
    return {};
}

std::optional<gpu::World> worldOf (int kind)
{
    switch (kind)
    {
        case highway:    return gpu::World::road;
        case towers:     return gpu::World::towers;
        case hyperdrive: return gpu::World::hyperdrive;
        case fighter:    return gpu::World::fighter;
        case sphere:     return gpu::World::turbine;
        case skyline:    return gpu::World::blocks;
        case tunnel:     return gpu::World::tunnel;
        case rover:      return gpu::World::mars;
        default:         return {};
    }
}

gpu::Frame worldFrame (int kind, juce::Rectangle<float> area, const Theme& t, const Input& in, const State& st, int width, int height)
{
    gpu::Frame f;
    f.width = width; f.height = height;
    f.seconds = draw::animClock (in.seconds);
    f.beat = in.beat;
    switch (kind)
    {
        case towers:     towersFrame (f, area, t, in, st); break;
        case hyperdrive: hyperdriveFrame (f, area, t, in, st); break;
        case fighter:    fighterFrame (f, area, t, in, st); break;
        case sphere:     turbineFrame (f, area, t, in, st); break;
        case skyline:    blocksFrame (f, area, t, in, st); break;
        case tunnel:     tunnelFrame (f, area, t, in, st); break;
        case rover:      marsFrame (f, area, t, in, st); break;
        default:         roadFrame (f, area, t, in, st); break;
    }
    return f;
}

float Loudest::toneIn (const float* s, int lines, int from, int to)
{
    int at = from;
    for (int k = from; k <= to; ++k) if (s[k] > s[at]) at = k;
    while (at > 1 && s[at - 1] > s[at]) --at;
    while (at < lines - 1 && s[at + 1] > s[at]) ++at;
    if (at < 1 || at > lines - 2) return (float) at;
    // the parabola through three lines
    const float a = s[at - 1], m = s[at], c = s[at + 1], bend = a - 2.0f * m + c;
    return (float) at + (bend < -1.0e-6f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / bend) : 0.0f);
}

void Loudest::follow (const Input& in, float dt)
{
    for (size_t b = 0; b < 24; ++b) level[b] += ((in.silent ? 0.0f : juce::jlimit (0.0f, 1.0f, in.bands[b])) - level[b]) * juce::jlimit (0.0f, 1.0f, dt / 0.42f);
    int best = 0;
    for (int b = 1; b < 24; ++b) if (level[(size_t) b] > level[(size_t) best]) best = b;
    const int was = band;
    leading = best == band ? 0.0f : leading + dt;
    if (band < 0 || leading > 0.7f || level[(size_t) best] > level[(size_t) band] * 1.10f + 0.01f) { band = best; leading = 0.0f; }
    if (level[(size_t) band] < 0.04f) { band = -1; hz = 0.0f; return; }
    const float now = in.peakHz[(size_t) band] > 0.0f ? in.peakHz[(size_t) band] : Bands::frequency ((float) band + 0.5f);
    hz = band != was || hz <= 0.0f ? now : hz + (now - hz) * juce::jlimit (0.0f, 1.0f, dt / 0.18f);
}

juce::String marsClock (juce::int64 when)
{
    const double days = (double) when / 86400000.0 + 2440587.5 + 69.184 / 86400.0;              // Julian date, by the clocks that know no leap seconds
    const double sols = (days - 2405522.0028779) / 1.0274912517;                                // days of Mars since the end of 1873
    const int minutes = (int) ((sols - std::floor (sols)) * 1440.0);
    return juce::String (minutes / 60).paddedLeft ('0', 2) + ":" + juce::String (minutes % 60).paddedLeft ('0', 2);
}

float gateEdge (Point<float> q, const std::array<float, 4>& f)
{
    const float a = juce::jmax (0.002f, f[2]), b = juce::jmax (0.001f, f[3]), across = std::abs (q.x * f[1] - q.y * f[0]), up = std::abs (q.x * f[0] + q.y * f[1]), along = up / a;
    const float lean = std::sqrt (1.0f + 4.0f * b * b * juce::jmin (1.0f, along * along) / (a * a));
    const float lens = along < 1.0f ? (across - b * (1.0f - along * along)) / lean : std::hypot (across / lean, up - a);
    const float k = std::hypot (across / b, along), round = k < 0.02f ? -b : k * (k - 1.0f) / juce::jmax (0.001f, std::hypot (across / (b * b), up / (a * a)));
    const float t = juce::jlimit (0.0f, 1.0f, (b / a - 0.25f) / 0.55f);
    return lens + (round - lens) * t * t * (3.0f - 2.0f * t);
}

float roverGap (Rectangle<float> r)
{
    const auto L = marsLook (r, false);
    float most = 0.0f;
    for (const float ahead : { 0.80f, -0.10f, -0.80f })
        for (const float beside : { -0.68f, 0.68f }) most = juce::jmax (most, L.onTrack (ahead, beside).getDistanceFrom (L.at (ahead, 0.0f, beside)));
    return most;
}

GatePlace gatePlace (Rectangle<float> r)
{
    const auto L = marsLook (r, false);
    return { L.gate, L.reach };
}

juce::Image keeperPictures()
{
    juce::MemoryInputStream in (SuiteAssets::keepers_webp, (size_t) SuiteAssets::keepers_webpSize, false);
    juce::WebPImageFormat webp;
    const auto img = webp.decodeImage (in);
    if (! img.isValid() || img.getWidth() != mars::keeper::width || img.getHeight() != mars::keeper::height) return juce::Image (juce::Image::ARGB, mars::keeper::width, mars::keeper::height, true, juce::SoftwareImageType());
    return juce::SoftwareImageType().convert (img.convertedToFormat (juce::Image::ARGB));
}

//==============================================================================
bool stillEmpty (const State& st)       { return st.dive != nullptr && st.dive->shown.image.isNull(); }

void State::dropPictures()
{
    for (auto* image : { &layer, &layer2, &towerFog, &glowSprite, &noise, &radar.tube, &radar.fall, &dashImg, &scopeImg, &skyline, &intruderImg, &halftone, &insets[0], &insets[1], &hills, &sky, &skyNight })
        *image = {};
    fogBanks.clear();
    mars.dropPictures();
    skyFor = cachedFor = gridBakedFor = fogBanksFor = {};
    dashFor = scopeFor = darkFor = {};
}

void State::resized (juce::Rectangle<float> was, juce::Rectangle<float> now)
{
    const float sx = now.getWidth() / was.getWidth(), sy = now.getHeight() / was.getHeight();
    if (was.getWidth() != now.getWidth() || was.getHeight() != now.getHeight())
    {
        const auto seconds = radar.fall;                 // (six seconds of the spectrum: a memory, and as large in every window)
        dropPictures();
        radar.fall = seconds;
    }
    const auto way = juce::AffineTransform::translation (-was.getX(), -was.getY()).scaled (sx, sy).translated (now.getX(), now.getY());
    auto move = [&] (float& x, float& y) { way.transformPoint (x, y); };
    move (wordPos.x, wordPos.y);
    for (auto& s : seeds) move (s.x, s.y);
    for (auto& s : sparks) { move (s.x, s.y); s.vx *= sx; s.vy *= sy; }
    for (auto& p : trails) p.applyTransform (way);
    for (auto& b : booms) b.size *= juce::jmin (sx, sy);
    tractorX *= sx;
    bearX *= sx;
    if (mars.drone.x > -1.0e8f) { move (mars.drone.x, mars.drone.y); move (mars.aim.x, mars.aim.y); mars.droneV = { mars.droneV.x * sx, mars.droneV.y * sy }; }
}

void paint (juce::Graphics& g, juce::Rectangle<float> area, const Theme& t, const Input& in, State& st, int kind, bool asBackground, bool characters)
{
    // no window, no scene: every one of them divides by its size (a page squeezed to nothing closed the program in Signal, and
    // Boi Burro never came to an end)
    if (! (area.getWidth() >= 4.0f && area.getHeight() >= 4.0f && area.getWidth() < 1.0e5f && area.getHeight() < 1.0e5f)) return;
    // another theme: nothing of the one before (skies and walls are kept by their size alone)
    if (st.madeFor == 0) { st.madeFor = kind; st.look = t; }        // (the first picture: nothing before it)
    else if (st.madeFor != kind)
    {
        State next;
        next.softwareImages = st.softwareImages;
        next.target = st.target;
        next.targetXf = st.targetXf;
        next.helper = st.helper;
        next.world = st.world;
        next.madeFor = kind;
        next.look = t;
        st = std::move (next);
    }
    else if (st.look.colours != t.colours || ! juce::exactlyEqual (st.look.grit, t.grit) || st.look.scanlines != t.scanlines || st.look.hud != t.hud)
    {
        st.dropPictures();
        st.look = t;
    }
    if (st.shownAt != area) { if (! st.shownAt.isEmpty()) st.resized (st.shownAt, area); st.shownAt = area; }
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
        case lissajous:  paintVectorScope (g, area, t, in, st, asBackground); break;
        case rover:      paintMars (g, area, t, in, st, asBackground, characters); break;
        case skyline:    paintIsoSpectrum (g, area, t, in, st, asBackground); break;
        case tunnel:     paintTunnel (g, area, t, in, st, asBackground); break;
        case farm:       paintFarm (g, area, t, in, st, asBackground, characters); break;
        case highway:
            paintHighway (g, area, t, in, st, asBackground);
            if (! asBackground && characters) paintCockpit (g, area, t, in, st);      // (never in the background layer)
            break;
        case fractal:    paintFractal (g, area, t, in, st, asBackground); break;
        case alley:      paintAlley (g, area, t, in, st, asBackground); break;
        case sphere:     paintSphere (g, area, t, in, st, asBackground); break;
        case testcard:   paintTestCard (g, area, t, in, st, asBackground); break;
        case terminal:   paintTerminal (g, area, t, in, st, asBackground); break;
        case radar:      paintRadar (g, area, t, in, st, asBackground); break;
        case thermal:    paintThermal (g, area, t, in, st, asBackground); break;
        case broadcast:  paintBroadcast (g, area, t, in, st, asBackground); break;
        case opart:      paintOpArt (g, area, t, in, st, asBackground); break;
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
            f.pos.y = f.to.y - std::max (0.0f, std::sin (draw::animClock (in.seconds) * 9.0f + f.phase)) * 3.0f * in.high * birdScale;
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

std::vector<Roam::Guest> Roam::guests (float homeScale) const
{
    std::vector<Guest> out;
    if (! active || lastDrawn.isEmpty()) return out;
    auto look = [&] (Rectangle<float> body, float scale)
    {
        // what stands in this window: the animals and birds there, not the whole stretch between them
        Rectangle<float> there;
        auto add = [&] (Rectangle<float> b) { b = b.getIntersection (body); if (! b.isEmpty()) there = there.isEmpty() ? b : there.getUnion (b); };
        for (auto* w : { &ox, &donkey }) if (w->stage != 0) add (walkerBounds (*w));
        for (auto& f : flyers) add (Rectangle<float> (24.0f * birdScale, 24.0f * birdScale).withCentre (homeBody.getTopLeft() + f.pos));
        const auto area = there.getSmallestIntegerContainer();
        if (area.isEmpty()) return;
        juce::Image picture (juce::Image::ARGB, juce::jmax (1, juce::roundToInt ((float) area.getWidth() * scale)), juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale)), true, juce::SoftwareImageType());
        {
            Canvas c (picture);
            c.g.addTransform (juce::AffineTransform::translation (-area.getPosition().toFloat())
                                  .scaled ((float) picture.getWidth() / (float) area.getWidth(), (float) picture.getHeight() / (float) area.getHeight()));
            paint (c.g, body);
        }
        out.push_back ({ area, picture });
    };
    look (homeBody, homeScale);
    for (auto& w : neighbours) look (w.body, w.scale);
    return out;
}

void Roam::show (const void* by, std::vector<Guest> g)
{
    const juce::ScopedLock sl (handover);
    if (owner == by) finished = std::move (g);
}

std::vector<Roam::Guest> Roam::shown() const
{
    const juce::ScopedLock sl (handover);
    return finished;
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
            op.tail = std::sin (draw::animClock (seconds) * 1.6f) * 0.7f;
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

void drive (const Input& in, State& st, float seconds)
{
    st.dt = juce::jlimit (0.0f, 0.2f, seconds);
    stepTraffic (in, st);
}

juce::StringArray dashboardFaults (float width, float height)
{
    const Rectangle<float> window (width, height);
    const auto cab = cabinOf (window, State());
    const float h = cab.dash.getHeight(), wide = cab.dash.getWidth() / h;
    // what stands on the dashboard, with its frame
    struct Part { juce::String name; Rectangle<float> area; };
    std::vector<Part> parts;
    for (int i = 0; i < 2; ++i)
        parts.push_back ({ i == 0 ? "left dial" : "right dial", Rectangle<float> (cab.dial * 2.32f, cab.dial * 2.32f).withCentre (cab.dials[i]) });
    parts.push_back ({ "radio", cab.radio.expanded (0.012f * h) });
    for (float side : { -1.0f, 1.0f })
    {
        if (const auto& vent = cab.vents[side < 0.0f ? 0 : 1]; ! vent.isEmpty()) parts.push_back ({ "vent", vent.expanded (0.012f * h) });
        parts.push_back ({ "round vent", Rectangle<float> (0.134f * h, 0.134f * h).withCentre ({ cab.dash.getX() + (side < 0.0f ? 0.048f : 0.950f) * wide * h, cab.dash.getY() + 0.872f * h }) });
    }
    parts.push_back ({ "hood", Rectangle<float> (cab.dials[1].x - cab.dials[0].x + 2.0f * cab.dial + 0.15f * h, 0.37f * h).withCentre ((cab.dials[0] + cab.dials[1]) * 0.5f) });
    juce::StringArray faults;
    for (size_t i = 0; i < parts.size(); ++i)
        for (size_t k = i + 1; k < parts.size(); ++k)
            if (parts[i].area.reduced (0.5f).intersects (parts[k].area.reduced (0.5f)) && ! (parts[k].name == "hood" && parts[i].name.endsWith ("dial")))
                faults.add ("the " + parts[i].name + " on the " + parts[k].name);
    if (cab.beside)
        for (int i = 0; i < 2; ++i)
        {
            const juce::String name = i == 0 ? "speed" : "gear";
            const auto f = cab.figures[i].expanded (0.012f * h);
            if (! window.contains (f)) faults.add (name + " cut by the window's edge");
            for (auto& p : parts)
                if (p.area.intersects (f)) faults.add (name + " on the " + p.name);
        }
    return faults;
}

} // namespace suite::scene
