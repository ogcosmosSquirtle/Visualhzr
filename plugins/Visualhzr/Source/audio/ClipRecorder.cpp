#include "ClipRecorder.h"

namespace visualhzr
{

ClipRecorder::ClipRecorder() = default;

ClipRecorder::~ClipRecorder()
{
    stop();
    diskThread.stopThread (2000);
}

juce::File ClipRecorder::getFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Visualhzr Recordings");
}

bool ClipRecorder::start (double sampleRate, const juce::String& sourceName)
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (isRecording()) return true;

    rate = sampleRate > 0 ? sampleRate : 48000.0;
    auto folder = getFolder();
    folder.createDirectory();

    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S");
    current = folder.getNonexistentChildFile ("Visualhzr " + stamp + " (" + juce::File::createLegalFileName (sourceName) + ")", ".wav", false);

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (current);
    if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen())
        return false;

    juce::WavAudioFormat wav;
    auto fileWriter = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                  .withNumChannels (2)
                                                                                  .withBitsPerSample (24));
    if (fileWriter == nullptr)
        return false;

    if (! diskThread.isThreadRunning())
        diskThread.startThread (juce::Thread::Priority::normal);

    samplesWritten = 0;
    overflowed = false;
    writer = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (fileWriter.release(), diskThread, (int) (rate * 4.0));

    {
        const juce::SpinLock::ScopedLockType sl (writerLock);
        active = writer.get();
    }
    if (onStateChanged) onStateChanged();
    return true;
}

juce::File ClipRecorder::stop()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! isRecording()) return {};

    {
        const juce::SpinLock::ScopedLockType sl (writerLock);   // waits for an in-flight write() to finish
        active = nullptr;
    }
    writer.reset();   // flushes the FIFO and closes the file

    lastClipSeconds = getSeconds();
    if (lastClipSeconds < 0.05) { current.deleteFile(); lastClip = juce::File(); }
    else                          lastClip = current;

    if (onStateChanged) onStateChanged();
    return lastClip;
}

void ClipRecorder::write (const float* l, const float* r, int n) noexcept
{
    const juce::SpinLock::ScopedTryLockType tl (writerLock);
    if (! tl.isLocked()) return;
    if (auto* w = active.load (std::memory_order_acquire))
    {
        const float* chans[2] = { l, r };
        if (w->write (chans, n)) samplesWritten.fetch_add (n, std::memory_order_relaxed);
        else overflowed = true;
    }
}

} // namespace visualhzr
