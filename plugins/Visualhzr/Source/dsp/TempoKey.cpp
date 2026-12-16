#include "TempoKey.h"

namespace visualhzr
{

//==============================================================================
void TempoKeyCore::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    fftOrder = fs < 70000.0 ? 11 : 12;
    N = 1 << fftOrder;
    hop = N / 8;                                   // ~5.5 ms
    hopSeconds = (double) hop / fs;
    fft = std::make_unique<juce::dsp::FFT> (fftOrder);
    window.resize ((size_t) N);
    juce::dsp::WindowingFunction<float>::fillWindowingTables (window.data(), (size_t) N, juce::dsp::WindowingFunction<float>::hann, false);
    frame.assign ((size_t) (2 * N), 0.0f);
    prevLog.assign ((size_t) (N / 2 + 1), 0.0f);

    chromaOrder = fs < 70000.0 ? 14 : 15;
    Nc = 1 << chromaOrder;                         // ~0.34 s: semitones resolved down to ~65 Hz
    chromaHop = juce::roundToInt (fs * 0.2);
    chromaFft = std::make_unique<juce::dsp::FFT> (chromaOrder);
    chromaWindow.resize ((size_t) Nc);
    juce::dsp::WindowingFunction<float>::fillWindowingTables (chromaWindow.data(), (size_t) Nc, juce::dsp::WindowingFunction<float>::hann, false);
    chromaFrame.assign ((size_t) (2 * Nc), 0.0f);

    history.assign ((size_t) juce::nextPowerOfTwo (juce::jmax (N, Nc)), 0.0f);
    fluxCap = (size_t) std::ceil (12.0 / hopSeconds);
    flux.assign (fluxCap, 0.0f);
    reset();
}

void TempoKeyCore::reset()
{
    std::fill (history.begin(), history.end(), 0.0f);
    std::fill (prevLog.begin(), prevLog.end(), 0.0f);
    std::fill (flux.begin(), flux.end(), 0.0f);
    histPos = 0;
    sinceHop = sinceChroma = 0;
    samplesIn = voicedSamples = 0;
    fluxCount = fluxWrite = 0;
    chromaAcc.fill (0.0);
    chromaWeight = 0.0;
}

void TempoKeyCore::process (const float* mono, int n)
{
    const auto mask = history.size() - 1;
    for (int i = 0; i < n; ++i)
    {
        history[histPos] = mono[i];
        histPos = (histPos + 1) & mask;
        ++samplesIn;
        if (++sinceHop >= hop)        { sinceHop = 0; analyseFrame(); }
        if (++sinceChroma >= chromaHop) { sinceChroma = 0; analyseChroma(); }
    }
}

void TempoKeyCore::analyseFrame()
{
    // the last N samples, windowed
    const auto mask = history.size() - 1;
    double energy = 0.0;
    for (int i = 0; i < N; ++i)
    {
        const float x = history[(histPos + history.size() - (size_t) N + (size_t) i) & mask];
        energy += (double) x * x;
        frame[(size_t) i] = x * window[(size_t) i];
    }
    std::fill (frame.begin() + N, frame.end(), 0.0f);
    fft->performFrequencyOnlyForwardTransform (frame.data(), true);

    const bool voiced = std::sqrt (energy / N) > 1.0e-3;          // above -60 dBFS
    // onset strength: how much the (log-compressed) spectrum rose since the previous frame, up to 10 kHz
    const int kMax = juce::jmin (N / 2, juce::roundToInt (10000.0 * N / fs));
    const float norm = 4.0f / (float) N;                           // a sine of amplitude A peaks at A
    float sum = 0.0f;
    for (int k = 1; k <= kMax; ++k)
    {
        const float lg = std::log1p (100.0f * frame[(size_t) k] * norm);
        sum += juce::jmax (0.0f, lg - prevLog[(size_t) k]);
        prevLog[(size_t) k] = lg;
    }
    if (voiced) voicedSamples += (uint64_t) hop;
    flux[fluxWrite] = voiced ? sum : 0.0f;
    fluxWrite = (fluxWrite + 1) % fluxCap;
    fluxCount = juce::jmin (fluxCount + 1, fluxCap);
}

