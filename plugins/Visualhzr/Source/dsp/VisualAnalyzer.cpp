#include "VisualAnalyzer.h"
#include "../PluginProcessor.h"

namespace visualhzr
{

VisualAnalyzer::VisualAnalyzer (VisualhzrProcessor& p) : proc (p)
{
    latestL.assign ((size_t) latestSize, 0.0f);
    latestR.assign ((size_t) latestSize, 0.0f);
    ensureFft (13);
}

double VisualAnalyzer::getSampleRate() const noexcept
{
    return proc.engine.getSampleRate();
}

void VisualAnalyzer::ensureFft (int order)
{
    order = juce::jlimit (11, 14, order);
    if (order == fftOrder && fft != nullptr) return;

    fftOrder = order;
    fftSize = 1 << order;
    fft = std::make_unique<juce::dsp::FFT> (order);

    window.resize ((size_t) fftSize);
    double sum = 0;
    for (int i = 0; i < fftSize; ++i)
    {
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1));
        sum += window[(size_t) i];
    }
    windowNorm = (float) (2.0 / sum);   // full-scale sine reads 0 dB

    const auto bins = (size_t) (fftSize / 2 + 1);
    fftBufA.assign ((size_t) fftSize * 2, 0.0f);
    fftBufB.assign ((size_t) fftSize * 2, 0.0f);
    specA.assign (bins, -120.0f);
    specB.assign (bins, -120.0f);
    specPeak.assign (bins, -120.0f);
    specRaw.assign (bins, -120.0f);
    tmpL.assign ((size_t) fftSize, 0.0f);
    tmpR.assign ((size_t) fftSize, 0.0f);
}

bool VisualAnalyzer::peekStandby()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto bc = proc.engine.out.blockCounter.load (std::memory_order_acquire);
    if (bc != lastBlockCounter) { lastBlockCounter = bc; lastBlockSeenMs = now; }
    return proc.engine.out.silent.load (std::memory_order_relaxed) || (now - lastBlockSeenMs) > 300.0;
}

//==============================================================================
void VisualAnalyzer::tick()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto dt = now - lastTickMs;
    if (dt < 9.0) return;                  // another window already updated this frame
    lastTickMs = now;
    frameMs = (float) juce::jlimit (1.0, 100.0, dt);

    // has the host stopped calling us? (transport stopped + plugin suspended)
    const auto bc = proc.engine.out.blockCounter.load (std::memory_order_acquire);
    if (bc != lastBlockCounter) { lastBlockCounter = bc; lastBlockSeenMs = now; }
    meters.hostIdle = (now - lastBlockSeenMs) > 300.0;

    updateMeters (frameMs);
    updateAlerts (frameMs);

    if (frozen) return;
    shown = meters;

    proc.ring.copyLatest (latestL.data(), latestR.data(), latestSize);
    if (now < spectrumWantedUntil)
        updateSpectrum (frameMs);
    updateScene (frameMs);
    ++frameCounter;
}

