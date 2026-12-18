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
    fluxMid.assign (fluxCap, 0.0f);
    fluxHi.assign (fluxCap, 0.0f);
    reset();
}

void TempoKeyCore::reset()
{
    std::fill (history.begin(), history.end(), 0.0f);
    std::fill (prevLog.begin(), prevLog.end(), 0.0f);
    std::fill (flux.begin(), flux.end(), 0.0f);
    std::fill (fluxMid.begin(), fluxMid.end(), 0.0f);
    std::fill (fluxHi.begin(), fluxHi.end(), 0.0f);
    histPos = 0;
    sinceHop = sinceChroma = 0;
    samplesIn = voicedSamples = 0;
    fluxCount = fluxWrite = 0;
    chromaAcc.fill (0.0);
    chromaWeight = 0.0;
    tuneRe = tuneIm = 0.0;
    silentChroma = 0;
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
    const int kLow = juce::roundToInt (200.0 * N / fs);             // kicks and bass below
    const int kMid = juce::roundToInt (5000.0 * N / fs);            // snares and claps up to here, hats above
    const float norm = 4.0f / (float) N;                           // a sine of amplitude A peaks at A
    float sumLo = 0.0f, sumMid = 0.0f, sumHi = 0.0f;
    for (int k = 1; k <= kMax; ++k)
    {
        const float lg = std::log1p (100.0f * frame[(size_t) k] * norm);
        (k <= kLow ? sumLo : (k <= kMid ? sumMid : sumHi)) += juce::jmax (0.0f, lg - prevLog[(size_t) k]);
        prevLog[(size_t) k] = lg;
    }
    if (voiced) voicedSamples += (uint64_t) hop;
    flux[fluxWrite] = voiced ? sumLo : 0.0f;
    fluxMid[fluxWrite] = voiced ? sumMid : 0.0f;
    fluxHi[fluxWrite] = voiced ? sumHi : 0.0f;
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
    if (std::sqrt (energy / Nc) < 1.0e-3)
    {
        // silence teaches nothing about the key (the last reading stays on show meanwhile)
        ++silentChroma;
        return;
    }
    if (silentChroma >= 10)
    {
        // sound after two seconds of silence: a new song, start the key afresh
        chromaAcc.fill (0.0);
        bassAcc.fill (0.0);
        chromaWeight = 0.0;
        tuneRe = tuneIm = 0.0;
    }
    silentChroma = 0;
    std::fill (chromaFrame.begin() + Nc, chromaFrame.end(), 0.0f);
    chromaFft->performFrequencyOnlyForwardTransform (chromaFrame.data(), true);
    const float norm = 4.0f / (float) Nc;
    const double binHz = fs / Nc;
    auto X = [&] (int k) { return (double) chromaFrame[(size_t) k] * norm; };

    // ---- tuning: where the spectral peaks (80 Hz - 2 kHz) sit against the 440 Hz grid, a circular
    // mean weighted by their size, over about a minute
    {
        const int k0 = juce::jmax (2, (int) (80.0 / binHz)), k1 = juce::jmin (Nc / 2 - 2, (int) (2000.0 / binHz));
        double mx = 0.0;
        for (int k = k0; k <= k1; ++k) mx = juce::jmax (mx, X (k));
        const double decay = std::exp (-0.2 / 60.0);
        tuneRe *= decay; tuneIm *= decay;
        for (int k = k0; k <= k1; ++k)
        {
            const double m = X (k);
            if (m <= 0.02 * mx || m <= X (k - 1) || m < X (k + 1)) continue;
            const double a = std::log (X (k - 1) + 1e-12), b = std::log (m + 1e-12), c = std::log (X (k + 1) + 1e-12);
            const double den = a - 2.0 * b + c;
            const double f = ((double) k + (den < 0.0 ? 0.5 * (a - c) / den : 0.0)) * binHz;
            double dev = 12.0 * std::log2 (f / 440.0);
            dev -= std::round (dev);
            tuneRe += m * std::cos (juce::MathConstants<double>::twoPi * dev);
            tuneIm += m * std::sin (juce::MathConstants<double>::twoPi * dev);
        }
    }
    const double tuning = std::abs (tuneRe) + std::abs (tuneIm) > 0.0 ? std::atan2 (tuneIm, tuneRe) / juce::MathConstants<double>::twoPi : 0.0;   // in semitones

    // ---- the spectrum gathered into semitones, E1 (MIDI 28) to E7 (100), on the measured tuning
    constexpr int m0 = 28, m1 = 100;
    semis.assign ((size_t) (m1 - m0 + 1), 0.0);
    {
        const int k0 = juce::jmax (1, (int) std::floor (440.0 * std::pow (2.0, (m0 - 0.5 - 69.0 + tuning) / 12.0) / binHz));
        const int k1 = juce::jmin (Nc / 2, (int) std::ceil (440.0 * std::pow (2.0, (m1 + 0.5 - 69.0 + tuning) / 12.0) / binHz));
        for (int k = k0; k <= k1; ++k)
        {
            const double midi = 69.0 + 12.0 * std::log2 ((double) k * binHz / 440.0) - tuning;
            const double nearest = std::round (midi);
            if (nearest < m0 || nearest > m1) continue;
            const double w = std::cos (juce::MathConstants<double>::pi * (midi - nearest));   // full weight on the note, none half-way
            const double v = X (k);
            semis[(size_t) ((int) nearest - m0)] += w * w * v * v;
        }
        for (auto& v : semis) v = std::sqrt (v);
    }
    // ---- the lowest octaves: below ~80 Hz a 0.34 s window cannot tell one semitone from the next
    // (and that is where kick drums live), so E1..D#2 is left out - a bass note there still counts
    // through its harmonics.  Up to C3, what spreads over many semitones at once (a kick's pitch
    // sweep, a rumble) is taken away: only notes that stand out of their surroundings remain
    {
        const auto orig = semis;
        constexpr int lowEnd = 48 - m0;                                  // C3
        std::array<double, 13> win {};
        for (int m = 0; m < lowEnd; ++m)
        {
            for (int j = -6; j <= 6; ++j)
                win[(size_t) (j + 6)] = orig[(size_t) juce::jlimit (0, (int) orig.size() - 1, m + j)];
            std::nth_element (win.begin(), win.begin() + 6, win.end());
            semis[(size_t) m] = juce::jmax (0.0, orig[(size_t) m] - 1.5 * win[6]);
        }
        for (int m = 0; m < 40 - m0; ++m) semis[(size_t) m] = 0.0;      // below E2
    }
    // ---- each note claims its harmonics, from the lowest up: the 3rd harmonic of a note is not
    // another note a fifth above (that tilted the keys towards their dominant)
    {
        static const int harm[] = { 12, 19, 24, 28, 31, 34, 36 };      // harmonics 2..8, in semitones
        constexpr double alpha = 0.6;
        for (size_t m = 0; m < semis.size(); ++m)
        {
            const double a = semis[m];
            if (a <= 0.0) continue;
            for (int h = 0; h < 7; ++h)
            {
                const size_t j = m + (size_t) harm[h];
                if (j >= semis.size()) break;
                semis[j] = juce::jmax (0.0, semis[j] - a * alpha * 2.0 / (double) (h + 2));
            }
        }
    }
    std::array<double, 12> c {};
    for (size_t m = 0; m < semis.size(); ++m)
        c[(size_t) (((int) m + m0) % 12)] += std::sqrt (semis[m]);
    double total = 0.0;
    for (auto v : c) total += v;
    if (total <= 0.0) return;
    // ~45 s memory; every frame with sound counts the same, however loud
    const double decay = std::exp (-0.2 / 45.0);
    for (size_t i = 0; i < 12; ++i) chromaAcc[i] = chromaAcc[i] * decay + c[i] / total;
    chromaWeight = chromaWeight * decay + 1.0;
    {
        std::array<double, 12> b {};
        double bt = 0.0;
        for (int m = 40; m <= 55; ++m)                                      // E2 .. G3
        {
            const double v = semis[(size_t) (m - m0)];
            b[(size_t) (m % 12)] += v; bt += v;
        }
        for (size_t i = 0; i < 12; ++i) bassAcc[i] = bassAcc[i] * decay + (bt > 0.0 ? b[i] / bt : 0.0);
    }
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
        // the three bands, each scaled by its own mean, so kicks, claps and hats count the same
        std::vector<float> o (M);
        double meanLo = 0.0, meanMid = 0.0, meanHi = 0.0;
        for (size_t i = 0; i < M; ++i)
        {
            const size_t ix = (fluxWrite + fluxCap - M + i) % fluxCap;
            meanLo += flux[ix]; meanMid += fluxMid[ix]; meanHi += fluxHi[ix];
        }
        meanLo  = juce::jmax (1.0e-9, meanLo  / (double) M);
        meanMid = juce::jmax (1.0e-9, meanMid / (double) M);
        meanHi  = juce::jmax (1.0e-9, meanHi  / (double) M);
        for (size_t i = 0; i < M; ++i)
        {
            const size_t ix = (fluxWrite + fluxCap - M + i) % fluxCap;
            o[i] = (float) (flux[ix] / meanLo + fluxMid[ix] / meanMid + fluxHi[ix] / meanHi);
        }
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

        // every tempo is scored by the repetition at its beat and at its bar, a little at its half beat
        auto A = [&] (double lag)
        {
            const int i = (int) std::floor (lag);
            if (i < 0 || i + 1 > Ltop + 1) return 0.0;
            const double f = lag - i;
            return acf[(size_t) i] * (1.0 - f) + acf[(size_t) i + 1] * f;
        };
        auto score = [&] (double bpm)
        {
            const double P = 60.0 / (bpm * hopSeconds);
            return (A (P) + A (4.0 * P) + 0.25 * A (0.5 * P)) * prior (bpm);
        };
        double bestBpm = 0.0, bestScore = 0.0;
        for (double b = 55.0; b <= 220.0; b += 0.25)
        {
            const double sc = score (b);
            if (sc > bestScore) { bestScore = sc; bestBpm = b; }
        }
        const int best = bestBpm > 0.0 ? juce::jlimit (Lmin, Ltop - 1, (int) std::round (60.0 / (bestBpm * hopSeconds))) : -1;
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
            double sumW = 0.0, sumP = 0.0, period = 60.0 / (bestBpm * hopSeconds);
            for (int k = 1; k <= 4; ++k)
            {
                if (k * best + 2 > Ltop) break;
                double h = 0.0;
                const double p = peakNear (period * k, h);
                if (h <= 0.0) continue;
                sumW += h; sumP += h * p / k;
                period = sumP / sumW;                      // each step refines where to look next
            }
            // the period, fitted finely: a comb of beats laid along the whole window (onsets slightly blurred
            // so it can sit between hops), the period and phase that collect the most onset strength.  The
            // peaks of the autocorrelation alone left up to 0.05 BPM of error (a DAW's 140 could show 139.9)
            {
                std::vector<float> sm (M, 0.0f);
                {
                    const float k3[] = { 0.06f, 0.24f, 0.4f, 0.24f, 0.06f };           // ~1.5 hops of blur
                    for (int i = 0; i < (int) M; ++i)
                    {
                        float acc2 = 0.0f;
                        for (int j = -2; j <= 2; ++j)
                            acc2 += k3[j + 2] * d[(size_t) juce::jlimit (0, (int) M - 1, i + j)];
                        sm[(size_t) i] = acc2;
                    }
                }
                auto at = [&] (double t)
                {
                    const int i = (int) std::floor (t);
                    if (i < 0 || i + 1 >= (int) M) return 0.0;
                    const double f = t - (double) i;
                    return (double) sm[(size_t) i] * (1.0 - f) + (double) sm[(size_t) i + 1] * f;
                };
                auto comb = [&] (double T)             // the best phase's sum, for period T (in hops)
                {
                    double bestSum = 0.0;
                    for (double ph = 0.0; ph < T; ph += 0.25)
                    {
                        double s2 = 0.0;
                        for (double t = (double) M - 1.0 - ph; t >= 0.0; t -= T) s2 += at (t);
                        bestSum = juce::jmax (bestSum, s2);
                    }
                    return bestSum;
                };
                double bestT = period, bestC = comb (period);
                for (int step = -30; step <= 30; ++step)                              // +-0.6 %, 0.02 % steps
                {
                    const double T = period * (1.0 + 0.0002 * (double) step);
                    const double cv = comb (T);
                    if (cv > bestC) { bestC = cv; bestT = T; }
                }
                period = bestT;
                // music made in a DAW runs at a whole tempo: when the nearest whole BPM fits as well as the
                // finest estimate (within what the window can tell apart), that is what is shown
                const double whole = std::round (bpmFor (period));
                if (whole >= 55.0 && whole <= 220.0 && std::abs (whole - bpmFor (period)) < 0.25)
                {
                    const double Tw = 60.0 / (whole * hopSeconds);
                    if (comb (Tw) >= 0.985 * bestC) period = Tw;
                }
            }
            res.bpm = (float) bpmFor (period);

            // confidence: how clearly the tempo beats every rival that is not its own half or double
            // (those are the same pulse, reported as the alternative), and that it repeats at all
            {
                double rival = 0.0;
                for (double b = 55.0; b <= 220.0; b += 0.25)
                {
                    bool related = false;
                    for (double f : { 0.5, 1.0, 2.0 })
                        related = related || std::abs (b - bestBpm * f) <= bestBpm * f * 0.03;
                    if (! related) rival = juce::jmax (rival, score (b));
                }
                std::vector<double> band (acf.begin() + Lmin, acf.begin() + juce::jmin (Lmax, Ltop) + 1);
                std::nth_element (band.begin(), band.begin() + (long) band.size() / 2, band.end());
                const double median = band[band.size() / 2];
                const double periodic = juce::jlimit (0.0, 1.0, (acf[(size_t) best] - median) / juce::jmax (1.0e-12, acf[0] - median) * 4.0);
                const double clear = juce::jlimit (0.0, 1.0, (1.0 - rival / juce::jmax (1.0e-12, bestScore)) * 2.5);
                res.confidence = (float) (periodic * clear);
            }

            // half or double tempo almost as likely?  say so (drum'n'bass at 174 often reads as 87:
            // the 174 is then shown as the alternative)
            for (double f : { 2.0, 0.5 })
                if (res.altBpm <= 0.0f)
                {
                    const double altBpm = res.bpm * f;
                    if (altBpm < 55.0 || altBpm > 220.0) continue;
                    if (score (altBpm) >= 0.6 * bestScore) res.altBpm = (float) altBpm;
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
        {
            double bm = 0.0;
            for (auto v : bassAcc) bm = juce::jmax (bm, v);
            for (size_t i = 0; i < 12; ++i) res.bass[i] = bm > 0.0 ? (float) (bassAcc[i] / bm) : 0.0f;
        }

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
        std::array<double, 24> r {};
        int best = 0;
        for (int k = 0; k < 24; ++k)
        {
            r[(size_t) k] = pearson (k < 12 ? major : minor, k % 12);
            if (r[(size_t) k] > r[(size_t) best]) best = k;
        }
        for (int k = 0; k < 24; ++k) res.keyScores[(size_t) k] = (float) r[(size_t) k];
        res.key = best % 12;
        res.minor = best >= 12;
        // the relative major / minor has the very same notes: not a rival, but worth saying when close
        const int rel = res.minor ? (res.key + 3) % 12 : 12 + (res.key + 9) % 12;
        double r2 = -2.0;
        for (int k = 0; k < 24; ++k)
            if (k != best && k != rel) r2 = juce::jmax (r2, r[(size_t) k]);
        const double r1 = r[(size_t) best];
        res.relativeAsLikely = r1 - r[(size_t) rel] < 0.05;
        const int par = res.minor ? res.key : 12 + res.key;               // same tonic, the other mode
        res.parallelAsLikely = r1 - r[(size_t) par] < 0.05;
        // confident when the best key fits well and stands clear of every other (non-relative) key
        res.keyConfidence = (float) (juce::jlimit (0.0, 1.0, (r1 - 0.45) / 0.4) * juce::jlimit (0.0, 1.0, 0.3 + (r1 - r2) / 0.15));
        res.tuningCents = (float) (std::atan2 (tuneIm, tuneRe) / juce::MathConstants<double>::twoPi * 100.0);
    }
    return res;
}

