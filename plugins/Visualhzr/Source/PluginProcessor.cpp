#include "PluginProcessor.h"
#include "ui/PluginEditor.h"
#include <thread>
#include "ui/MiniBar.h"
#include "ui/Workspace.h"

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
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            playing = pos->getIsPlaying();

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

void VisualhzrProcessor::setDeviceInputEnabled (bool shouldEnable)
{
   #if JucePlugin_Build_Standalone
    if (! isStandalone()) return;
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        // output is always silent (see analyse), so input can never feed back
        holder->getMuteInputValue().setValue (false);

        auto& dm = holder->deviceManager;
        auto setup = dm.getAudioDeviceSetup();
        if (shouldEnable)
        {
            if (setup.inputChannels.countNumberOfSetBits() == 0)
            {
                setup.useDefaultInputChannels = true;
                setup.inputChannels.setRange (0, 2, true);
            }
        }
        else
        {
            setup.useDefaultInputChannels = false;
            setup.inputChannels.clear();
        }
        dm.setAudioDeviceSetup (setup, true);
    }
   #else
    juce::ignoreUnused (shouldEnable);
   #endif
}

void VisualhzrProcessor::showAudioDeviceSettings()
{
   #if JucePlugin_Build_Standalone
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
        holder->showAudioSettingsDialog();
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
           #if JucePlugin_Build_Standalone
            if (auto* holder = juce::StandalonePluginHolder::getInstance())
                if (auto* dev = holder->deviceManager.getCurrentAudioDevice())
                {
                    const auto setup = holder->deviceManager.getAudioDeviceSetup();
                    return "Listening to: " + (setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : dev->getName())
                         + " (never played back)";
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
        if (p.settings.getBool (id::miniOpen) && ! p.isMiniBarVisible())
            p.setMiniBarVisible (true);
        p.restoreFloating();
    };

    // UI state lives on the message thread; hosts may restore from any thread
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        settings.replaceState (loaded);
        autoResetOnPlay = settings.getBool (id::autoReset);
        juce::MessageManager::callAsync ([sp = juce::WeakReference<VisualhzrProcessor> (this)]
        {
            if (auto* p = sp.get())
            {
                if (p->settings.getBool (id::miniOpen) && ! p->isMiniBarVisible()) p->setMiniBarVisible (true);
                p->restoreFloating();
            }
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
      << "Mini bar: " << (isMiniBarVisible() ? "open" : "closed") << ", floating panels: " << (int) floating.size() << "\n"
      << "Settings: " << settings.tree.toXmlString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) << "\n";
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

void VisualhzrProcessor::saveFloating()
{
    if (restoringFloating) return;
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
    settings.set (id::floating, juce::JSON::toString (juce::var (arr), true));
}

void VisualhzrProcessor::restoreFloating()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! floating.empty()) return;
    const auto parsed = juce::JSON::parse (settings.get (id::floating).toString());
    auto* arr = parsed.getArray();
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
