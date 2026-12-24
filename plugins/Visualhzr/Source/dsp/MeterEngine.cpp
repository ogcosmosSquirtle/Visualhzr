#include "MeterEngine.h"

namespace visualhzr
{

MeterEngine::MeterEngine()
{
    for (int i = 0; i < histBins; ++i)
    {
        const double lufs = -70.0 + ((double) i + 0.5) / 10.0;
        binEnergy[(size_t) i] = std::pow (10.0, (lufs + 0.691) / 10.0);
    }
    prepare (48000.0, 2);
}

//==============================================================================
void MeterEngine::prepare (double sampleRate, int numInputChannels)
{
    fs = sampleRate > 0 ? sampleRate : 48000.0;
    numChannels = juce::jlimit (1, 2, numInputChannels);

    // --- K-weighting (ITU-R BS.1770-4), coefficients derived for any sample rate
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K  = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        Biquad pre;
        pre.b0 = (Vh + Vb * K / Q + K * K) / a0;
        pre.b1 = 2.0 * (K * K - Vh) / a0;
        pre.b2 = (Vh - Vb * K / Q + K * K) / a0;
        pre.a1 = 2.0 * (K * K - 1.0) / a0;
        pre.a2 = (1.0 - K / Q + K * K) / a0;
        kPreL = kPreR = pre;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K  = std::tan (juce::MathConstants<double>::pi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        Biquad rlb;
        rlb.b0 = 1.0; rlb.b1 = -2.0; rlb.b2 = 1.0;
        rlb.a1 = 2.0 * (K * K - 1.0) / a0;
        rlb.a2 = (1.0 - K / Q + K * K) / a0;
        kRlbL = kRlbR = rlb;
    }

    subBlockLen = juce::jmax (1, (int) std::round (fs * 0.1));

    // --- true-peak interpolator: Kaiser-windowed sinc on a uniform grid (see TruePeakDetector)
    const int os = fs < 80000.0 ? 8 : (fs < 160000.0 ? 4 : 2);
    const int taps = 24;
    tpCoeffs.assign ((size_t) (os * taps), 0.0f);
    {
        const double beta = 7.0, half = taps * 0.5;
        auto besselI0 = [] (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) { term *= (x * 0.5 / k) * (x * 0.5 / k); sum += term; }
            return sum;
        };
        const double i0b = besselI0 (beta);
        for (int q = 1; q < os; ++q)
        {
            // the point q/os of a sample after the centre sample s[n - taps/2]; tap j holds s[n - j]
            double sum = 0.0;
            std::vector<double> c ((size_t) taps);
            for (int j = 0; j < taps; ++j)
            {
                const double u = (double) j - half + (double) q / (double) os;
                const double sinc = std::abs (u) < 1.0e-12 ? 1.0 : std::sin (juce::MathConstants<double>::pi * u) / (juce::MathConstants<double>::pi * u);
                const double r = u / half;
                const double w = std::abs (r) < 1.0 ? besselI0 (beta * std::sqrt (1.0 - r * r)) / i0b : 0.0;
                c[(size_t) j] = sinc * w;
                sum += c[(size_t) j];
            }
            for (int j = 0; j < taps; ++j)
                tpCoeffs[(size_t) (q * taps + j)] = (float) (c[(size_t) j] / sum);     // unity gain at DC
        }
    }
    tpL.prepare (os, tpCoeffs, taps);
    tpR.prepare (os, tpCoeffs, taps);

    msCoeff = 1.0 - std::exp (-1.0 / (0.3 * fs));
    vuCoeff = 1.0 - std::exp (-1.0 / (0.0452 * fs));

    subEnergies.fill (0.0);
    subWrite = subCount = 0;
    subSum = 0.0;
    subBlockPos = 0;
    doReset();
    msStateL = msStateR = lrState = 0;
    vu1L = vu2L = vu1R = vu2R = 0;
    silentSamples = 0;
}

//==============================================================================
void MeterEngine::TruePeakDetector::prepare (int oversampling, const std::vector<float>& coeffs, int tapsPerPhase)
{
    os = oversampling;
    taps = juce::jmin (tapsPerPhase, 32);
    h = &coeffs;
    reset();
}

void MeterEngine::TruePeakDetector::reset() noexcept
{
    hist.fill (0.0f);
    pos = heard = 0;
    g1 = g2 = 0.0f;
}

