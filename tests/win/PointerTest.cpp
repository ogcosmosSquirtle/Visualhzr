// Programs hide the mouse pointer while one types; it comes back when the mouse moves.  Windows also sends such a "move" when
// it thinks that another window may have come under the pointer.  A window of ours that is painted 60 times a second must not
// set that off, or the pointer blinks with every key, whatever program one types in.
//
// Our windows are in a process of their own (`--ours`), as in real life.  First it is shown that the test can see a pointer
// that comes back at all; where it cannot, nothing is claimed.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../../plugins/Visualhzr/Source/ui/LayeredPaint_win.h"

namespace
{
int moves = 0, cursors = 0;
LRESULT CALLBACK proc (HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_MOUSEMOVE) ++moves;
    if (m == WM_SETCURSOR) ++cursors;
    return DefWindowProcW (w, m, a, b);
}
WNDPROC editWas = nullptr;
LRESULT CALLBACK editProc (HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_MOUSEMOVE) ++moves;
    if (m == WM_SETCURSOR) ++cursors;
    return CallWindowProcW (editWas, w, m, a, b);
}
void pump()    { MSG m; while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); } }
DWORD pointer() { CURSORINFO c {}; c.cbSize = sizeof (c); return GetCursorInfo (&c) ? c.flags | (c.hCursor != nullptr ? 0x100u : 0u) : 0x8000u; }
bool showing()  { return pointer() == (0x100u | CURSOR_SHOWING); }

