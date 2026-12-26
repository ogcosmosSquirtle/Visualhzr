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
 #include <cerrno>
 #include <csignal>
 #include <unistd.h>
 #include "gui/GpuOpenGL.h"
#endif

namespace suite::gpu
{

//==============================================================================
struct SceneRenderer::Impl final : juce::Thread
{
    Impl() : juce::Thread ("Visualhzr graphics card", 8 * 1024 * 1024) {}       // (the driver works on it too, and takes the room it likes: Windows gives 1 MB unasked)
    void run() override;

    mutable juce::CriticalSection lock;         // guards what the two threads share, never held while drawing
    Frame next;
    bool waiting = false;
    juce::Image shown;
    World shownWorld = World::numWorlds;
    int shownNumber = 0;                        // (one more with every picture)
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

juce::Image SceneRenderer::latest (World w, int* number) const
{
    const juce::ScopedLock sl (impl->lock);
    if (number != nullptr) *number = impl->shownNumber;
    return impl->shownWorld == w ? impl->shown : juce::Image();
}
SceneRenderer::Status SceneRenderer::status() const           { const juce::ScopedLock sl (impl->lock); return impl->status; }

juce::int64 thisProcess()
{
   #if JUCE_WINDOWS
    return (juce::int64) GetCurrentProcessId();
   #else
    return (juce::int64) getpid();
   #endif
}

bool processRuns (juce::int64 process)
{
    if (process <= 0) return false;
   #if JUCE_WINDOWS
    const auto h = OpenProcess (SYNCHRONIZE, FALSE, (DWORD) process);
    if (h == nullptr) return GetLastError() == ERROR_ACCESS_DENIED;
    const bool runs = WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
    CloseHandle (h);
    return runs;
   #else
    return kill ((pid_t) process, 0) == 0 || errno == EPERM;
   #endif
}

juce::StringArray cards()
{
    juce::StringArray names;
    for (auto& n : cardNames()) names.add (juce::String::fromUTF8 (n.c_str()));
    return names;
}

/** How finely a card draws: as finely as the time for one picture allows, at any size, from the first picture on. */
struct Detail
{
    static constexpr float least = 0.34f, mostPoints = 8.3e6f;
    static constexpr float shown = 0.18f;       // where a card does not tell its time: a point shown (glow, film, the way back into memory) against a point of the world
    static constexpr float tooMuch = 13.0f;     // ms a picture, as coarse as it gets: not a card for this
    float fixedBudget = 0.0f;                   // (tests)
    int pictures = 0;

    /** The card's time for a picture (ms).  A screen of 70 pictures a second gives 14.  Of that a small window takes little,
        for everybody else's windows need the card too; one as large as a screen is what is being looked at. */
    float budget (float points) const
    {
        if (fixedBudget > 0.0f) return fixedBudget;
        return 5.0f + 4.0f * juce::jlimit (0.0f, 1.0f, (points - 0.6e6f) / 1.6e6f);
    }
    /** Finer than the screen, where there is time for it: smooth edges, and nothing that flickers in the distance. */
    static float most (float points)    { return 1.6f - 0.2f * juce::jlimit (0.0f, 1.0f, (points - 0.4e6f) / 1.2e6f); }

    void restart()                  { pictures = 0; world = rest = 0.0f; count = 0; now = 0.0f; calm = 0; width = height = 0; }

    float forSize (int w, int h)
    {
        const float points = (float) w * (float) h;
        const bool other = w != width || h != height;
        width = w; height = h;
        float wish;
        if (world <= 0.0f) wish = std::min (1.0f, std::sqrt (150000.0f / points));                  // unknown yet: a modest one
        else               wish = std::sqrt (std::max (0.0f, (budget (points) - rest * points) / world) / points);
        wish = juce::jlimit (least, juce::jmax (least, juce::jmin (most (points), std::sqrt (mostPoints / points))), wish);
        if (other || now <= 0.0f || wish < now * 0.93f) { now = wish; calm = 0; }                   // at once
        else if (wish > now * 1.12f || (wish > now * 1.02f && wish >= most (points) * 0.999f)) { if (++calm > 20) { now = std::min (wish, now * 1.4f); calm = 0; } }
        else calm = 0;
        return now;
    }
    /** What a picture cost: the world, for the points drawn, and the rest, for the points shown (ms). */
    void took (float worldMs, float restMs, int drawn, int seen)
    {
        if (++pictures <= 2) return;                                    // (compiled and moved to the card with the first ones)
        const auto at = (size_t) (count++ % 5);
        worlds[at] = worldMs / (float) drawn; rests[at] = restMs / (float) seen;
        const auto n = std::min (count, 5);
        auto middle = [n] (std::array<float, 5> of) { std::nth_element (of.begin(), of.begin() + n / 2, of.begin() + n); return of[(size_t) (n / 2)]; };
        world = middle (worlds); rest = middle (rests);                 // (another program's hiccup is not our cost)
    }

private:
    std::array<float, 5> worlds {}, rests {};
    int count = 0, calm = 0, width = 0, height = 0;
    float world = 0.0f, rest = 0.0f, now = 0.0f;                        // ms a point drawn, ms a point shown; points drawn a point shown, one way
};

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
        crashlog::note ("graphics card: gave up, " + reason);
        if (! threadShouldExit()) setReport ((card.isEmpty() ? juce::String() : card + ": ") + "not possible, " + reason);
    };