float MeterEngine::TruePeakDetector::process (float x) noexcept
{
    if (os <= 1 || h == nullptr) return std::abs (x);

    // mirrored history: hist[pos] and hist[pos + taps] both hold the newest sample
    pos = (pos == 0 ? taps : pos) - 1;
    hist[(size_t) pos] = x;
    hist[(size_t) (pos + taps)] = x;
    if (heard < taps && ++heard < taps)
        return std::abs (x);                 // what came before the first samples is not known: read only the samples
    const float* xs = hist.data() + pos;     // xs[0] newest ... xs[taps-1] oldest
    const float* c = h->data();

    float peak = 0.0f;
    // the grid points arrive in time order; whenever the middle one of the last three is a local
    // maximum, the parabola through the three gives the peak between grid points
    auto push = [&] (float g) noexcept
    {
        const float a = std::abs (g1), b = std::abs (g2), d = std::abs (g);
        if (b > 0.0f && b >= a && b >= d)
        {
            const float sgn = g2 >= 0.0f ? 1.0f : -1.0f;
            const float y0 = sgn * g1, y1 = sgn * g2, y2 = sgn * g;
            const float den = y0 - 2.0f * y1 + y2;
            float v = y1;
            if (den < 0.0f && y0 > 0.0f && y2 > 0.0f)
                v = y1 - (y0 - y2) * (y0 - y2) / (8.0f * den);
            peak = juce::jmax (peak, v);
        }
        peak = juce::jmax (peak, d);
        g1 = g2;
        g2 = g;
    };

    push (xs[taps / 2]);                     // the centre sample itself
    for (int q = 1; q < os; ++q)             // then the points between it and the next sample
    {
        const float* cq = c + q * taps;
        // four independent partial sums: lets the compiler use SIMD / pipelining (taps is a multiple of 4)
        float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
        for (int k = 0; k < taps; k += 4)
        {
            a0 += cq[k]     * xs[k];
            a1 += cq[k + 1] * xs[k + 1];
            a2 += cq[k + 2] * xs[k + 2];
            a3 += cq[k + 3] * xs[k + 3];
        }
        push ((a0 + a1) + (a2 + a3));
    }
    return peak;
}

//==============================================================================
void MeterEngine::doReset() noexcept
{
    intHist.fill (0);
    intEnergySum.fill (0.0);
    lraHist.fill (0);
    intBlocks = lraBlocks = 0;
    subsSinceReset = 0;
    samplesSinceReset = 0;

    out.integrated = -120.0f;
    out.lra = 0.0f;
    out.momentaryMax = -120.0f;
    out.shortTermMax = -120.0f;
    out.truePeakMax = 0.0f;
    out.programmePeak = 0.0f;
    out.samplePeakMax = 0.0f;
    out.clipCount = 0;
    out.measuredSeconds = 0.0;
    out.soundSeconds = 0.0;
}

