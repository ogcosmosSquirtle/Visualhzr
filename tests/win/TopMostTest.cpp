// The order of the pinned windows on the screen, with real windows (Windows only): a pinned window comes back over
// another program's, and never covers this program's own menu; and whether anything of a window can be seen.  The "other program" is this one started again.
#include "../../plugins/Visualhzr/Source/ui/TopMost_win.h"
#include "../../plugins/Visualhzr/Source/ui/Covered_win.h"
#include <cstdio>
#include <initializer_list>
#include <cstring>

static HWND make (const wchar_t* title, int x, int y, int w, int h)
{
    auto window = CreateWindowExW (WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", title, WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
    SetWindowPos (window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return window;
}

static void pump (int ms)
{
    for (const auto end = GetTickCount() + (DWORD) ms; GetTickCount() < end; Sleep (5))
        for (MSG m; PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW (&m);
}

static bool isAbove (HWND a, HWND b)
{
    for (HWND w = GetWindow (b, GW_HWNDPREV); w != nullptr; w = GetWindow (w, GW_HWNDPREV)) if (w == a) return true;
    return false;
}

static int failures = 0;
static void expect (const char* what, bool ok) { std::printf ("%-70s %s\n", what, ok ? "ok" : "FAILED"); if (! ok) ++failures; }

int main (int argc, char** argv)
{
    if (argc > 1 && std::strcmp (argv[1], "--other") == 0)
    {
        make (L"visualhzr-test-other", 120, 120, 300, 200);
        pump (8000);
        return 0;
    }
    auto keep = [] (HWND w)
    {
       #ifdef BEFORE_THE_FIX
        SetWindowPos (w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING);
       #else
        visualhzr::ghost::keepAboveOtherPrograms (w);
       #endif
    };
    auto left = make (L"left", 100, 100, 200, 150), right = make (L"right", 300, 100, 200, 150);
    auto menu = make (L"menu", 150, 150, 220, 260);
    pump (50);
    for (int i = 0; i < 6; ++i) { keep (left); keep (right); }
    expect ("the menu stays over the pinned windows", isAbove (menu, left) && isAbove (menu, right));

    wchar_t path[MAX_PATH] {}, command[MAX_PATH + 32] {};
    GetModuleFileNameW (nullptr, path, MAX_PATH);
    wsprintfW (command, L"\"%s\" --other", path);
    STARTUPINFOW si {}; si.cb = sizeof (si);
    PROCESS_INFORMATION pi {};
    if (! CreateProcessW (nullptr, command, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf ("the second program did not start\n"); return 1; }
    HWND other = nullptr;
    for (int i = 0; i < 100 && other == nullptr; ++i) { pump (50); other = FindWindowW (nullptr, L"visualhzr-test-other"); }
    pump (200);
    expect ("another program's topmost window comes over them", other != nullptr && isAbove (other, left) && isAbove (other, menu));
    keep (left); keep (right);
    expect ("the pinned windows come back over it", isAbove (left, other) && isAbove (right, other));
    expect ("and the menu with them, still on top", isAbove (menu, left) && isAbove (menu, right));
    SetWindowPos (left, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    keep (left);
    expect ("a pin that was taken away is put back", (GetWindowLongPtrW (left, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 && isAbove (left, other) && isAbove (menu, left));
    TerminateProcess (pi.hProcess, 0);

    {
        // what nobody can see is no reason to move anything, nor is one that will not give way a reason to try for ever:
        // every change of the order brings the mouse pointer back while one types in another program
        auto pinned = make (L"pinned", 60, 420, 200, 120), second = make (L"second", 300, 420, 200, 120);
        pump (50);
        auto order = [&] { for (HWND w = GetWindow (pinned, GW_HWNDPREV); w != nullptr; w = GetWindow (w, GW_HWNDPREV)) if (w == second) return 1; return 0; };
        const int was = order();
        for (int k = 0; k < 6; ++k) { visualhzr::ghost::keepAboveOtherPrograms (pinned); visualhzr::ghost::keepAboveOtherPrograms (second); }
        expect ("nothing over them: the order stays as it is", order() == was);
        DestroyWindow (pinned); DestroyWindow (second);
    }
    {
        using visualhzr::ghost::nothingShows;
        auto base = make (L"base", 500, 420, 200, 150);
        expect ("a window in the open can be seen", ! nothingShows (base));
        auto lid = make (L"lid", 480, 400, 260, 200);
        pump (50);
        expect ("behind a larger one it cannot", nothingShows (base));
        SetWindowPos (lid, nullptr, 480, 400, 120, 200, SWP_NOZORDER | SWP_NOACTIVATE);
        expect ("half behind it: it can", ! nothingShows (base));
        auto rest = make (L"rest", 600, 400, 140, 200);
        pump (50);
        for (auto w : { lid, rest }) SetWindowPos (w, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        expect ("behind two that cover it together: it cannot", nothingShows (base));
        SetWindowLongPtrW (rest, GWL_EXSTYLE, GetWindowLongPtrW (rest, GWL_EXSTYLE) | WS_EX_LAYERED);
        SetLayeredWindowAttributes (rest, 0, 120, LWA_ALPHA);
        expect ("one of them see-through: it can", ! nothingShows (base));
        ShowWindow (rest, SW_HIDE); ShowWindow (lid, SW_HIDE);
        expect ("nothing before it any more: it can", ! nothingShows (base));
        ShowWindow (base, SW_MINIMIZE);
        pump (50);
        expect ("minimised: it cannot", nothingShows (base));
        DestroyWindow (rest); DestroyWindow (lid); DestroyWindow (base);
    }
    std::printf ("%s\n", failures == 0 ? "TOPMOST TEST PASSED" : "TOPMOST TEST FAILED");
    return failures == 0 ? 0 : 1;
}
