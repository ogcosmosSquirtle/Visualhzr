#pragma once

#include <suite_core/suite_core.h>
#include "Settings.h"
#include "dsp/MeterEngine.h"
#include "dsp/VisualAnalyzer.h"
#include "audio/SystemAudioCapture.h"
#include "audio/ClipRecorder.h"
#include "ui/Liquid.h"

namespace juce { class AudioDeviceManager; }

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
    void reset() override { engine.noteGap(); }     // the host stopped the stream: what comes next is another passage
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
    // the Art's scene of a window that has just gone (detached, put back, another page): the next one goes on with it
    // (ArtDisplay; the message thread only; not beyond the life of the editor, nor for long)
    std::shared_ptr<void> artInWaiting;
    double artWaitsSince = 0.0;
    bool editorOpen = false;
    /** ...as the windows show them: each looks with its own frame whether there is something new. */
    std::vector<suite::scene::Roam::Guest> guests;
    unsigned guestsSerial = 0;
    void showGuests (std::vector<suite::scene::Roam::Guest> g)
    {
        if (g.empty() && guests.empty()) return;
        guests = std::move (g);
        ++guestsSerial;
    }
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
    std::atomic<double> hostBpm { 0.0 };          // the DAW's project tempo, when it gives one (0 = none: standalone)
    std::atomic<double> heardBpm { 0.0 };             // the tempo the BPM & Key monitor shows (0: none, off, or unsure)

    //==========================================================================
    /** Panels pulled out of the plugin window into their own windows (anywhere on
        screen).  Owned here so they stay open with the plugin window closed. */
    void detachPanel (const juce::var& panelSpec, juce::Rectangle<int> screenBounds, bool alwaysOnTop = true);
    void dockPanel (juce::Component* floatingWindow);   // back into the current page
    void saveFloating();
    void restoreFloating();
    void restoreWindows();                              // the detached windows and the mini bar, as they were

    /** One click: every detached window lined up, as one group, along an edge of the screen they
        are on (a row along the top or bottom, a column down a side), in the order they are in now. */
    enum class Edge { top, bottom, left, right };
    void arrangeFloating (Edge);

    /** Window sets: the detached windows (which displays, where, how grouped) saved under a name in
        the suite's settings (every project, the standalone too) and brought back in one click.
        Loading a set replaces the windows open now; those are kept as the set "(previous windows)". */
    juce::StringArray getWindowSetNames() const;
    void saveWindowSet (const juce::String& name);
    void loadWindowSet (const juce::String& name);
    void deleteWindowSet (const juce::String& name);
    static constexpr const char* previousWindowsSet = "(previous windows)";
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
    /** The standalone's audio inputs (microphones, interfaces), by name, and the one listened to when
        "Audio input" is the source. */
    juce::StringArray getInputDevices();
    juce::String getInputDevice() const;                            // the one that is open
    juce::String getChosenInput() const                             { return settings.tree.getProperty (id::inputDevice).toString(); }
    /** Set while the input that was chosen is not there and another one stands in for it: "X is not connected". */
    juce::String getInputNote() const                               { return getSource() == Source::input ? inputNote : juce::String(); }
    /** Listens to this input from now on. */
    void useInputDevice (const juce::String& name);
    /** Opens the input's options (channels, sample rate): nothing about outputs or MIDI, which are never used. */
    void showInputSettings();
    /** Where this system keeps the permission a source needs, as something that can be opened (empty if none). */
    static juce::String privacySettings (Source);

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
    void setDeviceInputEnabled (bool shouldEnable, const juce::String& device = {});   // empty: the last one used

    /** While the standalone listens to an audio input: reopens it if its sound stops arriving (a device
        that went away, or an audio thread that stopped working), and gives up with a message after a few tries.
        And when devices come and go: back to the chosen input as soon as it is there again. */
    struct InputWatch : private juce::Timer, private juce::ChangeListener
    {
        explicit InputWatch (VisualhzrProcessor& p) : proc (p) {}
        ~InputWatch() override   { end(); }
        void begin();                                       // after the input was opened (or could not be)
        void end();                                         // another source
        void look();                                        // what is plugged in and open now, against the last look
        void chosenAgain()       { standInTries = 0; }      // somebody picked an input
    private:
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override   { look(); }
        void takeNote (juce::AudioDeviceManager&);
        VisualhzrProcessor& proc;
        juce::uint32 lastCount = 0;
        int silentTicks = 0, retries = 0, standInTicks = 0, standInTries = 0;
        bool reopen = false;                                // at the next tick: never from inside a device's own message
        juce::StringArray lastNames;
        juce::String lastOpen, lastDefault;
    };
    InputWatch inputWatch { *this };
    juce::String inputNote;
    std::atomic<juce::uint32> blockCount { 0 };             // audio blocks received (any source)
    juce::String inputError;                                // why the audio input is not listening, if it is not
    void handleTransport();

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

    std::atomic<bool> autoResetOnPlay { true };
    bool wasPlaying = false;
    juce::HeapBlock<float> convL, convR;
    int convSize = 0;

    std::unique_ptr<juce::Component> miniBar;
    std::vector<std::unique_ptr<juce::Component>> floating;
    bool restoringFloating = false;
    juce::var floatingAsVar() const;              // the detached windows, as saved
    void createFloating (const juce::var& list);  // opens windows from such a list

    std::atomic<int> activeSource { (int) Source::daw };
    std::atomic_flag engineBusy = ATOMIC_FLAG_INIT;     // two producers (host / capture) never write at once
    double hostSampleRate = 48000.0;
    int hostChannels = 2;
    std::unique_ptr<SystemAudioCapture> capture;

    JUCE_DECLARE_WEAK_REFERENCEABLE (VisualhzrProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisualhzrProcessor)
};

} // namespace visualhzr
