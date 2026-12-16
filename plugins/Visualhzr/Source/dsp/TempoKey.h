#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

class VisualhzrProcessor;

//==============================================================================
/**
    Tempo (BPM) and key estimation from a mono stream: the pure algorithm, no threads
    (so it can be tested with signals whose answer is known).

    Tempo: an onset-strength curve (spectral flux of log magnitudes, ~5.5 ms hop), its
    autocorrelation over the last ~10 s, the beat period picked with a mild perceptual
    preference around 120 BPM (it only decides between octaves), then refined with the
    peaks at 1-4 times the period (precision ~0.1 BPM).  When half or double the tempo is
    about as likely, that alternative is reported too instead of a false certainty.

    Key: a 12-bin chromagram (55 Hz - 2 kHz, every 0.2 s, ~25 s memory) correlated with the
    24 Krumhansl-Kessler key profiles (12 major, 12 minor).

    Both are estimates of what the music suggests, given with a confidence.
*/
class TempoKeyCore
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (const float* mono, int n);

    struct Result
    {
        float bpm = 0.0f, confidence = 0.0f;       // 0 = no estimate yet
        float altBpm = 0.0f;                       // half or double tempo, when almost as likely (0 = none)
        double lastBeatSeconds = 0.0;              // stream time of the most recent beat (for a beat light)
        int key = -1;                              // 0 = C ... 11 = B, -1 = none yet
        bool minor = false;
        float keyConfidence = 0.0f;
        std::array<float, 12> chroma {};           // pitch-class energy, max = 1
        float secondsHeard = 0.0f;                 // audio with sound in it, analysed so far
    };
    Result estimate() const;

    double streamSeconds() const noexcept   { return (double) samplesIn / fs; }

    static juce::String keyName (int key, bool minor);
    static juce::String camelot (int key, bool minor);

private:
    void analyseFrame();
    void analyseChroma();

    double fs = 48000.0;
    int fftOrder = 11, N = 2048, hop = 256;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, frame, prevLog;
    std::vector<float> history;                    // the last N samples (and more for the chroma FFT)
    size_t histPos = 0;
    int sinceHop = 0;
    uint64_t samplesIn = 0, voicedSamples = 0;

    std::vector<float> flux;                       // onset strength, ring of fluxCap frames
    size_t fluxCap = 0, fluxCount = 0, fluxWrite = 0;
    double hopSeconds = 0.0;

    // chroma
    int chromaOrder = 14, Nc = 16384, chromaHop = 9600, sinceChroma = 0;
    std::unique_ptr<juce::dsp::FFT> chromaFft;
    std::vector<float> chromaWindow, chromaFrame;
    std::array<double, 12> chromaAcc {};
    double chromaWeight = 0.0;
};

//==============================================================================
/** Runs a TempoKeyCore on its own thread, fed from the processor's audio ring, only while it
    exists (the BPM & Key panel creates it when its analysis is on, and deletes it when off). */
class TempoKeyAnalyzer : private juce::Thread
{
public:
    explicit TempoKeyAnalyzer (VisualhzrProcessor&);
    ~TempoKeyAnalyzer() override;

    TempoKeyCore::Result latest() const;
    void restart()   { restartRequested.store (true); }

private:
    void run() override;

    VisualhzrProcessor& proc;
    TempoKeyCore core;
    mutable juce::SpinLock lock;
    TempoKeyCore::Result result;
    std::atomic<bool> restartRequested { false };
    std::deque<float> recentBpm;
};

} // namespace visualhzr
