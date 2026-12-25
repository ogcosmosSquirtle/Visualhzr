#pragma once

namespace suite::draw
{

/** Chooses the refreshes of the screen that get a new picture, for one window.

    A picture shown every 2nd refresh, always, looks smooth; one shown now after 2, now after 3, looks as if it
    stuttered, even when more of them are drawn.  So the distance between two pictures is a whole number of
    refreshes that suits this screen (60 Hz: each one; 120: every 2nd; 165: every 3rd; 240: every 4th).

    All windows are painted by one thread, and on Windows a see-through one is painted by the processor at the refresh
    after the one it asked at.  If all of them ask at the same refresh, all of the painting falls into the next one: more
    of it than fits (7 ms at 144 Hz), and the refresh after that is lost - for every window (72 pictures a second became
    60).  So the refreshes are counted once for all the windows of a screen, and each window has its turn among the
    refreshes that go to one picture: the windows share them out by how long each takes to paint.  And a turn that was
    lost is made up for at the next refresh, without moving the ones that follow. */
class FramePacer
{
public:
    /** `seeThrough`: painted at the refresh after its frame (see above). */
    explicit FramePacer (bool seeThrough = false) : slot ((int) (all().size() & 1)), late (seeThrough ? 1 : 0)   { all().push_back (this); }
    ~FramePacer()                                                               { std::erase (all(), this); }

    /** Refreshes from one picture to the next: the most that keep the rate near `wanted` a second or above. */
    static int refreshesFor (double screenHz, double wanted) noexcept
    {
        return juce::jmax (1, (int) (screenHz / (wanted * 0.83)));
    }

    /** Call with every refresh; true when this one gets a picture.  `nowMs` is when the screen was refreshed, as the system
        tells it - not when the word of it arrived: the interface's thread hears of it late when it was busy. */
    bool due (double nowMs, double wanted) noexcept
    {
        measure (nowMs);
        every = refreshesFor (hz(), wanted);
        const auto refresh = beat().at (nowMs, 1000.0 / hz());
        const auto turnNow = (refresh + slot) / every;
        if (every > 1 && turnNow == lastTurn && refresh >= lastRefresh && refresh - lastRefresh < every) return false;
        lastTurn = turnNow; lastRefresh = refresh;
        if ((++frames & 255) == 0) share();
        return true;
    }

    /** How long the window just took to paint. */
    void painted (double ms) noexcept          { cost += ((float) ms - cost) * 0.05f; }

    /** The screen's own rate, where the system tells it (asked now and then: a window moves between screens). */
    void follow (const juce::Component& c)
    {
        if ((asked++ & 63) != 0) return;
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (c.getScreenBounds());
        double told = d != nullptr ? d->verticalFrequencyHz.value_or (0.0) : 0.0;
       #if JUCE_LINUX || JUCE_BSD
        if (told <= 0.0) told = 100.0;              // JUCE's own timer stands in for a screen that does not tell
        screen = this;                              // (each window its own timer: nothing to count together)
       #else
        screen = d != nullptr ? reinterpret_cast<const void*> ((juce::pointer_sized_int) (d->totalArea.getX() * 65537 + d->totalArea.getY() + 1)) : nullptr;
       #endif
        toldHz = told >= 20.0 && told <= 1000.0 ? told : 0.0;
    }

    /** What the screen does: as told, else as measured from the refreshes themselves. */
    double hz() const noexcept      { return toldHz > 0.0 ? toldHz : measuredHz; }

    void setScreenHz (double told) noexcept     { toldHz = told; }      // (0: measure it)
    void setScreen (const void* s) noexcept     { screen = s; }
    int turn() const noexcept                   { return slot; }

    /** For the diagnostics: what painting the windows of this screen takes, for one picture of each, and the most that falls into
        one refresh; and how long a refresh is. */
    struct Load { float together = 0.0f, fullest = 0.0f, refresh = 0.0f; int windows = 0; };
    Load load() const
    {
        std::vector<float> now ((size_t) juce::jmax (1, every), 0.0f);
        Load l;
        for (const auto* p : all()) if (p->screen == screen && p->every == every) { l.together += p->cost; ++l.windows; now[(size_t) p->paintsAt (p->slot)] += p->cost; }
        l.fullest = *std::max_element (now.begin(), now.end());
        l.refresh = (float) (1000.0 / hz());
        return l;
    }

