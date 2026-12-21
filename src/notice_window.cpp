#include "status_notice.hpp"
#include "game_window.hpp"
#include "shared.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <system_error>
#include <thread>

namespace vt::notice {
namespace {
constexpr wchar_t class_name[] = L"ViseTweaksFallbackNotice";
std::mutex state_mutex;
std::condition_variable wake;
std::thread worker;
bool running;
Message desired = Message::None;
std::atomic<Message> painted{Message::None};
std::atomic<int> paint_unit{100};

void text(HDC dc, const char* value, int x, int y, int width, int height, int size, bool bold, COLORREF color) {
    wchar_t wide[160]{};
    const auto length = MultiByteToWideChar(CP_UTF8, 0, value, -1, wide, static_cast<int>(std::size(wide)));
    if (!length) return;
    HFONT font = CreateFontW(-size, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const auto old = font ? SelectObject(dc, font) : nullptr;
    const auto old_color = SetTextColor(dc, color);
    const auto old_mode = SetBkMode(dc, TRANSPARENT);
    RECT rect{x, y, x + width, y + height};
    DrawTextW(dc, wide, length - 1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
    SetBkMode(dc, old_mode);
    SetTextColor(dc, old_color);
    if (old) SelectObject(dc, old);
    if (font) DeleteObject(font);
}

void set_title(HWND hwnd, Message message) {
    wchar_t wide[160]{};
    if (MultiByteToWideChar(CP_UTF8, 0, title(message), -1, wide, static_cast<int>(std::size(wide))))
        SetWindowTextW(hwnd, wide);
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const auto dc = BeginPaint(hwnd, &paint);
        if (dc) {
            RECT rect{};
            GetClientRect(hwnd, &rect);
            const int width = rect.right, height = rect.bottom;
            const int unit = paint_unit.load();
            const int pad = 28 * unit / 100, accent = 5 * unit / 100;
            HBRUSH background = CreateSolidBrush(RGB(9, 12, 19));
            HBRUSH stripe = CreateSolidBrush(RGB(209, 46, 102));
            if (background) { FillRect(dc, &rect, background); DeleteObject(background); }
            RECT stripe_rect{0, 0, accent, height};
            if (stripe) { FillRect(dc, &stripe_rect, stripe); DeleteObject(stripe); }
            const auto current = painted.load();
            if (current != Message::None) {
                const bool progress = current == Message::SaveStarted || current == Message::QuitStarted;
                text(dc, title(current), pad, height * 20 / 100, width - 2 * pad, height * 28 / 100,
                     std::max(16, (progress ? 36 : 28) * unit / 100), true, RGB(255, 255, 255));
                text(dc, detail(current), pad, height * 53 / 100, width - 2 * pad, height * 25 / 100,
                     std::max(12, (progress ? 23 : 20) * unit / 100), false, RGB(199, 209, 230));
            }
            EndPaint(hwnd, &paint);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, message, w, l);
}

HWND create_window(HINSTANCE module, bool& registered) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = module;
    wc.lpszClassName = class_name;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    if (RegisterClassW(&wc)) registered = true;
    else if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    const auto hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                                      WS_EX_TOPMOST | WS_EX_TOOLWINDOW, class_name, L"ViseTweaks",
                                      WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, module, nullptr);
    if (!hwnd) return nullptr;
    SetLayeredWindowAttributes(hwnd, 0, 235, LWA_ALPHA);
    return hwnd;
}

void loop() {
    HWND notice_window = nullptr, game = nullptr;
    HINSTANCE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&window_proc), &module)) module = GetModuleHandleW(nullptr);
    bool warned = false, shown = false, registered = false;
    Message previous = Message::None;
    int last_x = 0, last_y = 0, last_w = 0, last_h = 0;
    while (true) {
        Message message = Message::None;
        {
            std::unique_lock lock(state_mutex);
            if (!running) break;
            message = desired;
        }
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (message == Message::None) {
            if (notice_window && shown) { ShowWindow(notice_window, SW_HIDE); shown = false; }
        } else {
            if (!notice_window) {
                SetLastError(ERROR_SUCCESS);
                notice_window = create_window(module, registered);
            }
            if (!notice_window && !warned) {
                warned = true;
                char error[128]{};
                std::snprintf(error, sizeof(error),
                              "ViseTweaks: could not create the fallback prompt window (error %lu)", GetLastError());
                shared::log(VISE_LOG_ERROR, error);
            }
            if (notice_window && previous != message) {
                painted = previous = message;
                set_title(notice_window, message);
                InvalidateRect(notice_window, nullptr, TRUE);
            }
            if (!game || !IsWindow(game)) game = window::find();
            if (notice_window && window::available(game) && window::foreground(game)) {
                RECT rect{};
                POINT origin{};
                if (GetClientRect(game, &rect) && ClientToScreen(game, &origin)) {
                    const int game_w = rect.right - rect.left, game_h = rect.bottom - rect.top;
                    const int unit = std::max(65, std::min(150, std::min(game_w * 100 / 1920, game_h * 100 / 1080)));
                    const int width = std::min(game_w * 90 / 100, 560 * unit / 100);
                    const int height = std::min(game_h * 45 / 100, 176 * unit / 100);
                    const int x = origin.x + (game_w - width) / 2, y = origin.y + (game_h - height) / 2;
                    if (width >= 200 && height >= 80) {
                        paint_unit = unit;
                        if (x != last_x || y != last_y || width != last_w || height != last_h) {
                            SetWindowPos(notice_window, HWND_TOPMOST, x, y, width, height,
                                         SWP_NOACTIVATE | SWP_SHOWWINDOW);
                            last_x = x; last_y = y; last_w = width; last_h = height;
                        }
                        if (!shown) {
                            ShowWindow(notice_window, SW_SHOWNOACTIVATE);
                            shown = true;
                            shared::log(VISE_LOG_INFO, "ViseTweaks: fallback prompt shown");
                        }
                    }
                }
            } else if (notice_window && shown) { ShowWindow(notice_window, SW_HIDE); shown = false; }
        }
        std::unique_lock lock(state_mutex);
        if (running) wake.wait_for(lock, std::chrono::milliseconds(100));
    }
    if (notice_window) DestroyWindow(notice_window);
    if (registered && module) UnregisterClassW(class_name, module);
}
}

bool platform_start() noexcept {
    std::lock_guard lock(state_mutex);
    if (running) return true;
    try {
        running = true;
        worker = std::thread(loop);
        return true;
    } catch (const std::system_error&) {
        running = false;
        return false;
    }
}
void platform_stop() noexcept {
    {
        std::lock_guard lock(state_mutex);
        running = false;
        desired = Message::None;
    }
    wake.notify_all();
    if (worker.joinable()) worker.join();
    painted = Message::None;
}
void platform_show(Message message) noexcept {
    {
        std::lock_guard lock(state_mutex);
        desired = message;
    }
    wake.notify_one();
}
void platform_hide() noexcept { platform_show(Message::None); }
}
