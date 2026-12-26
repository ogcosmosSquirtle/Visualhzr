#include "GhostMode.h"
#if JUCE_MAC
 #include <objc/message.h>
 #include <objc/runtime.h>
#endif

namespace visualhzr::ghost
{

/*  Here the shortcut is looked for: is it held right now, whichever program has the focus? */
struct HotKey::Impl : juce::Timer
{
    explicit Impl (HotKey& o) : owner (o)   {}
    ~Impl() override                        { stopTimer(); }

    void timerCallback() override
    {
        const auto now = juce::ModifierKeys::getCurrentModifiersRealtime();
        const auto m = key.getModifiers();
        const bool down = key.isValid() && m.isCtrlDown() == now.isCtrlDown() && m.isAltDown() == now.isAltDown() && m.isShiftDown() == now.isShiftDown()
                       && juce::KeyPress::isKeyCurrentlyDown (key.getKeyCode());
        if (down && ! wasDown && owner.onChange != nullptr) owner.onChange (! (owner.isOn != nullptr && owner.isOn()));
        wasDown = down;
    }

    HotKey& owner;
    juce::KeyPress key;
    bool wasDown = false;
};

HotKey::HotKey() : impl (std::make_unique<Impl> (*this)) {}
HotKey::~HotKey() = default;
void HotKey::set (const juce::KeyPress& k)      { impl->key = k; if (k.isValid()) impl->startTimerHz (25); else impl->stopTimer(); }
bool HotKey::isTaken() const                    { return false; }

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

juce::String keptOnTop()            { return "by the system"; }
void keepOnTop (juce::Component&) {}      // the window manager keeps always-on-top windows on top

bool nothingShows (juce::Component& window)
{
    auto* peer = window.getPeer();
    if (peer == nullptr) return false;
    if (peer->isMinimised()) return true;
   #if JUCE_MAC
    // macOS knows whether any of a window can be seen ([NSWindow occlusionState] & NSWindowOcclusionStateVisible)
    if (auto view = (id) peer->getNativeHandle())
        if (auto its = ((id (*) (id, SEL)) objc_msgSend) (view, sel_registerName ("window")))
            return (((unsigned long (*) (id, SEL)) objc_msgSend) (its, sel_registerName ("occlusionState")) & 2ul) == 0;
   #endif
    return false;
}

} // namespace visualhzr::ghost
