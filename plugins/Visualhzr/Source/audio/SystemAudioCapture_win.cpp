// Windows: WASAPI loopback capture of the default output device ("what you hear").
// No microphone is opened and nothing is played back.
#include "SystemAudioCapture.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#if defined (_MSC_VER)
 #pragma comment (lib, "ole32.lib")
#endif

namespace visualhzr
{

namespace
{
    // GUIDs/keys defined locally so no extra import library or INITGUID games are needed
    const CLSID kCLSID_MMDeviceEnumerator = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
    const IID   kIID_IMMDeviceEnumerator  = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };
    const IID   kIID_IAudioClient         = { 0x1CB9AD4C, 0xDBFA, 0x4C32, { 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2 } };
    const IID   kIID_IAudioCaptureClient  = { 0xC8ADBD64, 0xE71E, 0x48A0, { 0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17 } };
    const GUID  kSubtypeFloat             = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
    const GUID  kSubtypePcm               = { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
    const PROPERTYKEY kFriendlyName       = { { 0xA45C254E, 0xDF1C, 0x4EFD, { 0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0 } }, 14 };

    template <typename T> void release (T*& p)   { if (p != nullptr) { p->Release(); p = nullptr; } }

    std::string toUtf8 (const wchar_t* w)
    {
        if (w == nullptr) return {};
        const int len = WideCharToMultiByte (CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        if (len <= 1) return {};
        std::string s ((size_t) len - 1, '\0');
        WideCharToMultiByte (CP_UTF8, 0, w, -1, s.data(), len, nullptr, nullptr);
        return s;
    }

    std::string hresultText (const char* what, HRESULT hr)
    {
        char buf[96];
        std::snprintf (buf, sizeof (buf), "%s failed (0x%08lX)", what, (unsigned long) hr);
        return buf;
    }

    enum class SampleKind { float32, int16, int24, int32, unsupported };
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

    void setStatus (std::string s)
    {
        std::lock_guard<std::mutex> l (statusLock);
        status = std::move (s);
    }

    void run()
    {
        const HRESULT co = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);

        while (running.load())
        {
            session();   // returns when the device changes, fails or we stop

            // retry after a short pause (device unplugged, exclusive-mode app, ...)
            for (int i = 0; i < 10 && running.load(); ++i)
                std::this_thread::sleep_for (std::chrono::milliseconds (50));
        }

        if (SUCCEEDED (co)) CoUninitialize();
        setStatus ("Stopped");
    }

    static std::wstring defaultDeviceId (IMMDeviceEnumerator* e)
    {
        IMMDevice* d = nullptr;
        std::wstring id;
        if (SUCCEEDED (e->GetDefaultAudioEndpoint (eRender, eConsole, &d)) && d != nullptr)
        {
            LPWSTR raw = nullptr;
            if (SUCCEEDED (d->GetId (&raw)) && raw != nullptr) { id = raw; CoTaskMemFree (raw); }
            d->Release();
        }
        return id;
    }

    void session()
    {
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;
        WAVEFORMATEX* fmt = nullptr;

        auto cleanup = [&]
        {
            if (client != nullptr) client->Stop();
            release (capture);
            release (client);
            release (device);
            release (enumerator);
            if (fmt != nullptr) { CoTaskMemFree (fmt); fmt = nullptr; }
        };

        HRESULT hr = CoCreateInstance (kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL, kIID_IMMDeviceEnumerator, (void**) &enumerator);
        if (FAILED (hr)) { setStatus (hresultText ("Audio device list", hr)); cleanup(); return; }

        hr = enumerator->GetDefaultAudioEndpoint (eRender, eConsole, &device);
        if (FAILED (hr) || device == nullptr) { setStatus ("No output device: nothing to capture"); cleanup(); return; }

        std::wstring deviceId;
        {
            LPWSTR raw = nullptr;
            if (SUCCEEDED (device->GetId (&raw)) && raw != nullptr) { deviceId = raw; CoTaskMemFree (raw); }
        }

        std::string name = "default output";
        {
            IPropertyStore* props = nullptr;
            if (SUCCEEDED (device->OpenPropertyStore (STGM_READ, &props)) && props != nullptr)
            {
                PROPVARIANT v;
                PropVariantInit (&v);
                if (SUCCEEDED (props->GetValue (kFriendlyName, &v)) && v.vt == VT_LPWSTR)
                    name = toUtf8 (v.pwszVal);
                PropVariantClear (&v);
                props->Release();
            }
        }

        hr = device->Activate (kIID_IAudioClient, CLSCTX_ALL, nullptr, (void**) &client);
        if (FAILED (hr)) { setStatus (hresultText ("Opening output device", hr)); cleanup(); return; }

        hr = client->GetMixFormat (&fmt);
        if (FAILED (hr) || fmt == nullptr) { setStatus (hresultText ("Reading device format", hr)); cleanup(); return; }

        // sample format of the shared-mode mix (normally 32-bit float)
        SampleKind kind = SampleKind::unsupported;
        GUID sub = {};
        bool isExt = fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22;
        if (isExt) sub = reinterpret_cast<WAVEFORMATEXTENSIBLE*> (fmt)->SubFormat;
        const bool isFloat = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT || (isExt && IsEqualGUID (sub, kSubtypeFloat));
        const bool isPcm   = fmt->wFormatTag == WAVE_FORMAT_PCM        || (isExt && IsEqualGUID (sub, kSubtypePcm));
        if (isFloat && fmt->wBitsPerSample == 32) kind = SampleKind::float32;
        else if (isPcm && fmt->wBitsPerSample == 16) kind = SampleKind::int16;
        else if (isPcm && fmt->wBitsPerSample == 24) kind = SampleKind::int24;
        else if (isPcm && fmt->wBitsPerSample == 32) kind = SampleKind::int32;
        if (kind == SampleKind::unsupported) { setStatus ("Unsupported device format"); cleanup(); return; }

        const int channels = std::max<int> (1, fmt->nChannels);
        const int bytesPerSample = fmt->wBitsPerSample / 8;
        const int frameBytes = fmt->nBlockAlign;
        const double rate = (double) fmt->nSamplesPerSec;

        // Room for one second of sound. This is not a delay (every packet is read as soon as it arrives):
        // it only means that nothing is lost when a busy computer wakes this thread late.
        const REFERENCE_TIME bufferDuration = 10000000;
        hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, bufferDuration, 0, fmt, nullptr);
        if (FAILED (hr)) { setStatus (hresultText ("Starting loopback capture", hr)); cleanup(); return; }

        hr = client->GetService (kIID_IAudioCaptureClient, (void**) &capture);
        if (FAILED (hr)) { setStatus (hresultText ("Loopback service", hr)); cleanup(); return; }

        if (onFormat) onFormat (rate);

        hr = client->Start();
        if (FAILED (hr)) { setStatus (hresultText ("Starting capture", hr)); cleanup(); return; }

        {
            char rateText[32];
            std::snprintf (rateText, sizeof (rateText), "%.1f kHz", rate / 1000.0);
            setStatus ("Listening to: " + name + " (" + rateText + ")");
        }

        constexpr int chunk = 1024;
        std::vector<float> left (chunk), right (chunk);
        auto lastData = std::chrono::steady_clock::now();
        auto lastDeviceCheck = lastData;

        auto emitSilence = [&] (int frames)
        {
            std::fill (left.begin(), left.end(), 0.0f);
            std::fill (right.begin(), right.end(), 0.0f);
            while (frames > 0)
            {
                const int n = std::min (frames, chunk);
                if (onAudio) onAudio (left.data(), right.data(), n);
                frames -= n;
            }
        };

        while (running.load())
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (5));