void TempoKeyCore::KeyHold::apply (Result& res, double now)
{
    if (res.key < 0) { reset(); return; }                 // nothing yet, or a new song
    const auto& sc = res.keyScores;
    const int best = res.minor ? 12 + res.key : res.key;
    if (shown < 0 || res.secondsHeard < 10.0f) shown = best;       // the first seconds: still taking shape, no holding
    if (best == shown) challenger = -1;
    else
    {
        if (challenger != best) { challenger = best; since = now; }
        const float lead = sc[(size_t) best] - sc[(size_t) shown];
        if ((now - since >= 4.0 && lead > 0.01f) || lead > 0.06f) { shown = best; challenger = -1; }
    }
    if (shown == best) return;
    // the key held on screen, with its own relative / parallel notes
    res.key = shown % 12;
    res.minor = shown >= 12;
    const float r1 = sc[(size_t) shown];
    const int rel = res.minor ? (res.key + 3) % 12 : 12 + (res.key + 9) % 12;
    const int par = res.minor ? res.key : 12 + res.key;
    res.relativeAsLikely = std::abs (r1 - sc[(size_t) rel]) < 0.05f || sc[(size_t) rel] > r1;
    res.parallelAsLikely = std::abs (r1 - sc[(size_t) par]) < 0.05f || sc[(size_t) par] > r1;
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
