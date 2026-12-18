#pragma once

#include <functional>
#include <memory>
#include <string>

namespace visualhzr
{

/**
    Captures what the computer is playing ("what you hear") without any
    microphone and without playing anything back.

    Windows: WASAPI loopback on the default output device; follows the default
    device when it changes.  macOS 14.2+: a Core Audio process tap of every app
    (asks for the "System Audio Recording" permission once); follows the default
    output device too.  Linux / older macOS: not supported (isSupported() false).

    Plain C++ (no JUCE) so the Windows part can be compile-checked anywhere.
    Callbacks run on the capture thread.
*/
class SystemAudioCapture
{
public:
    /** Interleaved-free stereo blocks: left, right, number of frames. */
    using AudioCallback  = std::function<void (const float*, const float*, int)>;
    /** Called (on the capture thread) before the first block of every new device/format. */
    using FormatCallback = std::function<void (double sampleRate)>;

    SystemAudioCapture (AudioCallback onAudio, FormatCallback onFormat);
    ~SystemAudioCapture();

    static bool isSupported();

    void start();
    void stop();
    bool isRunning() const;

    /** Human-readable state: device name + rate, or the last error. Thread-safe. */
    std::string getStatus() const;

    struct Impl;

private:
    std::unique_ptr<Impl> impl;
};

} // namespace visualhzr