    const auto device = openDevice (wanted.toStdString(), allowSoftware, why);
    if (device == nullptr) { fail (juce::String::fromUTF8 (why.c_str())); return; }
    card = juce::String::fromUTF8 (device->card.c_str());

    enum Picture { plates, picture, glowA, glowB, wideA, wideB, result, relief, uneven, still };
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
    World platesOf = World::numWorlds;                                  // whose pictures lie on the card: Night Drive's signs, Rust's machines
    bool haveUneven = false;
    std::array<float, 40> stillFor {};                                  // (Night Drive: what the picture of all that never moves in the car was made for)
    World world = World::numWorlds;

    // how many points are drawn for a point shown (one way): more on a fast card (smooth edges), fewer on a slow one.  It
    // follows from what a million points cost on this card, so that a window that grows never has to pay for a finer
    // picture than there is time for: with steps taken now and then, one went from 0.1 to 6 million points at once
    Detail detail;
    int reportIn = 0, drawn = 0;
    juce::Point<int> noted;
    float ms = 0.0f, prepared = 0.0f;
    const bool adapts = ! device->pretend || budgetForTests > 0.0f;     // (a processor pretending to be a card is only for looking at the picture)
    detail.fixedBudget = budgetForTests;
    const bool judged = ! device->pretend || limitForTests > 0.0f;
    const float limit = limitForTests > 0.0f ? limitForTests : Detail::tooMuch;
    int slow = 0;                                                       // pictures over the limit (one within it takes three back)

    // The card draws one picture while the one before is on its way into memory: large ones take as long for that as for the
    // drawing, and the card stood idle meanwhile
    struct Sent { juce::Image image; World world = World::numWorlds; float detail = 1.0f; int drawnPoints = 0; double since = 0.0; bool usual = true; };
    std::deque<Sent> sent;
    double lastArrival = 0.0;
    // the oldest one under way: 1 it is here and shown, 0 not yet, -1 the card gave up (and that is said)
    auto arrive = [&] (bool waitForIt)
    {
        auto& s = sent.front();
        float worldMs = -1.0f, restMs = -1.0f;
        int here = 0;
        {
            const juce::Image::BitmapData px (s.image, juce::Image::BitmapData::writeOnly);
            here = device->receive (px.data, px.lineStride, waitForIt, worldMs, restMs);
        }
        if (here == 0) return 0;
        if (here < 0) { fail ("the graphics driver reported an error"); return -1; }
        const auto of = std::move (s);
        sent.pop_front();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const int seen = of.image.getWidth() * of.image.getHeight();
        if (worldMs + restMs > (float) (now - of.since) + 1.0f) worldMs = -1.0f;         // (longer than it was away: some drivers count nonsense at first)
        if (worldMs < 0.0f)
        {
            // (it does not tell: what passed since it was free, shared out as such a picture usually is)
            const auto took = (float) (now - juce::jmax (of.since, lastArrival));
            worldMs = took * (float) of.drawnPoints / ((float) of.drawnPoints + Detail::shown * (float) seen);
            restMs = took - worldMs;
        }
        lastArrival = now;
        if (of.world != world) return 1;                                // (another theme meanwhile)
        const float took = worldMs + restMs;
        const bool first = detail.pictures == 0;                        // (the driver finishes its own preparations with it)
        if (adapts && of.usual) detail.took (worldMs, restMs, of.drawnPoints, seen);
        ms = ms <= 0.0f || first || detail.pictures < 3 ? took : ms + (took - ms) * 0.1f;
        {
            const juce::ScopedLock sl (lock);
            shown = of.image; shownWorld = world; ++shownNumber;
            status = { Status::State::running, card, {}, ms, of.detail, ++drawn, false };
        }
        if (judged && of.usual && (of.detail <= Detail::least * 1.03f || ! adapts))
        {
            slow = took > limit ? slow + 1 : juce::jmax (0, slow - 3);
            if (slow > 90)
            {
                fail ("this graphics card is too slow for it in a window of this size (" + juce::String (ms, 0) + " ms a picture)");
                const juce::ScopedLock sl (lock);
                status.tooSlow = true;
                return -1;
            }
        }
        if (prepared <= 0.0f) prepared = (float) (now - opened) * 0.001f;
        if (reportIn-- <= 0)
        {
            reportIn = 60;
            setReport (card + ", first picture after " + juce::String (prepared, 1) + " s, " + juce::String (ms, 1) + " ms per picture of " + juce::String (of.image.getWidth()) + "x" + juce::String (of.image.getHeight()) + ", detail " + juce::String (juce::roundToInt (of.detail * 100.0f)) + "%");
        }
        return 1;
    };

