// The graphics-card side of the suite, compiled on its own: it needs the operating systems' headers.
// Nothing here is loaded, and no graphics driver is touched, until a SceneRenderer is made or the cards are listed.
#include "suite_core.h"
#include "gui/GpuScene.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include "gui/GpuDirect3D.h"
#else
 #include "gui/GpuOpenGL.h"
#endif

namespace suite::gpu
{

//==============================================================================
struct SceneRenderer::Impl final : juce::Thread
{
    Impl() : juce::Thread ("Visualhzr graphics card") {}
    void run() override;

    mutable juce::CriticalSection lock;         // guards what the two threads share, never held while drawing
    Frame next;
    bool waiting = false;
    juce::Image shown;
    World shownWorld = World::numWorlds;
    Status status;

    juce::String wanted;                        // the card asked for (its name; empty: the system's first)
    juce::Image signs;                          // drawn on the message thread (fonts), sent to the card once
    std::vector<juce::Image> pool;              // drawing thread only

    juce::Image freeImage (int w, int h)
    {
        for (auto& i : pool)
            if (i.getWidth() == w && i.getHeight() == h && i.getReferenceCount() == 1) return i;
        pool.erase (std::remove_if (pool.begin(), pool.end(), [=] (const juce::Image& i) { return i.getWidth() != w || i.getHeight() != h; }), pool.end());
        pool.push_back (juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()));
        return pool.back();
    }

    static juce::Image drawSigns()
    {
        constexpr int w = 768, h = 256;
        juce::Image img (juce::Image::ARGB, w, h * 2, true, juce::SoftwareImageType());
        juce::Graphics g (img);
        const char* const texts[] = { "A1  NORTE", "SAIDA 12" };
        for (int k = 0; k < 2; ++k)
        {
            const auto r = juce::Rectangle<int> (0, k * h, w, h).toFloat();
            g.setColour (juce::Colour (0xff0e6a3c));
            g.fillRect (r);
            g.setColour (juce::Colour (0xffeef2ee));
            g.drawRoundedRectangle (r.reduced (14.0f), 18.0f, 9.0f);
            g.setFont (labelFont (104.0f, true));
            g.drawFittedText (texts[k], r.reduced (40.0f, 0.0f).withTrimmedBottom (62.0f).withTrimmedTop (20.0f).toNearestInt(), juce::Justification::centred, 1);
            juce::Path arrow;
            const auto a = r.withTrimmedTop (170.0f).withTrimmedBottom (34.0f).withSizeKeepingCentre (74.0f, 50.0f);
            arrow.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
            g.fillPath (arrow);
        }
        return img;
    }
};

/** Renderers nobody looks at any more whose thread is still inside the graphics driver (the first time, a driver may
    take seconds over the scene).  They end on their own; whatever is left when the last window of the program or of the
    plugin has gone is waited for then, because its code may be unloaded right after. */
struct SceneRenderer::Leaving final : private juce::DeletedAtShutdown
{
    ~Leaving() override
    {
        const juce::ScopedLock sl (lock());
        for (auto& r : renderers) r->stopThread (20000);
        current() = nullptr;
    }

    static void add (std::unique_ptr<Impl> r)
    {
        const juce::ScopedLock sl (lock());
        if (current() == nullptr) current() = new Leaving();
        auto& all = current()->renderers;
        all.erase (std::remove_if (all.begin(), all.end(), [] (const auto& old) { return ! old->isThreadRunning(); }), all.end());
        all.push_back (std::move (r));
    }

private:
    static juce::CriticalSection& lock()    { static juce::CriticalSection l; return l; }
    static Leaving*& current()              { static Leaving* c = nullptr; return c; }
    std::vector<std::unique_ptr<Impl>> renderers;
};

SceneRenderer::SceneRenderer (const juce::String& wantedCard) : impl (std::make_unique<Impl>())
{
    impl->wanted = wantedCard;
    impl->signs = Impl::drawSigns();
    impl->startThread (juce::Thread::Priority::normal);
}

