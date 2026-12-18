#include "TempoKey.h"
#include "../PluginProcessor.h"

namespace visualhzr
{

//==============================================================================
TempoKeyAnalyzer::TempoKeyAnalyzer (VisualhzrProcessor& p) : juce::Thread ("Visualhzr tempo + key"), proc (p)
{
    startThread (juce::Thread::Priority::low);
}

TempoKeyAnalyzer::~TempoKeyAnalyzer()
{
    stopThread (2000);
}

TempoKeyCore::Result TempoKeyAnalyzer::latest() const
{
    const juce::SpinLock::ScopedLockType sl (lock);
    return result;
}

void TempoKeyAnalyzer::run()
{
    double fs = proc.engine.getSampleRate();
    core.prepare (fs);
    auto& ring = proc.ring;
    uint64_t readPos = ring.getWritePosition();
    constexpr int chunk = 4096;
    std::vector<float> l ((size_t) chunk), r ((size_t) chunk), mono ((size_t) chunk);
    double lastEstimate = 0.0;

    while (! threadShouldExit())
    {
        if (restartRequested.exchange (false) || std::abs (proc.engine.getSampleRate() - fs) > 0.5)
        {
            fs = proc.engine.getSampleRate();
            core.prepare (fs);
            recentBpm.clear();
            keyHold.reset();
            readPos = ring.getWritePosition();
            const juce::SpinLock::ScopedLockType sl (lock);
            result = {};
        }

        const auto w = ring.getWritePosition();
        if (w - readPos > (uint64_t) ring.capacity() - (uint64_t) chunk)       // fell behind: jump ahead
            readPos = w - (uint64_t) chunk;
        while (readPos < w && ! threadShouldExit())
        {
            const int n = (int) juce::jmin<uint64_t> ((uint64_t) chunk, w - readPos);
            ring.copyRange (readPos, n, l.data(), r.data());
            for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (l[(size_t) i] + r[(size_t) i]);
            core.process (mono.data(), n);
            readPos += (uint64_t) n;
        }

        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastEstimate > 500.0)
        {
            lastEstimate = now;
            auto res = core.estimate();
            // steadiness: the median of the last estimates when they agree (a song's tempo does not jump)
            if (res.bpm > 0.0f)
            {
                recentBpm.push_back (res.bpm);
                while (recentBpm.size() > 7) recentBpm.pop_front();
                std::vector<float> v (recentBpm.begin(), recentBpm.end());
                std::sort (v.begin(), v.end());
                const float med = v[v.size() / 2];
                if (std::abs (res.bpm - med) / med < 0.03f) res.bpm = med;
                else res.confidence *= 0.6f;                  // it is changing: less sure
            }
            keyHold.apply (res, core.streamSeconds());
            // the time base for the beat light: the UI compares it with the same clock
            res.lastBeatSeconds = res.lastBeatSeconds - core.streamSeconds() + now / 1000.0;
            const juce::SpinLock::ScopedLockType sl (lock);
            result = res;
        }
        wait (40);
    }
}

} // namespace visualhzr
