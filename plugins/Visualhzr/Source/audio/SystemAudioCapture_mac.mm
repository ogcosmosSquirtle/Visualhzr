// macOS: "what you hear" through a Core Audio process tap (macOS 14.2 or later): no driver to install,
// no microphone, nothing played back.  A stereo tap of everything the computer plays is wrapped in a
// private aggregate device (with the current output device as its clock), and its input is read here.
// The first start asks for the "System Audio Recording" permission (Info.plist: NSAudioCaptureUsageDescription);
// while it is not granted the tap delivers silence.
//
// Compiled with ARC (see CMakeLists.txt).
#include "SystemAudioCapture.h"

#import <Foundation/Foundation.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreAudio/AudioHardwareTapping.h>
#import <CoreAudio/CATapDescription.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace visualhzr
{

namespace
{
    AudioObjectPropertyAddress addressOf (AudioObjectPropertySelector selector,
                                          AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal)
    {
        return { selector, scope, 0 /* main element */ };
    }

    AudioObjectID defaultOutputDevice()
    {
        AudioObjectID device = kAudioObjectUnknown;
        UInt32 size = sizeof (device);
        const auto a = addressOf (kAudioHardwarePropertyDefaultOutputDevice);
        if (AudioObjectGetPropertyData (kAudioObjectSystemObject, &a, 0, nullptr, &size, &device) != noErr)
            return kAudioObjectUnknown;
        return device;
    }

    NSString* stringProperty (AudioObjectID object, AudioObjectPropertySelector selector)
    {
        CFStringRef s = nullptr;
        UInt32 size = sizeof (s);
        const auto a = addressOf (selector);
        if (AudioObjectGetPropertyData (object, &a, 0, nullptr, &size, &s) != noErr || s == nullptr)
            return nil;
        return (__bridge_transfer NSString*) s;
    }

    std::string utf8 (NSString* s)
    {
        return s != nil ? std::string ([s UTF8String]) : std::string();
    }

    std::string errorText (const char* what, OSStatus e)
    {
        // Core Audio errors are mostly four-character codes ('who?', '!dev', ...)
        const auto u = (uint32_t) e;
        char code[5] = { (char) (u >> 24), (char) (u >> 16), (char) (u >> 8), (char) u, 0 };
        const bool printable = std::all_of (code, code + 4, [] (char c) { return c >= 32 && c < 127; });
        char buf[160];
        if (printable) std::snprintf (buf, sizeof (buf), "%s failed ('%s')", what, code);
        else           std::snprintf (buf, sizeof (buf), "%s failed (%d)", what, (int) e);
        return buf;
    }

    double nowSeconds()
    {
        using namespace std::chrono;
        return duration<double> (steady_clock::now().time_since_epoch()).count();
    }
}

//==============================================================================
struct SystemAudioCapture::Impl
{
    AudioCallback onAudio;
    FormatCallback onFormat;

    std::thread thread;
    std::atomic<bool> running { false };

    mutable std::mutex statusLock;
    std::string status { "Stopped" };
    std::string listening;                          // "Listening to: ..." of the running session

    // the session (capture thread; the IO block only reads what is set before it starts)
    AudioObjectID tapID = kAudioObjectUnknown, aggregateID = kAudioObjectUnknown;
    AudioDeviceIOProcID procID = nullptr;
    bool nonInterleaved = false;
    UInt32 channels = 2;
    std::vector<float> left, right;
    std::atomic<double> sessionStart { 0.0 };
    std::atomic<bool> heardSound { false };

    void setStatus (std::string s)
    {
        std::lock_guard<std::mutex> l (statusLock);
        status = std::move (s);
    }

    std::string getStatus() const
    {
        std::lock_guard<std::mutex> l (statusLock);
        if (! running.load() || listening.empty() || status != listening)
            return status;
        // a tap without the permission delivers pure digital silence: after a few seconds of it, say how to allow it
        if (! heardSound.load() && nowSeconds() - sessionStart.load() > 4.0)
            return listening + " - no sound yet. If something is playing, allow Visualhzr in System Settings > "
                               "Privacy & Security > Screen & System Audio Recording (System Audio Recording Only), "
                               "then restart Visualhzr";
        return listening;
    }

    void run()
    {
        while (running.load())
        {
            if (@available (macOS 14.2, *))
                session();      // returns when the output device changes, something fails or we stop
            else
            {
                setStatus ("System audio needs macOS 14.2 or later (on older systems use a loopback device such as BlackHole as the audio input)");
                break;
            }

            // retry after a short pause (device unplugged, permission changed, ...)
            for (int i = 0; i < 10 && running.load(); ++i)
                std::this_thread::sleep_for (std::chrono::milliseconds (50));
        }
        std::lock_guard<std::mutex> l (statusLock);
        if (status.rfind ("System audio needs", 0) != 0) status = "Stopped";
        listening.clear();
    }

    /** Called on Core Audio's IO thread: copies the tap's two channels out and hands them on. */
    void deliver (const AudioBufferList* in) noexcept
    {
        if (in == nullptr || in->mNumberBuffers == 0 || ! onAudio || left.empty()) return;

        // the tap's stream comes after any input streams of the output device (an audio interface has some)
        const UInt32 nb = in->mNumberBuffers;
        const float* l = nullptr;
        const float* r = nullptr;
        int frames = 0, stride = 1;
        if (nonInterleaved && channels >= 2 && nb >= 2)
        {
            const auto& bl = in->mBuffers[nb - 2];
            const auto& br = in->mBuffers[nb - 1];
            l = static_cast<const float*> (bl.mData);
            r = static_cast<const float*> (br.mData);
            frames = (int) (std::min (bl.mDataByteSize, br.mDataByteSize) / sizeof (float));
        }
        else
        {
            const auto& b = in->mBuffers[nb - 1];
            stride = (int) std::max<UInt32> (1, b.mNumberChannels);
            l = static_cast<const float*> (b.mData);
            r = stride > 1 ? l + 1 : l;
            frames = (int) (b.mDataByteSize / (sizeof (float) * (UInt32) stride));
        }
        if (l == nullptr || r == nullptr || frames <= 0) return;

        float peak = 0.0f;
        for (int done = 0; done < frames;)
        {
            const int n = std::min (frames - done, (int) left.size());
            for (int i = 0; i < n; ++i)
            {
                const float a = l[(size_t) (done + i) * (size_t) stride];
                const float b = r[(size_t) (done + i) * (size_t) stride];
                left[(size_t) i] = a;
                right[(size_t) i] = b;
                peak = std::max (peak, std::max (std::abs (a), std::abs (b)));
            }
            onAudio (left.data(), right.data(), n);
            done += n;
        }
        if (peak > 1.0e-7f) heardSound.store (true);
    }

    API_AVAILABLE (macos (14.2)) void session()
    {
        CATapDescription* description = nil;
        auto cleanup = [&]
        {
            if (aggregateID != kAudioObjectUnknown && procID != nullptr)
            {
                AudioDeviceStop (aggregateID, procID);
                AudioDeviceDestroyIOProcID (aggregateID, procID);
            }
            procID = nullptr;
            if (aggregateID != kAudioObjectUnknown) AudioHardwareDestroyAggregateDevice (aggregateID);
            aggregateID = kAudioObjectUnknown;
            if (tapID != kAudioObjectUnknown) AudioHardwareDestroyProcessTap (tapID);
            tapID = kAudioObjectUnknown;
            description = nil;
            std::lock_guard<std::mutex> l (statusLock);
            listening.clear();
        };

        const AudioObjectID output = defaultOutputDevice();
        if (output == kAudioObjectUnknown) { setStatus ("No output device: nothing to capture"); return; }
        NSString* outputUID = stringProperty (output, kAudioDevicePropertyDeviceUID);
        NSString* outputName = stringProperty (output, kAudioObjectPropertyName);
        if (outputUID == nil) { setStatus ("Reading the output device failed"); return; }

        // a stereo mix of everything every app plays (Visualhzr itself plays nothing)
        description = [[CATapDescription alloc] initStereoGlobalTapButExcludeProcesses: @[]];
        description.name = @"Visualhzr";
        description.UUID = [NSUUID UUID];
        description.muteBehavior = CATapUnmuted;
        OSStatus e = AudioHardwareCreateProcessTap (description, &tapID);
        if (e != noErr || tapID == kAudioObjectUnknown)
        {
            tapID = kAudioObjectUnknown;
            setStatus (errorText ("Creating the system audio tap", e));
            cleanup();
            return;
        }

        AudioStreamBasicDescription format {};
        UInt32 size = sizeof (format);
        const auto formatAddress = addressOf (kAudioTapPropertyFormat);
        e = AudioObjectGetPropertyData (tapID, &formatAddress, 0, nullptr, &size, &format);
        if (e != noErr) { setStatus (errorText ("Reading the tap format", e)); cleanup(); return; }
        if (format.mFormatID != kAudioFormatLinearPCM || (format.mFormatFlags & kAudioFormatFlagIsFloat) == 0
             || format.mBitsPerChannel != 32 || format.mChannelsPerFrame == 0)
        {
            setStatus ("Unsupported tap format");
            cleanup();
            return;
        }
        nonInterleaved = (format.mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0;
        channels = format.mChannelsPerFrame;

        // a private aggregate device: the output device for the clock, the tap as its input
        NSDictionary* aggregate = @{
            @kAudioAggregateDeviceNameKey:          @"Visualhzr system audio",
            @kAudioAggregateDeviceUIDKey:           [[NSUUID UUID] UUIDString],
            @kAudioAggregateDeviceMainSubDeviceKey: outputUID,
            @kAudioAggregateDeviceIsPrivateKey:     @YES,
            @kAudioAggregateDeviceIsStackedKey:     @NO,
            @kAudioAggregateDeviceTapAutoStartKey:  @YES,
            @kAudioAggregateDeviceSubDeviceListKey: @[ @{ @kAudioSubDeviceUIDKey: outputUID } ],
            @kAudioAggregateDeviceTapListKey:       @[ @{ @kAudioSubTapDriftCompensationKey: @YES,
                                                          @kAudioSubTapUIDKey: [description.UUID UUIDString] } ],
        };
        e = AudioHardwareCreateAggregateDevice ((__bridge CFDictionaryRef) aggregate, &aggregateID);
        if (e != noErr || aggregateID == kAudioObjectUnknown)
        {
            aggregateID = kAudioObjectUnknown;
            setStatus (errorText ("Creating the capture device", e));
            cleanup();
            return;
        }

        Float64 rate = 0.0;
        size = sizeof (rate);
        const auto rateAddress = addressOf (kAudioDevicePropertyNominalSampleRate);
        if (AudioObjectGetPropertyData (aggregateID, &rateAddress, 0, nullptr, &size, &rate) != noErr || rate <= 0.0)
            rate = format.mSampleRate;
        if (rate <= 0.0) rate = 48000.0;

        left.assign (8192, 0.0f);
        right.assign (8192, 0.0f);
        if (onFormat) onFormat (rate);

        Impl* self = this;
        e = AudioDeviceCreateIOProcIDWithBlock (&procID, aggregateID, nullptr,
                ^(const AudioTimeStamp*, const AudioBufferList* input, const AudioTimeStamp*, AudioBufferList*, const AudioTimeStamp*)
                {
                    self->deliver (input);
                });
        if (e != noErr || procID == nullptr)
        {
            procID = nullptr;
            setStatus (errorText ("Opening the capture device", e));
            cleanup();
            return;
        }

        heardSound.store (false);
        sessionStart.store (nowSeconds());
        e = AudioDeviceStart (aggregateID, procID);
        if (e != noErr) { setStatus (errorText ("Starting the capture", e)); cleanup(); return; }

        {
            char rateText[32];
            std::snprintf (rateText, sizeof (rateText), "%.1f kHz", rate / 1000.0);
            const auto name = outputName != nil ? utf8 (outputName) : std::string ("output device");
            std::lock_guard<std::mutex> l (statusLock);
            listening = "Listening to: everything played on " + name + " (" + rateText + ")";
            status = listening;
        }

        // follow the default output device (headphones plugged in, AirPods, an interface...)
        while (running.load())
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (250));
            if (defaultOutputDevice() != output) break;
        }
        cleanup();
    }
};

//==============================================================================
SystemAudioCapture::SystemAudioCapture (AudioCallback a, FormatCallback f) : impl (std::make_unique<Impl>())
{
    impl->onAudio = std::move (a);
    impl->onFormat = std::move (f);
}

SystemAudioCapture::~SystemAudioCapture()   { stop(); }

bool SystemAudioCapture::isSupported()
{
    if (@available (macOS 14.2, *)) return true;
    return false;
}

bool SystemAudioCapture::isRunning() const  { return impl->running.load(); }

void SystemAudioCapture::start()
{
    if (impl->running.exchange (true)) return;
    impl->setStatus ("Starting...");
    impl->thread = std::thread ([this] { impl->run(); });
}

void SystemAudioCapture::stop()
{
    impl->running.store (false);
    if (impl->thread.joinable()) impl->thread.join();
}

std::string SystemAudioCapture::getStatus() const
{
    return impl->getStatus();
}

} // namespace visualhzr