SceneRenderer::~SceneRenderer()
{
    impl->signalThreadShouldExit();
    impl->notify();
    if (! impl->waitForThreadToExit (60)) Leaving::add (std::move (impl));
}

void SceneRenderer::submit (Frame f)
{
    {
        const juce::ScopedLock sl (impl->lock);
        std::swap (impl->next, f);              // (the old one ends here, not under the lock)
        impl->waiting = true;
    }
    impl->notify();
}

static juce::CriticalSection& reportLock()      { static juce::CriticalSection l; return l; }
static juce::String& reportText()               { static juce::String s; return s; }

juce::String SceneRenderer::report()             { const juce::ScopedLock sl (reportLock()); return juce::String (reportText().toRawUTF8()); }

static void setReport (const juce::String& s)   { const juce::ScopedLock sl (reportLock()); reportText() = s; }

juce::Image SceneRenderer::latest (World w) const            { const juce::ScopedLock sl (impl->lock); return impl->shownWorld == w ? impl->shown : juce::Image(); }
SceneRenderer::Status SceneRenderer::status() const           { const juce::ScopedLock sl (impl->lock); return impl->status; }

juce::StringArray cards()
{
    juce::StringArray names;
    for (auto& n : cardNames()) names.add (juce::String::fromUTF8 (n.c_str()));
    return names;
}

/** Clouds, rock and mist: a picture of four kinds of unevenness that repeats without a seam.  Red: soft and wide, green:
    ridges, blue: finer, alpha: finer still. */
static std::vector<std::array<uint16_t, 4>> unevenness (int size)
{
    // smooth noise that repeats every `cells`
    auto noise = [] (float x, float y, int cells, juce::uint32 seed)
    {
        auto at = [cells, seed] (int ix, int iy)
        {
            juce::uint32 h = (juce::uint32) ((ix % cells) + cells * (iy % cells)) * 0x9E3779B1u + seed * 0x85EBCA77u;
            h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
            return (float) (h >> 8) * (1.0f / 16777215.0f);
        };
        const int ix = (int) x, iy = (int) y;
        float fx = x - (float) ix, fy = y - (float) iy;
        fx = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
        fy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);
        const float top = at (ix, iy) + (at (ix + 1, iy) - at (ix, iy)) * fx, low = at (ix, iy + 1) + (at (ix + 1, iy + 1) - at (ix, iy + 1)) * fx;
        return top + (low - top) * fy;
    };
    std::vector<std::array<uint16_t, 4>> out ((size_t) (size * size));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
        {
            const float u = (float) x / (float) size, v = (float) y / (float) size;
            std::array<float, 4> sum {};
            float part = 0.5f, ridge = 1.0f;
            for (int o = 0, cells = 4; o < 5; ++o, cells *= 2, part *= 0.5f)
            {
                const float c = (float) cells;
                sum[0] += part * noise (u * c, v * c, cells, (juce::uint32) o + 1);
                float r = 1.0f - std::abs (2.0f * noise (u * c, v * c, cells, (juce::uint32) o + 11) - 1.0f);
                r *= r * ridge;
                ridge = juce::jlimit (0.0f, 1.0f, r * 1.6f);            // rough on the ridges, smooth in the valleys
                sum[1] += part * r;
                sum[2] += part * noise (u * c * 4.0f, v * c * 4.0f, cells * 4, (juce::uint32) o + 21);
                if (o < 3) sum[3] += part * noise (u * c * 16.0f, v * c * 16.0f, cells * 16, (juce::uint32) o + 31);
            }
            out[(size_t) (y * size + x)] = { Frame::figure (sum[0] / 0.97f), Frame::figure (sum[1]), Frame::figure (sum[2] / 0.97f), Frame::figure (sum[3] / 0.875f) };
        }
    return out;
}

