#include "PluginProcessor.h"
#include "audio/MicPermission.h"
#include "ui/PluginEditor.h"
#include <thread>
#include "ui/MiniBar.h"
#include "ui/Workspace.h"
#include "ui/Art3D.h"
#include "ui/GraphicsCard.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_devices/juce_audio_devices.h>
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

namespace visualhzr
{

VisualhzrProcessor::VisualhzrProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    ring.prepare (1 << 17);
    settings.tree.addListener (this);
    autoResetOnPlay = settings.getBool (id::autoReset);

    capture = std::make_unique<SystemAudioCapture> (
        [this] (const float* l, const float* r, int n) { feed (l, r, n); },
        [this] (double sr) { prepareEngine (sr, 2); });

    // pick the source once the host/standalone wrapper is fully constructed
    juce::MessageManager::callAsync ([sp = juce::WeakReference<VisualhzrProcessor> (this)]
    {
        if (auto* p = sp.get()) p->applySource (p->resolveSource (p->settings.getInt (id::source)));
    });
}

VisualhzrProcessor::~VisualhzrProcessor()
{
    capture.reset();               // joins the capture thread before anything it uses goes away
    settings.tree.removeListener (this);
    restoringFloating = true;      // closing windows must not rewrite the saved list
    floating.clear();
    miniBar.reset();
}

bool VisualhzrProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void VisualhzrProcessor::prepareEngine (double sampleRate, int channels)
{
    while (engineBusy.test_and_set (std::memory_order_acquire)) std::this_thread::yield();
    engine.prepare (sampleRate, channels);
    engineBusy.clear (std::memory_order_release);
}

void VisualhzrProcessor::feed (const float* l, const float* r, int n) noexcept
{
    // never blocks: if the other producer is mid-block (only while switching sources) drop this one
    if (engineBusy.test_and_set (std::memory_order_acquire)) return;
    engine.process (l, r, n);
    ring.push (l, r, n);
    recorder.write (l, r, n);
    engineBusy.clear (std::memory_order_release);
}

void VisualhzrProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostSampleRate = sampleRate;
    hostChannels = juce::jlimit (1, 2, getTotalNumInputChannels());
    if (getSource() != Source::system)
        prepareEngine (sampleRate, hostChannels);
    loadMeasurer.reset (sampleRate, juce::jmax (1, samplesPerBlock));
    preparedBlockSize = samplesPerBlock;
    maxBlockSize = 0;
    ++prepareCount;
    convL.allocate ((size_t) juce::jmax (1, samplesPerBlock), true);
    convR.allocate ((size_t) juce::jmax (1, samplesPerBlock), true);
    convSize = juce::jmax (1, samplesPerBlock);
}

//==============================================================================
void VisualhzrProcessor::handleTransport()
{
    bool playing = false;
    double bpm = 0.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto b = pos->getBpm()) bpm = *b;
        }
    hostBpm.store (isStandalone() || bpm < 20.0 || bpm > 999.0 ? 0.0 : bpm, std::memory_order_relaxed);

    if (playing && ! wasPlaying && autoResetOnPlay.load (std::memory_order_relaxed))
        engine.requestReset();   // fresh integrated loudness every time you press play

    wasPlaying = playing;
    hostIsPlaying.store (playing, std::memory_order_relaxed);
}

template <typename Sample>
void VisualhzrProcessor::analyse (juce::AudioBuffer<Sample>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const auto numIn = getTotalNumInputChannels();
    const auto n = buffer.getNumSamples();
    blockCount.fetch_add (1, std::memory_order_relaxed);
    if (numIn <= 0 || n <= 0) return;

    juce::AudioProcessLoadMeasurer::ScopedTimer loadTimer (loadMeasurer, n);
    lastBlockSize.store (n, std::memory_order_relaxed);
    if (n > maxBlockSize.load (std::memory_order_relaxed)) maxBlockSize.store (n, std::memory_order_relaxed);

    for (auto ch = numIn; ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, n);

    handleTransport();

    const auto source = getSource();
    const bool standalone = isStandalone();
    const bool listenToThisBlock = standalone ? source == Source::input : source == Source::daw;

    if (listenToThisBlock)
    {
        if constexpr (std::is_same_v<Sample, float>)
        {
            const float* l = buffer.getReadPointer (0);
            const float* r = numIn > 1 ? buffer.getReadPointer (1) : l;
            feed (l, r, n);
        }
        else
        {
            // double precision hosts: convert in chunks (no allocation)
            for (int start = 0; start < n; start += convSize)
            {
                const auto len = juce::jmin (convSize, n - start);
                const double* l = buffer.getReadPointer (0, start);
                const double* r = numIn > 1 ? buffer.getReadPointer (1, start) : l;
                for (int i = 0; i < len; ++i) { convL[i] = (float) l[i]; convR[i] = (float) r[i]; }
                feed (convL.get(), convR.get(), len);
            }
        }
    }

    // As a standalone app Visualhzr is only an analyser: it never sends the input
    // (e.g. a microphone) to the speakers.  In a DAW the audio passes untouched.
    if (standalone)
        buffer.clear();
}

void VisualhzrProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)          { analyse (b); }
void VisualhzrProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&)         { analyse (b); }
// keep measuring while bypassed: the meter is an observer, the audio passes untouched
void VisualhzrProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { analyse (b); }
void VisualhzrProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { analyse (b); }

//==============================================================================
void VisualhzrProcessor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop)
{
    if (prop == id::autoReset)
        autoResetOnPlay = settings.getBool (id::autoReset);

    if (prop == id::source && juce::MessageManager::existsAndIsCurrentThread())
    {
        const auto wanted = resolveSource (settings.getInt (id::source));
        if (wanted != getSource() || (wanted == Source::system && ! capture->isRunning()))
            applySource (wanted);
    }
}

//==============================================================================
bool VisualhzrProcessor::canUseSource (Source s) const
{
    switch (s)
    {
        case Source::daw:    return ! isStandalone();
        case Source::system: return systemAudioSupported();
        case Source::input:  return isStandalone();
    }
    return false;
}

VisualhzrProcessor::Source VisualhzrProcessor::resolveSource (int stored) const
{
    if (stored >= 0 && stored <= 2 && canUseSource ((Source) stored))
        return (Source) stored;
    if (isStandalone())
        return systemAudioSupported() ? Source::system : Source::input;
    return Source::daw;
}

juce::String VisualhzrProcessor::sourceName (Source s)
{
    switch (s)
    {
        case Source::daw:    return "DAW track";
        case Source::system: return "System audio";
        case Source::input:  return "Audio input";
    }
    return {};
}

void VisualhzrProcessor::toggleRecording (const void* owner)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (recorder.isRecording())
    {
        recorder.lastClipOwner = owner;
        recorder.stop();
    }
    else
        recorder.start (engine.getSampleRate(), sourceName (getSource()));
}

void VisualhzrProcessor::applySource (Source s)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (recorder.isRecording() && s != getSource())
        recorder.stop();               // a clip never mixes two sources / sample rates
    activeSource.store ((int) s);

    if (s == Source::system)
    {
        capture->start();                    // prepares the engine at the device rate itself
        setDeviceInputEnabled (false);       // no microphone open while listening to the system
    }
    else
    {
        capture->stop();
        prepareEngine (hostSampleRate, hostChannels);
        setDeviceInputEnabled (s == Source::input);
    }
}

#if JucePlugin_Build_Standalone
/** The computer's default device of the current kind of device (empty if there is none). */
static juce::String defaultDeviceName (juce::AudioDeviceManager& dm, bool isInput)
{
    if (auto* type = dm.getCurrentDeviceTypeObject())
    {
        const auto names = type->getDeviceNames (isInput);
        const int i = type->getDefaultDeviceIndex (isInput);
        return names[juce::isPositiveAndBelow (i, names.size()) ? i : 0];
    }
    return {};
}
#endif

