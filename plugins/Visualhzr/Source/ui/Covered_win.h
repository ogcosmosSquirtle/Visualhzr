#pragma once
// Whether anything of a window can be seen at all.
// (Only the system's functions here, so that the test can include it on its own.)
#include <windows.h>
#include <dwmapi.h>
#pragma comment (lib, "dwmapi.lib")

namespace visualhzr::ghost
{

/** True when the window is minimised, on another virtual desktop, or wholly behind other windows.  A window that may let
    through what is behind it (layered, or transparent to the mouse) covers nothing: better to paint once too often. */
inline bool nothingShows (HWND window)
{
    const HWND top = GetAncestor (window, GA_ROOT);
    if (top == nullptr || ! IsWindow (window)) return false;
    if (IsIconic (top)) return true;
    auto cloaked = [] (HWND w) { DWORD c = 0; return SUCCEEDED (DwmGetWindowAttribute (w, DWMWA_CLOAKED, &c, sizeof (c))) && c != 0; };
    if (cloaked (top)) return true;
    RECT mine {};
    if (! GetWindowRect (window, &mine) || IsRectEmpty (&mine)) return false;

    HRGN rest = CreateRectRgnIndirect (&mine);
    bool nothing = false;
    int steps = 0;
    for (HWND w = GetWindow (top, GW_HWNDPREV); w != nullptr && ! nothing && ++steps < 2000; w = GetWindow (w, GW_HWNDPREV))
    {
        if (! IsWindowVisible (w) || IsIconic (w)) continue;
        if ((GetWindowLongPtrW (w, GWL_EXSTYLE) & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) != 0) continue;
        RECT other {}, shared {};
        if (FAILED (DwmGetWindowAttribute (w, DWMWA_EXTENDED_FRAME_BOUNDS, &other, sizeof (other))) && ! GetWindowRect (w, &other)) continue;
        if (! IntersectRect (&shared, &mine, &other) || cloaked (w)) continue;
        HRGN its = CreateRectRgnIndirect (&other), shape = CreateRectRgn (0, 0, 0, 0);
        if (GetWindowRgn (w, shape) != ERROR)                   // (one that is not a rectangle)
        {
            RECT at {};
            GetWindowRect (w, &at);
            OffsetRgn (shape, at.left, at.top);
            CombineRgn (its, its, shape, RGN_AND);
        }
        nothing = CombineRgn (rest, rest, its, RGN_DIFF) == NULLREGION;
        DeleteObject (its);
        DeleteObject (shape);
    }
    DeleteObject (rest);
    return nothing;
}

} // namespace visualhzr::ghost
