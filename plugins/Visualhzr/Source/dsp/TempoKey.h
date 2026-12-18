#pragma once

#include <suite_core/suite_core.h>

namespace visualhzr
{

class VisualhzrProcessor;

//==============================================================================
/**
    Tempo (BPM) and key estimation from a mono stream: the pure algorithm, no threads
    (so it can be tested with signals whose answer is known).

    Tempo: three onset-strength curves (spectral flux of log magnitudes, ~5.5 ms hop: below 200 Hz
    the kicks and the 808, 200 Hz - 5 kHz snares and claps, above 5 kHz the hats), each normalised so
    they count the same (a clap once a bar is not drowned by the hats), their
    autocorrelation over the last ~10 s; every tempo from 55 to 220 BPM is scored by how strongly the
    music repeats at its beat AND at its bar (4 beats), plus a little at its half beat, with a mild
    preference around 120 BPM that only decides between octaves.  (Picking the single strongest
    repetition read trap's dotted kick pattern - 1.5 beats apart - as the tempo: 128 BPM as 85-88.)
    The period is then refined with the peaks at 1-4 times it (precision ~0.1 BPM).  When half or
    double the tempo is about as likely, that alternative is reported too.

    Key, every 0.2 s: the tuning is measured first (the spectral peaks' offset from A = 440 Hz,
    a running circular mean), then the spectrum is gathered into semitones from E1 to E7 on that
    tuning (below E2 nothing can be told apart in a 0.34 s window and kick drums live there, so it
    is left out; up to C3 only notes that stand out of their surroundings count, not a kick's sweep);
    each note claims its own harmonics (from the lowest up), so the 3rd harmonic of a note
    does not count as the note a fifth above (which tilted keys towards their dominant); the
    pitch classes (~45 s memory, forgotten after 2 s of silence: a new song) are correlated with the
    24 Krumhansl-Kessler key profiles.  A relative major/minor shares every note with its key, so it
    is reported as such when it is almost as likely, instead of lowering the confidence.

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
        bool relativeAsLikely = false;             // the relative major/minor fits almost as well
        bool parallelAsLikely = false;             // the same tonic in the other mode fits almost as well
        float tuningCents = 0.0f;                  // the music's A against 440 Hz, in cents
        std::array<float, 12> chroma {};           // pitch-class energy, max = 1
        std::array<float, 12> bass {};             // the bass line's pitch classes, max = 1
        std::array<float, 24> keyScores {};        // fit of each key (0..11 major, 12..23 minor)
        float secondsHeard = 0.0f;                 // audio with sound in it, analysed so far
    };
    Result estimate() const;

    /** Steadiness for the key on screen: a key that fits about as well as the one shown (its relative, its
        fifth) only takes over once it has led for a few seconds, or at once when it clearly leads -
        the reading no longer flips back and forth between two keys that share their notes. */
    struct KeyHold
    {
        int shown = -1, challenger = -1;
        double since = 0.0;
        void reset()   { shown = challenger = -1; since = 0.0; }
        void apply (Result& res, double nowSeconds);
    };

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

    std::vector<float> flux, fluxMid, fluxHi;      // onset strength < 200 Hz, 200 Hz - 5 kHz, > 5 kHz (rings of fluxCap frames)
    size_t fluxCap = 0, fluxCount = 0, fluxWrite = 0;
    double hopSeconds = 0.0;

    // chroma
    int chromaOrder = 14, Nc = 16384, chromaHop = 9600, sinceChroma = 0;
    std::unique_ptr<juce::dsp::FFT> chromaFft;
    std::vector<float> chromaWindow, chromaFrame;
    std::array<double, 12> chromaAcc {};
    std::array<double, 12> bassAcc {};             // the bass line (E2..G3) as pitch classes: where the tonic usually sits
    double chromaWeight = 0.0;
    double tuneRe = 0.0, tuneIm = 0.0;             // circular mean of the peaks' offsets from the 440 grid
    int silentChroma = 0;                          // chroma frames of silence in a row
    std::vector<double> semis;                     // E1..E7, one per semitone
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
    TempoKeyCore::KeyHold keyHold;
};

} // namespace visualhzr