void VisualhzrProcessor::setDeviceInputEnabled (bool shouldEnable, const juce::String& device)
{
   #if JucePlugin_Build_Standalone
    if (! isStandalone()) return;
    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr) return;

    // output is always silent (see analyse), so input can never feed back
    holder->getMuteInputValue().setValue (false);
    inputError.clear();
    auto& dm = holder->deviceManager;
    auto setup = dm.getAudioDeviceSetup();
    // the one that was picked, in the menu or in the input's options (empty: never picked, so the computer's
    // default).  The one that is open may be a stand-in for it: it must not take its place in the settings
    if (device.isNotEmpty()) { settings.set (id::inputDevice, device); inputWatch.chosenAgain(); }
    const auto chosen = getChosenInput();
    inputNote.clear();

    if (shouldEnable)
    {
        // the system's permission first (macOS): without it a microphone gives pure silence
        if (mic::access() == mic::Access::denied)
        {
            inputWatch.end();
            inputError = "The microphone is switched off for Visualhzr: allow it in System Settings > Privacy & Security > Microphone, then choose Audio input again";
            return;
        }
        if (mic::access() == mic::Access::undetermined)
        {
            inputWatch.end();
            inputError = "Waiting for the system's permission to use the microphone...";
            mic::request ([sp = juce::WeakReference<VisualhzrProcessor> (this)] (bool)
            {
                juce::MessageManager::callAsync ([sp]
                {
                    if (auto* p = sp.get())
                        if (p->getSource() == Source::input) p->setDeviceInputEnabled (true);
                });
            });
            return;
        }

        // ONLY the input device.  Visualhzr plays nothing, so an output device has no use here: opened next to
        // the microphone it made two devices (two clocks) run together, and the app could crawl.
        setup.outputDeviceName = {};
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();

        setup.inputDeviceName = chosen.isNotEmpty() ? chosen : defaultDeviceName (dm, true);
        if (setup.inputDeviceName.isEmpty())
        {
            inputError = "No audio input (microphone or interface) found on this computer";
            inputWatch.begin();                             // one that is plugged in now is opened
            return;
        }

        // two channels by name: "the default channels" meant NONE once System audio had turned the input off
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.inputChannels.setRange (0, 2, true);          // (a mono microphone uses its one)
        setup.sampleRate = 0.0;                             // the microphone's own rate
        setup.bufferSize = 0;

        inputError = dm.setAudioDeviceSetup (setup, true);
        if (inputError.isNotEmpty() && setup.inputDeviceName != defaultDeviceName (dm, true))
        {
            // the chosen one is gone (unplugged): the computer's default stands in, and says so
            setup.inputDeviceName = defaultDeviceName (dm, true);
            if (setup.inputDeviceName.isNotEmpty()) inputError = dm.setAudioDeviceSetup (setup, false);
        }
        if (inputError.isEmpty() && dm.getCurrentAudioDevice() == nullptr) inputError = "The audio input could not be opened";
        if (inputError.isNotEmpty())
        {
            inputError = "The audio input could not be opened (" + inputError.replace ("\n", " ").trim() + "): choose it again, or another one";
           #if JUCE_WINDOWS
            inputError << "  (check Windows Settings > Privacy & security > Microphone: desktop apps must be allowed)";
           #endif
        }
        inputWatch.begin();
    }
    else
    {
        inputWatch.end();
        // no input at all (no microphone in use while listening to the computer): only the output device
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        if (setup.outputDeviceName.isEmpty())
        {
            setup.outputDeviceName = defaultDeviceName (dm, false);
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.clear();
            setup.outputChannels.setRange (0, 2, true);
            setup.sampleRate = 0.0;
            setup.bufferSize = 0;
        }
        dm.setAudioDeviceSetup (setup, true);
    }
   #else
    juce::ignoreUnused (shouldEnable, device);
   #endif
}

void VisualhzrProcessor::InputWatch::timerCallback()
{
    if (proc.getSource() != Source::input) { stopTimer(); return; }
    if (reopen) { proc.setDeviceInputEnabled (true); return; }          // (begins this watch again)

    // the chosen input is plugged in but could not be opened (one that was just plugged in may need a moment)
    if (proc.inputNote.isNotEmpty() && lastNames.contains (proc.getChosenInput()) && standInTries < 2 && ++standInTicks >= 3)
    {
        ++standInTries;
        proc.setDeviceInputEnabled (true);
        return;
    }

    const auto count = proc.blockCount.load (std::memory_order_relaxed);
    if (count != lastCount) { lastCount = count; silentTicks = 0; retries = 0; return; }
    if (++silentTicks < 2) return;                          // two seconds without a single block
    silentTicks = 0;
    const int tries = ++retries;
    if (tries <= 3)
    {
        proc.setDeviceInputEnabled (true);                  // opens it again (and begins this watch again)
        retries = tries;
        return;
    }
    stopTimer();                                            // (a device that is plugged in starts it again)
    if (proc.inputError.isNotEmpty()) return;               // it says already why there is none
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance()) holder->deviceManager.closeAudioDevice();
   #endif
    lastOpen.clear();
    proc.inputNote.clear();
    proc.inputError = "The audio input stopped answering: choose it again, or another one";
}

void VisualhzrProcessor::InputWatch::begin()
{
    silentTicks = 0; retries = 0; standInTicks = 0;
    reopen = false;
    lastCount = proc.blockCount.load (std::memory_order_relaxed);
    startTimer (1000);
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        takeNote (holder->deviceManager);
        holder->deviceManager.addChangeListener (this);
    }
   #endif
}

void VisualhzrProcessor::InputWatch::end()
{
    stopTimer();
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->deviceManager.removeChangeListener (this);
   #endif
}

void VisualhzrProcessor::InputWatch::takeNote (juce::AudioDeviceManager& dm)
{
   #if JucePlugin_Build_Standalone
    if (auto* type = dm.getCurrentDeviceTypeObject()) lastNames = type->getDeviceNames (true);
    lastDefault = defaultDeviceName (dm, true);
    lastOpen = dm.getCurrentAudioDevice() != nullptr ? dm.getAudioDeviceSetup().inputDeviceName : juce::String();

    const auto chosen = proc.getChosenInput();
    proc.inputNote = chosen.isEmpty() || lastOpen.isEmpty() || lastOpen == chosen ? juce::String()
                   : chosen + (lastNames.contains (chosen) ? " could not be opened" : " is not connected");
   #else
    juce::ignoreUnused (dm);
   #endif
}

