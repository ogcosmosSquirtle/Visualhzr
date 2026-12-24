#pragma once

#include <functional>

namespace visualhzr::mic
{

/** The system's permission to hear the microphone.  macOS asks the user once (Info.plist holds the text);
    until it is granted the microphone delivers silence.  Elsewhere there is nothing to ask. */
enum class Access { granted, denied, undetermined };

#if defined (__APPLE__)
Access access();
/** Asks (the system shows its dialog the first time) and answers later, on any thread. */
void request (std::function<void (bool granted)> done);
#else
inline Access access()                                 { return Access::granted; }
inline void request (std::function<void (bool)> done)  { if (done) done (true); }
#endif

} // namespace visualhzr::mic
