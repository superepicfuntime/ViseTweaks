#include "game_window.hpp"
#include <cstdlib>
#include <cstdint>

namespace vt::window {
namespace {
struct Window { DWORD pid, thread; HWND best = nullptr; long area = 0; };
BOOL CALLBACK pick_window(HWND w, LPARAM data) {
    auto& f = *reinterpret_cast<Window*>(data);
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(w, &pid);
    RECT rc{};
    if (pid != f.pid || thread == f.thread || !IsWindowVisible(w) || !GetClientRect(w, &rc)) return TRUE;
    const long area = (rc.right - rc.left) * (rc.bottom - rc.top);
    if (area > f.area) { f.best = w; f.area = area; }
    return TRUE;
}
HWND find_window() {
    Window w{GetCurrentProcessId(), GetCurrentThreadId()};
    EnumWindows(pick_window, reinterpret_cast<LPARAM>(&w));
    return w.best;
}
}
HWND find() noexcept { return find_window(); }
bool foreground(HWND game) noexcept { return game && GetForegroundWindow() == game && !IsIconic(game); }
bool flat(HWND game) noexcept {
    RECT rc{}; POINT origin{};
    if (!game || !GetClientRect(game, &rc) || !ClientToScreen(game, &origin) || rc.right < 200 || rc.bottom < 200) return false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    bool same = true;
    for (int i = 0; i < 9 && same; ++i) {
        const int x = origin.x + (i % 3) * (rc.right - 20) / 2 + 10;
        const int y = origin.y + (i / 3) * (rc.bottom - 140) / 2 + 10;
        const COLORREF c = GetPixel(screen, x, y);
        same = c != CLR_INVALID && std::abs(int(GetRValue(c)) - 32) <= 3 &&
               std::abs(int(GetGValue(c)) - 32) <= 3 && std::abs(int(GetBValue(c)) - 44) <= 3;
    }
    ReleaseDC(nullptr, screen);
    return same;
}
}
