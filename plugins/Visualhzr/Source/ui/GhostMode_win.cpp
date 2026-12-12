#include "GhostMode.h"
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace visualhzr::ghost
{

static bool down (int vk)   { return (GetAsyncKeyState (vk) & 0x8000) != 0; }

bool isComboDown (const juce::KeyPress& k)
{
    if (! k.isValid()) return false;
    const auto m = k.getModifiers();
    if (m.isCtrlDown() != down (VK_CONTROL)) return false;
    if (m.isAltDown()  != down (VK_MENU))    return false;
    if (m.isShiftDown() != down (VK_SHIFT))  return false;
    auto code = k.getKeyCode() & 0xffff;                 // JUCE codes = virtual keys (letters upper case)
    if (code >= 'a' && code <= 'z') code -= 'a' - 'A';
    return down (code);
}

void setClickThrough (juce::Component& window, bool on)
{
    auto hwnd = (HWND) window.getWindowHandle();
    if (hwnd == nullptr) return;
    // a layered window with WS_EX_TRANSPARENT lets every click fall through to the window below
    const auto ex = GetWindowLongPtrW (hwnd, GWL_EXSTYLE);
    const auto want = on ? (ex | WS_EX_TRANSPARENT | WS_EX_LAYERED) : (ex & ~(LONG_PTR) WS_EX_TRANSPARENT);
    if (want != ex) SetWindowLongPtrW (hwnd, GWL_EXSTYLE, want);
}

void keepOnTop (juce::Component& window)
{
    if (auto hwnd = (HWND) window.getWindowHandle())
        SetWindowPos (hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
}

} // namespace visualhzr::ghost