void TempoKeyCore::analyseChroma()
{
    const auto mask = history.size() - 1;
    double energy = 0.0;
    for (int i = 0; i < Nc; ++i)
    {
        const float x = history[(histPos + history.size() - (size_t) Nc + (size_t) i) & mask];
        energy += (double) x * x;
        chromaFrame[(size_t) i] = x * chromaWindow[(size_t) i];
    }
    if (std::sqrt (energy / Nc) < 1.0e-3) return;                // silence teaches nothing about the key
    std::fill (chromaFrame.begin() + Nc, chromaFrame.end(), 0.0f);
    chromaFft->performFrequencyOnlyForwardTransform (chromaFrame.data(), true);

    std::array<double, 12> c {};
    const float norm = 4.0f / (float) Nc;
    const int k0 = juce::jmax (1, (int) std::floor (55.0 * Nc / fs)), k1 = juce::jmin (Nc / 2, (int) std::ceil (2000.0 * Nc / fs));
    for (int k = k0; k <= k1; ++k)
    {
        const double f = (double) k * fs / Nc;
        const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
        const double nearest = std::round (midi);
        const double d = midi - nearest;
        const double w = std::cos (juce::MathConstants<double>::pi * d);   // full weight on a semitone, none half-way
        const int pc = ((int) nearest % 12 + 12) % 12;
        c[(size_t) pc] += w * w * std::log1p (1000.0 * chromaFrame[(size_t) k] * norm);
    }
    double total = 0.0;
    for (auto v : c) total += v;
    if (total <= 0.0) return;
    // ~25 s memory; every frame with sound counts the same, however loud
    const double decay = std::exp (-0.2 / 25.0);
    for (size_t i = 0; i < 12; ++i) chromaAcc[i] = chromaAcc[i] * decay + c[i] / total;
    chromaWeight = chromaWeight * decay + 1.0;
}

