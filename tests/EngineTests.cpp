#include <juce_audio_formats/juce_audio_formats.h>
#include "../plugins/Visualhzr/Source/dsp/SpectrumMath.h"
#include <dsp/MeterEngine.h>
#include <dsp/TempoKey.h>
#include <cstdio>

using visualhzr::MeterEngine;

static int failures = 0;
static void check (const char* name, double value, double expected, double tol)
{
    const bool ok = std::abs (value - expected) <= tol;
    if (! ok) ++failures;
    std::printf ("[%s] %-48s %9.3f  (expected %.3f +/- %.2f)\n", ok ? " OK " : "FAIL", name, value, expected, tol);
}

/** Feeds a generator for `seconds` in 512-sample blocks. */
template <typename Gen>
static void run (MeterEngine& e, double fs, double seconds, Gen&& gen)
{
    std::vector<float> l (512), r (512);
    const auto total = (int64_t) (fs * seconds);
    for (int64_t pos = 0; pos < total; pos += 512)
    {
        const int n = (int) std::min<int64_t> (512, total - pos);
        for (int i = 0; i < n; ++i) gen (pos + i, l[(size_t) i], r[(size_t) i]);
        e.process (l.data(), r.data(), n);
    }
}

static float dbToGain (double db) { return (float) std::pow (10.0, db / 20.0); }

/** VisualhzrTests file1.wav file2.wav ... : prints what the engine measures on each file. */
static int analyseFiles (int argc, char** argv)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    for (int a = 1; a < argc; ++a)
    {
        juce::File f (juce::File::getCurrentWorkingDirectory().getChildFile (argv[a]));
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr) { std::printf ("cannot read %s\n", argv[a]); continue; }

        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (reader->sampleRate, (int) reader->numChannels);
        juce::AudioBuffer<float> buf ((int) reader->numChannels, 512);
        float minCorr = 1.0f;
        bool sawSilent = false;
        for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += 512)
        {
            const int n = (int) std::min<juce::int64> (512, reader->lengthInSamples - pos);
            reader->read (&buf, 0, n, pos, true, true);
            e.process (buf.getReadPointer (0), buf.getReadPointer (buf.getNumChannels() > 1 ? 1 : 0), n);
            minCorr = juce::jmin (minCorr, e.out.correlation.load());
            sawSilent = sawSilent || e.out.silent.load();
        }
        const auto tp = suite::gainToDb (e.out.truePeakMax.load()), sp = suite::gainToDb (e.out.samplePeakMax.load());
        std::printf ("%-60s M %6.1f  S %6.1f  Mmax %6.1f  I %6.1f  LRA %4.1f  TP %6.2f  SP %6.2f  PLR %4.1f  corr(end) %+.2f  corr(min) %+.2f  silentSeen %d\n",
                     f.getFileName().toRawUTF8(), e.out.momentary.load(), e.out.shortTerm.load(), e.out.momentaryMax.load(),
                     e.out.integrated.load(), e.out.lra.load(), tp, sp, tp - e.out.integrated.load(),
                     e.out.correlation.load(), minCorr, sawSilent ? 1 : 0);
    }
    return 0;
}