void VisualhzrProcessor::InputWatch::look()
{
   #if JucePlugin_Build_Standalone
    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr || proc.getSource() != Source::input) return;
    auto& dm = holder->deviceManager;
    const auto names = lastNames;
    const auto open = lastOpen, byDefault = lastDefault;
    takeNote (dm);
    if (names == lastNames && open == lastOpen && byDefault == lastDefault) return;

    // another one is open although the one before it is still plugged in: it was picked in the input's options
    if (lastOpen.isNotEmpty() && open.isNotEmpty() && lastOpen != open && lastNames.contains (open))
    {
        proc.settings.set (id::inputDevice, lastOpen);
        proc.inputNote.clear();
        chosenAgain();
    }

    const auto chosen = proc.getChosenInput();
    const bool cameBack = chosen != lastOpen && lastNames.contains (chosen) && ! names.contains (chosen);
    if (cameBack) chosenAgain();
    if (cameBack
         || (lastOpen.isEmpty() && ! lastNames.isEmpty())                                // there was none, or JUCE put none in its place
         || dm.getAudioDeviceSetup().outputDeviceName.isNotEmpty()                       // JUCE opened an output as well
         || (chosen.isEmpty() && lastOpen != lastDefault))                               // the computer has another default now
    {
        reopen = true;
        if (! isTimerRunning()) startTimer (1000);
    }
   #endif
}

juce::StringArray VisualhzrProcessor::getInputDevices()
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        if (auto* type = holder->deviceManager.getCurrentDeviceTypeObject())
        {
            type->scanForDevices();              // one plugged in a moment ago is there too
            const auto names = type->getDeviceNames (true);
            inputWatch.look();
            return names;
        }
   #endif
    return {};
}

juce::String VisualhzrProcessor::getInputDevice() const
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        if (const auto open = holder->deviceManager.getAudioDeviceSetup().inputDeviceName; open.isNotEmpty())
            return open;
   #endif
    return settings.get (id::inputDevice).toString();
}

void VisualhzrProcessor::useInputDevice (const juce::String& name)
{
    if (! canUseSource (Source::input) || name.isEmpty()) return;
    settings.set (id::inputDevice, name);
    if (getSource() != Source::input) settings.set (id::source, (int) Source::input);      // opens it
    else setDeviceInputEnabled (true, name);
}

#if JucePlugin_Build_Standalone
/** The options of the audio input.  JUCE's own audio window also offers an output, a test tone, MIDI inputs and
    a "mute the input" switch: none of them means anything here, and the last one only made the app deaf. */
class InputSettings : public juce::Component
{
public:
    explicit InputSettings (juce::AudioDeviceManager& dm) : selector (dm, 0, 2, 0, 0, false, false, true, false)
    {
        setLookAndFeel (&lnf);
        addAndMakeVisible (selector);
        setSize (470, 250);
    }
    ~InputSettings() override   { setLookAndFeel (nullptr); }
    void paint (juce::Graphics& g) override   { g.fillAll (lnf.findColour (juce::ResizableWindow::backgroundColourId)); }
    void resized() override   { selector.setBounds (getLocalBounds().reduced (6)); }

private:
    suite::SuiteLookAndFeel lnf;
    juce::AudioDeviceSelectorComponent selector;
};
#endif

void VisualhzrProcessor::showInputSettings()
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new InputSettings (holder->deviceManager));
        o.dialogTitle = "Visualhzr  -  audio input";
        o.dialogBackgroundColour = juce::SharedResourcePointer<suite::ThemeManager>()->shown()[suite::Role::chassis];
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar = true;
        o.resizable = false;
        o.launchAsync();
    }
   #endif
}

juce::String VisualhzrProcessor::privacySettings (Source s)
{
   #if JUCE_WINDOWS
    return s == Source::input ? "ms-settings:privacy-microphone" : juce::String();
   #elif JUCE_MAC
    return s == Source::input  ? "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone"
         : s == Source::system ? "x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture" : juce::String();
   #else
    juce::ignoreUnused (s);
    return {};
   #endif
}

