#include "controller_cursor.hpp"
#include <atomic>

namespace vt::cursor {
namespace {
shared::Log logger;
HWND game;
HHOOK hook;
std::atomic<bool> hide, warned_hook;
bool cursor_hidden;
void log(bool error, const char* text) { if (logger) logger(error, text); }
LRESULT CALLBACK after_message(int code, WPARAM w, LPARAM l) {
    if (code >= 0 && hide.load(std::memory_order_relaxed)) {
        const auto* m = reinterpret_cast<const CWPRETSTRUCT*>(l);
        if (m && m->message == WM_SETCURSOR && LOWORD(m->lParam) == HTCLIENT) SetCursor(nullptr);
    }
    return CallNextHookEx(nullptr, code, w, l);
}
void update_cursor(bool value) {
    if (cursor_hidden == value) return;
    cursor_hidden = value;
    hide.store(value, std::memory_order_release);
    if (game && IsWindow(game)) {
        if (!PostMessageW(game, WM_SETCURSOR, reinterpret_cast<WPARAM>(game), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE))) {
            if (!warned_hook.exchange(true)) log(true, "ViseTweaks: could not update the game cursor");
        } else warned_hook = false;
    }
}
bool install_hook() {
    if (hook || !game) return bool(hook);
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&after_message), &module)) return false;
    hook = SetWindowsHookExW(WH_CALLWNDPROCRET, after_message, module, GetWindowThreadProcessId(game, nullptr));
    if (!hook) {
        if (!warned_hook.exchange(true)) log(true, "ViseTweaks: could not hook the game window for the controller cursor");
        return false;
    }
    warned_hook = false;
    log(false, "ViseTweaks: controller cursor hook installed");
    return true;
}
}
void start(shared::Log log) noexcept { logger = log; warned_hook = false; }
void stop() noexcept {
    if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
    if (cursor_hidden && game && IsWindow(game))
        PostMessageW(game, WM_SETCURSOR, reinterpret_cast<WPARAM>(game), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    hide = false;
    cursor_hidden = false;
    game = nullptr;
    logger = nullptr;
}
void tick(HWND window) noexcept {
    if (game != window) {
        if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
        game = window;
        cursor_hidden = false;
        hide = false;
    }
    if (game) install_hook();
}
void show(bool visible) noexcept { update_cursor(!visible); }
}
