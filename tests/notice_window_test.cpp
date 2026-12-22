#include "status_notice.hpp"
#include "shared.hpp"
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <thread>

namespace {
void VISE_CALL log(void*, vise_log_level_t, vise_str_view_t message) {
    std::printf("%s\n", vise::view(message).data());
}
bool wait_for(bool (*condition)()) {
    for (int i = 0; i < 30; ++i) {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return condition();
}
HWND window() { return FindWindowW(L"ViseTweaksFallbackNotice", nullptr); }
bool exists() { return window() != nullptr; }
bool gone() { return window() == nullptr; }
bool hidden() { return window() && !IsWindowVisible(window()); }
bool saving() {
    wchar_t title[160]{};
    return window() && GetWindowTextW(window(), title, 160) &&
           std::wcscmp(title, L"Saving game...") == 0;
}
bool failed() {
    wchar_t title[160]{};
    return window() && GetWindowTextW(window(), title, 160) &&
           std::wcscmp(title, L"Quit Game failed") == 0;
}
}

int main() {
    using namespace vt::notice;
    struct Stop { ~Stop() { platform_stop(); } } stop;
    vise_host_api_v1 host{};
    host.log = log;
    vt::shared::set_host(&host);
    const auto foreground = GetForegroundWindow();
    if (!platform_start() || !platform_start()) { std::puts("start failed"); return 1; }
    platform_show(Message::SaveStarted);
    if (!wait_for(exists) || !wait_for(saving)) { std::puts("window/title failed"); return 2; }
    const auto hwnd = window();
    const auto style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    constexpr LONG_PTR expected = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                  WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    if ((style & expected) != expected || GetForegroundWindow() != foreground) { std::puts("style/focus failed"); return 3; }
    platform_show(Message::QuitFailed);
    if (!wait_for(failed)) { std::puts("title update failed"); return 4; }
    platform_hide();
    if (!wait_for(hidden)) { std::puts("hide failed"); return 5; }
    platform_stop();
    if (!wait_for(gone)) { std::puts("shutdown failed"); return 6; }
    std::puts("PASS ViseTweaks fallback window");
    return 0;
}
