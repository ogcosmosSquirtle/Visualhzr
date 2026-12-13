#pragma once

#include <suite_core/suite_core.h>
#include "Settings.h"
#include "dsp/MeterEngine.h"
#include "dsp/VisualAnalyzer.h"
#include "audio/SystemAudioCapture.h"
#include "audio/ClipRecorder.h"
#include "ui/Liquid.h"

namespace visualhzr
{

/**
    The processor never touches the audio (100 % transparent, zero latency).
    It measures continuously in the background — also while bypassed and while
    no window is open — so every meter is already up to date the instant you
    look at it.

    What it listens to (the "source") is selectable:
      - DAW:    the track/bus it is inserted on (plugin formats)
      - System: everything the computer plays (Windows loopback, no microphone)
      - Input:  an audio input device (standalone only)
    As a standalone app it NEVER plays anything back: it is a pure analyser, so a
    microphone can never be heard (or feed back) through the speakers.
*/
class VisualhzrProcessor : public juce::AudioProcessor,
                      private juce::ValueTree::Listener
{
public:
    VisualhzrProcessor();
    ~VisualhzrProcessor() override;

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
    ClipRecorder recorder;          // REC: what Visualhzr hears -> WAV clip (drag into the DAW)
    LiquidField liquid;             // "water drops" between floating windows that join
    suite::scene::Roam roam;        // Boi Burro's animals visiting the windows of a group
    juce::SharedResourcePointer<suite::Fonts> fonts;   // embedded typefaces live as long as the plugin

    /** Starts or stops a recording; `owner` is the control that shows the resulting clip. */
    void toggleRecording (const void* owner);
    Settings settings;
    VisualAnalyzer analyzer { *this };

    /** The floating, always-on-top mini bar (owned here so it survives the editor). */
    void setMiniBarVisible (bool shouldShow);
    bool isMiniBarVisible() const noexcept   { return miniBar != nullptr; }
    juce::Component* getMiniBar() const noexcept { return miniBar.get(); }

    std::atomic<bool> hostIsPlaying { false };

    //==========================================================================
    /** Panels pulled out of the plugin window into their own windows (anywhere on
        screen).  Owned here so they stay open with the plugin window closed. */
    void detachPanel (const juce::var& panelSpec, juce::Rectangle<int> screenBounds, bool alwaysOnTop = true);
    void dockPanel (juce::Component* floatingWindow);   // back into the current page
    void saveFloating();
    void restoreFloating();
    int  getNumFloating() const noexcept       { return (int) floating.size(); }
    /** Every floating window of this instance (detached panels + mini bar): they snap and group. */
    std::vector<juce::Component*> getFloatingWindows() const
    {
        std::vector<juce::Component*> v;
        for (auto& f : floating) v.push_back (f.get());
        if (miniBar != nullptr) v.push_back (miniBar.get());
        return v;
    }
    /** The same windows, with the transparent margin each one keeps for the liquid sides. */
    std::vector<LiquidField::Win> getLiquidWindows() const;

    //==========================================================================
    enum class Source { daw = 0, system = 1, input = 2 };

    Source getSource() const noexcept          { return (Source) activeSource.load(); }
    bool isStandalone() const noexcept         { return wrapperType == wrapperType_Standalone; }
    bool canUseSource (Source) const;
    static bool systemAudioSupported()         { return SystemAudioCapture::isSupported(); }
    static juce::String sourceName (Source);
    /** Device / capture status for the UI ("Listening to: Speakers (48 kHz)", errors...). */
    juce::String getSourceStatus() const;
    /** Opens the standalone audio device dialog (input device choice). */
    void showAudioDeviceSettings();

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
    void feed (const float* l, const float* r, int n) noexcept;     // the only writer of engine + ring
    void prepareEngine (double sampleRate, int channels);
    void applySource (Source);
    Source resolveSource (int stored) const;
    void setDeviceInputEnabled (bool);
    void handleTransport();

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

    std::atomic<bool> autoResetOnPlay { true };
    bool wasPlaying = false;
    juce::HeapBlock<float> convL, convR;
    int convSize = 0;

    std::unique_ptr<juce::Component> miniBar;
    std::vector<std::unique_ptr<juce::Component>> floating;
    bool restoringFloating = false;

    std::atomic<int> activeSource { (int) Source::daw };
    std::atomic_flag engineBusy = ATOMIC_FLAG_INIT;     // two producers (host / capture) never write at once
    double hostSampleRate = 48000.0;
    int hostChannels = 2;
    std::unique_ptr<SystemAudioCapture> capture;

    JUCE_DECLARE_WEAK_REFERENCEABLE (VisualhzrProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisualhzrProcessor)
};

} // namespace visualhzr
