#pragma once
// Pinned windows over every other program, without ever covering this program's own menus and hints.
// (Only the system's functions here, so that the test can include it on its own.)
#include <windows.h>
#include <dwmapi.h>
#pragma comment (lib, "dwmapi.lib")

namespace visualhzr::ghost
{

/** For the diagnostics: how often pinned windows had to be put back on top since the start, and what had covered them last. */
struct PutBack { int times = 0; wchar_t by[64] {}, title[64] {}; };
inline PutBack& putBack()      { static PutBack p; return p; }

/** Brings a pinned window back up when another program's window covers it (a video player or an overlay that
    made itself topmost later).  It used to be put on top blindly twice a second, and landed over the menu or the
    hint this very program had just opened: now it only moves when it is really covered, and whatever this program
    had above it (menus, hints, other pinned windows) comes up with it, in the same order.

    Every change of the order makes Windows look again for what is under the mouse, and the pointer, which programs hide
    while one types, comes back: it blinked with every key.  So nothing is moved because of a window that nobody can see
    (Windows keeps such ones open, over everything, for typing), and never again and again because of the same one. */
inline void keepAboveOtherPrograms (HWND window)
{
    if (window == nullptr || ! IsWindow (window)) return;

    // the windows that came back over ours, or never went below: how often, and until when they are left alone
    struct Rival { HWND window; int times; ULONGLONG since, until; };
    static Rival rivals[16] {};
    const auto now = GetTickCount64();
    auto rivalOf = [now] (HWND w) -> Rival&
    {
        Rival* oldest = &rivals[0];
        for (auto& x : rivals) { if (x.window == w) return x; if (x.since < oldest->since) oldest = &x; }
        *oldest = { w, 0, now, 0 };
        return *oldest;
    };
    auto cannotBeSeen = [] (HWND w)
    {
        // hidden by the system itself, or an overlay that lets the mouse through (it only draws over what is there)
        DWORD cloaked = 0;
        if (SUCCEEDED (DwmGetWindowAttribute (w, DWMWA_CLOAKED, &cloaked, sizeof (cloaked))) && cloaked != 0) return true;
        const auto style = GetWindowLongPtrW (w, GWL_EXSTYLE);
        return (style & WS_EX_TRANSPARENT) != 0 && (style & WS_EX_LAYERED) != 0;
    };
    RECT mine {};
    GetWindowRect (window, &mine);

    HWND ours[64] {};
    int numOurs = 0;
    bool covered = (GetWindowLongPtrW (window, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0;         // something took the pin away
    HWND by = nullptr;
    int steps = 0;
    for (HWND w = GetWindow (window, GW_HWNDPREV); w != nullptr && ++steps < 2000; w = GetWindow (w, GW_HWNDPREV))
    {
        if (! IsWindowVisible (w)) continue;
        DWORD process = 0;
        GetWindowThreadProcessId (w, &process);
        if (process == GetCurrentProcessId())
        {
            if (numOurs < 64 && (GetWindowLongPtrW (w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) ours[numOurs++] = w;
            continue;
        }
        RECT other {}, shared {};
        if (covered || ! GetWindowRect (w, &other) || ! IntersectRect (&shared, &mine, &other)) continue;
        // the menus and hints of other programs come and go: they may pass over
        wchar_t name[32] {};
        GetClassNameW (w, name, 31);
        if (lstrcmpW (name, L"#32768") != 0 && lstrcmpW (name, L"tooltips_class32") != 0
             && ! cannotBeSeen (w) && now >= rivalOf (w).until) { covered = true; by = w; }
    }
    if (! covered) return;

    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
    SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, flags);
    for (int i = 0; i < numOurs; ++i) SetWindowPos (ours[i], HWND_TOPMOST, 0, 0, 0, 0, flags);      // the lowest first
    ++putBack().times;
    if (by == nullptr) return;
    GetClassNameW (by, putBack().by, 63);
    GetWindowTextW (by, putBack().title, 63);

    // one that stays above whatever we do (some of the system's own do) is left alone from now on; one that puts itself back
    // again and again (another program's pin) is only passed now and then, or both would fight for ever
    auto& rival = rivalOf (by);
    if (now - rival.since > 60000) { rival.times = 0; rival.since = now; }
    bool stays = false;
    steps = 0;
    for (HWND w = GetWindow (window, GW_HWNDPREV); w != nullptr && ! stays && ++steps < 2000; w = GetWindow (w, GW_HWNDPREV)) stays = w == by;
    if (stays) rival.until = now + 3600000;
    else if (++rival.times >= 4) { rival.until = now + 30000; rival.times = 0; rival.since = now; }
}

} // namespace visualhzr::ghost