//==============================================================================
TempoKeyCore::Result TempoKeyCore::estimate() const
{
    Result res;
    res.secondsHeard = (float) ((double) voicedSamples / fs);

    // ---- tempo
    const size_t M = juce::jmin (fluxCount, (size_t) std::round (10.0 / hopSeconds));
    if (res.secondsHeard >= 4.0f && M >= (size_t) (4.0 / hopSeconds))
    {
        std::vector<float> o (M);
        for (size_t i = 0; i < M; ++i)
            o[i] = flux[(fluxWrite + fluxCap - M + i) % fluxCap];
        // remove the slow trend (a local mean over ~0.4 s) and keep only the rises
        const int halfW = juce::jmax (1, (int) std::round (0.2 / hopSeconds));
        std::vector<float> d (M);
        {
            double acc = 0.0; int count = 0;
            int lo = 0, hi = -1;
            for (int i = 0; i < (int) M; ++i)
            {
                while (hi < juce::jmin ((int) M - 1, i + halfW)) { ++hi; acc += o[(size_t) hi]; ++count; }
                while (lo < i - halfW) { acc -= o[(size_t) lo]; ++lo; --count; }
                d[(size_t) i] = juce::jmax (0.0f, o[(size_t) i] - (float) (acc / juce::jmax (1, count)));
            }
        }
        const int Lmin = juce::jmax (2, (int) std::floor (60.0 / (220.0 * hopSeconds)));
        const int Lmax = (int) std::ceil (60.0 / (55.0 * hopSeconds));
        const int Ltop = juce::jmin ((int) M - 2, 4 * Lmax + 3);
        std::vector<double> acf ((size_t) Ltop + 2, 0.0);
        for (int L = 0; L <= Ltop + 1 && L < (int) M; ++L)
        {
            double s = 0.0;
            for (size_t i = (size_t) L; i < M; ++i) s += (double) d[i] * d[i - (size_t) L];
            acf[(size_t) L] = s / (double) (M - (size_t) L);
        }
        auto bpmFor = [this] (double lag) { return 60.0 / (lag * hopSeconds); };
        auto prior = [] (double bpm) { const double o2 = std::log2 (bpm / 120.0); return std::exp (-0.5 * o2 * o2); };

        int best = -1;
        double bestScore = 0.0;
        for (int L = Lmin; L <= juce::jmin (Lmax, Ltop - 1); ++L)
        {
            if (acf[(size_t) L] < acf[(size_t) L - 1] || acf[(size_t) L] < acf[(size_t) L + 1]) continue;   // local peaks only
            const double sc = acf[(size_t) L] * prior (bpmFor (L));
            if (sc > bestScore) { bestScore = sc; best = L; }
        }
        if (best > 0 && acf[0] > 0.0)
        {
            // the period, refined on the peaks at 1, 2, 3 and 4 periods (each k times more precise)
            auto peakNear = [&] (double centre, double& height)
            {
                const int c = (int) std::round (centre);
                int l = c;
                for (int j = c - 2; j <= c + 2; ++j)
                    if (j >= 1 && j <= Ltop && acf[(size_t) j] > acf[(size_t) l]) l = j;
                if (l < 1 || l > Ltop) { height = 0.0; return centre; }
                const double a = acf[(size_t) l - 1], b = acf[(size_t) l], cc = acf[(size_t) l + 1];
                const double den = a - 2.0 * b + cc;
                height = b;
                return den < 0.0 ? (double) l + 0.5 * (a - cc) / den : (double) l;
            };
            double sumW = 0.0, sumP = 0.0, period = best;
            for (int k = 1; k <= 4; ++k)
            {
                if (k * best + 2 > Ltop) break;
                double h = 0.0;
                const double p = peakNear (period * k, h);
                if (h <= 0.0) continue;
                sumW += h; sumP += h * p / k;
                period = sumP / sumW;                      // each step refines where to look next
            }
            // music with dense drums at a fast tempo (drum'n'bass, 160-180) reads as its half too:
            // when the pulse at double speed is strong and stays at or under 180 BPM, show the faster one
            {
                double hDouble = 0.0;
                const double pd = peakNear (period * 0.5, hDouble);
                if (bpmFor (pd) <= 180.0 && hDouble >= 0.55 * acf[(size_t) best])
                {
                    res.altBpm = (float) bpmFor (period);
                    period = pd;
                    // refine the new period on its own multiples
                    double sw = 0.0, sp = 0.0, per = period;
                    for (int k = 1; k <= 4 && k * per + 2 <= Ltop; ++k)
                    {
                        double h = 0.0;
                        const double p = peakNear (per * k, h);
                        if (h <= 0.0) continue;
                        sw += h; sp += h * p / k;
                        per = sp / sw;
                    }
                    period = per;
                }
            }
            res.bpm = (float) bpmFor (period);

            // confidence: how far the beat peak stands above the typical correlation
            std::vector<double> band (acf.begin() + Lmin, acf.begin() + juce::jmin (Lmax, Ltop) + 1);
            std::nth_element (band.begin(), band.begin() + (long) band.size() / 2, band.end());
            const double median = band[band.size() / 2];
            res.confidence = (float) juce::jlimit (0.0, 1.0, (acf[(size_t) best] - median) / juce::jmax (1.0e-12, acf[0] - median) * 1.4);

            // half or double tempo almost as likely?  say so
            for (double f : { 2.0, 0.5 })
                if (res.altBpm <= 0.0f)
                {
                    const double alt = period / f;
                    const double altBpm = bpmFor (alt);
                    if (altBpm < 55.0 || altBpm > 220.0 || alt + 2 > Ltop) continue;
                    double h = 0.0;
                    peakNear (alt, h);
                    if (h * prior (altBpm) >= 0.8 * bestScore) res.altBpm = (float) altBpm;
                }

            // where the beats fall: the phase whose comb collects the most onset strength
            const int P = juce::jmax (1, (int) std::round (period));
            int bestPhase = 0;
            double bestSum = -1.0;
            for (int ph = 0; ph < P; ++ph)
            {
                double s = 0.0;
                for (double t = (double) M - 1.0 - ph; t >= 0.0; t -= period) s += d[(size_t) t];
                if (s > bestSum) { bestSum = s; bestPhase = ph; }
            }
            res.lastBeatSeconds = streamSeconds() - (double) bestPhase * hopSeconds - (double) (N / 2) / fs;
        }
    }

    // ---- key
    if (chromaWeight > 8.0)                       // a couple of seconds of sound at least
    {
        double mx = 0.0;
        for (auto v : chromaAcc) mx = juce::jmax (mx, v);
        for (size_t i = 0; i < 12; ++i) res.chroma[i] = mx > 0.0 ? (float) (chromaAcc[i] / mx) : 0.0f;

        static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        auto pearson = [&] (const double* prof, int root)
        {
            double mx2 = 0, my = 0;
            for (int i = 0; i < 12; ++i) { mx2 += chromaAcc[(size_t) ((i + root) % 12)]; my += prof[i]; }
            mx2 /= 12.0; my /= 12.0;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                const double x = chromaAcc[(size_t) ((i + root) % 12)] - mx2, y = prof[i] - my;
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            return sxx > 0.0 && syy > 0.0 ? sxy / std::sqrt (sxx * syy) : 0.0;
        };
        double r1 = -2.0, r2 = -2.0;
        for (int root = 0; root < 12; ++root)
            for (int m = 0; m < 2; ++m)
            {
                const double r = pearson (m == 0 ? major : minor, root);
                if (r > r1) { r2 = r1; r1 = r; res.key = root; res.minor = m == 1; }
                else if (r > r2) r2 = r;
            }
        // confident when the best key fits well and clearly better than the runner-up
        res.keyConfidence = (float) (juce::jlimit (0.0, 1.0, r1) * juce::jlimit (0.0, 1.0, (r1 - r2) / 0.12 + 0.25));
    }
    return res;
}

juce::String TempoKeyCore::keyName (int key, bool minor)
{
    static const char* majorNames[] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    static const char* minorNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "G#", "A", "Bb", "B" };
    if (key < 0 || key > 11) return "--";
    return juce::String (minor ? minorNames[key] : majorNames[key]) + (minor ? " minor" : " major");
}

juce::String TempoKeyCore::camelot (int key, bool minor)
{
    static const int majorNum[] = { 8, 3, 10, 5, 12, 7, 2, 9, 4, 11, 6, 1 };
    static const int minorNum[] = { 5, 12, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10 };
    if (key < 0 || key > 11) return "--";
    return juce::String (minor ? minorNum[key] : majorNum[key]) + (minor ? "A" : "B");
}

} // namespace visualhzr