struct Layer
{
    HWND window = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    int w = 0, h = 0, turn = 0;
    Layer (int x, int y, int width, int height, BYTE alpha, DWORD extra) : w (width), h (height)
    {
        window = CreateWindowExW (WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | extra, L"PointerTest", L"layer", WS_POPUP, x, y, w, h, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER); info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        dc = CreateCompatibleDC (nullptr);
        bitmap = CreateDIBSection (dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        SelectObject (dc, bitmap);
        auto* p = static_cast<DWORD*> (bits);
        for (int i = 0; i < w * h; ++i) p[i] = alpha == 0 ? 0u : (DWORD) alpha << 24 | 0x202020u;
        ShowWindow (window, SW_SHOWNOACTIVATE);
    }
    ~Layer() { DestroyWindow (window); DeleteDC (dc); DeleteObject (bitmap); }
    void paint (int how)
    {
        RECT r {};
        GetWindowRect (window, &r);
        POINT at { r.left, r.top }, from {};
        SIZE size { w, h };
        BLENDFUNCTION blend { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (how == 1) UpdateLayeredWindow (window, nullptr, &at, &size, dc, &from, 0, &blend, ULW_ALPHA);           // as JUCE does
        if (how == 2) UpdateLayeredWindow (window, nullptr, nullptr, &size, dc, &from, 0, &blend, ULW_ALPHA);
        if (how == 3) UpdateLayeredWindow (window, nullptr, nullptr, nullptr, dc, &from, 0, &blend, ULW_ALPHA);
        if (how == 4) { SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
        if (how == 5) visualhzr::updateLayer (window, at, size, dc, from, blend);
        if (how == 6) { SetWindowPos (window, nullptr, r.left + (++turn & 1), r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }
        if (how == 7) { UpdateLayeredWindow (window, nullptr, &at, &size, dc, &from, 0, &blend, ULW_ALPHA); SetCursor (LoadCursorW (nullptr, MAKEINTRESOURCEW (32512))); }
        if (how == 8) ShowWindow (window, ++turn & 1 ? SW_HIDE : SW_SHOWNOACTIVATE);
        if (how == 9) SetLayeredWindowAttributes (window, 0, (BYTE) (200 + (++turn & 1)), LWA_ALPHA);
    }
};

/** For so long: how many of the looks found the pointer on the screen, and what the text field was told. */
struct Seen { int shown = 0, looks = 0; };
Seen wait (DWORD ms)
{
    Seen s;
    for (const auto start = GetTickCount(); GetTickCount() - start < ms;) { pump(); Sleep (4); ++s.looks; if (showing()) ++s.shown; }
    return s;
}
void press (WORD k)
{
    INPUT key[2] {};
    key[0].type = key[1].type = INPUT_KEYBOARD;
    key[0].ki.wVk = key[1].ki.wVk = k; key[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput (2, key, sizeof (INPUT));
}

/** The process with our windows: paints until it is ended. */
int ours (char** a)
{
    Layer layer (std::atoi (a[0]), std::atoi (a[1]), std::atoi (a[2]), std::atoi (a[3]), (BYTE) std::atoi (a[4]), (DWORD) std::atoi (a[5]));
    const int how = std::atoi (a[6]);
    if (how != 9) layer.paint (1);
    for (;;) { layer.paint (how); pump(); Sleep (14); }
}
}

int main (int argc, char** argv)
{
    WNDCLASSW c {};
    c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = L"PointerTest"; c.hCursor = LoadCursorW (nullptr, MAKEINTRESOURCEW (32512));
    c.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
    RegisterClassW (&c);
    if (argc == 9 && std::strcmp (argv[1], "--ours") == 0) return ours (argv + 2);

    std::printf ("a mouse is there: %d, buttons %d, the pointer: %lx\n", GetSystemMetrics (SM_MOUSEPRESENT), GetSystemMetrics (SM_CMOUSEBUTTONS), pointer());
    // a computer without a mouse shows no pointer; with the mouse driven by the keyboard's number block it does
    MOUSEKEYS keys {};
    keys.cbSize = sizeof (keys);
    SystemParametersInfoW (SPI_GETMOUSEKEYS, sizeof (keys), &keys, 0);
    const auto keysWere = keys;
    keys.dwFlags |= MKF_AVAILABLE | MKF_MOUSEKEYSON;
    keys.iMaxSpeed = 40; keys.iTimeToMaxSpeed = 3000;
    if (! showing()) SystemParametersInfoW (SPI_SETMOUSEKEYS, sizeof (keys), &keys, 0);
    BOOL vanish = FALSE;
    SystemParametersInfoW (SPI_GETMOUSEVANISH, 0, &vanish, 0);
    SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) TRUE, 0);

    HWND app = CreateWindowExW (0, L"PointerTest", L"another program", WS_POPUP | WS_VISIBLE, 200, 200, 600, 400, nullptr, nullptr, c.hInstance, nullptr);
    HWND text = CreateWindowExW (0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 600, 400, app, nullptr, c.hInstance, nullptr);
    editWas = (WNDPROC) SetWindowLongPtrW (text, GWLP_WNDPROC, (LONG_PTR) editProc);
    auto front = [&] { press (VK_MENU); SetForegroundWindow (app); SetFocus (text); wait (60); };
    auto nudge = [] { mouse_event (MOUSEEVENTF_MOVE, 3, 0, 0, 0); wait (40); mouse_event (MOUSEEVENTF_MOVE, (DWORD) -3, 0, 0, 0); wait (80); };
    SetCursorPos (400, 350);
    front(); nudge();
    std::printf ("after a move of the mouse: the pointer %lx, moves told %d; in front: %d\n", pointer(), moves, GetForegroundWindow() == app);
    const bool canShow = showing();
    press ('A'); wait (60);
    const bool canHide = ! showing();
    nudge();
    const bool comesBack = showing();
    std::printf ("shown %d, hidden by a key %d, back after a move %d%s\n", canShow, canHide, comesBack, canShow && canHide && comesBack ? "" : "   -> THIS COMPUTER CANNOT TELL: only the moves count");
    const bool able = canShow && canHide && comesBack;

    struct Case { const char* name; int x, y, w, h, alpha; DWORD extra; int how; bool control; };
    const Case all[] = {
        { "no window of ours",                          0,   0,   0,   0,   0,   0, 0, false },
        { "CONTROL elsewhere, shown and hidden",        820, 300, 180, 120, 255, 0, 8, true },
        { "CONTROL elsewhere, moved to and fro",        820, 300, 180, 120, 255, 0, 6, true },
        { "elsewhere, as JUCE paints",                  820, 300, 180, 120, 255, 0, 1, false },
        { "elsewhere, without its place",               820, 300, 180, 120, 255, 0, 2, false },
        { "elsewhere, without place and size",          820, 300, 180, 120, 255, 0, 3, false },
        { "elsewhere, put on top again and again",      820, 300, 180, 120, 255, 0, 4, false },
        { "elsewhere, another transparency",            820, 300, 180, 120, 255, 0, 9, false },
        { "elsewhere, our way",                         820, 300, 180, 120, 255, 0, 5, false },
        { "clear edge under the pointer, as JUCE",      380, 330, 180, 120, 0,   0, 1, false },
        { "clear edge under the pointer, our way",      380, 330, 180, 120, 0,   0, 5, false },
        { "see-through under the pointer, as JUCE",     380, 330, 180, 120, 90,  WS_EX_TRANSPARENT, 1, false },
        { "see-through under the pointer, our way",     380, 330, 180, 120, 90,  WS_EX_TRANSPARENT, 5, false },
        { "solid under the pointer, as JUCE",           380, 330, 180, 120, 255, 0, 1, false },
        { "solid under the pointer, pointer set too",   380, 330, 180, 120, 255, 0, 7, false },
        { "solid under the pointer, our way",           380, 330, 180, 120, 255, 0, 5, false },
    };
    char self[MAX_PATH] {};
    GetModuleFileNameA (nullptr, self, MAX_PATH);
    std::printf ("\n%-44s %7s %8s %14s\n", "", "moves", "cursors", "back after a key");
    bool ok = true;
    for (auto& k : all)
    {
        PROCESS_INFORMATION child {};
        if (k.how != 0)
        {
            char line[MAX_PATH + 100];
            std::snprintf (line, sizeof (line), "\"%s\" --ours %d %d %d %d %d %lu %d", self, k.x, k.y, k.w, k.h, k.alpha, k.extra, k.how);
            STARTUPINFOA start {};
            start.cb = sizeof (start);
            CreateProcessA (nullptr, line, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &child);
            wait (500);
        }
        front(); nudge();
        moves = cursors = 0;
        wait (900);
        const int m = moves, s = cursors;
        int shown = 0, looks = 0;
        for (int i = 0; i < 5; ++i) { press ('A'); wait (12); const auto seen = wait (200); shown += seen.shown; looks += seen.looks; }
        const int back = shown * 100 / (looks > 0 ? looks : 1);
        const bool good = k.how != 5 || (m <= 2 && (! able || back <= 5));
        ok = ok && good;
        std::printf ("%-44s %7d %8d %12d %%  %s\n", k.name, m, s, back, k.how == 5 ? (good ? "ok" : "WRONG") : "");
        std::fflush (stdout);
        if (child.hProcess != nullptr) { TerminateProcess (child.hProcess, 0); WaitForSingleObject (child.hProcess, 1000); CloseHandle (child.hProcess); CloseHandle (child.hThread); wait (60); }
    }
    SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) vanish, 0);
    SystemParametersInfoW (SPI_SETMOUSEKEYS, sizeof (keysWere), (void*) &keysWere, 0);
    std::printf ("%s\n", ok ? "POINTER TEST PASSED" : "POINTER TEST FAILED");
    std::fflush (stdout);
    return ok ? 0 : 1;
}
