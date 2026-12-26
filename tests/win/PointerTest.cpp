// Programs hide the mouse pointer while one types; it comes back when the mouse moves.  Windows also sends such a "move" when
// it thinks that another window may have come under the pointer.  A window of ours that is painted 60 times a second must not
// set that off, or the pointer blinks with every key, whatever program one types in.
//
//   PointerTest            our way of painting; exit code 1 if the pointer comes back by itself
//   PointerTest --all      a table: what each way of painting does (to find the cause)
#include <windows.h>
#include <cstdio>
#include <cstring>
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
bool showing() { CURSORINFO c {}; c.cbSize = sizeof (c); return GetCursorInfo (&c) && (c.flags & CURSOR_SHOWING) != 0 && c.hCursor != nullptr; }

struct Layer
{
    HWND window = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    int w = 0, h = 0;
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
    }
};

/** One key typed into an edit field, the pointer resting: for how long it is hidden, of the next 400 ms. */
int hiddenAfterKey (Layer* layer, int how)
{
    INPUT key[2] {};
    key[0].type = key[1].type = INPUT_KEYBOARD;
    key[0].ki.wVk = key[1].ki.wVk = 'A'; key[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput (2, key, sizeof (INPUT));
    const auto start = GetTickCount();
    int hidden = 0, all = 0;
    while (GetTickCount() - start < 400)
    {
        if (layer != nullptr) layer->paint (how);
        pump();
        Sleep (14);
        pump();
        ++all;
        if (! showing()) ++hidden;
    }
    return hidden * 400 / (all > 0 ? all : 1);
}
}

int main (int argc, char** argv)
{
    const bool table = argc > 1 && std::strcmp (argv[1], "--all") == 0;
    WNDCLASSW c {};
    c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = L"PointerTest"; c.hCursor = LoadCursorW (nullptr, MAKEINTRESOURCEW (32512));
    c.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
    RegisterClassW (&c);
    BOOL vanish = FALSE;
    SystemParametersInfoW (SPI_GETMOUSEVANISH, 0, &vanish, 0);
    SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) TRUE, 0);

    // "another program": a window with a text field that has the focus, the pointer resting on it
    HWND app = CreateWindowExW (WS_EX_TOPMOST, L"PointerTest", L"another program", WS_POPUP | WS_VISIBLE, 200, 200, 600, 400, nullptr, nullptr, c.hInstance, nullptr);
    HWND text = CreateWindowExW (0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 600, 400, app, nullptr, c.hInstance, nullptr);
    editWas = (WNDPROC) SetWindowLongPtrW (text, GWLP_WNDPROC, (LONG_PTR) editProc);
    SetForegroundWindow (app); SetFocus (text);
    SetCursorPos (400, 350);
    for (int i = 0; i < 30; ++i) { pump(); Sleep (10); }

    struct Case { const char* name; int x, y, w, h; BYTE alpha; DWORD extra; int how; };
    const Case all[] = {
        { "no window of ours",                          0,   0,   0,   0,   0,   0, 0 },
        { "elsewhere, as JUCE paints",                  820, 300, 180, 120, 255, 0, 1 },
        { "elsewhere, without its place",               820, 300, 180, 120, 255, 0, 2 },
        { "elsewhere, without place and size",          820, 300, 180, 120, 255, 0, 3 },
        { "elsewhere, put on top again and again",      820, 300, 180, 120, 255, 0, 4 },
        { "elsewhere, our way",                         820, 300, 180, 120, 255, 0, 5 },
        { "clear edge under the pointer, as JUCE",      380, 330, 180, 120, 0,   0, 1 },
        { "clear edge under the pointer, our way",      380, 330, 180, 120, 0,   0, 5 },
        { "see-through under the pointer, as JUCE",     380, 330, 180, 120, 90,  WS_EX_TRANSPARENT, 1 },
        { "see-through under the pointer, our way",     380, 330, 180, 120, 90,  WS_EX_TRANSPARENT, 5 },
        { "solid under the pointer, as JUCE",           380, 330, 180, 120, 255, 0, 1 },
        { "solid under the pointer, our way",           380, 330, 180, 120, 255, 0, 5 },
    };
    std::printf ("%-44s %8s %8s %18s\n", "for one second / after a key", "moves", "cursors", "hidden (of 400 ms)");
    bool ok = true;
    int usual = 0;
    for (auto& k : all)
    {
        if (! table && k.how != 0 && k.how != 5) continue;
        Layer* layer = k.how != 0 ? new Layer (k.x, k.y, k.w, k.h, k.alpha, k.extra) : nullptr;
        if (layer != nullptr) for (int i = 0; i < 10; ++i) { layer->paint (1); pump(); Sleep (14); }
        SetForegroundWindow (app); SetFocus (text);
        for (int i = 0; i < 20; ++i) { pump(); Sleep (10); }
        moves = cursors = 0;
        const auto start = GetTickCount();
        while (GetTickCount() - start < 1000) { if (layer != nullptr) layer->paint (k.how); pump(); Sleep (14); pump(); }
        const int m = moves, s = cursors, hidden = hiddenAfterKey (layer, k.how);
        if (k.how == 0) usual = hidden;
        const bool good = k.how != 5 || (m <= 2 && hidden >= usual - 60);
        ok = ok && good;
        std::printf ("%-44s %8d %8d %18d  %s\n", k.name, m, s, hidden, k.how == 5 ? (good ? "ok" : "WRONG") : "");
        delete layer;
        mouse_event (MOUSEEVENTF_MOVE, 1, 0, 0, 0); pump(); Sleep (30); SetCursorPos (400, 350); pump(); Sleep (30); pump();
    }
    if (usual == 0) std::printf ("(this computer does not hide the pointer: only the moves were looked at)\n");
    SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) vanish, 0);
    std::printf ("%s\n", ok ? "POINTER TEST PASSED" : "POINTER TEST FAILED");
    std::fflush (stdout);
    return ok ? 0 : 1;
}