void SceneRenderer::Impl::run()
{
    std::string why;
    juce::String card;
    auto fail = [&] (const juce::String& reason)
    {
        const juce::ScopedLock sl (lock);
        status.state = Status::State::unavailable;
        status.card = card;
        status.why = reason;
        shown = {};
        if (! threadShouldExit()) setReport ((card.isEmpty() ? juce::String() : card + ": ") + "not possible, " + reason);
    };

    const auto device = openDevice (wanted.toStdString(), allowSoftware, why);
    if (device == nullptr) { fail (juce::String::fromUTF8 (why.c_str())); return; }
    card = juce::String::fromUTF8 (device->card.c_str());

    enum Picture { plates, picture, glowA, glowB, wideA, wideB, result, relief, uneven };
    const auto opened = juce::Time::getMillisecondCounterHiRes();
    // (the first time, a driver may take seconds over each part: a window closed meanwhile: no more than this part)
    bool ready[numPasses] {};
    auto prepare = [&] (int pass, int part, int parts)
    {
        if (ready[pass]) return true;
        setReport (card + ", preparing the scene, part " + juce::String (part) + " of " + juce::String (parts));
        ready[pass] = device->prepare (pass, why);
        if (! ready[pass]) fail ("the graphics driver does not accept the scene: " + juce::String::fromUTF8 (why.c_str()).upToFirstOccurrenceOf ("\n", false, false).substring (0, 160));
        return ready[pass];
    };
    for (int pass = 0; pass < firstWorld; ++pass)
        if (threadShouldExit() || ! prepare (pass, pass + 1, firstWorld + 1)) return;
    bool haveSigns = false, haveUneven = false;
    World world = World::numWorlds;

    // how many pixels are drawn per pixel shown: more on a fast card (smooth edges), fewer on a slow one
    constexpr float details[] = { 0.4f, 0.5f, 0.6f, 0.75f, 0.85f, 1.0f, 1.25f, 1.5f, 2.0f };
    int detail = 5, highest = 8, sinceChange = 0, reportIn = 0;
    float ms = 0.0f, prepared = 0.0f;
    const bool adapts = ! device->pretend;      // (a processor pretending to be a card is only for looking at the picture)

    while (! threadShouldExit())
    {
        Frame f;
        bool go = false;
        {
            const juce::ScopedLock sl (lock);
            std::swap (go, waiting);
            if (go) std::swap (f, next);
        }
        device->idle();
        if (! go || f.width < 2 || f.height < 2) { wait (250); continue; }

        // another theme: only what it needs is prepared, when it is first shown
        if (f.world != world)
        {
            {
                const juce::ScopedLock sl (lock);
                status = { Status::State::starting, card, {}, 0.0f, 1.0f };
                shown = {};
            }
            if (! prepare (firstWorld + (int) f.world, firstWorld + 1, firstWorld + 1)) return;
            bool ok = true;
            if (f.world == World::road)
            {
                if (! haveSigns)
                {
                    const juce::Image::BitmapData px (signs, juce::Image::BitmapData::readOnly);
                    ok = haveSigns = device->load (plates, px.data, px.lineStride, px.width, px.height);
                }
            }
            else if (! haveUneven)
                ok = haveUneven = device->feed (uneven, unevenness (256).front().data(), 256, 256, true);
            if (! ok) { fail ("the graphics driver reported an error"); return; }
            world = f.world;
            detail = 5; highest = 8; sinceChange = 0; ms = 0.0f; reportIn = 0;
        }

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const float k = details[detail];
        const int w = juce::jlimit (16, 3840, juce::roundToInt ((float) f.width * k)), h = juce::jlimit (16, 2400, juce::roundToInt ((float) f.height * k));
        const int gw = juce::jmax (4, f.width / 3), gh = juce::jmax (4, f.height / 3), ww = juce::jmax (4, f.width / 12), wh = juce::jmax (4, f.height / 12);
        if (! (device->make (picture, w, h, true) && device->make (result, f.width, f.height, false)
               && device->make (glowA, gw, gh, true) && device->make (glowB, gw, gh, true) && device->make (wideA, ww, wh, true) && device->make (wideB, ww, wh, true)))
        { fail ("the graphics card is out of memory for this window"); return; }

        // 1. the world
        float u[Device::numNumbers][4] {};
        static_assert (sizeof (u) == sizeof (f.numbers));
        std::memcpy (u, f.numbers.data(), sizeof (u));
        u[0][0] = (float) w; u[0][1] = (float) h;
        if (f.relief.empty()) device->draw (firstWorld + (int) world, picture, { plates }, u);
        else
        {
            if (! device->feed (relief, f.relief.front().data(), f.reliefWidth, f.reliefHeight, false)) { fail ("the graphics driver reported an error"); return; }
            device->draw (firstWorld + (int) world, picture, { relief, uneven }, u);
        }

        // 2. what is bright, blurred: near and far
        auto put = [&u] (int i, float a, float b, float c, float d) { u[i][0] = a; u[i][1] = b; u[i][2] = c; u[i][3] = d; };
        auto smaller = [&] (int from, int to, int tw, int th, float cut)
        {
            put (0, (float) tw, (float) th, 0.25f / (float) tw, 0.25f / (float) th);
            put (1, cut, 0.0f, 0.0f, 0.0f);
            device->draw (shrink, to, { from }, u);
        };
        auto soften = [&] (int a, int b, int tw, int th, int times)
        {
            for (int i = 0; i < times; ++i)
            {
                put (0, (float) tw, (float) th, 1.0f / (float) tw, 0.0f);
                device->draw (blur, b, { a }, u);
                put (0, (float) tw, (float) th, 0.0f, 1.0f / (float) th);
                device->draw (blur, a, { b }, u);
            }
        };
        smaller (picture, glowA, gw, gh, 0.55f);
        soften (glowA, glowB, gw, gh, 1);
        smaller (glowA, wideA, ww, wh, 0.0f);
        soften (wideA, wideB, ww, wh, 2);

        // 3. the film
        put (0, (float) f.width, (float) f.height, f.vanish.x, f.vanish.y);
        put (1, f.smear, f.exposure, f.seconds, f.beat);
        device->draw (film, result, { picture, glowA, wideA }, u);

        auto image = freeImage (f.width, f.height);
        bool ok = false;
        {
            const juce::Image::BitmapData px (image, juce::Image::BitmapData::writeOnly);
            ok = device->read (result, px.data, px.lineStride);
        }
        if (! ok) { fail ("the graphics driver reported an error"); return; }

        const auto took = (float) (juce::Time::getMillisecondCounterHiRes() - t0);
        ms = ms <= 0.0f || sinceChange < 2 ? took : ms + (took - ms) * 0.1f;
        {
            const juce::ScopedLock sl (lock);
            shown = image; shownWorld = world;
            status = { Status::State::running, card, {}, ms, k };
        }
        if (prepared <= 0.0f) prepared = (float) (juce::Time::getMillisecondCounterHiRes() - opened) * 0.001f;
        if (reportIn-- <= 0)
        {
            reportIn = 60;
            setReport (card + ", first picture after " + juce::String (prepared, 1) + " s, " + juce::String (ms, 1) + " ms per picture of " + juce::String (f.width) + "x" + juce::String (f.height) + ", detail " + juce::String (juce::roundToInt (k * 100.0f)) + "%");
        }
        // a frame must be ready well within 1/60 s; a step up that did not hold is not tried again
        if (adapts && ++sinceChange > 45)
        {
            if (ms > 11.0f && detail > 0)                 { highest = juce::jmin (highest, detail - 1); --detail; sinceChange = 0; }
            else if (ms < 4.0f && detail < highest)       { ++detail; sinceChange = 0; }
        }
    }
}

} // namespace suite::gpu