void MeterEngine::process (const float* left, const float* right, int n) noexcept
{
    if (resetRequested.exchange (false))
        doReset();
    if (tpResetRequested.exchange (false))
    {
        out.truePeakMax = 0.0f;
        out.samplePeakMax = 0.0f;
        out.clipCount = 0;
    }
    if (gapNoted.exchange (false))
    {
        tpL.reset();
        tpR.reset();
    }

    if (right == nullptr) right = left;
    const bool stereo = numChannels > 1 && right != left;
    const double chanGainR = numChannels > 1 ? 1.0 : 0.0;   // mono: measure one channel only

    float pkL = 0, pkR = 0, tpkL = 0, tpkR = 0;
    uint32_t clips = 0;
    bool anySignal = false;

    double msL = msStateL, msR = msStateR, lr = lrState;
    const double a = msCoeff;
    double v1L = vu1L, v2L = vu2L, v1R = vu1R, v2R = vu2R;
    const double vc = vuCoeff;

    for (int i = 0; i < n; ++i)
    {
        const float xl = left[i];
        const float xr = right[i];
        const float al = std::abs (xl), ar = std::abs (xr);

        pkL = juce::jmax (pkL, al);
        pkR = juce::jmax (pkR, ar);
        if (al >= 1.0f || ar >= 1.0f) ++clips;
        if (al > 1.0e-5f || ar > 1.0e-5f) anySignal = true;

        const float tl = tpL.process (xl), tr = stereo ? tpR.process (xr) : tl;
        tpkL = juce::jmax (tpkL, tl);
        tpkR = juce::jmax (tpkR, tr);
        waveTpAcc = juce::jmax (waveTpAcc, tl, tr);

        // ~300 ms mean square + cross term for correlation
        msL += a * ((double) xl * xl - msL);
        msR += a * ((double) xr * xr - msR);
        lr  += a * ((double) xl * xr - lr);

        // VU needle
        v1L += vc * ((double) al - v1L);  v2L += vc * (v1L - v2L);
        v1R += vc * ((double) ar - v1R);  v2R += vc * (v1R - v2R);

        // K-weighted energy for loudness
        const double kl = kRlbL.process (kPreL.process (xl));
        double e = kl * kl;
        if (chanGainR > 0.0)
        {
            const double kr = kRlbR.process (kPreR.process (xr));
            e += kr * kr;
        }
        subSum += e;

        if (++subBlockPos >= subBlockLen)
            finishSubBlock();

        // waveform history (min/max per 256 samples)
        if (waveChunkPos == 0)
            waveAcc = { xl, xl, xr, xr, 0.0f };
        else
        {
            waveAcc.minL = juce::jmin (waveAcc.minL, xl); waveAcc.maxL = juce::jmax (waveAcc.maxL, xl);
            waveAcc.minR = juce::jmin (waveAcc.minR, xr); waveAcc.maxR = juce::jmax (waveAcc.maxR, xr);
        }
        waveRmsAcc += 0.5 * ((double) xl * xl + (double) xr * xr);
        if (++waveChunkPos >= 256)
        {
            waveAcc.rms = (float) std::sqrt (waveRmsAcc / 256.0);
            waveAcc.truePeak = waveTpAcc;          // so the dBTP ceiling is judged on true peaks, not samples
            waveHistory.push (waveAcc);
            waveChunkPos = 0;
            waveRmsAcc = 0.0;
            waveTpAcc = 0.0f;
        }
    }

    // avoid denormals in long silences
    if (msL < 1.0e-20) msL = 0;
    if (msR < 1.0e-20) msR = 0;
    if (std::abs (lr) < 1.0e-20) lr = 0;
    msStateL = msL; msStateR = msR; lrState = lr;
    if (v2L < 1.0e-12) v1L = v2L = 0;
    if (v2R < 1.0e-12) v1R = v2R = 0;
    vu1L = v1L; vu2L = v2L; vu1R = v1R; vu2R = v2R;
    // Calibration (AES17, the usual "0 VU = -18 dBFS" convention): a sine reads its peak level in dBFS,
    // i.e. a -18 dBFS sine sits on 0 VU.  The needle integrates the rectified average (0.6366 A for a
    // sine), hence pi / 2.
    constexpr double vuCal = 1.5707963268;
    out.vuL.store ((float) (v2L * vuCal), std::memory_order_relaxed);
    out.vuR.store ((float) ((stereo ? v2R : v2L) * vuCal), std::memory_order_relaxed);

    samplesSinceReset += (uint64_t) n;

    // --- publish
    suite::atomicMax (out.peakL, pkL);
    suite::atomicMax (out.peakR, pkR);
    suite::atomicMax (out.truePeakL, tpkL);
    suite::atomicMax (out.truePeakR, tpkR);
    suite::atomicMax (out.truePeakMax, juce::jmax (tpkL, tpkR));
    suite::atomicMax (out.programmePeak, juce::jmax (tpkL, tpkR));
    suite::atomicMax (out.samplePeakMax, juce::jmax (pkL, pkR));
    if (clips > 0) out.clipCount.fetch_add (clips, std::memory_order_relaxed);

    out.msL.store ((float) msL, std::memory_order_relaxed);
    out.msR.store ((float) msR, std::memory_order_relaxed);

    const double denom = std::sqrt (msL * msR);
    const bool hasEnergy = (msL + msR) > 1.0e-9;          // ≈ -90 dBFS
    if (hasEnergy)
        // one channel silent: correlation is undefined -> show 0 (as reference meters do)
        corrHold = denom > 1.0e-12 ? (float) juce::jlimit (-1.0, 1.0, lr / denom) : 0.0f;
    out.correlation.store (hasEnergy ? corrHold : 1.0f, std::memory_order_relaxed);

    const double mid  = (msL + msR + 2.0 * lr) * 0.25;
    const double side = (msL + msR - 2.0 * lr) * 0.25;
    out.width.store (hasEnergy ? (float) juce::jlimit (0.0, 1.0, side / juce::jmax (1.0e-12, mid + side)) : 0.0f, std::memory_order_relaxed);
    out.balance.store (hasEnergy ? (float) juce::jlimit (-1.0, 1.0, (msR - msL) / juce::jmax (1.0e-12, msL + msR)) : 0.0f, std::memory_order_relaxed);

    // silence: wake instantly, fall asleep after 0.4 s
    if (anySignal) silentSamples = 0;
    else silentSamples = (int) juce::jmin<int64_t> ((int64_t) silentSamples + n, (int64_t) fs * 10);
    out.silent.store (silentSamples > (int) (fs * 0.4), std::memory_order_relaxed);

    out.blockCounter.fetch_add (1, std::memory_order_release);
}

