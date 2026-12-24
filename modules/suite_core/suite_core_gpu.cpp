// The graphics-card side of the suite, compiled on its own: it needs the operating systems' headers.
// Nothing here is loaded, and no graphics driver is touched, until a RoadRenderer is made or the cards are listed.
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
struct RoadRenderer::Impl final : juce::Thread
{
    Impl() : juce::Thread ("Visualhzr graphics card") {}
    void run() override;

    mutable juce::CriticalSection lock;         // guards what the two threads share, never held while drawing
    RoadFrame next;
    bool waiting = false;
    juce::Image shown;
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
struct RoadRenderer::Leaving final : private juce::DeletedAtShutdown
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

RoadRenderer::RoadRenderer (const juce::String& wantedCard) : impl (std::make_unique<Impl>())
{
    impl->wanted = wantedCard;
    impl->signs = Impl::drawSigns();
    impl->startThread (juce::Thread::Priority::normal);
}

RoadRenderer::~RoadRenderer()
{
    impl->signalThreadShouldExit();
    impl->notify();
    if (! impl->waitForThreadToExit (60)) Leaving::add (std::move (impl));
}

void RoadRenderer::submit (const RoadFrame& f)
{
    {
        const juce::ScopedLock sl (impl->lock);
        impl->next = f;
        impl->waiting = true;
    }
    impl->notify();
}

static juce::CriticalSection& reportLock()      { static juce::CriticalSection l; return l; }
static juce::String& reportText()               { static juce::String s; return s; }

juce::String RoadRenderer::report()             { const juce::ScopedLock sl (reportLock()); return juce::String (reportText().toRawUTF8()); }

static void setReport (const juce::String& s)   { const juce::ScopedLock sl (reportLock()); reportText() = s; }

juce::Image RoadRenderer::latest() const                    { const juce::ScopedLock sl (impl->lock); return impl->shown; }
RoadRenderer::Status RoadRenderer::status() const           { const juce::ScopedLock sl (impl->lock); return impl->status; }

juce::StringArray cards()
{
    juce::StringArray names;
    for (auto& n : cardNames()) names.add (juce::String::fromUTF8 (n.c_str()));
    return names;
}

/** The numbers of the world's pass (what each is: GpuRoadShaders.h). */
static void fill (float (&u)[Device::numNumbers][4], const RoadFrame& f, int w, int h)
{
    auto put = [&u] (int i, float a, float b = 0.0f, float c = 0.0f, float d = 0.0f) { u[i][0] = a; u[i][1] = b; u[i][2] = c; u[i][3] = d; };
    auto light = [] (juce::Colour c) { return std::array<float, 3> { std::pow (c.getFloatRed(), 2.2f), std::pow (c.getFloatGreen(), 2.2f), std::pow (c.getFloatBlue(), 2.2f) }; };
    const int n = juce::jlimit (0, RoadFrame::maxCars, f.numCars);
    put (0, (float) w, (float) h, (float) n + 0.5f);
    put (1, f.centreX, f.horizon, f.focal, f.pivotY);
    // (every distance along the road repeats within 10920 m: 42, 12, 8, 6, 4 and 520)
    put (2, f.camX, f.lean, std::fmod (f.travelled, 10920.0f), f.speed);
    put (3, f.seconds, f.level);
    put (4, f.level, f.low, f.high, f.beat);
    const auto beam = light (f.beam), accent = light (f.accent);
    put (5, beam[0], beam[1], beam[2]);
    put (6, accent[0], accent[1], accent[2]);
    put (7, f.moon.x, f.moon.y, f.moonSize);
    for (int i = 0; i < n; ++i)
    {
        const auto& c = f.cars[(size_t) i];
        const float seed = 1.0f + (float) (c.seed % 997);
        put (8 + i, c.x, c.z, c.brake, c.truck ? -seed : seed);
        const auto p = light (c.colour);
        put (24 + i, p[0], p[1], p[2]);
    }
    std::copy (f.bands.begin(), f.bands.end(), &u[40][0]);
    for (size_t i = 0; i < f.cabin.size(); ++i) std::copy (f.cabin[i].begin(), f.cabin[i].end(), &u[46 + i][0]);
}

void RoadRenderer::Impl::run()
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

    enum Picture { plates, picture, glowA, glowB, wideA, wideB, result };
    const auto opened = juce::Time::getMillisecondCounterHiRes();
    for (int pass = 0; pass < numPasses; ++pass)
    {
        // (the first time, a driver may take seconds over each part: a window closed meanwhile: no more than this part)
        if (threadShouldExit()) return;
        setReport (card + ", preparing the scene, part " + juce::String (pass + 1) + " of " + juce::String (numPasses));
        if (device->prepare (pass, why)) continue;
        fail ("the graphics driver does not accept the scene: " + juce::String::fromUTF8 (why.c_str()).upToFirstOccurrenceOf ("\n", false, false).substring (0, 160));
        return;
    }
    {
        const juce::Image::BitmapData px (signs, juce::Image::BitmapData::readOnly);
        if (! device->load (plates, px.data, px.lineStride, px.width, px.height)) { fail ("the graphics driver reported an error"); return; }
    }

    // how many pixels are drawn per pixel shown: more on a fast card (smooth edges), fewer on a slow one
    constexpr float details[] = { 0.4f, 0.5f, 0.6f, 0.75f, 0.85f, 1.0f, 1.25f, 1.5f, 2.0f };
    int detail = 5, highest = 8, sinceChange = 0, reportIn = 0;
    float ms = 0.0f, prepared = 0.0f;
    const bool adapts = ! device->pretend;      // (a processor pretending to be a card is only for looking at the picture)

    while (! threadShouldExit())
    {
        RoadFrame f;
        bool go = false;
        {
            const juce::ScopedLock sl (lock);
            std::swap (go, waiting);
            if (go) f = next;
        }
        device->idle();
        if (! go || f.width < 2 || f.height < 2) { wait (250); continue; }

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const float k = details[detail];
        const int w = juce::jlimit (16, 3840, juce::roundToInt ((float) f.width * k)), h = juce::jlimit (16, 2400, juce::roundToInt ((float) f.height * k));
        const int gw = juce::jmax (4, f.width / 3), gh = juce::jmax (4, f.height / 3), ww = juce::jmax (4, f.width / 12), wh = juce::jmax (4, f.height / 12);
        if (! (device->make (picture, w, h, true) && device->make (result, f.width, f.height, false)
               && device->make (glowA, gw, gh, true) && device->make (glowB, gw, gh, true) && device->make (wideA, ww, wh, true) && device->make (wideB, ww, wh, true)))
        { fail ("the graphics card is out of memory for this window"); return; }

        // 1. the world
        float u[Device::numNumbers][4] {};
        fill (u, f, w, h);
        device->draw (world, picture, { plates }, u);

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
        put (0, (float) f.width, (float) f.height, f.centreX * (float) f.height / (float) f.width, f.horizon);
        put (1, f.speed / 90.0f, 1.55f, f.seconds, f.beat);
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
            shown = image;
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