void VisualAnalyzer::updateScene (float dt)
{
    auto& s = scene;
    // the animation clock counts from the first frame of this process, not from when the computer booted:
    // the system counter can be days or weeks old (Windows' fast start-up does not reset it), and the
    // scenes' float phases then lost precision until the motion stepped visibly
    static const double epochMs = juce::Time::getMillisecondCounterHiRes();
    const auto nowMs = juce::Time::getMillisecondCounterHiRes();
    s.seconds = (nowMs - epochMs) / 1000.0;
    s.silent = isStandby();

    // the samples of this frame: low band (< 150 Hz), high band (> 3 kHz), the rest is "mid"
    const auto sr = getSampleRate();
    const int n = juce::jlimit (64, latestSize, (int) (sr * (double) dt / 1000.0));
    const float* L = latestL.data() + latestSize - n;
    const float* R = latestR.data() + latestSize - n;
    const auto aLow  = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 150.0 / sr));
    const auto aHigh = (float) (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3000.0 / sr));
    double eLow = 0, eHigh = 0, eAll = 0;
    for (int i = 0; i < n; ++i)
    {
        const float m = 0.5f * (L[i] + R[i]);
        sceneLow += aLow * (m - sceneLow);
        sceneHp  += aHigh * (m - sceneHp);
        const float hi = m - sceneHp;
        eLow += (double) sceneLow * sceneLow;
        eHigh += (double) hi * hi;
        eAll += (double) m * m;
    }
    auto toDb = [n] (double e) { return (float) (10.0 * std::log10 (e / (double) n + 1.0e-12)); };
    auto norm = [] (float db, float floor, float top) { return juce::jlimit (0.0f, 1.0f, (db - floor) / (top - floor)); };
    const float lowDb = toDb (eLow), highDb = toDb (eHigh), midDb = toDb (juce::jmax (0.0, eAll - eLow - eHigh));
    auto follow = [dt] (float& v, float target) { v += (target - v) * juce::jlimit (0.0f, 1.0f, dt / (target > v ? 30.0f : 160.0f)); };
    follow (s.low,  s.silent ? 0.0f : norm (lowDb,  -50.0f, -8.0f));
    follow (s.mid,  s.silent ? 0.0f : norm (midDb,  -54.0f, -10.0f));
    follow (s.high, s.silent ? 0.0f : norm (highDb, -60.0f, -16.0f));
    follow (s.level, s.silent ? 0.0f : norm (juce::jmax (meters.rmsDb[0], meters.rmsDb[1]), -48.0f, -6.0f));

    // beat: the low band jumps above its recent average
    lowAvgDb += (lowDb - lowAvgDb) * juce::jlimit (0.0f, 1.0f, dt / 400.0f);
    if (! s.silent && lowDb > -42.0f && lowDb - lowAvgDb > 3.0f && nowMs - lastBeatMs > 180.0)
    {
        s.beat = 1.0f;
        lastBeatMs = nowMs;
    }
    else
        s.beat *= std::exp (-dt / 180.0f);

    // the tempo, as the BPM & Key monitor shows it, or the DAW's own while it plays: a scene never makes one up
    {
        const auto heard = proc.heardBpm.load (std::memory_order_relaxed);
        s.bpm = (float) (s.silent ? 0.0 : (heard > 0.0 ? heard : (meters.playing ? proc.hostBpm.load (std::memory_order_relaxed) : 0.0)));
    }
    s.clip = juce::jmax (meters.peakDb[0], meters.peakDb[1]) >= -0.05f;
    s.balance += (juce::jlimit (-1.0f, 1.0f, s.silent ? 0.0f : meters.balance) - s.balance) * juce::jlimit (0.0f, 1.0f, dt / 300.0f);
    {
        const float ref = proc.settings.getFloat (id::vuRef);      // the same 0 VU as the VU monitor
        s.vuL = s.silent ? -40.0f : meters.vuDbfs[0] - ref;
        s.vuR = s.silent ? -40.0f : meters.vuDbfs[1] - ref;
    }

    // 24 log-spaced bands (scene::Bands) from the FFT, when a scene asked for it
    const bool haveSpectrum = nowMs < spectrumWantedUntil && fftSize > 0 && (int) specRaw.size() >= fftSize / 2 + 1 && binHz > 0.0f;
    for (int b = 0; b < (int) s.bands.size(); ++b)
    {
        float target = 0.0f;
        if (haveSpectrum && ! s.silent)
        {
            const float f0 = suite::scene::Bands::frequency ((float) b);
            const float f1 = suite::scene::Bands::frequency ((float) (b + 1));
            const int k0 = juce::jlimit (1, fftSize / 2, (int) (f0 / binHz));
            const int k1 = juce::jlimit (k0, fftSize / 2, (int) (f1 / binHz));
            int at = k0;
            for (int k = k0; k <= k1; ++k) if (specRaw[(size_t) k] > specRaw[(size_t) at]) at = k;
            target = norm (specRaw[(size_t) at], -78.0f, -18.0f);
            // where exactly its loudest tone is: between the lines of the FFT, by the parabola through three of them
            float between = 0.0f;
            if (at > 1 && at < fftSize / 2)
            {
                const float a = specRaw[(size_t) at - 1], m = specRaw[(size_t) at], c = specRaw[(size_t) at + 1], bend = a - 2.0f * m + c;
                if (bend < -1.0e-6f) between = juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / bend);
            }
            s.peakHz[(size_t) b] = ((float) at + between) * binHz;
        }
        follow (s.bands[(size_t) b], target);
    }

    // stereo pairs for X-Y figures: 128 of the newest samples, auto-gained
    {
        const int span = juce::jmin (latestSize, (int) (sr * 0.03));
        const int step = juce::jmax (1, span / 128);
        const float* l = latestL.data() + latestSize - step * 128;
        const float* rr = latestR.data() + latestSize - step * 128;
        float peak = 1.0e-4f;
        for (int i = 0; i < 128; ++i) peak = juce::jmax (peak, std::abs (l[i * step]), std::abs (rr[i * step]));
        xyGain += (0.9f / juce::jmax (0.02f, peak) - xyGain) * juce::jlimit (0.0f, 1.0f, dt / 400.0f);
        for (int i = 0; i < 128; ++i)
        {
            s.left[(size_t) i]  = s.silent ? 0.0f : juce::jlimit (-1.0f, 1.0f, l[i * step] * xyGain);
            s.right[(size_t) i] = s.silent ? 0.0f : juce::jlimit (-1.0f, 1.0f, rr[i * step] * xyGain);
        }
    }

    // the waveform, 64 points of the newest ~40 ms, auto-gained
    {
        const int span = juce::jmin (latestSize, (int) (sr * 0.04));
        const int seg = juce::jmax (1, span / 64);
        const float* l = latestL.data() + latestSize - seg * 64;
        const float* rr = latestR.data() + latestSize - seg * 64;
        float peak = 1.0e-4f;
        for (int i = 0; i < 64; ++i)
        {
            float best = 0.0f;
            for (int j = 0; j < seg; ++j)
            {
                const float v = 0.5f * (l[i * seg + j] + rr[i * seg + j]);
                if (std::abs (v) > std::abs (best)) best = v;
            }
            s.wave[(size_t) i] = best;
            peak = juce::jmax (peak, std::abs (best));
        }
        waveGain += (1.0f / juce::jmax (0.02f, peak) - waveGain) * juce::jlimit (0.0f, 1.0f, dt / 300.0f);
        for (auto& v : s.wave) v = juce::jlimit (-1.0f, 1.0f, v * waveGain * (s.silent ? 0.0f : 1.0f));
    }
}

