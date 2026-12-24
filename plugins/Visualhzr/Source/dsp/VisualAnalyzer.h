#pragma once

#include <suite_core/suite_core.h>
#include "../Settings.h"
#include "AlertRules.h"

namespace visualhzr
{

class VisualhzrProcessor;

//==============================================================================
/** Display-ready meter values (with ballistics) for one UI frame. */
struct MeterSnapshot
{
    std::array<float, 2> peakDb { -120, -120 }, holdDb { -120, -120 }, rmsDb { -120, -120 }, truePeakDb { -120, -120 };
    std::array<bool, 2>  clip { false, false };

    float momentary = -120, shortTerm = -120, integrated = -120, lra = 0;
    float momentaryMax = -120, shortTermMax = -120;
    float truePeakMaxDb = -120, samplePeakMaxDb = -120;
    float plr = 0;                   // peak-to-loudness ratio (true peak - integrated, both since the last full reset)
    bool hasPlr = false;             // there is enough sound for it to mean something
    float correlation = 1, width = 0, balance = 0, balanceDb = 0;
    std::array<float, 2> vuDbfs { -120, -120 };   // VU needle (sine-RMS calibrated), in dBFS
    double seconds = 0;              // since the reset
    double soundSeconds = 0;         // of which sound: what the integrated value is made of
    uint32_t clipCount = 0;

    bool silent = true;              // no signal for a moment
    bool hostIdle = true;            // host is not calling the plugin (stopped / suspended)
    bool playing = false;
};

//==============================================================================
/** "Context engine": what deserves the user's attention right now. */
struct Alert
{
    enum class Kind { truePeak, truePeakBefore, phase, tooLoud, integratedHigh, integratedLow, squashed, balance };
    Kind kind;
    int severity = 1;                // 0 info, 1 caution, 2 problem
    juce::String title, detail;
    ViewType inspect = ViewType::spectrum;
    int block = -1;                  // meter block to highlight (0..5)
    juce::String brief;              // the detail in a few words, where there is little room
};

//==============================================================================
/**
    UI-side analysis shared by every window of one plugin instance (main
    editor + mini bar).  Runs on the message thread, only while something is
    visible, and computes each frame once no matter how many windows ask.
*/
class VisualAnalyzer
{
public:
    explicit VisualAnalyzer (VisualhzrProcessor&);

    /** Call once per display frame from every consumer; work happens once per frame. */
    void tick();

    bool frozen = false;

    MeterSnapshot meters;                               // always the live ones (cards, levels, mini bar)
    MeterSnapshot shown;                                // what the displays show: the same, held while frozen
    bool shownStandby() const noexcept                  { return shown.silent || shown.hostIdle; }
    std::vector<Alert> alerts;                          // sorted, most important first
    const Alert* topAlert() const noexcept              { return alerts.empty() ? nullptr : &alerts.front(); }
    /** Seconds of sound before the integrated loudness is judged against the target. */
    static constexpr double verdictSeconds = 20.0;
    /** True once "within the target" (or not) can be said at all: enough sound heard, loud enough to measure. */
    bool hasVerdict() const noexcept                    { return meters.soundSeconds >= verdictSeconds && meters.integrated > -70.0f; }
    /** One call for attention at a time: only the card that the sentence at the bottom speaks of. */
    bool isAlertActiveForBlock (int block, int& severity) const noexcept;

    bool isStandby() const noexcept                     { return meters.silent || meters.hostIdle; }

    /** Very cheap standby check (two atomics), safe to call on every vblank. */
    bool peekStandby();

    /** Displays that need the FFT call this every frame; nobody asking = no FFT (saves CPU). */
    void requestSpectrum() noexcept   { spectrumWantedUntil = juce::Time::getMillisecondCounterHiRes() + 300.0; }
    double getSampleRate() const noexcept;

    // --- spectrum (dB per FFT bin, slope applied) ---------------------------
    int  fftSize = 0;
    float binHz = 0;
    std::vector<float> specA, specB, specPeak, specRaw;   // A = mid/left, B = side/right (if enabled)
    bool hasSecondTrace = false;
    uint64_t frameCounter = 0;                            // increments every computed frame

    // --- most recent raw samples for scopes ---------------------------------
    static constexpr int latestSize = 16384;
    std::vector<float> latestL, latestR;

    float frameMs = 16.7f;

    /** What the music is doing, for the theme scenes (bands, beat, clip, silence). */
    suite::scene::Input scene;

    void resetPeakHolds();
    void clearClips()   { meters.clip = { false, false }; }

private:
    void updateMeters (float dtMs);
    void updateSpectrum (float dtMs);
    void updateAlerts (float dtMs);
    void updateScene (float dtMs);
    void ensureFft (int order);

    float sceneLow = 0, sceneHp = 0, lowAvgDb = -60.0f, waveGain = 1.0f, xyGain = 1.0f;
    double lastBeatMs = 0;

    VisualhzrProcessor& proc;
    double lastTickMs = 0;
    uint32_t lastBlockCounter = 0;
    double lastBlockSeenMs = 0;

    std::unique_ptr<juce::dsp::FFT> fft;
    int fftOrder = 0;
    std::vector<float> window, fftBufA, fftBufB, tmpL, tmpR;
    float windowNorm = 1.0f;

    std::array<float, 2> holdTimerMs { 0, 0 };

    // how long each condition has lasted (warnings)
    Sustained phaseFor { 400.0f, 600.0f }, loudFor { 2000.0f, 1000.0f }, leanFor { 1500.0f, 1000.0f };
    int leanSide = 0;                                     // -1 left, +1 right: a new side starts counting again
    double lastTpOverMs = -1.0e9;
    float lastTpOverDb = -120;
    double spectrumWantedUntil = 0.0;
};

} // namespace visualhzr
