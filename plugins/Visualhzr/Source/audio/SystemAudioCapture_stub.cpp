// Platforms without system-audio capture (yet): macOS, Linux.
#include "SystemAudioCapture.h"

namespace visualhzr
{

struct SystemAudioCapture::Impl {};

SystemAudioCapture::SystemAudioCapture (AudioCallback, FormatCallback) : impl (std::make_unique<Impl>()) {}
SystemAudioCapture::~SystemAudioCapture() = default;

bool SystemAudioCapture::isSupported()           { return false; }
void SystemAudioCapture::start()                 {}
void SystemAudioCapture::stop()                  {}
bool SystemAudioCapture::isRunning() const       { return false; }
std::string SystemAudioCapture::getStatus() const
{
   #if defined (__APPLE__)
    return "System audio capture is not available on macOS yet (use a virtual device such as BlackHole as input)";
   #else
    return "System audio capture is not available on this platform yet (use a monitor/loopback input device)";
   #endif
}

} // namespace visualhzr