int main (int argc, char** argv)
{
    // unbuffered: if anything ever crashes, the log still shows how far it got
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    // MeterEngine holds ~250 KB of history buffers: tests keep them on the heap
    // (Windows threads only have 1 MB of stack)
    if (argc > 1) return analyseFiles (argc, argv);

    const double twoPi = juce::MathConstants<double>::twoPi;

    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n--- %.0f Hz ---\n", fs);

        // EBU 3341 #1: stereo 1 kHz sine at -23 dBFS -> -23.0 LUFS (M, S, I)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            const auto a = dbToGain (-23.0);
            run (e, fs, 20.0, [&] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("1k sine -23 dBFS: momentary", e.out.momentary.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: short-term", e.out.shortTerm.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: integrated", e.out.integrated.load(), -23.0, 0.1);
            check ("1k sine -23 dBFS: correlation", e.out.correlation.load(), 1.0, 0.001);
        }

        // EBU 3341 #3-ish: gating. 10 s @ -36, 60 s @ -23, 10 s @ -36 -> -23.0
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 80.0, [&] (int64_t i, float& l, float& r)
            {
                const double t = (double) i / fs;
                const auto a = dbToGain (t < 10.0 || t >= 70.0 ? -36.0 : -23.0);
                l = r = a * (float) std::sin (twoPi * 1000.0 * t);
            });
            check ("gated programme: integrated", e.out.integrated.load(), -23.0, 0.1);
        }

        // relative gate: 20 s @ -72 (absolute-gated) + 20 s @ -23
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 40.0, [&] (int64_t i, float& l, float& r)
            {
                const double t = (double) i / fs;
                l = r = dbToGain (t < 20.0 ? -72.0 : -23.0) * (float) std::sin (twoPi * 1000.0 * t);
            });
            check ("absolute gate -70: integrated", e.out.integrated.load(), -23.0, 0.1);
        }

        // true peak: fs/4 sine with 45 deg phase -> samples at 0.707, true peak 1.0 (0 dBTP)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 1.0, [&] (int64_t i, float& l, float& r)
            {
                l = r = (float) std::sin (twoPi * 0.25 * (double) i + juce::MathConstants<double>::pi / 4.0);
            });
            check ("fs/4 sine 45deg: sample peak dBFS", suite::gainToDb (e.out.samplePeakMax.load()), -3.01, 0.05);
            // the abrupt start really overshoots a little between samples: measure the steady sine
            e.requestTruePeakReset();
            int64_t t0 = (int64_t) fs;
            run (e, fs, 0.5, [&] (int64_t i, float& l, float& r)
            {
                l = r = (float) std::sin (twoPi * 0.25 * (double) (i + t0) + juce::MathConstants<double>::pi / 4.0);
            });
            check ("fs/4 sine 45deg: true peak dBTP", suite::gainToDb (e.out.truePeakMax.load()), 0.0, 0.02);
        }

        // true peak, 997 Hz at -6 dBFS: TP must equal sample peak (within 0.2)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = 0.5f * (float) std::sin (twoPi * 997.0 * (double) i / fs); });
            check ("997 Hz -6 dBFS: true peak", suite::gainToDb (e.out.truePeakMax.load()), -6.02, 0.2);
        }

        // classic VU (AES17): a sine reads its peak level, so a -18 dBFS sine sits on 0 VU (ref -18);
        // 99 % of the reading after 300 ms
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = 0.1f * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: 1k sine, peak -20 dBFS -> reads -20.0 dBFS (AES17)", suite::gainToDb (e.out.vuL.load()), -20.0, 0.1);
            auto e2p = std::make_unique<MeterEngine>(); auto& e2 = *e2p; e2.prepare (fs, 2);
            run (e2, fs, 0.3, [&] (int64_t i, float& l, float& r) { l = r = 0.1f * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: after 300 ms the needle is at 99 % (-0.09 dB)", suite::gainToDb (e2.out.vuL.load()), -20.0 - 0.09, 0.12);
            auto e3p = std::make_unique<MeterEngine>(); auto& e3 = *e3p; e3.prepare (fs, 2);
            const float a18 = dbToGain (-18.0);
            run (e3, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = r = a18 * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("VU: -18 dBFS sine with 0 VU = -18 dBFS -> 0.0 VU", suite::gainToDb (e3.out.vuL.load()) + 18.0, 0.0, 0.1);
        }

        // spectrum read-out: a tone between two bins is found at its true frequency and level
        // (Hann window, 8192 points, like the Spectrum monitor); the raw nearest bin would be up to 1.42 dB low
        for (double freq : { 1000.0, 1002.9, 61.0, 12345.0 })
        {
            const int N = 8192;
            const double amp = 0.5;                                  // -6.02 dBFS
            std::vector<double> x ((size_t) N);
            double wsum = 0.0;
            for (int i = 0; i < N; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (twoPi * i / (N - 1));
                wsum += w;
                x[(size_t) i] = amp * std::sin (twoPi * freq * i / fs + 0.3) * w;
            }
            auto dbAt = [&] (int k)
            {
                double re = 0, im = 0;
                for (int i = 0; i < N; ++i) { re += x[(size_t) i] * std::cos (twoPi * k * i / N); im -= x[(size_t) i] * std::sin (twoPi * k * i / N); }
                return 20.0 * std::log10 (std::sqrt (re * re + im * im) * 2.0 / wsum + 1.0e-15);
            };
            const auto k = (int) std::round (freq * N / fs);
            const auto p = visualhzr::spectrum::refinePeak (dbAt, k, 3, N / 2);
            const auto name1 = juce::String ("spectrum read-out ") + juce::String (freq, 1) + " Hz: frequency";
            const auto name2 = juce::String ("spectrum read-out ") + juce::String (freq, 1) + " Hz: level (-6.02 dBFS)";
            check (name1.toRawUTF8(), p.bin * fs / N, freq, fs / N * 0.08);
            check (name2.toRawUTF8(), p.db, -6.02, 0.15);
        }

        // waveform history keeps the true peak of each point (the dBTP ceiling is judged on it)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 0.5, [&] (int64_t i, float& l, float& r) { l = r = (float) std::sin (twoPi * fs * 0.25 * (double) i / fs + 0.25 * twoPi * 0.5); });
            std::array<visualhzr::WavePoint, 4> pts {};
            const int got = e.waveHistory.copyLatest (pts.data(), 4);
            float tp = 0, sp = 0;
            for (int k = 0; k < got; ++k) { tp = juce::jmax (tp, pts[(size_t) k].truePeak); sp = juce::jmax (sp, pts[(size_t) k].maxL); }
            check ("waveform point: sample peak of fs/4 @45deg (-3.01)", suite::gainToDb (sp), -3.01, 0.05);
            check ("waveform point: its true peak (0 dBTP)", suite::gainToDb (tp), 0.0, 0.5);
        }

        // correlation / balance / width
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = 0.3f * (float) std::sin (twoPi * 440.0 * (double) i / fs); r = -l; });
            check ("anti-phase: correlation", e.out.correlation.load(), -1.0, 0.01);
            check ("anti-phase: width (side share)", e.out.width.load(), 1.0, 0.01);
        }
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 2.0, [&] (int64_t i, float& l, float& r) { l = 0.3f * (float) std::sin (twoPi * 440.0 * (double) i / fs); r = 0.0f; });
            check ("left channel only: correlation (undefined -> 0)", e.out.correlation.load(), 0.0, 0.001);
            check ("left channel only: balance (-1 = hard left)", e.out.balance.load(), -1.0, 0.001);
        }
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            juce::Random rnd (7);
            run (e, fs, 3.0, [&] (int64_t, float& l, float& r) { l = rnd.nextFloat() - 0.5f; r = rnd.nextFloat() - 0.5f; });
            check ("uncorrelated noise: correlation", e.out.correlation.load(), 0.0, 0.08);
        }

        // silence detection: wakes within one block
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
            run (e, fs, 1.0, [&] (int64_t, float& l, float& r) { l = r = 0.0f; });
            const bool asleep = e.out.silent.load();
            std::vector<float> l (64, 0.1f), r (64, 0.1f);
            e.process (l.data(), r.data(), 64);
            const bool awake = ! e.out.silent.load();
            check ("standby after silence, awake after 64 samples", (asleep && awake) ? 1.0 : 0.0, 1.0, 0.0);
        }

        // mono input: a mono -23 dBFS 1 kHz sine = -26 LUFS (single channel)
        {
            auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 1);
            const auto a = dbToGain (-23.0);
            run (e, fs, 10.0, [&] (int64_t i, float& l, float& r) { l = r = a * (float) std::sin (twoPi * 1000.0 * (double) i / fs); });
            check ("mono channel 1k -23 dBFS: integrated", e.out.integrated.load(), -26.01, 0.1);
        }
    }

    // LRA: 20 s @ -20 + 20 s @ -30 (EBU 3342 #1 style -> 10 LU)
    {
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        run (e, fs, 40.0, [&] (int64_t i, float& l, float& r)
        {
            const double t = (double) i / fs;
            l = r = dbToGain (t < 20.0 ? -20.0 : -30.0) * (float) std::sin (twoPi * 1000.0 * t);
        });
        std::printf ("\n");
        check ("LRA 20s@-20 + 20s@-30", e.out.lra.load(), 10.0, 0.2);
    }

    // True peak against the exact answer: a pure sine's continuous peak IS its amplitude.
    // Sweep frequency (up to 20 kHz) and phase at every common sample rate; report the worst error.
    {
        std::printf ("\n");
        for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            double worstUnder = 0.0, worstOver = 0.0;
            for (double f : { 100.0, 1000.0, 3000.0, 6000.0, 10000.0, 14000.0, 17000.0, 19000.0, 20000.0 })
                for (int ph = 0; ph < 12; ++ph)
                {
                    auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
                    const double phase = twoPi * (double) ph / 12.0 + 0.123;
                    // a sine that starts abruptly really has inter-sample overshoot at its first samples
                    // (a step): let it settle, then measure only the steady sine
                    int64_t t = 0;
                    auto gen = [&] (int64_t i, float& l, float& r)
                    {
                        l = r = 0.5f * (float) std::sin (twoPi * f * (double) (i + t) / fs + phase);
                    };
                    run (e, fs, 0.05, gen);
                    t = (int64_t) (fs * 0.05);          // continue exactly where the first part stopped
                    e.requestTruePeakReset();
                    run (e, fs, 0.2, gen);
                    const double err = suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f);
                    worstUnder = std::min (worstUnder, err);
                    worstOver = std::max (worstOver, err);
                }
            char name[96];
            std::snprintf (name, sizeof (name), "true peak sweep %.1f kHz: worst under-read (dB)", fs / 1000.0);
            check (name, worstUnder, 0.0, 0.05);
            std::snprintf (name, sizeof (name), "true peak sweep %.1f kHz: worst over-read (dB)", fs / 1000.0);
            check (name, worstOver, 0.0, 0.02);
        }
    }

    // The hard case: frequencies locked to the sample grid (fs/3, fs/4, fs/6, fs/8), so every peak
    // falls at the same place between two samples, for every such place
    {
        std::printf ("\n");
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            double worstUnder = 0.0, worstOver = 0.0;
            for (double div : { 3.0, 4.0, 6.0, 8.0 })
                for (int k = 0; k < 8; ++k)
                {
                    const double f = fs / div, off = (double) k / 8.0;
                    auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
                    int64_t t = 0;
                    auto gen = [&] (int64_t i, float& l, float& r)
                    {
                        l = r = 0.5f * (float) std::cos (twoPi * f * ((double) (i + t) - off) / fs);
                    };
                    run (e, fs, 0.05, gen);
                    t = (int64_t) (fs * 0.05);
                    e.requestTruePeakReset();
                    run (e, fs, 0.1, gen);
                    const double err = suite::gainToDb (e.out.truePeakMax.load()) - suite::gainToDb (0.5f);
                    worstUnder = std::min (worstUnder, err);
                    worstOver = std::max (worstOver, err);
                }
            char name[96];
            std::snprintf (name, sizeof (name), "true peak locked %.1f kHz: worst under-read (dB)", fs / 1000.0);
            check (name, worstUnder, 0.0, 0.05);
            std::snprintf (name, sizeof (name), "true peak locked %.1f kHz: worst over-read (dB)", fs / 1000.0);
            check (name, worstOver, 0.0, 0.02);
        }
    }

    // ---- Tempo + key (the BPM & Key panel): signals whose answer is known
    {
        std::printf ("\n");
        auto feed = [] (visualhzr::TempoKeyCore& c, const std::vector<float>& x)
        {
            for (size_t i = 0; i < x.size(); i += 512)
                c.process (x.data() + i, (int) std::min<size_t> (512, x.size() - i));
        };
        // a drum pattern: kick on every beat, snare on 2 and 4, closed hi-hat on the eighths
        auto drums = [&] (double fs, double bpm, double secs)
        {
            std::vector<float> x ((size_t) (fs * secs));
            juce::Random rnd (3);
            const double beat = 60.0 / bpm;
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs;
                const auto b = (int) std::floor (t / beat);
                const double tb = t - b * beat, th = std::fmod (t, beat * 0.5);
                double v = 0.8 * std::sin (twoPi * (50.0 * tb + 3.0 * (1.0 - std::exp (-tb / 0.02)))) * std::exp (-tb / 0.09);
                if (b % 2 == 1) v += (rnd.nextFloat() - 0.5f) * 0.6 * std::exp (-tb / 0.06) + 0.25 * std::sin (twoPi * 190.0 * tb) * std::exp (-tb / 0.05);
                v += (rnd.nextFloat() - 0.5f) * 0.25 * std::exp (-th / 0.012);
                x[i] = (float) v * 0.6f;
            }
            return x;
        };
        struct T { double bpm, fs; };
        for (auto tc : { T { 128.0, 44100.0 }, T { 93.0, 48000.0 }, T { 100.5, 48000.0 }, T { 140.0, 44100.0 }, T { 174.0, 48000.0 }, T { 120.0, 96000.0 } })
        {
            visualhzr::TempoKeyCore c;
            c.prepare (tc.fs);
            feed (c, drums (tc.fs, tc.bpm, 16.0));
            const auto r = c.estimate();
            // the tempo, or an octave of it when the panel also shows the right one as the alternative
            double got = r.bpm;
            if (std::abs (got - tc.bpm) > 1.0 && std::abs (r.altBpm - tc.bpm) < 1.0) got = r.altBpm;
            char name[96];
            std::snprintf (name, sizeof (name), "tempo %.1f BPM drums @ %.1f kHz (shown %.1f / alt %.1f)", tc.bpm, tc.fs / 1000.0, r.bpm, r.altBpm);
            check (name, got, tc.bpm, 0.3);
        }

        // no rhythm at all (steady noise): it must not claim a tempo with confidence
        {
            visualhzr::TempoKeyCore c;
            c.prepare (48000.0);
            std::vector<float> x ((size_t) (48000.0 * 16.0));
            juce::Random rnd (11);
            for (auto& v : x) v = (rnd.nextFloat() - 0.5f) * 0.3f;
            feed (c, x);
            check ("tempo: steady noise -> low confidence", c.estimate().confidence, 0.0, 0.3);
        }

        // chord progressions, each chord 2 s (a bass note + a triad, with a few harmonics)
        auto chords = [&] (double fs, const std::vector<std::vector<int>>& prog, int repeats)
        {
            const double per = 2.0;
            std::vector<float> x ((size_t) (fs * per * (double) prog.size() * repeats));
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / fs;
                const auto ci = (size_t) (t / per) % prog.size();
                const double tc = std::fmod (t, per);
                const double env = std::min (1.0, tc / 0.01) * std::exp (-tc / 1.5);
                double v = 0.0;
                for (size_t n = 0; n < prog[ci].size(); ++n)
                {
                    const int note = n == 0 ? prog[ci][0] - 12 : prog[ci][n];          // the first is also played as a bass
                    const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                    for (int h = 1; h <= 4; ++h) v += std::sin (twoPi * f * h * t) / (h * 1.5);
                    if (n == 0) for (int h = 1; h <= 4; ++h) v += std::sin (twoPi * f * 2.0 * h * t) / (h * 2.0);
                }
                x[i] = (float) (0.08 * v * env);
            }
            return x;
        };
        struct K { const char* name; std::vector<std::vector<int>> prog; int key; bool minor; };
        const K keys[] = {
            { "C major  (C F G C)",  { { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 60, 64, 67 } }, 0, false },
            { "A minor  (Am Dm E Am)", { { 57, 60, 64 }, { 62, 65, 69 }, { 64, 68, 71 }, { 57, 60, 64 } }, 9, true },
            { "F# major (F# B C# F#)", { { 66, 70, 73 }, { 71, 75, 78 }, { 73, 77, 80 }, { 66, 70, 73 } }, 6, false },
            { "E minor  (Em Am B Em)", { { 64, 67, 71 }, { 57, 60, 64 }, { 59, 63, 66 }, { 64, 67, 71 } }, 4, true },
        };
        for (auto& k : keys)
        {
            visualhzr::TempoKeyCore c;
            c.prepare (48000.0);
            feed (c, chords (48000.0, k.prog, 3));
            const auto r = c.estimate();
            const bool ok = r.key == k.key && r.minor == k.minor;
            char name[120];
            std::snprintf (name, sizeof (name), "key %s -> %s (confidence %.2f)", k.name,
                           visualhzr::TempoKeyCore::keyName (r.key, r.minor).toRawUTF8(), r.keyConfidence);
            check (name, ok ? 1.0 : 0.0, 1.0, 0.0);
        }
    }

    // CPU: how much of one core the always-on engine needs
    {
        const double fs = 48000.0;
        auto engine = std::make_unique<MeterEngine>(); auto& e = *engine; e.prepare (fs, 2);
        juce::Random rnd (1);
        std::vector<float> l (512), r (512);
        for (size_t i = 0; i < 512; ++i) { l[i] = rnd.nextFloat() - 0.5f; r[i] = rnd.nextFloat() - 0.5f; }
        const int blocks = (int) (fs * 60.0 / 512.0);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int b = 0; b < blocks; ++b) e.process (l.data(), r.data(), 512);
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::printf ("\nCPU: 60 s of stereo 48 kHz audio processed in %.1f ms  ->  %.3f %% of one core\n", ms, ms / 600.0);
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
