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
    settings.set (id::miniOpen, isMiniBarVisible());
    if (auto xml = settings.tree.createXml())
        copyXmlToBinary (*xml, dest);
}

void LumaProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        settings.replaceState (juce::ValueTree::fromXml (*xml));
        autoResetOnPlay = settings.getBool (id::autoReset);

        if (settings.getBool (id::miniOpen))
            juce::MessageManager::callAsync ([sp = juce::WeakReference<LumaProcessor> (this)]
            {
                if (auto* p = sp.get()) p->setMiniBarVisible (true);
            });
    }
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