juce::String VisualhzrProcessor::getSourceStatus() const
{
    switch (getSource())
    {
        case Source::daw:    return "Listening to the DAW track this plugin is inserted on";
        case Source::system: return juce::String (capture->getStatus());
        case Source::input:
        {
            if (inputError.isNotEmpty()) return inputError;
           #if JucePlugin_Build_Standalone
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
            {
                if (auto* dev = holder->deviceManager.getCurrentAudioDevice())
                {
                    const auto setup = holder->deviceManager.getAudioDeviceSetup();
                    return "Listening to: " + (setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : dev->getName())
                         + " (never played back)" + (inputNote.isNotEmpty() ? ", because " + inputNote : juce::String());
                }
                return "No audio input is open: choose one";
            }
           #endif
            return "Listening to the audio input (never played back)";
        }
    }
    return {};
}

void VisualhzrProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    // Some hosts call this from a background thread: work on a copy, never touch
    // the live tree (its listeners are UI components).
    auto copy = settings.tree.createCopy();
    copy.setProperty (id::miniOpen, isMiniBarVisible(), nullptr);
    copy.setProperty ("version", getVersionString(), nullptr);
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, dest);
}

void VisualhzrProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;

    auto loaded = juce::ValueTree::fromXml (*xml);
    if (! loaded.hasType (id::VisualhzrState)) return;

    // the only value the audio thread needs, applied immediately
    autoResetOnPlay = (bool) loaded.getProperty (id::autoReset, true);

    auto apply = [loaded] (VisualhzrProcessor& p)
    {
        p.settings.replaceState (loaded);
        p.autoResetOnPlay = p.settings.getBool (id::autoReset);
        p.restoreWindows();
    };

    // UI state lives on the message thread; hosts may restore from any thread
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        settings.replaceState (loaded);
        autoResetOnPlay = settings.getBool (id::autoReset);
        juce::MessageManager::callAsync ([sp = juce::WeakReference<VisualhzrProcessor> (this)]
        {
            if (auto* p = sp.get()) p->restoreWindows();
        });
    }
    else
    {
        juce::MessageManager::callAsync ([sp = juce::WeakReference<VisualhzrProcessor> (this), apply]
        {
            if (auto* p = sp.get()) apply (*p);
        });
    }
}

//==============================================================================
juce::String VisualhzrProcessor::getVersionString()
{
   #ifndef VHZ_BUILD_ID
    #define VHZ_BUILD_ID "local"
   #endif
    return juce::String (VHZ_VERSION_STRING) + " (" + VHZ_BUILD_ID + ")";
}

juce::String VisualhzrProcessor::getDiagnostics() const
{
    const auto& m = analyzer.meters;
    juce::String d;
    d << "Visualhzr " << getVersionString() << "\n"
      << "Format: " << getWrapperTypeDescription (wrapperType) << "\n"
      << "Host: " << juce::PluginHostType().getHostDescription() << "\n"
      << "OS: " << juce::SystemStats::getOperatingSystemName()
      << (juce::SystemStats::isOperatingSystem64Bit() ? " 64-bit" : " 32-bit") << "\n"
      << "CPU: " << juce::SystemStats::getCpuModel() << " (" << juce::SystemStats::getNumCpus() << " threads)\n"
      << "Sample rate: " << juce::String (getSampleRate(), 0) << " Hz\n"
      << "Block size: prepared " << preparedBlockSize.load() << ", last " << lastBlockSize.load()
      << ", max " << maxBlockSize.load() << "\n"
      << "Channels: in " << getTotalNumInputChannels() << ", out " << getTotalNumOutputChannels() << "\n"
      << "Precision: " << (isUsingDoublePrecision() ? "double" : "float") << "\n"
      << "DSP load: " << juce::String (loadMeasurer.getLoadAsPercentage(), 2) << " % of block budget, xruns "
      << loadMeasurer.getXRunCount() << "\n"
      << "prepareToPlay calls: " << (int) prepareCount.load() << "\n"
      << "Non-realtime (offline render): " << (isNonRealtime() ? "yes" : "no") << "\n"
      << "State: " << (m.hostIdle ? "host idle" : (m.silent ? "silent" : "signal")) << (m.playing ? ", playing" : "") << "\n"
      << "Meters: M " << juce::String (m.momentary, 1) << "  S " << juce::String (m.shortTerm, 1)
      << "  I " << juce::String (m.integrated, 1) << "  TPmax " << juce::String (m.truePeakMaxDb, 1)
      << "  corr " << juce::String (m.correlation, 2) << "\n"
      << "Target: " << settings.targetName() << " " << juce::String (settings.targetLufs(), 1)
      << " LUFS / " << juce::String (settings.ceiling(), 1) << " dBTP\n"
      << "Source: " << sourceName (getSource()) << " - " << getSourceStatus() << "\n"
      << "Recording: " << (recorder.isRecording() ? "yes, " + juce::String (recorder.getSeconds(), 1) + " s" : juce::String ("no"))
      << "  folder " << ClipRecorder::getFolder().getFullPathName() << "\n"
      << "Graphics cards: " << (GraphicsCard::list().isEmpty() ? juce::String ("the system decides") : GraphicsCard::list().joinIntoString (", "))
      << "; chosen: " << (GraphicsCard::chosen().isEmpty() ? juce::String ("automatic") : GraphicsCard::chosen()) << "\n"
      << "3D Art: " << (Art3D::enabled() ? "on, " + juce::String (Art3D::numChosen()) + " of " + juce::String (Art3D::numWorlds) + " themes" : "off")
      << (Art3D::note().isNotEmpty() ? " - " + Art3D::note() : juce::String())
      << (suite::gpu::SceneRenderer::report().isNotEmpty() ? " (" + suite::gpu::SceneRenderer::report() + ")" : juce::String()) << "\n"
      << "Pinned windows: " << ghost::keptOnTop() << "\n"
      << "Mini bar: " << (isMiniBarVisible() ? "open" : "closed") << ", floating panels: " << (int) floating.size() << "\n"
      << "Settings: " << settings.tree.toXmlString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) << "\n";
    if (const auto crash = suite::crashlog::last(); crash.isNotEmpty()) d << "\n" << crash;
    return d;
}

