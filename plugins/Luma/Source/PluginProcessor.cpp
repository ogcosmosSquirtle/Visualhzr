#include "PluginProcessor.h"
#include "ui/PluginEditor.h"
#include "ui/MiniBar.h"

namespace luma
{

LumaProcessor::LumaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    ring.prepare (1 << 17);
    settings.tree.addListener (this);
    autoResetOnPlay = settings.getBool (id::autoReset);
}

LumaProcessor::~LumaProcessor()
{
    settings.tree.removeListener (this);
    miniBar.reset();
}

bool LumaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void LumaProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, getTotalNumInputChannels());
    loadMeasurer.reset (sampleRate, juce::jmax (1, samplesPerBlock));
    preparedBlockSize = samplesPerBlock;
    maxBlockSize = 0;
    ++prepareCount;
    convL.allocate ((size_t) juce::jmax (1, samplesPerBlock), true);
    convR.allocate ((size_t) juce::jmax (1, samplesPerBlock), true);
    convSize = juce::jmax (1, samplesPerBlock);
}

//==============================================================================
void LumaProcessor::handleTransport()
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
void LumaProcessor::analyse (juce::AudioBuffer<Sample>& buffer)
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

    if constexpr (std::is_same_v<Sample, float>)
    {
        const float* l = buffer.getReadPointer (0);
        const float* r = numIn > 1 ? buffer.getReadPointer (1) : l;
        engine.process (l, r, n);
        ring.push (l, r, n);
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
            engine.process (convL.get(), convR.get(), len);
            ring.push (convL.get(), convR.get(), len);
        }
    }
}

void LumaProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)          { analyse (b); }
void LumaProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&)         { analyse (b); }
// keep measuring while bypassed: the meter is an observer, the audio passes untouched
void LumaProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { analyse (b); }
void LumaProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { analyse (b); }

//==============================================================================
void LumaProcessor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& prop)
{
    if (prop == id::autoReset)
        autoResetOnPlay = settings.getBool (id::autoReset);
}

void LumaProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    // Some hosts call this from a background thread: work on a copy, never touch
    // the live tree (its listeners are UI components).
    auto copy = settings.tree.createCopy();
    copy.setProperty (id::miniOpen, isMiniBarVisible(), nullptr);
    copy.setProperty ("version", getVersionString(), nullptr);
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, dest);
}

void LumaProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;

    auto loaded = juce::ValueTree::fromXml (*xml);
    if (! loaded.hasType (id::LumaState)) return;

    // the only value the audio thread needs, applied immediately
    autoResetOnPlay = (bool) loaded.getProperty (id::autoReset, true);

    auto apply = [loaded] (LumaProcessor& p)
    {
        p.settings.replaceState (loaded);
        p.autoResetOnPlay = p.settings.getBool (id::autoReset);
        if (p.settings.getBool (id::miniOpen) && ! p.isMiniBarVisible())
            p.setMiniBarVisible (true);
    };

    // UI state lives on the message thread; hosts may restore from any thread
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        settings.replaceState (loaded);
        autoResetOnPlay = settings.getBool (id::autoReset);
        if (settings.getBool (id::miniOpen))
            juce::MessageManager::callAsync ([sp = juce::WeakReference<LumaProcessor> (this)]
            {
                if (auto* p = sp.get()) if (! p->isMiniBarVisible()) p->setMiniBarVisible (true);
            });
    }
    else
    {
        juce::MessageManager::callAsync ([sp = juce::WeakReference<LumaProcessor> (this), apply]
        {
            if (auto* p = sp.get()) apply (*p);
        });
    }
}

//==============================================================================
juce::String LumaProcessor::getVersionString()
{
   #ifndef LUMA_BUILD_ID
    #define LUMA_BUILD_ID "local"
   #endif
    return juce::String (LUMA_VERSION_STRING) + " (" + LUMA_BUILD_ID + ")";
}

juce::String LumaProcessor::getDiagnostics() const
{
    const auto& m = analyzer.meters;
    juce::String d;
    d << "Luma " << getVersionString() << "\n"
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
      << "Mini bar: " << (isMiniBarVisible() ? "open" : "closed") << "\n"
      << "Settings: " << settings.tree.toXmlString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) << "\n";
    return d;
}

void LumaProcessor::setMiniBarVisible (bool shouldShow)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (shouldShow == isMiniBarVisible()) return;

    if (shouldShow) miniBar = std::make_unique<MiniBar> (*this);
    else            miniBar.reset();

    settings.set (id::miniOpen, shouldShow);
}

juce::AudioProcessorEditor* LumaProcessor::createEditor()
{
    return new LumaEditor (*this);
}

} // namespace luma

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new luma::LumaProcessor();
}
