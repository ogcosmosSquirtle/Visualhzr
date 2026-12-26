// Programs hide the mouse pointer while one types; it comes back when the mouse moves.  Windows also sends such a "move" when
// it thinks that another window may have come under the pointer.  A window of ours that is painted 60 times a second must not
// set that off, or the pointer blinks with every key, whatever program one types in.
//
// Our windows are in a process of their own (`--ours`), as in real life.  First it is shown that the test can see a pointer
// that comes back at all; where it cannot, nothing is claimed.
#include <windows.h>
#include <dwmapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include "../../plugins/Visualhzr/Source/ui/TopMost_win.h"
#pragma comment (lib, "user32.lib")
#pragma comment (lib, "gdi32.lib")
#pragma comment (lib, "dwmapi.lib")

namespace
{
int moves = 0, cursors = 0;
constexpr UINT ask = WM_APP + 7;
LRESULT CALLBACK proc (HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_MOUSEMOVE) ++moves;
    if (m == WM_SETCURSOR) ++cursors;
    if (m == ask) { const auto all = moves * 1000 + cursors; moves = cursors = 0; return all; }
    wchar_t name[32] {};
    if (m == WM_SETCURSOR && GetClassNameW (w, name, 31) && name[7] == L'L') return TRUE;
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
    int w = 0, h = 0, turn = 0, count = 0;
    DWORD* bits = nullptr;
    bool solid = false;
    Layer (int x, int y, int width, int height, BYTE alpha, DWORD extra, bool layered, const wchar_t* kind) : w (width), h (height)
    {
        window = CreateWindowExW ((layered ? WS_EX_LAYERED : 0) | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | extra, kind, L"layer", WS_POPUP, x, y, w, h, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof (BITMAPINFOHEADER); info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* memory = nullptr;
        dc = CreateCompatibleDC (nullptr);
        bitmap = CreateDIBSection (dc, &info, DIB_RGB_COLORS, &memory, nullptr, 0);
        SelectObject (dc, bitmap);
        auto* p = bits = static_cast<DWORD*> (memory);
        solid = alpha == 255;
        for (int i = 0; i < w * h; ++i) p[i] = alpha == 0 ? 0u : (DWORD) alpha << 24 | 0x202020u;
        ShowWindow (window, SW_SHOWNOACTIVATE);
    }
    ~Layer() { DestroyWindow (window); DeleteDC (dc); DeleteObject (bitmap); }
    void paint (int how)
    {
        if (solid && how < 6) for (int i = 0; i < w * h; ++i) bits[i] = (++count / (w * h)) % 40 < 20 ? 0xff2060a0u : 0xffa06020u;
        RECT r {};
        GetWindowRect (window, &r);
        POINT at { r.left, r.top }, from {};
        SIZE size { w, h };
        BLENDFUNCTION blend { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (how == 1) UpdateLayeredWindow (window, nullptr, &at, &size, dc, &from, 0, &blend, ULW_ALPHA);           // as JUCE does
        if (how == 2) UpdateLayeredWindow (window, nullptr, nullptr, &size, dc, &from, 0, &blend, ULW_ALPHA);
        if (how == 3) UpdateLayeredWindow (window, nullptr, nullptr, nullptr, dc, &from, 0, &blend, ULW_ALPHA);
        if (how == 4) { SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
        if (how == 5)
        {
            // (as JUCE is mended to do it in CMakeLists.txt)
            const auto shown = reinterpret_cast<HANDLE> (((size_t) size.cx << 20) + (size_t) size.cy + 1);
            const bool same = GetPropW (window, L"VisualhzrShown") == shown;
            if (UpdateLayeredWindow (window, nullptr, nullptr, same ? nullptr : &size, dc, &from, 0, &blend, ULW_ALPHA)) { if (! same) SetPropW (window, L"VisualhzrShown", shown); }
        }
        if (how == 6) { SetWindowPos (window, nullptr, r.left + (++turn & 1), r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }
        if (how == 7) { UpdateLayeredWindow (window, nullptr, &at, &size, dc, &from, 0, &blend, ULW_ALPHA); SetCursor (LoadCursorW (nullptr, MAKEINTRESOURCEW (32512))); }
        if (how == 8) ShowWindow (window, ++turn & 1 ? SW_HIDE : SW_SHOWNOACTIVATE);
        if (how == 9) SetLayeredWindowAttributes (window, 0, (BYTE) (200 + (++turn & 1)), LWA_ALPHA);
    }
};

std::map<std::string, int> events;
void CALLBACK happened (HWINEVENTHOOK, DWORD event, HWND w, LONG object, LONG, DWORD, DWORD)
{
    if (object != OBJID_WINDOW || w == nullptr) return;
    char kind[64] {}, title[64] {};
    GetClassNameA (w, kind, 63); GetWindowTextA (w, title, 63);
    const char* what = event == EVENT_OBJECT_SHOW ? "shown" : event == EVENT_OBJECT_HIDE ? "hidden" : event == EVENT_OBJECT_REORDER ? "order" : event == EVENT_OBJECT_LOCATIONCHANGE ? "place" : event == EVENT_OBJECT_CREATE ? "made" : event == EVENT_OBJECT_DESTROY ? "gone" : nullptr;
    if (what != nullptr) ++events[std::string (what) + "  " + title + "  (" + kind + ")"];
}
/** For so long: how many of the looks found the pointer on the screen, and what the text field was told. */
struct Seen { int shown = 0, looks = 0; };
HWND unseen = nullptr;
void unseenOnTop()
{
    if (unseen == nullptr) return;
    HWND above = GetWindow (unseen, GW_HWNDPREV);
    for (int k = 0; above != nullptr && k < 200; ++k, above = GetWindow (above, GW_HWNDPREV))
    {
        wchar_t title[16] {};
        if (GetWindowTextW (above, title, 15) && lstrcmpW (title, L"layer") == 0) { SetWindowPos (unseen, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); return; }
    }
}
Seen wait (DWORD ms)
{
    Seen s;
    for (const auto start = GetTickCount(); GetTickCount() - start < ms;) { pump(); unseenOnTop(); Sleep (4); ++s.looks; if (showing()) ++s.shown; }
    return s;
}
void press (WORD k)
{
    INPUT key[2] {};
    key[0].type = key[1].type = INPUT_KEYBOARD;
    key[0].ki.wVk = key[1].ki.wVk = k; key[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput (2, key, sizeof (INPUT));
}

/** `PointerTest --with <command line>`: the real program beside a text field, for ten seconds. */
int with (const char* command)
{
    const auto module = GetModuleHandleW (nullptr);
    std::string line (command);
    STARTUPINFOA start {}; start.cb = sizeof (start);
    PROCESS_INFORMATION program {};
    if (! CreateProcessA (nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &program)) { std::printf ("cannot start %s\n", command); return 1; }
    for (const auto from = GetTickCount(); GetTickCount() - from < 12000;) { pump(); Sleep (10); }
    // a free place for the text field: none of its windows there
    struct All { DWORD id; RECT r[64]; int n; } theirs { program.dwProcessId, {}, 0 };
    EnumWindows ([] (HWND w, LPARAM p) -> BOOL { auto& t = *(All*) p; DWORD id = 0; GetWindowThreadProcessId (w, &id); if (id == t.id && IsWindowVisible (w) && t.n < 64) { GetWindowRect (w, &t.r[t.n]); char name[64] {}; GetWindowTextA (w, name, 63); std::printf ("its window: %s  %ld %ld %ld %ld\n", name, t.r[t.n].left, t.r[t.n].top, t.r[t.n].right, t.r[t.n].bottom); ++t.n; } return TRUE; }, (LPARAM) &theirs);
    POINT at { -1, -1 };
    for (int y = GetSystemMetrics (SM_CYSCREEN) - 110; y >= 0 && at.x < 0; y -= 20)
        for (int x = GetSystemMetrics (SM_CXSCREEN) - 170; x >= 0 && at.x < 0; x -= 20)
        {
            RECT spot { x, y, x + 160, y + 60 }, shared {};
            bool free = true;
            for (int k = 0; k < theirs.n; ++k) if (IntersectRect (&shared, &spot, &theirs.r[k])) free = false;
            if (free) at = { x, y };
        }
    int answer = 0;
    if (at.x < 0) std::printf ("NOT CHECKED: no free place on this screen\n");
    else
    {
        HWND app = CreateWindowExW (WS_EX_TOPMOST, L"PointerTest", L"another program", WS_POPUP | WS_VISIBLE, at.x, at.y, 160, 60, nullptr, nullptr, module, nullptr);
        HWND text = CreateWindowExW (0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 160, 60, app, nullptr, module, nullptr);
        editWas = (WNDPROC) SetWindowLongPtrW (text, GWLP_WNDPROC, (LONG_PTR) editProc);
        SetCursorPos (at.x + 80, at.y + 30);
        press (VK_MENU); SetForegroundWindow (app); SetFocus (text); wait (500);
        auto hook = SetWinEventHook (EVENT_OBJECT_CREATE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, happened, program.dwProcessId, 0, WINEVENT_OUTOFCONTEXT);
        moves = 0;
        wait (10000);
        const int m = moves;
        UnhookWinEvent (hook);
        int shown = 0, looks = 0;
        for (int i = 0; i < 20; ++i) { press ('A'); wait (12); const auto seen = wait (300); shown += seen.shown; looks += seen.looks; }
        std::printf ("the text field at %ld %ld: told of %d moves in 10 s with the mouse at rest; after a key the pointer is there %d %% of the time\n", at.x, at.y, m, shown * 100 / looks);
        for (auto& e : events) std::printf ("   %5d x  %s\n", e.second, e.first.c_str());
        int says = 0;
        for (auto& e : events) says += e.second;
        answer = m > 3 || says > 60 ? 1 : 0;
        std::printf ("%s\n", answer == 0 ? "PROGRAM LEAVES THE POINTER ALONE" : "PROGRAM MAKES THE POINTER BLINK, OR TELLS EVERYBODY FOR NOTHING");
    }
    std::fflush (stdout);
    TerminateProcess (program.hProcess, 0);
    return answer;
}

/** The process with our windows: paints until it is ended. */
int ours (char** a)
{
    // (kinds of window: with the arrow as its class's pointer; without one, as JUCE's; one that leaves the pointer alone)
    const int how = std::atoi (a[6]) % 100, kind = std::atoi (a[6]) / 100;
    if (how == 12)
    {
        // three pinned windows as in the program: each looks twice a second whether another program covers it
        HWND three[3];
        for (int k = 0; k < 3; ++k) three[k] = CreateWindowExW (WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"PointerTest", L"layer", WS_POPUP | WS_VISIBLE, 820, 200 + 90 * k, 150, 80, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        for (int turn = 0;; ++turn) { if (turn % 10 == 0) visualhzr::ghost::keepAboveOtherPrograms (three[turn / 10 % 3]); pump(); Sleep (14); }
    }
    Layer layer (std::atoi (a[0]), std::atoi (a[1]), std::atoi (a[2]), std::atoi (a[3]), (BYTE) std::atoi (a[4]), (DWORD) std::atoi (a[5]), how != 11, kind == 0 ? L"PointerTest" : kind == 1 ? L"PointerNone" : L"PointerLeft");
    if (how != 9 && how != 11) layer.paint (1);
    for (;;) { layer.paint (how); pump(); Sleep (14); }
}
}

int main (int argc, char** argv)
{
    WNDCLASSW c {};
    c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW (nullptr); c.lpszClassName = L"PointerTest"; c.hCursor = LoadCursorW (nullptr, MAKEINTRESOURCEW (32512));
    c.hbrBackground = (HBRUSH) (COLOR_WINDOW + 1);
    RegisterClassW (&c);
    c.hCursor = nullptr;
    c.lpszClassName = L"PointerNone"; RegisterClassW (&c);
    c.lpszClassName = L"PointerLeft"; RegisterClassW (&c);
    if (argc == 9 && std::strcmp (argv[1], "--ours") == 0) return ours (argv + 2);

    if (argc == 3 && std::strcmp (argv[1], "--with") == 0)
    {
        MOUSEKEYS k {}; k.cbSize = sizeof (k); SystemParametersInfoW (SPI_GETMOUSEKEYS, sizeof (k), &k, 0); k.dwFlags |= MKF_AVAILABLE | MKF_MOUSEKEYSON; k.iMaxSpeed = 40; k.iTimeToMaxSpeed = 3000;
        SystemParametersInfoW (SPI_SETMOUSEKEYS, sizeof (k), &k, 0);
        SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) TRUE, 0);
        return with (argv[2]);
    }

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
        { "elsewhere, painted",                         820, 300, 180, 120, 255, 0, 1, false },
        { "elsewhere, painted as we do now",            820, 300, 180, 120, 255, 0, 5, false },
        { "clear edge under the pointer, painted",      380, 330, 180, 120, 0,   0, 1, false },
        { "see-through under the pointer, painted",     380, 330, 180, 120, 90,  WS_EX_TRANSPARENT, 1, false },
        { "ordinary window under it, never painted",    380, 330, 180, 120, 255, 0, 11, false },
        { "solid under it, never painted",              380, 330, 180, 120, 255, 0, 10, false },
        { "solid under it, painted",                    380, 330, 180, 120, 255, 0, 1, false },
        { "no class pointer, never painted",            380, 330, 180, 120, 255, 0, 110, false },
        { "no class pointer, painted",                  380, 330, 180, 120, 255, 0, 101, false },
        { "no class pointer, painted, pointer set",     380, 330, 180, 120, 255, 0, 107, false },
        { "leaves the pointer alone, never painted",    380, 330, 180, 120, 255, 0, 210, false },
        { "leaves the pointer alone, painted",          380, 330, 180, 120, 255, 0, 201, false },
        { "three pinned, nothing over them",            0,   0,   10,  10,  255, 0, 12, false },
        { "three pinned, an unseen window over them",   1,   0,   10,  10,  255, 0, 12, false },
    };
    char self[MAX_PATH] {};
    GetModuleFileNameA (nullptr, self, MAX_PATH);
    std::printf ("\n%-44s %7s %8s %14s   %s   %s\n", "", "moves", "cursors", "back after a key", "ours was told", "hidden at .. ms, back at .. ms, said to all, picture seen to change");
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
        if (k.how == 12 && k.x == 1)
        {
            unseen = CreateWindowExW (WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"PointerTest", L"unseen", WS_POPUP, 0, 0, 1000, 700, nullptr, nullptr, c.hInstance, nullptr);
            BOOL yes = TRUE;
            const auto hr = DwmSetWindowAttribute (unseen, 13 /* DWMWA_CLOAK */, &yes, sizeof (yes));
            ShowWindow (unseen, SW_SHOWNOACTIVATE);
            DWORD cloaked = 0;
            DwmGetWindowAttribute (unseen, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof (cloaked));
            if (FAILED (hr) || cloaked == 0) std::printf ("(the unseen window could not be made: %lx, %lu)\n", hr, cloaked);
        }
        front(); nudge();
        moves = cursors = 0;
        events.clear();
        auto hook = k.how != 0 ? SetWinEventHook (EVENT_OBJECT_CREATE, EVENT_OBJECT_LOCATIONCHANGE, nullptr, happened, child.dwProcessId, 0, WINEVENT_OUTOFCONTEXT) : nullptr;
        int one = 0, two = 0;
        HDC screen = GetDC (nullptr);
        for (int look = 0; look < 30; ++look) { wait (30); const auto c1 = GetPixel (screen, k.x + 90, k.y + 60); if (c1 == RGB (0x20, 0x60, 0xa0)) ++one; if (c1 == RGB (0xa0, 0x60, 0x20)) ++two; }
        ReleaseDC (nullptr, screen);
        if (hook != nullptr) UnhookWinEvent (hook);
        int says = 0;
        for (auto& e : events) says += e.second;
        const int m = moves, s = cursors;
        // what our own window is told, and one key followed closely
        const HWND mine = child.hProcess != nullptr ? FindWindowW (nullptr, L"layer") : nullptr;
        auto told = [&] { DWORD_PTR n = 0; if (mine != nullptr) SendMessageTimeoutW (mine, ask, 0, 0, SMTO_ABORTIFHUNG, 200, &n); return (int) n; };
        told();
        double gone = -1.0, again = -1.0;
        {
            LARGE_INTEGER f {}, from {}, at {};
            QueryPerformanceFrequency (&f); QueryPerformanceCounter (&from);
            press ('A');
            for (double ms = 0.0; ms < 150.0;)
            {
                pump();
                const bool there = showing();
                QueryPerformanceCounter (&at);
                ms = (double) (at.QuadPart - from.QuadPart) * 1000.0 / (double) f.QuadPart;
                if (! there && gone < 0.0) gone = ms;
                if (there && gone >= 0.0 && again < 0.0) again = ms;
            }
        }
        const int heard = told();
        int shown = 0, looks = 0;
        for (int i = 0; i < 5; ++i) { press ('A'); wait (12); const auto seen = wait (200); shown += seen.shown; looks += seen.looks; }
        const int back = shown * 100 / (looks > 0 ? looks : 1);
        const bool good = k.how == 5 && (says > 3 || one == 0 || two == 0) ? false : k.control ? m > 5 : (m <= 2 && (! able || k.x == 380 || back <= 5));         // (over a solid window it is never hidden at all)
        ok = ok && good;
        std::printf ("%-44s %7d %8d %12d %%   %3d m %3d c   %6.1f  %6.1f   %4d   %s   %s\n", k.name, m, s, back, heard / 1000, heard % 1000, gone, again, says, one > 0 && two > 0 ? "yes" : "no ", good ? "ok" : "WRONG");
        std::fflush (stdout);
        if (child.hProcess != nullptr) { TerminateProcess (child.hProcess, 0); WaitForSingleObject (child.hProcess, 1000); CloseHandle (child.hProcess); CloseHandle (child.hThread); wait (60); }
    }
    SystemParametersInfoW (SPI_SETMOUSEVANISH, 0, (void*) (INT_PTR) vanish, 0);
    SystemParametersInfoW (SPI_SETMOUSEKEYS, sizeof (keysWere), (void*) &keysWere, 0);
    std::printf ("%s\n", ok ? "POINTER TEST PASSED" : "POINTER TEST FAILED");
    std::fflush (stdout);
    return ok ? 0 : 1;
}