void VisualhzrProcessor::setMiniBarVisible (bool shouldShow)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (shouldShow == isMiniBarVisible()) return;

    if (shouldShow) miniBar = std::make_unique<MiniBar> (*this);
    else            miniBar.reset();

    settings.set (id::miniOpen, shouldShow);
}

//==============================================================================
void VisualhzrProcessor::detachPanel (const juce::var& spec, juce::Rectangle<int> screenBounds, bool onTop)
{
    JUCE_ASSERT_MESSAGE_THREAD
    floating.push_back (std::make_unique<FloatingPanel> (*this, PanelSpec::fromVar (spec), screenBounds, onTop));
    saveFloating();
}

void VisualhzrProcessor::dockPanel (juce::Component* window)
{
    JUCE_ASSERT_MESSAGE_THREAD
    for (auto it = floating.begin(); it != floating.end(); ++it)
    {
        if (it->get() != window) continue;
        auto spec = static_cast<FloatingPanel*> (window)->spec;
        floating.erase (it);   // closes the window

        // put it back where it was: the page it came from, same relative position
        auto list = pages::load (settings);
        int page = juce::isPositiveAndBelow (spec.homePage, (int) list.size()) ? spec.homePage : -1;
        if (page < 0)
        {
            // detached by an older version (no page remembered): the built-in page with a slot for
            // this very display at this very spot is where it came from (e.g. All)
            float best = 0.03f;
            for (int i = 0; i < juce::jmin (5, (int) list.size()); ++i)
                for (const auto& d : pages::defaultPage (i).panels)
                {
                    if (d.kind != spec.kind || d.type != spec.type) continue;
                    const auto diff = std::abs (d.rel.getX() - spec.rel.getX()) + std::abs (d.rel.getY() - spec.rel.getY())
                                    + std::abs (d.rel.getWidth() - spec.rel.getWidth()) + std::abs (d.rel.getHeight() - spec.rel.getHeight());
                    if (diff < best) { best = diff; page = i; }
                }
        }
        if (page < 0) page = juce::jlimit (0, (int) list.size() - 1, settings.getInt (id::page));
        if (spec.rel.isEmpty()) spec.rel = { 0.25f, 0.2f, 0.5f, 0.5f };
        spec.homePage = -1;
        list[(size_t) page].panels.push_back (spec);
        settings.set (id::pages, pages::serialise (list));
        saveFloating();
        return;
    }
}

juce::var VisualhzrProcessor::floatingAsVar() const
{
    juce::Array<juce::var> arr;
    for (auto& w : floating)
        if (auto* fp = dynamic_cast<FloatingPanel*> (w.get()))
        {
            auto v = fp->spec.toVar();
            auto* o = v.getDynamicObject();
            const auto b = fp->getBounds();
            o->setProperty ("sx", b.getX()); o->setProperty ("sy", b.getY());
            o->setProperty ("sw", b.getWidth()); o->setProperty ("sh", b.getHeight());
            o->setProperty ("top", fp->isAlwaysOnTop());
            arr.add (v);
        }
    return juce::var (arr);
}

void VisualhzrProcessor::saveFloating()
{
    if (restoringFloating) return;
    settings.set (id::floating, juce::JSON::toString (floatingAsVar(), true));
}

