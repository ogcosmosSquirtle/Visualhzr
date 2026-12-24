// macOS: asks for the microphone permission by name instead of waiting for the first sound of it
// (compiled with ARC, see CMakeLists.txt)
#include "MicPermission.h"

#import <AVFoundation/AVFoundation.h>

#include <memory>
#include <utility>

namespace visualhzr::mic
{

Access access()
{
    switch ([AVCaptureDevice authorizationStatusForMediaType: AVMediaTypeAudio])
    {
        case AVAuthorizationStatusAuthorized:     return Access::granted;
        case AVAuthorizationStatusNotDetermined:  return Access::undetermined;
        case AVAuthorizationStatusDenied:
        case AVAuthorizationStatusRestricted:     return Access::denied;
    }
    return Access::denied;
}

void request (std::function<void (bool)> done)
{
    auto callback = std::make_shared<std::function<void (bool)>> (std::move (done));
    [AVCaptureDevice requestAccessForMediaType: AVMediaTypeAudio
                             completionHandler: ^(BOOL granted) { if (*callback) (*callback) (granted == YES); }];
}

} // namespace visualhzr::mic
