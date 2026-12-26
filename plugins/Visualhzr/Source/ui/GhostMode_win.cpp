#include "GhostMode.h"
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include "TopMost_win.h"
#include "Covered_win.h"

namespace visualhzr::ghost
{

//==============================================================================
/*  The shortcut is registered with Windows, which then tells us when it is pressed: this program never looks at the
    keyboard.  Only one program can have a shortcut, though, and there may be several of ours (a DAW, the program on its own):
    the one that has it passes the word on to the others, each of which has an invisible window for it. */
struct HotKey::Impl : private juce::Timer
{
    explicit Impl (HotKey& o) : owner (o)
    {
        WNDCLASSW c {};
        c.lpfnWndProc = proc;
        c.hInstance = module();
        c.lpszClassName = name();
        RegisterClassW (&c);
        window = CreateWindowExW (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, name(), L"Visualhzr shortcut", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, module(), nullptr);
        SetWindowLongPtrW (window, GWLP_USERDATA, (LONG_PTR) this);
    }
    ~Impl() override
    {
        stopTimer();
        if (window == nullptr) return;
        release();
        SetWindowLongPtrW (window, GWLP_USERDATA, 0);
        DestroyWindow (window);
        UnregisterClassW (name(), module());
    }

    void set (const juce::KeyPress& k)
    {
        release();
        key = k;
        claim();
    }

    void claim()
    {
        const auto m = key.getModifiers();
        mine = window != nullptr && key.isValid()
            && RegisterHotKey (window, 1, (m.isCtrlDown() ? MOD_CONTROL : 0u) | (m.isAltDown() ? MOD_ALT : 0u) | (m.isShiftDown() ? MOD_SHIFT : 0u) | MOD_NOREPEAT, virtualKey (key.getKeyCode())) != FALSE;
        // another one has it: it may go, and then the shortcut is free
        if (mine || ! key.isValid()) stopTimer(); else startTimer (3000);
    }

    /** JUCE names the keys that write something by what they write, and only the others by Windows' own number. */
    static UINT virtualKey (int code)
    {
        if ((code & 0x10000) != 0) return (UINT) (code & 0xffff);
        const auto k = VkKeyScanW ((WCHAR) code);
        return (k & 0xff) != 0xff ? (UINT) (k & 0xff) : (UINT) code;
    }
    void release()              { if (mine) UnregisterHotKey (window, 1); mine = false; }
    void timerCallback() override   { claim(); }

    /** Taken by a program that is none of ours. */
    bool taken() const
    {
        if (mine || ! key.isValid()) return false;
        for (HWND w = FindWindowExW (nullptr, nullptr, name(), nullptr); w != nullptr; w = FindWindowExW (nullptr, w, name(), nullptr))
            if (w != window) return false;
        return true;
    }

    static const wchar_t* name()    { return L"VisualhzrShortcut"; }
    static HINSTANCE module()       { return (HINSTANCE) juce::Process::getCurrentModuleInstanceHandle(); }
    static UINT word()              { static const UINT w = RegisterWindowMessageW (L"Visualhzr.SeeThrough"); return w; }

    static LRESULT CALLBACK proc (HWND w, UINT message, WPARAM a, LPARAM b)
    {
        if (auto* me = reinterpret_cast<Impl*> (GetWindowLongPtrW (w, GWLP_USERDATA)))
        {
            if (message == WM_HOTKEY)
            {
                const WPARAM on = me->owner.isOn != nullptr && me->owner.isOn() ? 0 : 1;
                for (HWND other = FindWindowExW (nullptr, nullptr, name(), nullptr); other != nullptr; other = FindWindowExW (nullptr, other, name(), nullptr))
                    PostMessageW (other, word(), on, 0);
                return 0;
            }
            if (message == word()) { if (me->owner.onChange != nullptr) me->owner.onChange (a != 0); return 0; }
        }
        return DefWindowProcW (w, message, a, b);
    }

    HotKey& owner;
    HWND window = nullptr;
    juce::KeyPress key;
    bool mine = false;
};

HotKey::HotKey() : impl (std::make_unique<Impl> (*this)) {}
HotKey::~HotKey() = default;
void HotKey::set (const juce::KeyPress& k)      { impl->set (k); }
bool HotKey::isTaken() const                    { return impl->taken(); }

//==============================================================================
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
    keepAboveOtherPrograms ((HWND) window.getWindowHandle());
}

juce::String keptOnTop()
{
    const auto& p = putBack();
    return "put back " + juce::String (p.times) + " times" + (p.by[0] != 0 ? ", last because of \"" + juce::String (p.by) + "\" (" + juce::String (p.title) + ")" : juce::String());
}

bool nothingShows (juce::Component& window)
{
    return nothingShows ((HWND) window.getWindowHandle());
}

} // namespace visualhzr::ghost