void VisualhzrProcessor::createFloating (const juce::var& list)
{
    auto* arr = list.getArray();
    if (arr == nullptr) return;
    const juce::ScopedValueSetter<bool> svs (restoringFloating, true);
    const auto screens = juce::Desktop::getInstance().getDisplays().getTotalBounds (true);
    for (auto& v : *arr)
    {
        juce::Rectangle<int> b ((int) v.getProperty ("sx", 100), (int) v.getProperty ("sy", 100),
                                (int) v.getProperty ("sw", 500), (int) v.getProperty ("sh", 320));
        if (! screens.intersects (b)) b.setPosition (screens.getCentre() - juce::Point<int> (b.getWidth() / 2, b.getHeight() / 2));
        floating.push_back (std::make_unique<FloatingPanel> (*this, PanelSpec::fromVar (v), b, (bool) v.getProperty ("top", true)));
    }
    // a screen may have gone since they were saved: every group back inside one
    WindowGroupDrag::keepGroupsOnScreen (getFloatingWindows());
}

void VisualhzrProcessor::restoreFloating()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! floating.empty()) return;
    createFloating (juce::JSON::parse (settings.get (id::floating).toString()));
}

void VisualhzrProcessor::restoreWindows()
{
    const bool mini = settings.getBool (id::miniOpen);
    restoreFloating();
    if (mini && ! isMiniBarVisible()) setMiniBarVisible (true);      // the last one, so it is in front of the others
}

//==============================================================================
void VisualhzrProcessor::arrangeFloating (Edge edge)
{
    JUCE_ASSERT_MESSAGE_THREAD
    std::vector<juce::Component*> wins;
    for (auto& w : floating) wins.push_back (w.get());
    if (wins.empty()) return;

    // the screen they are (mostly) on, and their order along the chosen edge as they are now
    juce::Rectangle<int> all;
    for (auto* w : wins) all = all.isEmpty() ? WindowGroupDrag::bodyOf (*w) : all.getUnion (WindowGroupDrag::bodyOf (*w));
    const auto area = WindowGroupDrag::screenArea (all.withSizeKeepingCentre (2, 2));
    const bool row = edge == Edge::top || edge == Edge::bottom;
    // their order is the one they have now, read along the way they are laid out now: a row read
    // left to right becomes a column read top to bottom (the one in the middle stays in the middle),
    // and the other way round
    const bool nowAcross = all.getWidth() >= all.getHeight();
    std::stable_sort (wins.begin(), wins.end(), [nowAcross] (juce::Component* a, juce::Component* b)
    {
        const auto ca = WindowGroupDrag::bodyOf (*a).getCentre(), cb = WindowGroupDrag::bodyOf (*b).getCentre();
        if (nowAcross) return ca.x != cb.x ? ca.x < cb.x : ca.y < cb.y;
        return ca.y != cb.y ? ca.y < cb.y : ca.x < cb.x;
    });

    // a row shares one height (a column one width); each window keeps its proportions, and the
    // whole line shrinks if it would not fit the screen
    std::vector<int> along;
    std::vector<int> sizes;
    for (auto* w : wins)
    {
        const auto b = WindowGroupDrag::bodyOf (*w);
        sizes.push_back (row ? b.getHeight() : b.getWidth());
    }
    auto sorted = sizes;
    std::sort (sorted.begin(), sorted.end());
    const int across = row ? juce::jlimit (110, juce::jmax (110, area.getHeight() / 3), sorted[sorted.size() / 2])
                           : juce::jlimit (180, juce::jmax (180, area.getWidth() / 3), sorted[sorted.size() / 2]);
    double total = 0.0;
    for (auto* w : wins)
    {
        const auto b = WindowGroupDrag::bodyOf (*w);
        const double aspect = row ? (double) b.getWidth() / juce::jmax (1, b.getHeight()) : (double) b.getHeight() / juce::jmax (1, b.getWidth());
        along.push_back (juce::jlimit (row ? 120 : 80, row ? area.getWidth() : area.getHeight(), juce::roundToInt (aspect * across)));
        total += along.back();
    }
    const double room = row ? area.getWidth() : area.getHeight();
    if (total > room)
        for (auto& a : along) a = juce::jmax (row ? 120 : 80, (int) std::floor (a * room / total));
    int sum = 0;
    for (auto a : along) sum += a;

    int pos = row ? area.getCentreX() - sum / 2 : area.getCentreY() - sum / 2;
    pos = juce::jmax (row ? area.getX() : area.getY(), pos);
    juce::Rectangle<int> line;
    for (size_t i = 0; i < wins.size(); ++i)
    {
        juce::Rectangle<int> body;
        if (edge == Edge::top)    body = { pos, area.getY(), along[i], across };
        if (edge == Edge::bottom) body = { pos, area.getBottom() - across, along[i], across };
        if (edge == Edge::left)   body = { area.getX(), pos, across, along[i] };
        if (edge == Edge::right)  body = { area.getRight() - across, pos, across, along[i] };
        pos += along[i];
        line = line.isEmpty() ? body : line.getUnion (body);
        const int m = (int) wins[i]->getProperties().getWithDefault ("vhzLiquidMargin", 0);
        WindowGlider::glide (wins[i], body.expanded (m), 320.0);          // in step with the screen, easing into place
    }
    // the mini bar steps out of the way
    if (miniBar != nullptr)
    {
        auto mb = WindowGroupDrag::bodyOf (*miniBar);
        if (mb.intersects (line))
        {
            if (edge == Edge::top)    mb.setY (line.getBottom() + 8);
            if (edge == Edge::bottom) mb.setY (line.getY() - mb.getHeight() - 8);
            if (edge == Edge::left)   mb.setX (line.getRight() + 8);
            if (edge == Edge::right)  mb.setX (line.getX() - mb.getWidth() - 8);
            const int m = (int) miniBar->getProperties().getWithDefault ("vhzLiquidMargin", 0);
            juce::Desktop::getInstance().getAnimator().animateComponent (miniBar.get(), WindowGroupDrag::keepOnScreen (mb.expanded (m), m), 1.0f, 320, false, 1.6, 0.0);
        }
    }
    juce::Timer::callAfterDelay (330, [this, alive = juce::WeakReference<VisualhzrProcessor> (this)]
    {
        if (alive == nullptr) return;
        WindowGroupDrag::keepGroupsOnScreen (getFloatingWindows());
        saveFloating();
    });
}

