#pragma once

namespace suite
{

//==============================================================================
/** Lock-free helpers that are safe to call from the audio thread. */
inline void atomicMax (std::atomic<float>& a, float v) noexcept
{
    auto cur = a.load (std::memory_order_relaxed);
    while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {}
}

inline float gainToDb (float g, float floorDb = -120.0f) noexcept
{
    return g > 0.0f ? juce::jmax (floorDb, 20.0f * std::log10 (g)) : floorDb;
}

inline float powerToDb (float p, float floorDb = -120.0f) noexcept
{
    return p > 0.0f ? juce::jmax (floorDb, 10.0f * std::log10 (p)) : floorDb;
}

//==============================================================================
// The ring below is read without a lock on purpose (see there): a build that watches the threads (-fsanitize=thread) must
// not stop at it, or it sees nothing else.
#if defined (__SANITIZE_THREAD__)
 #define SUITE_UNWATCHED __attribute__ ((no_sanitize_thread, noinline))
#elif defined (__has_feature)
 #if __has_feature (thread_sanitizer)
  #define SUITE_UNWATCHED __attribute__ ((no_sanitize ("thread"), noinline))
 #endif
#endif
#ifndef SUITE_UNWATCHED
 #define SUITE_UNWATCHED
#endif

/**
    Single-writer / multi-reader ring of stereo frames.

    The audio thread writes with push() (wait-free, no allocation).  Any number
    of UI consumers can either
      - grab the most recent N frames  (copyLatest)   e.g. FFT, scopes
      - stream everything they missed  (Reader::read) e.g. spectrogram, history

    The buffer is large (several seconds) so readers practically never get
    lapped; if they do, they simply skip ahead (a visual can always drop data,
    the audio thread must never wait).
*/
class StereoRing
{
public:
    void prepare (int capacityPow2Frames)
    {
        const auto cap = (size_t) juce::nextPowerOfTwo (juce::jmax (1024, capacityPow2Frames));
        left.assign (cap, 0.0f);
        right.assign (cap, 0.0f);
        mask = cap - 1;
        writePos.store (0);
    }

    size_t capacity() const noexcept   { return left.size(); }

    /** Audio thread. */
    SUITE_UNWATCHED void push (const float* l, const float* r, int n) noexcept
    {
        if (left.empty()) return;
        auto w = writePos.load (std::memory_order_relaxed);

        for (int i = 0; i < n; ++i)
        {
            const auto idx = (size_t) ((w + (uint64_t) i) & mask);
            left[idx]  = l[i];
            right[idx] = r[i];
        }

        writePos.store (w + (uint64_t) n, std::memory_order_release);
    }

    uint64_t getWritePosition() const noexcept   { return writePos.load (std::memory_order_acquire); }

    /** Copies the latest n frames (oldest first). */
    void copyLatest (float* l, float* r, int n) const noexcept
    {
        if (left.empty()) return;
        const auto w = getWritePosition();
        copyRange (w - (uint64_t) n, n, l, r);
    }

    SUITE_UNWATCHED void copyRange (uint64_t start, int n, float* l, float* r) const noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const auto idx = (size_t) ((start + (uint64_t) i) & mask);
            l[i] = left[idx];
            if (r != nullptr) r[i] = right[idx];
        }
    }

    /** A UI consumer that streams the frames it has not seen yet. */
    struct Reader
    {
        uint64_t pos = 0;
        bool initialised = false;

        /** Calls fn (l, r, n) with consecutive chunks; returns frames consumed. */
        template <typename Fn>
        int read (const StereoRing& ring, int maxFrames, std::vector<float>& tmpL, std::vector<float>& tmpR, Fn&& fn)
        {
            const auto w = ring.getWritePosition();
            if (! initialised) { pos = w; initialised = true; return 0; }

            auto available = (int64_t) (w - pos);
            if (available <= 0) return 0;

            const auto safe = (int64_t) ring.capacity() / 2;
            if (available > safe)  { pos = w - (uint64_t) safe; available = safe; }   // lapped: skip
            available = juce::jmin<int64_t> (available, maxFrames);

            const auto n = (int) available;
            if ((int) tmpL.size() < n) { tmpL.resize ((size_t) n); tmpR.resize ((size_t) n); }
            ring.copyRange (pos, n, tmpL.data(), tmpR.data());
            pos += (uint64_t) n;
            fn (tmpL.data(), tmpR.data(), n);
            return n;
        }
    };

private:
    std::vector<float> left, right;
    uint64_t mask = 0;
    std::atomic<uint64_t> writePos { 0 };
};

//==============================================================================
/** Simple attack/release ballistics used by meters on the UI side. */
struct Ballistics
{
    float value = -120.0f;
    void process (float target, float attackCoeff, float releaseCoeff) noexcept
    {
        const auto c = target > value ? attackCoeff : releaseCoeff;
        value += (target - value) * c;
    }
    static float coeffFor (float timeMs, float frameMs) noexcept
    {
        return timeMs <= 0.0f ? 1.0f : 1.0f - std::exp (-frameMs / timeMs);
    }
};

} // namespace suite