//==============================================================================
void MeterEngine::finishSubBlock() noexcept
{
    subEnergies[(size_t) subWrite] = subSum / (double) subBlockLen;
    subWrite = (subWrite + 1) % (int) subEnergies.size();
    subCount = juce::jmin (subCount + 1, 1 << 30);
    subsSinceReset = juce::jmin (subsSinceReset + 1, 1 << 30);
    subSum = 0.0;
    subBlockPos = 0;

    auto meanOfLast = [this] (int count)
    {
        count = juce::jmin (count, subCount, (int) subEnergies.size());
        if (count <= 0) return 0.0;
        double s = 0.0;
        for (int i = 1; i <= count; ++i)
            s += subEnergies[(size_t) ((subWrite - i + (int) subEnergies.size()) % (int) subEnergies.size())];
        return s / (double) count;
    };

    const auto mLufs = energyToLufs (meanOfLast (4));
    const auto sLufs = energyToLufs (meanOfLast (30));

    out.momentary.store (subCount >= 4 ? mLufs : -120.0f, std::memory_order_relaxed);
    out.shortTerm.store (subCount >= 4 ? sLufs : -120.0f, std::memory_order_relaxed);   // ramps in during first 3 s
    loudnessHistory.push ({ subCount >= 4 ? mLufs : -120.0f, subCount >= 4 ? sLufs : -120.0f });

    if (subCount >= 4 && subsSinceReset >= 4)
    {
        if (mLufs > out.momentaryMax.load()) out.momentaryMax.store (mLufs);

        // gated integrated loudness: 400 ms blocks with 75 % overlap
        if (mLufs > -70.0f)
        {
            const auto bin = (size_t) binFor (mLufs);
            ++intHist[bin];
            intEnergySum[bin] += meanOfLast (4);
            ++intBlocks;
        }
        out.integrated.store (computeIntegrated(), std::memory_order_relaxed);
        out.soundSeconds.store ((double) intBlocks * 0.1, std::memory_order_relaxed);
    }

    if (subCount >= 30 && subsSinceReset >= 30)
    {
        if (sLufs > out.shortTermMax.load()) out.shortTermMax.store (sLufs);
        if (sLufs > -70.0f)
        {
            ++lraHist[(size_t) binFor (sLufs)];
            ++lraBlocks;
        }
        out.lra.store (computeLRA(), std::memory_order_relaxed);
    }

    out.measuredSeconds.store ((double) samplesSinceReset / fs, std::memory_order_relaxed);
}

float MeterEngine::computeIntegrated() const noexcept
{
    if (intBlocks == 0) return -120.0f;

    double sum = 0.0; uint64_t count = 0;
    for (int i = 0; i < histBins; ++i)
        if (const auto c = intHist[(size_t) i]) { sum += intEnergySum[(size_t) i]; count += c; }
    if (count == 0) return -120.0f;

    const auto relGate = energyToLufs (sum / (double) count) - 10.0f;
    const int start = binFor (relGate) + ((-70.0f + (float) binFor (relGate) / 10.0f) < relGate ? 1 : 0);

    sum = 0.0; count = 0;
    for (int i = juce::jmax (0, start); i < histBins; ++i)
        if (const auto c = intHist[(size_t) i]) { sum += intEnergySum[(size_t) i]; count += c; }

    return count > 0 ? energyToLufs (sum / (double) count) : -120.0f;
}

float MeterEngine::computeLRA() const noexcept
{
    if (lraBlocks < 2) return 0.0f;

    double sum = 0.0; uint64_t count = 0;
    for (int i = 0; i < histBins; ++i)
        if (const auto c = lraHist[(size_t) i]) { sum += c * binEnergy[(size_t) i]; count += c; }
    if (count == 0) return 0.0f;

    const auto relGate = energyToLufs (sum / (double) count) - 20.0f;
    const int start = juce::jmax (0, binFor (relGate));

    uint64_t total = 0;
    for (int i = start; i < histBins; ++i) total += lraHist[(size_t) i];
    if (total < 2) return 0.0f;

    const auto lowIdx  = (uint64_t) std::llround ((double) (total - 1) * 0.10);
    const auto highIdx = (uint64_t) std::llround ((double) (total - 1) * 0.95);
    int lowBin = -1, highBin = -1;
    uint64_t acc = 0;
    for (int i = start; i < histBins; ++i)
    {
        acc += lraHist[(size_t) i];
        if (lowBin < 0 && acc > lowIdx)  lowBin = i;
        if (highBin < 0 && acc > highIdx) { highBin = i; break; }
    }
    if (lowBin < 0 || highBin < 0) return 0.0f;
    return (float) (highBin - lowBin) / 10.0f;
}

} // namespace visualhzr
