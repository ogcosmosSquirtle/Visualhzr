#pragma once
// How a window with see-through parts is given its new picture.
// (Only the system's functions here, so that the test can include it on its own.)
#include <windows.h>

namespace visualhzr
{

/** The new picture alone, when the window is where it was and as large as it was: told its place again, Windows looks anew for
    what is under the mouse, 60 times a second. */
inline BOOL updateLayer (HWND window, POINT at, SIZE size, HDC picture, POINT from, BLENDFUNCTION blend)
{
    // the size is asked for where it is a new one; the place is never ours to change here (windows are moved by SetWindowPos)
    (void) at;
    static thread_local struct { HWND window; SIZE size; } last[32] {};
    auto* mine = &last[0];
    for (auto& l : last) if (l.window == window) { mine = &l; break; } else if (l.window == nullptr || ! IsWindow (l.window)) mine = &l;
    const bool same = mine->window == window && mine->size.cx == size.cx && mine->size.cy == size.cy;
    const BOOL done = UpdateLayeredWindow (window, nullptr, nullptr, same ? nullptr : &size, picture, &from, 0, &blend, ULW_ALPHA);
    if (done) { mine->window = window; mine->size = size; }
    return done;
}

} // namespace visualhzr