    while (! threadShouldExit())
    {
        while (! sent.empty())
        {
            const int here = arrive (false);
            if (here < 0) return;
            if (here == 0) break;
        }
        Frame f;
        bool go = false;
        {
            const juce::ScopedLock sl (lock);
            std::swap (go, waiting);
            if (go) std::swap (f, next);
        }
        device->idle();
        if (! go || f.width < 2 || f.height < 2) { wait (sent.empty() ? 250 : 1); continue; }
        if ((int) sent.size() >= Device::maxUnderWay && arrive (true) < 0) return;

        // another theme: only what it needs is prepared, when it is first shown
        if (f.world != world)
        {
            world = World::numWorlds;                                   // (what is still under way shows the one before: no longer wanted)
            while (! sent.empty()) if (arrive (true) < 0) return;
            {
                const juce::ScopedLock sl (lock);
                status = { Status::State::starting, card, {}, 0.0f, 1.0f, 0, false };
                shown = {};
            }
            if (! prepare (firstWorld + (int) f.world, firstWorld + 1, firstWorld + 1)) return;
            if (f.world == World::road && ! prepare (standing, firstWorld + 1, firstWorld + 1)) return;
            bool ok = true;
            if ((f.world == World::road || f.world == World::mars) && platesOf != f.world)
            {
                const auto from = f.world == World::road ? signs : scene::keeperPictures();
                const juce::Image::BitmapData px (from, juce::Image::BitmapData::readOnly);
                ok = device->load (plates, px.data, px.lineStride, px.width, px.height);
                platesOf = f.world;
            }
            if (f.world != World::road && ! haveUneven)
                ok = (haveUneven = device->feed (uneven, unevenness (256).front().data(), 256, 256, true)) && ok;
            if (! ok) { fail ("the graphics driver reported an error"); return; }
            world = f.world;
            detail.restart(); ms = 0.0f; reportIn = 0; slow = 0; drawn = 0;
        }

        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const float k = adapts ? detail.forSize (f.width, f.height) : 1.0f;
        const int w = juce::jlimit (16, 3840, juce::roundToInt ((float) f.width * k)), h = juce::jlimit (16, 2400, juce::roundToInt ((float) f.height * k));
        if (f.width != noted.x || f.height != noted.y)
        {
            noted = { f.width, f.height };
            crashlog::note ("graphics card: " + juce::String (f.width) + " x " + juce::String (f.height) + ", drawn at " + juce::String (w) + " x " + juce::String (h));
        }
        const int gw = juce::jmax (4, f.width / 3), gh = juce::jmax (4, f.height / 3), ww = juce::jmax (4, f.width / 12), wh = juce::jmax (4, f.height / 12);
        using P = Device::Points;
        if (! (device->make (picture, w, h, P::light) && device->make (result, f.width, f.height, P::bytes)
               && device->make (glowA, gw, gh, P::light) && device->make (glowB, gw, gh, P::light) && device->make (wideA, ww, wh, P::light) && device->make (wideB, ww, wh, P::light)))
        { fail ("the graphics card is out of memory for this window"); return; }

        // 1. the world
        float u[Device::numNumbers][4] {};
        static_assert (sizeof (u) == sizeof (f.numbers));
        std::memcpy (u, f.numbers.data(), sizeof (u));
        u[0][0] = (float) w; u[0][1] = (float) h;
        bool usual = true;
        if (world == World::road)
        {
            // the dashboard stands still: its shape is looked for once, for this size, and only lit with every picture
            std::array<float, 40> now {};
            size_t n = 0;
            now[n++] = (float) w; now[n++] = (float) h;
            for (int i : { 46, 47, 48, 49, 57 }) for (int c = 0; c < (i == 47 ? 3 : 4); ++c) now[n++] = u[i][c];       // (all but the wheel's angle)
            if (now != stillFor)
            {
                if (! device->make (still, w, h, P::exact)) { fail ("the graphics card is out of memory for this window"); return; }
                device->draw (standing, still, {}, u);
                stillFor = now;
                usual = false;
            }
        }
        device->begin();
        if (world == World::road)   device->draw (firstWorld + (int) world, picture, { plates, still }, u);
        else if (f.relief.empty() && world != World::mars) device->draw (firstWorld + (int) world, picture, { uneven, uneven }, u);
        else
        {
            if (f.relief.empty() || ! device->feed (relief, f.relief.front().data(), f.reliefWidth, f.reliefHeight, false)) { fail ("the graphics driver reported an error"); return; }
            if (world == World::mars) device->draw (firstWorld + (int) world, picture, { plates, uneven, relief }, u);
            else                      device->draw (firstWorld + (int) world, picture, { relief, uneven }, u);
        }
        device->worldDone();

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
        put (2, (float) w, (float) h, k, 0.0f);
        device->draw (film, result, { picture, glowA, wideA }, u);
        if (! device->send (result)) { fail ("the graphics driver reported an error"); return; }
        sent.push_back ({ freeImage (f.width, f.height), world, k, w * h, t0, usual });
    }
}

} // namespace suite::gpu
