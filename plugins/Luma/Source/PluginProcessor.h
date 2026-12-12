#pragma once

#include <suite_core/suite_core.h>
#include "Settings.h"
#include "dsp/MeterEngine.h"
#include "dsp/VisualAnalyzer.h"

namespace luma
{

/**
    The processor never touches the audio (100 % transparent, zero latency).
    It measures continuously in the background — also while bypassed and while
    no window is open — so every meter is already up to date the instant you
    look at it.
*/
class LumaProcessor : public juce::AudioProcessor,
                      private juce::ValueTree::Listener
{
public:
    LumaProcessor();
    ~LumaProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override  { return true; }

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                          { return true; }

    const juce::String getName() const override              { return JucePlugin_Name; }
    bool acceptsMidi() const override                        { return false; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override             { return 0.0; }

    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    MeterEngine engine;
    suite::StereoRing ring;
    Settings settings;
    VisualAnalyzer analyzer { *this };

    /** The floating, always-on-top mini bar (owned here so it survives the editor). */
    void setMiniBarVisible (bool shouldShow);
    bool isMiniBarVisible() const noexcept   { return miniBar != nullptr; }
    juce::Component* getMiniBar() const noexcept { return miniBar.get(); }

    std::atomic<bool> hostIsPlaying { false };

    //==========================================================================
    // Diagnostics (for testing in real sessions and for bug reports)
    juce::AudioProcessLoadMeasurer loadMeasurer;     // audio-thread cost vs. block budget
    std::atomic<int> lastBlockSize { 0 }, maxBlockSize { 0 };
    std::atomic<int> preparedBlockSize { 0 };
    std::atomic<uint32_t> prepareCount { 0 };

    /** Multi-line report: version, host, format, OS, audio config, load, settings. */
    juce::String getDiagnostics() const;
    static juce::String getVersionString();

private:
    template <typename Sample>
    void analyse (juce::AudioBuffer<Sample>&);
    void handleTransport();

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

    std::atomic<bool> autoResetOnPlay { true };
    bool wasPlaying = false;
    juce::HeapBlock<float> convL, convR;
    int convSize = 0;

    std::unique_ptr<juce::Component> miniBar;

    JUCE_DECLARE_WEAK_REFERENCEABLE (LumaProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LumaProcessor)
};

} // namespace luma
