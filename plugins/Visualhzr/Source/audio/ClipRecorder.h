#pragma once

#include <suite_core/suite_core.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace visualhzr
{

/**
    Records what Visualhzr is listening to (DAW track, system audio or input)
    into a 24-bit WAV clip, ready to be dragged into the DAW.

    write() is called from the audio / capture thread: it never blocks (a
    try-lock + lock-free FIFO), the disk work happens on a background thread.
*/
class ClipRecorder
{
public:
    ClipRecorder();
    ~ClipRecorder();

    /** Message thread. */
    bool start (double sampleRate, const juce::String& sourceName);
    juce::File stop();
    bool isRecording() const noexcept            { return active.load() != nullptr; }
    double getSeconds() const noexcept           { return (double) samplesWritten.load() / juce::jmax (1.0, rate); }
    double getSampleRate() const noexcept        { return rate; }

    /** Audio / capture thread. */
    void write (const float* l, const float* r, int n) noexcept;

    static juce::File getFolder();

    /** The most recent finished clip (empty if none / deleted). */
    juce::File lastClip;
    double lastClipSeconds = 0.0;
    const void* lastClipOwner = nullptr;   // the control that recorded it shows the clip chip

    std::function<void()> onStateChanged;  // message thread, for UI refresh

private:
    juce::TimeSliceThread diskThread { "Visualhzr clip writer" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::SpinLock writerLock;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> active { nullptr };
    std::atomic<juce::int64> samplesWritten { 0 };
    std::atomic<bool> overflowed { false };
    double rate = 48000.0;
    juce::File current;
};

} // namespace visualhzr