//==============================================================================
static juce::var readWindowSets()
{
    juce::SharedResourcePointer<suite::ThemeManager> tm;
    auto v = juce::JSON::parse (tm->getSuiteSettings().getValue ("visualhzrWindowSets"));
    return v.isObject() ? v : juce::var (new juce::DynamicObject());
}

static void writeWindowSets (const juce::var& sets)
{
    juce::SharedResourcePointer<suite::ThemeManager> tm;
    tm->getSuiteSettings().setValue ("visualhzrWindowSets", juce::JSON::toString (sets, true));
    tm->getSuiteSettings().saveIfNeeded();
}

juce::StringArray VisualhzrProcessor::getWindowSetNames() const
{
    juce::StringArray names;
    const auto sets = readWindowSets();          // kept alive while its names are read
    if (auto* o = sets.getDynamicObject())
        for (auto& p : o->getProperties()) names.add (p.name.toString());
    names.sortNatural();
    // "(previous windows)" last
    if (names.contains (previousWindowsSet))
    {
        names.removeString (previousWindowsSet);
        names.add (previousWindowsSet);
    }
    return names;
}

void VisualhzrProcessor::saveWindowSet (const juce::String& name)
{
    const auto n = name.trim();
    if (n.isEmpty() || floating.empty()) return;
    auto sets = readWindowSets();
    sets.getDynamicObject()->setProperty (n, floatingAsVar());
    writeWindowSets (sets);
}

void VisualhzrProcessor::loadWindowSet (const juce::String& name)
{
    JUCE_ASSERT_MESSAGE_THREAD
    auto sets = readWindowSets();
    const auto set = sets.getDynamicObject()->getProperty (name);
    if (! set.isArray()) return;
    // what is open now is not lost: it becomes "(previous windows)"
    if (! floating.empty() && name != previousWindowsSet)
    {
        sets.getDynamicObject()->setProperty (previousWindowsSet, floatingAsVar());
        writeWindowSets (sets);
    }
    {
        const juce::ScopedValueSetter<bool> svs (restoringFloating, true);
        auto old = std::move (floating);       // the list is empty while the old windows close
        floating.clear();
        old.clear();
    }
    createFloating (set);
    if (miniBar != nullptr)
    {
        // the set may have landed on the mini bar: it steps out of the way, and is never behind
        std::vector<juce::Component*> panels;
        for (auto& w : floating) panels.push_back (w.get());
        miniBar->setBounds (WindowGroupDrag::clearOf (miniBar->getBounds(), panels));
        miniBar->toFront (false);
    }
    saveFloating();
}

void VisualhzrProcessor::deleteWindowSet (const juce::String& name)
{
    auto sets = readWindowSets();
    sets.getDynamicObject()->removeProperty (name);
    writeWindowSets (sets);
}

juce::AudioProcessorEditor* VisualhzrProcessor::createEditor()
{
    return new VisualhzrEditor (*this);
}

std::vector<LiquidField::Win> VisualhzrProcessor::getLiquidWindows() const
{
    std::vector<LiquidField::Win> v;
    for (auto& f : floating) v.push_back ({ f.get(), FloatingPanel::margin });
    if (miniBar != nullptr) v.push_back ({ miniBar.get(), 0 });
    return v;
}

} // namespace visualhzr

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new visualhzr::VisualhzrProcessor();
}