            UINT32 packet = 0;
            hr = capture->GetNextPacketSize (&packet);
            if (FAILED (hr)) { setStatus (hresultText ("Capture (device changed?)", hr)); break; }

            const auto now = std::chrono::steady_clock::now();

            if (packet == 0)
            {
                // Windows sends nothing while nothing plays: keep the meters' clock running
                const auto idleMs = std::chrono::duration<double, std::milli> (now - lastData).count();
                if (idleMs >= 30.0)
                {
                    emitSilence ((int) (rate * std::min (idleMs, 100.0) / 1000.0));
                    lastData = now;
                }
            }

            while (packet > 0 && running.load())
            {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                hr = capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr);
                if (FAILED (hr)) break;

                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;

                for (UINT32 done = 0; done < frames;)
                {
                    const int n = (int) std::min<UINT32> ((UINT32) chunk, frames - done);
                    if (silent)
                    {
                        std::fill (left.begin(), left.begin() + n, 0.0f);
                        std::fill (right.begin(), right.begin() + n, 0.0f);
                    }
                    else
                    {
                        const BYTE* base = data + (size_t) done * (size_t) frameBytes;
                        auto sampleAt = [&] (int frame, int ch) -> float
                        {
                            const BYTE* p = base + (size_t) frame * (size_t) frameBytes + (size_t) ch * (size_t) bytesPerSample;
                            switch (kind)
                            {
                                case SampleKind::float32: { float f; std::memcpy (&f, p, 4); return f; }
                                case SampleKind::int16:   { int16_t v; std::memcpy (&v, p, 2); return (float) v / 32768.0f; }
                                case SampleKind::int24:   { const int32_t v = (int32_t) ((uint32_t) p[0] << 8 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 24) >> 8;
                                                            return (float) v / 8388608.0f; }
                                case SampleKind::int32:   { int32_t v; std::memcpy (&v, p, 4); return (float) ((double) v / 2147483648.0); }
                                case SampleKind::unsupported: break;
                            }
                            return 0.0f;
                        };
                        for (int i = 0; i < n; ++i)
                        {
                            left[(size_t) i]  = sampleAt (i, 0);
                            right[(size_t) i] = sampleAt (i, channels > 1 ? 1 : 0);   // front L/R of any layout
                        }
                    }
                    if (onAudio) onAudio (left.data(), right.data(), n);
                    done += (UINT32) n;
                }

                capture->ReleaseBuffer (frames);
                lastData = now;

                hr = capture->GetNextPacketSize (&packet);
                if (FAILED (hr)) break;
            }
            if (FAILED (hr)) { setStatus (hresultText ("Capture (device changed?)", hr)); break; }

            // follow the default output device when the user switches it in Windows
            if (std::chrono::duration<double> (now - lastDeviceCheck).count() > 1.0)
            {
                lastDeviceCheck = now;
                if (defaultDeviceId (enumerator) != deviceId) break;
            }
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

bool SystemAudioCapture::isSupported()      { return true; }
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
    std::lock_guard<std::mutex> l (impl->statusLock);
    return impl->status;
}

} // namespace visualhzr
