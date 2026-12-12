#include "GhostMode.h"

namespace visualhzr::ghost
{

bool isComboDown (const juce::KeyPress& k)
{
    if (! k.isValid()) return false;
    const auto now = juce::ModifierKeys::getCurrentModifiersRealtime();
    const auto m = k.getModifiers();
    if (m.isCtrlDown() != now.isCtrlDown() || m.isAltDown() != now.isAltDown() || m.isShiftDown() != now.isShiftDown()) return false;
    return juce::KeyPress::isKeyCurrentlyDown (k.getKeyCode());
}

void setClickThrough (juce::Component& window, bool on)
{
    auto* peer = window.getPeer();
    if (peer == nullptr) return;
    const auto flags = peer->getStyleFlags();
    const auto want = on ? (flags | juce::ComponentPeer::windowIgnoresMouseClicks)
                         : (flags & ~juce::ComponentPeer::windowIgnoresMouseClicks);
    if (want == flags) return;
    const bool onTop = window.isAlwaysOnTop();
    window.removeFromDesktop();
    window.addToDesktop (want);
    window.setAlwaysOnTop (onTop);
    window.setVisible (true);
}

void keepOnTop (juce::Component&) {}      // the window manager keeps always-on-top windows on top

} // namespace visualhzr::ghost