void VisualAnalyzer::resetPeakHolds()
{
    meters.holdDb = { -120, -120 };
    std::fill (specPeak.begin(), specPeak.end(), -120.0f);
}

//==============================================================================
void VisualAnalyzer::updateMeters (float dt)
{
    auto& o = proc.engine.out;
    auto& m = meters;
    const bool idle = m.hostIdle;

    const float pk[2]  = { o.peakL.exchange (0.0f), o.peakR.exchange (0.0f) };
    const float tpk[2] = { o.truePeakL.exchange (0.0f), o.truePeakR.exchange (0.0f) };
    const float ms[2]  = { idle ? 0.0f : o.msL.load(), idle ? 0.0f : o.msR.load() };

    m.vuDbfs = { idle ? -120.0f : suite::gainToDb (o.vuL.load()), idle ? -120.0f : suite::gainToDb (o.vuR.load()) };

    const float fallDbPerMs = 0.024f;      // 24 dB/s, smooth but responsive
    for (int c = 0; c < 2; ++c)
    {
        const auto p = suite::gainToDb (pk[c]);
        m.peakDb[(size_t) c] = p >= m.peakDb[(size_t) c] ? p : juce::jmax (p, m.peakDb[(size_t) c] - fallDbPerMs * dt);

        const auto tp = suite::gainToDb (tpk[c]);
        m.truePeakDb[(size_t) c] = tp >= m.truePeakDb[(size_t) c] ? tp : juce::jmax (tp, m.truePeakDb[(size_t) c] - fallDbPerMs * dt);

        const auto r = suite::powerToDb (ms[c]);
        m.rmsDb[(size_t) c] += (r - m.rmsDb[(size_t) c]) * suite::Ballistics::coeffFor (r > m.rmsDb[(size_t) c] ? 15.0f : 120.0f, dt);

        // peak hold: 1.5 s, then falls
        auto& hold = m.holdDb[(size_t) c];
        auto& timer = holdTimerMs[(size_t) c];
        if (p >= hold) { hold = p; timer = 0; }
        else if ((timer += dt) > 1500.0f) hold = juce::jmax (p, hold - 0.03f * dt);

        if (pk[c] >= 1.0f) m.clip[(size_t) c] = true;
    }

    auto lufs = [idle] (float v) { return idle ? -120.0f : v; };
    m.momentary    = lufs (o.momentary.load());
    m.shortTerm    = lufs (o.shortTerm.load());
    m.integrated   = o.integrated.load();
    m.lra          = o.lra.load();
    m.momentaryMax = o.momentaryMax.load();
    m.shortTermMax = o.shortTermMax.load();
    m.truePeakMaxDb   = suite::gainToDb (o.truePeakMax.load());
    m.samplePeakMaxDb = suite::gainToDb (o.samplePeakMax.load());
    // peak and loudness of the same stretch of sound, whatever was reset on its own in between
    const auto programmePeakDb = suite::gainToDb (o.programmePeak.load());
    m.hasPlr = m.integrated > -70.0f && programmePeakDb > -100.0f;
    m.plr = m.hasPlr ? programmePeakDb - m.integrated : 0.0f;
    m.correlation = o.correlation.load();
    m.width       = o.width.load();
    m.balance     = o.balance.load();
    // R vs L energy in dB; a silent side counts as -40 dB (hard-panned / one channel missing)
    m.balanceDb   = (ms[0] + ms[1] > 1.0e-10f)
                        ? juce::jlimit (-40.0f, 40.0f, 10.0f * std::log10 ((ms[1] + 1.0e-14f) / (ms[0] + 1.0e-14f)))
                        : 0.0f;
    m.seconds     = o.measuredSeconds.load();
    m.soundSeconds = o.soundSeconds.load();
    m.clipCount   = o.clipCount.load();
    m.silent      = o.silent.load() || idle;
    m.playing     = proc.hostIsPlaying.load();
}

