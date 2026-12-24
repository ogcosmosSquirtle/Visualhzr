#pragma once
// Pinned windows over every other program, without ever covering this program's own menus and hints.
// (Only the system's functions here, so that the test can include it on its own.)
#include <windows.h>

namespace visualhzr::ghost
{

/** Brings a pinned window back up when another program's window covers it (a video player or an overlay that
    made itself topmost later).  It used to be put on top blindly twice a second, and landed over the menu or the
    hint this very program had just opened: now it only moves when it is really covered, and whatever this program
    had above it (menus, hints, other pinned windows) comes up with it, in the same order. */
inline void keepAboveOtherPrograms (HWND window)
{
    if (window == nullptr || ! IsWindow (window)) return;
    RECT mine {};
    GetWindowRect (window, &mine);

    HWND ours[64] {};
    int numOurs = 0;
    bool covered = (GetWindowLongPtrW (window, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0;         // something took the pin away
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
        if (lstrcmpW (name, L"#32768") != 0 && lstrcmpW (name, L"tooltips_class32") != 0) covered = true;
    }
    if (! covered) return;

    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING;
    SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, flags);
    for (int i = 0; i < numOurs; ++i) SetWindowPos (ours[i], HWND_TOPMOST, 0, 0, 0, 0, flags);      // the lowest first
}

} // namespace visualhzr::ghost