    /** Shares the refreshes out among the windows of this one's screen: the dearest first, each to where least is painted.
        Things stay as they are unless that takes a good part off the fullest refresh. */
    void share()
    {
        if (every < 2) return;
        std::vector<FramePacer*> here;
        for (auto* p : all()) if (p->screen == screen && p->every == every) here.push_back (p);
        std::sort (here.begin(), here.end(), [] (const FramePacer* a, const FramePacer* b) { return a->cost > b->cost; });
        std::vector<float> now ((size_t) every, 0.0f), then ((size_t) every, 0.0f);
        std::vector<int> wanted;
        for (auto* p : here)
        {
            now[(size_t) p->paintsAt (p->slot)] += p->cost;
            int best = p->slot;
            for (int s = 0; s < every; ++s) if (then[(size_t) p->paintsAt (s)] < then[(size_t) p->paintsAt (best)] - 1.0e-4f) best = s;
            then[(size_t) p->paintsAt (best)] += p->cost;
            wanted.push_back (best);
        }
        const float worst = *std::max_element (now.begin(), now.end());
        if (*std::max_element (then.begin(), then.end()) > worst - juce::jmax (0.2f, 0.12f * worst)) return;
        for (size_t i = 0; i < here.size(); ++i) here[i]->slot = wanted[i];
    }

private:
    /** Which of the refreshes that go to one picture this window would be painted at, with turn `s`. */
    int paintsAt (int s) const noexcept     { return (((every - s) + late) % every + every) % every; }

    /** The refreshes of one screen, counted.  The word of one comes now a little late, now a little early: so they are counted
        against a clock that beats at the screen's rate and only leans towards what is heard (each gap rounded by itself
        would count some of them twice). */
    struct Beat
    {
        double clock = -1.0e9;
        juce::int64 count = 0;
        juce::int64 at (double nowMs, double length) noexcept
        {
            const double gap = nowMs - clock;
            if (gap < -2.0 * length || gap > 1000.0) { clock = nowMs; return ++count; }         // (the start, or after a pause)
            if (const int n = juce::roundToInt (gap / length); n > 0)
            {
                count += n;
                clock += n * length;
                clock += (nowMs - clock) * 0.15;
            }
            return count;
        }
    };
    static std::vector<FramePacer*>& all()  { static std::vector<FramePacer*> pacers; return pacers; }       // (the interface's thread only)
    Beat& beat() const                      { static std::map<const void*, Beat> beats; if (screen == nullptr) return own; if (beats.size() > 64) beats.clear(); return beats[screen]; }

    void measure (double nowMs) noexcept
    {
        const double gap = nowMs - lastTick;
        lastTick = nowMs;
        if (toldHz > 0.0 || gap <= 0.0 || gap > 60.0) return;       // (a pause is not a refresh)
        gaps[(size_t) count] = (float) gap;
        if (++count < (int) gaps.size()) return;
        count = 0;
        auto sorted = gaps;
        // (a busy computer skips refreshes: one of the shorter gaps is one refresh, the longer ones hold two or three)
        std::nth_element (sorted.begin(), sorted.begin() + sorted.size() / 3, sorted.end());
        const float typical = juce::jmax (1.0f, sorted[sorted.size() / 3]);
        double total = 0.0; int refreshes = 0;
        for (const float g : gaps) { total += g; refreshes += juce::jmax (1, juce::roundToInt (g / typical)); }
        const double now = juce::jlimit (20.0, 1000.0, 1000.0 * refreshes / total);
        // the same screen until it is clearly another: a measure that wavers must not change the rhythm
        if (std::abs (now - measuredHz) > 0.06 * measuredHz) measuredHz = now;
    }

    double toldHz = 0.0, measuredHz = 60.0, lastTick = 0.0;
    std::array<float, 63> gaps {};
    int count = 0;
    unsigned asked = 0, frames = 0;
    const void* screen = nullptr;
    mutable Beat own;
    juce::int64 lastTurn = -1, lastRefresh = -1000000;
    int every = 1, slot = 0;
    const int late;
    float cost = 0.0f;
    JUCE_DECLARE_NON_COPYABLE (FramePacer)
};

} // namespace suite::draw
