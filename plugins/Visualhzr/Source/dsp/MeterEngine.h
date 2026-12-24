#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

//==============================================================================
/** Single-writer history ring for small POD records (audio thread -> UI). */
template <typename T, size_t Capacity>
class HistoryRing
{
    static_assert ((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
public:
    void push (const T& v) noexcept
    {
        const auto w = writeIndex.load (std::memory_order_relaxed);
        data[(size_t) (w & (Capacity - 1))] = v;
        writeIndex.store (w + 1, std::memory_order_release);
    }

    uint64_t size() const noexcept   { return writeIndex.load (std::memory_order_acquire); }

    /** Copies up to n most recent entries (oldest first); returns count. */
    int copyLatest (T* dest, int n) const noexcept
    {
        const auto w = size();
        const auto count = (int) juce::jmin<uint64_t> ((uint64_t) n, juce::jmin<uint64_t> (w, Capacity - 64));
        for (int i = 0; i < count; ++i)
            dest[i] = data[(size_t) ((w - (uint64_t) count + (uint64_t) i) & (Capacity - 1))];
        return count;
    }

    void clear() noexcept   { writeIndex.store (0, std::memory_order_release); }

    static constexpr size_t capacity = Capacity;

private:
    std::array<T, Capacity> data {};
    std::atomic<uint64_t> writeIndex { 0 };
};

struct LoudnessPoint { float momentary = -120.0f, shortTerm = -120.0f; };
struct WavePoint     { float minL = 0, maxL = 0, minR = 0, maxR = 0, rms = 0, truePeak = 0; };

//==============================================================================
/**
    Everything that must keep measuring even when no window is open runs here,
    on the audio thread: sample/true peak, RMS, BS.1770-4 / EBU R128 loudness
    (momentary, short-term, gated integrated, LRA), stereo correlation/width/
    balance, clip counting, silence detection, and the loudness + waveform
    histories.

    Real-time safe: no locks, no allocation in process(); results are published
    through atomics and wait-free rings.
*/
class MeterEngine
{
public:
    MeterEngine();

    void prepare (double sampleRate, int numInputChannels);
    void process (const float* left, const float* right, int numSamples) noexcept;

    /** Any thread: integrated loudness, LRA, maxima and clip counters restart. */
    void requestReset() noexcept           { resetRequested.store (true); }
    void requestTruePeakReset() noexcept   { tpResetRequested.store (true); }

    /** Any thread: the next block does not continue the last one (the stream stopped in between),
        so the jump between the two is not part of the sound and is not read as a peak. */
    void noteGap() noexcept                { gapNoted.store (true); }

    double getSampleRate() const noexcept  { return fs; }

    //==========================================================================
    struct Published
    {
        // "since last read" values: the UI exchanges them with 0
        std::atomic<float> peakL { 0 }, peakR { 0 };
        std::atomic<float> truePeakL { 0 }, truePeakR { 0 };

        // continuous values
        std::atomic<float> msL { 0 }, msR { 0 };                 // mean square, ~300 ms
        std::atomic<float> momentary { -120 }, shortTerm { -120 }, integrated { -120 }, lra { 0 };
        std::atomic<float> momentaryMax { -120 }, shortTermMax { -120 };
        std::atomic<float> truePeakMax { 0 }, samplePeakMax { 0 }; // linear, since reset
        std::atomic<float> programmePeak { 0 };    // linear, of the same stretch as the integrated loudness (resetting
                                                   // the true-peak read-out alone does not touch it): for the PLR
        std::atomic<float> correlation { 1 }, width { 0 }, balance { 0 };
        std::atomic<float> vuL { 0 }, vuR { 0 };                   // classic VU (300 ms ballistics), linear, AES17: a sine reads its peak
        std::atomic<uint32_t> clipCount { 0 };
        std::atomic<double> measuredSeconds { 0 };                 // time since the reset
        std::atomic<double> soundSeconds { 0 };                    // of which sound (above the -70 LUFS gate): what "integrated" is made of
        std::atomic<bool> silent { true };
        std::atomic<uint32_t> blockCounter { 0 };
    } out;

    HistoryRing<LoudnessPoint, 8192> loudnessHistory;   // 10 points / s  (~13 min)
    HistoryRing<WavePoint, 8192>     waveHistory;       // 1 point / 256 samples (~45 s @ 48 kHz)

    static float energyToLufs (double e) noexcept   { return e > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (e)) : -120.0f; }

private:
    //==========================================================================
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        inline double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0; }
    };

    /** BS.1770-4 Annex 2 style true-peak meter, done more precisely than the minimum:
        the signal is interpolated on a uniform grid of `os` points per sample (8 at 44.1/48 kHz,
        4 at 88.2/96 kHz, 2 above) by a Kaiser-windowed sinc that is flat to ~20 kHz, and every
        local maximum of the grid is refined with a parabola (the peak between grid points).
        Measured against a 64x reference: within a few hundredths of a dB, never over-reading.
        After a reset it interpolates only once its window is full of samples it has really heard:
        starting in the middle of a sound is not a jump from silence (that read up to 1.1 dB over). */
    struct TruePeakDetector
    {
        void prepare (int oversampling, const std::vector<float>& coeffs, int tapsPerPhase);
        float process (float x) noexcept;   // largest |true peak| found at this step
        void reset() noexcept;

        int os = 1, taps = 1, pos = 0;
        int heard = 0;                      // samples since the reset, up to taps
        const std::vector<float>* h = nullptr;    // h[q * taps + j]: point q/os after the centre sample, tap j (0 = newest)
        std::array<float, 64> hist {};      // 2 * taps (mirrored for contiguous reads)
        float g1 = 0.0f, g2 = 0.0f;         // the last two grid points, in time order
    };

    static constexpr int histBins = 1000;   // 0.1 LU from -70 LUFS to +30 LUFS
    static int binFor (float lufs) noexcept  { return juce::jlimit (0, histBins - 1, (int) ((lufs + 70.0f) * 10.0f)); }

    void doReset() noexcept;
    void finishSubBlock() noexcept;
    float computeIntegrated() const noexcept;
    float computeLRA() const noexcept;

    double fs = 48000.0;
    int numChannels = 2;

    Biquad kPreL, kPreR, kRlbL, kRlbR;

    // 100 ms sub-blocks
    int subBlockLen = 4800, subBlockPos = 0;
    double subSum = 0.0;
    std::array<double, 30> subEnergies {};
    int subWrite = 0, subCount = 0, subsSinceReset = 0;

    std::array<uint32_t, histBins> intHist {}, lraHist {};
    std::array<double, histBins> binEnergy {};
    std::array<double, histBins> intEnergySum {};   // exact energy per bin (bins only quantise the gate)
    uint64_t intBlocks = 0, lraBlocks = 0;
    uint64_t samplesSinceReset = 0;

    // true peak
    std::vector<float> tpCoeffs;
    TruePeakDetector tpL, tpR;

    // smoothing (≈300 ms)
    double msCoeff = 0.0, msStateL = 0, msStateR = 0, lrState = 0;
    // VU: full-wave rectifier into a critically damped 2nd-order integrator
    // (two equal poles, tau 45 ms -> 99 % of the reading after 300 ms, IEC 60268-17)
    double vuCoeff = 0.0, vu1L = 0, vu2L = 0, vu1R = 0, vu2R = 0;
    float corrHold = 1.0f;

    // waveform history chunks
    int waveChunkPos = 0;
    WavePoint waveAcc;
    double waveRmsAcc = 0.0;
    float waveTpAcc = 0.0f;

    // silence detection
    int silentSamples = 0;

    std::atomic<bool> resetRequested { false }, tpResetRequested { false }, gapNoted { false };
};

} // namespace visualhzr