//==============================================================================
void VisualAnalyzer::updateSpectrum (float dt)
{
    const auto& s = proc.settings;
    ensureFft (s.getInt (id::fftOrder));

    const auto mode = s.getInt (id::specMode);       // 0 mid, 1 L/R, 2 M/S
    hasSecondTrace = mode != 0;
    const auto sr = (float) getSampleRate();
    binHz = sr / (float) fftSize;

    // take the newest fftSize samples
    const auto offset = latestSize - fftSize;
    const float* L = latestL.data() + juce::jmax (0, offset);
    const float* R = latestR.data() + juce::jmax (0, offset);

    for (int i = 0; i < fftSize; ++i)
    {
        float a, b;
        if (mode == 1) { a = L[i]; b = R[i]; }
        else           { a = 0.5f * (L[i] + R[i]); b = 0.5f * (L[i] - R[i]); }
        fftBufA[(size_t) i] = a * window[(size_t) i];
        fftBufB[(size_t) i] = b * window[(size_t) i];
    }
    std::fill (fftBufA.begin() + fftSize, fftBufA.end(), 0.0f);
    fft->performFrequencyOnlyForwardTransform (fftBufA.data(), true);
    if (hasSecondTrace)
    {
        std::fill (fftBufB.begin() + fftSize, fftBufB.end(), 0.0f);
        fft->performFrequencyOnlyForwardTransform (fftBufB.data(), true);
    }

    const auto slope = s.getFloat (id::slope);       // dB / octave tilt around 1 kHz
    const auto smoothing = s.getInt (id::specSmoothing);
    const float releaseMs = smoothing == 0 ? 60.0f : (smoothing == 1 ? 220.0f : 650.0f);
    const float relC = suite::Ballistics::coeffFor (releaseMs, dt);
    const float atkC = suite::Ballistics::coeffFor (smoothing == 2 ? 40.0f : 10.0f, dt);
    const float peakFall = 0.012f * dt;              // 12 dB/s
    const bool  doPeak = s.getBool (id::peakHold);

    const int bins = fftSize / 2 + 1;
    for (int k = 1; k < bins; ++k)
    {
        const auto f = (float) k * binHz;
        const auto tilt = slope * std::log2 (juce::jmax (1.0f, f) / 1000.0f);

        const auto da = suite::gainToDb (fftBufA[(size_t) k] * windowNorm, -150.0f) + tilt;
        specRaw[(size_t) k] = da;
        auto& va = specA[(size_t) k];
        va += (da - va) * (da > va ? atkC : relC);

        if (hasSecondTrace)
        {
            const auto db2 = suite::gainToDb (fftBufB[(size_t) k] * windowNorm, -150.0f) + tilt;
            auto& vb = specB[(size_t) k];
            vb += (db2 - vb) * (db2 > vb ? atkC : relC);
        }

        if (doPeak)
        {
            auto& pk = specPeak[(size_t) k];
            pk = juce::jmax (va, pk - peakFall);
        }
    }
    specA[0] = specA[1]; specB[0] = specB[1]; specPeak[0] = specPeak[1]; specRaw[0] = specRaw[1];
}

//==============================================================================
bool VisualAnalyzer::isAlertActiveForBlock (int block, int& severity) const noexcept
{
    const auto* top = topAlert();
    if (top == nullptr || top->block != block) return false;
    severity = top->severity;
    return true;
}

