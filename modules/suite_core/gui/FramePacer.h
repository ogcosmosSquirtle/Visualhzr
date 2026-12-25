#pragma once

namespace suite::draw
{

/** Chooses the refreshes of the screen that get a new picture.

    A picture shown every 2nd refresh, always, looks smooth; one shown now after 2, now after 3, looks as if it
    stuttered, even when more of them are drawn.  So the distance between two pictures is a whole number of
    refreshes that suits this screen (60 Hz: each one; 120: every 2nd; 165: every 3rd; 240: every 4th), and a
    refresh that arrives a little late or early does not change it. */
class FramePacer
{
public:
    /** Refreshes from one picture to the next: the most that keep the rate near `wanted` a second or above. */
    static int refreshesFor (double screenHz, double wanted) noexcept
    {
        return juce::jmax (1, (int) (screenHz / (wanted * 0.83)));
    }

    /** Call with every refresh; true when this one gets a picture.  `nowMs` is when the screen was refreshed, as the system
        tells it - not when the word of it arrived: the interface's thread hears of a refresh late when it was busy, and a
        picture that was started 4 ms late once made the next one, on time, look too early by those 4 ms.  It then waited
        for another refresh (144 Hz: 48 pictures a second where there had been 72). */
    bool due (double nowMs, double wanted) noexcept
    {
        measure (nowMs);
        if (nowMs - lastMs < ((double) refreshesFor (hz(), wanted) - 0.5) * 1000.0 / hz()) return false;
        lastMs = nowMs;
        return true;
    }

    /** The screen's own rate, where the system tells it (asked now and then: a window moves between screens). */
    void follow (const juce::Component& c)
    {
        if ((asked++ & 63) != 0) return;
        const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (c.getScreenBounds());
        double told = d != nullptr ? d->verticalFrequencyHz.value_or (0.0) : 0.0;
       #if JUCE_LINUX || JUCE_BSD
        if (told <= 0.0) told = 100.0;              // JUCE's own timer stands in for a screen that does not tell
       #endif
        toldHz = told >= 20.0 && told <= 1000.0 ? told : 0.0;
    }

    /** What the screen does: as told, else as measured from the refreshes themselves. */
    double hz() const noexcept      { return toldHz > 0.0 ? toldHz : measuredHz; }

    void setScreenHz (double told) noexcept     { toldHz = told; }      // (0: measure it)

private:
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

    double toldHz = 0.0, measuredHz = 60.0, lastTick = 0.0, lastMs = -1.0e9;
    std::array<float, 63> gaps {};
    int count = 0;
    unsigned asked = 0;
};

} // namespace suite::draw
