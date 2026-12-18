#include "game_window.hpp"
#include <cstdlib>
#include <cstdint>

namespace vt::window {
namespace {
struct WindowSearch { DWORD pid, thread; HWND best = nullptr; long area = 0; };
BOOL CALLBACK pick_window(HWND window, LPARAM data) {
    auto& search = *reinterpret_cast<WindowSearch*>(data);
    DWORD pid = 0;
    const DWORD thread = GetWindowThreadProcessId(window, &pid);
    RECT client{};
    if (pid != search.pid || thread == search.thread || !IsWindowVisible(window) || !GetClientRect(window, &client)) return TRUE;
    const long area = (client.right - client.left) * (client.bottom - client.top);
    if (area > search.area) { search.best = window; search.area = area; }
    return TRUE;
}
HWND find_window() {
    WindowSearch search{GetCurrentProcessId(), GetCurrentThreadId()};
    EnumWindows(pick_window, reinterpret_cast<LPARAM>(&search));
    return search.best;
}
}
HWND find() noexcept { return find_window(); }
bool foreground(HWND game) noexcept {
    if (!game || IsIconic(game)) return false;
    const auto foreground = GetForegroundWindow();
    return foreground == game || (foreground && GetAncestor(foreground, GA_ROOTOWNER) == game);
}
bool available(HWND game) noexcept { return game && IsWindow(game); }
bool flat(HWND game) noexcept {
    RECT client{}; POINT origin{};
    if (!game || IsIconic(game) || !GetClientRect(game, &client) || !ClientToScreen(game, &origin) ||
        client.right < 200 || client.bottom < 200) return false;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    // The runner title screen has a flat dark color at nine inset sample points.
    bool same = true;
    for (int i = 0; i < 9 && same; ++i) {
        const int x = origin.x + (i % 3) * (client.right - 20) / 2 + 10;
        const int y = origin.y + (i / 3) * (client.bottom - 140) / 2 + 10;
        const COLORREF color = GetPixel(screen, x, y);
        same = color != CLR_INVALID && std::abs(int(GetRValue(color)) - 32) <= 3 &&
               std::abs(int(GetGValue(color)) - 32) <= 3 && std::abs(int(GetBValue(color)) - 44) <= 3;
    }
    ReleaseDC(nullptr, screen);
    return same;
}
}