void VisualAnalyzer::updateAlerts (float dt)
{
    alerts.clear();
    const auto& s = proc.settings;
    if (! s.getBool (id::smart)) return;

    const auto& m = meters;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto target = s.targetLufs();
    const auto ceiling = s.ceiling();
    const bool live = ! m.silent;

    // 1. true peak over the ceiling (instant, stays visible 2.5 s).  Said as what is going on now: the card named
    //    "True peak" shows the highest since the reset, which may be another number
    const auto tpNow = juce::jmax (m.truePeakDb[0], m.truePeakDb[1]);
    if (tpNow > ceiling + 0.05f && live) { lastTpOverMs = now; lastTpOverDb = juce::jmax (lastTpOverDb, tpNow); }
    if (now - lastTpOverMs < 2500.0)
        alerts.push_back ({ Alert::Kind::truePeak, 2, "Peaking at " + suite::draw::db (lastTpOverDb, 1) + " dBTP",
                            "Over your " + juce::String (ceiling, 1) + " dBTP ceiling: risk of distortion after encoding.",
                            ViewType::waveform, 3, "Over your " + juce::String (ceiling, 1) + " dBTP ceiling." });
    else
        lastTpOverDb = -120.0f;

    // 2. phase problems
    if (phaseFor.update (live, m.correlation < -0.1f, m.correlation < 0.0f, dt))
        alerts.push_back ({ Alert::Kind::phase, m.correlation < -0.3f ? 2 : 1, "Correlation " + juce::String (m.correlation, 2),
                            "Left and right are cancelling: this part will lose energy in mono.", ViewType::xy, 5, "Cancels in mono." });

    // 3. louder than the target
    if (loudFor.update (live, m.shortTerm > target + 1.5f, m.shortTerm > target + 0.5f, dt))
        alerts.push_back ({ Alert::Kind::tooLoud, 1, "Short-term +" + juce::String (m.shortTerm - target, 1) + " LU",
                            "Above the " + s.targetName() + " target (" + juce::String (target, 0) + " LUFS): platforms will turn it down.",
                            ViewType::loudness, 1, "Above " + s.targetName() + "." });

    // 4. integrated vs target (after enough sound to judge it)
    if (hasVerdict())
    {
        const auto diff = m.integrated - target;
        if (diff > 1.0f)
            alerts.push_back ({ Alert::Kind::integratedHigh, 1, "Integrated +" + juce::String (diff, 1) + " LU",
                                "Whole programme is louder than " + s.targetName() + ".", ViewType::loudness, 2, "Louder than " + s.targetName() + "." });
        else if (diff < -2.0f)
            alerts.push_back ({ Alert::Kind::integratedLow, 0, "Integrated " + juce::String (diff, 1) + " LU",
                                "Quieter than " + s.targetName() + ": there is room to push.", ViewType::loudness, 2, "Quieter than " + s.targetName() + "." });

        // 5. over-compression
        if (m.plr > 0.0f && m.plr < 6.0f)
            alerts.push_back ({ Alert::Kind::squashed, 1, "PLR " + juce::String (m.plr, 1) + " LU",
                                "Very little peak-to-loudness ratio: heavily limited, transients may feel flat.",
                                ViewType::waveform, 4, "Heavily limited." });
    }

    // 6. stereo balance
    const int lean = m.balanceDb < -1.5f ? -1 : (m.balanceDb > 1.5f ? 1 : 0);
    if (lean != 0 && lean != leanSide) { leanSide = lean; leanFor.reset(); }
    if (leanFor.update (live, lean != 0, (float) leanSide * m.balanceDb > 1.0f, dt))
    {
        const bool oneSide = std::abs (m.balanceDb) >= 30.0f;
        const juce::String side = m.balanceDb < 0 ? "left" : "right";
        alerts.push_back ({ Alert::Kind::balance, oneSide ? 2 : 1,
                            oneSide ? "Only " + side + " channel" : "Leans " + side + " " + juce::String (std::abs (m.balanceDb), 1) + " dB",
                            oneSide ? "The other channel is silent: check panning, routing or a mono source on one side."
                                    : "One side is consistently louder than the other.", ViewType::xy, -1,      // (no card shows the balance)
                            oneSide ? "The other channel is silent." : "One side is louder." });
    }

    // 7. a peak that went over the ceiling earlier in this measurement: nothing is "all good" until it is reset.
    //    Said after what is going on now, and without lighting the block (its own light is red already)
    if (m.truePeakMaxDb > ceiling + 0.05f && now - lastTpOverMs >= 2500.0)
        alerts.push_back ({ Alert::Kind::truePeakBefore, 1, "Peaked at " + suite::draw::db (m.truePeakMaxDb, 1) + " dBTP",
                            "It went over your " + juce::String (ceiling, 1) + " dBTP ceiling since the last reset (R).",
                            ViewType::waveform, -1, "Went over " + juce::String (ceiling, 1) + " dBTP." });

    std::stable_sort (alerts.begin(), alerts.end(), [] (const Alert& a, const Alert& b) { return a.severity > b.severity; });
}

} // namespace visualhzr
