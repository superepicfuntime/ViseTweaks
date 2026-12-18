#include "controller_cursor.hpp"
#include <atomic>

namespace vt::cursor {
namespace {
shared::Log logger;
HWND game;
HHOOK hook;
std::atomic<bool> hide, warned_hook;
bool cursor_hidden;
DWORD window_thread;
LRESULT CALLBACK after_message(int code, WPARAM w, LPARAM l) {
    if (code >= 0 && hide.load(std::memory_order_relaxed)) {
        // The game's own WM_SETCURSOR handler must not restore the cursor after controller input.
        const auto* m = reinterpret_cast<const CWPRETSTRUCT*>(l);
        if (m && m->message == WM_SETCURSOR && LOWORD(m->lParam) == HTCLIENT &&
            (!game || m->hwnd == game)) SetCursor(nullptr);
    }
    return CallNextHookEx(nullptr, code, w, l);
}
void update_cursor(bool value) {
    if (cursor_hidden == value) return;
    cursor_hidden = value;
    hide.store(value, std::memory_order_release);
    if (game && IsWindow(game)) {
        if (!SendNotifyMessageW(game, WM_SETCURSOR, reinterpret_cast<WPARAM>(game), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE))) {
            if (!warned_hook.exchange(true)) shared::log_if(logger, true, "ViseTweaks: could not update the game cursor");
        } else warned_hook = false;
    }
}
bool install_hook() {
    if (hook || !game) return bool(hook);
    const auto module = shared::module_for(reinterpret_cast<const void*>(&after_message));
    if (!module) return false;
    window_thread = GetWindowThreadProcessId(game, nullptr);
    if (!window_thread) return false;
    hook = SetWindowsHookExW(WH_CALLWNDPROCRET, after_message, module, window_thread);
    if (!hook) {
        if (!warned_hook.exchange(true)) shared::log_if(logger, true, "ViseTweaks: could not hook the game window for the controller cursor");
        return false;
    }
    warned_hook = false;
    shared::log_if(logger, false, "ViseTweaks: controller cursor hook installed");
    return true;
}
}
void start(shared::Log log) noexcept { logger = log; warned_hook = false; }
void stop() noexcept {
    if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
    if (cursor_hidden && game && IsWindow(game))
        SendNotifyMessageW(game, WM_SETCURSOR, reinterpret_cast<WPARAM>(game), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    hide = false;
    cursor_hidden = false;
    game = nullptr;
    window_thread = 0;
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
void refresh() noexcept {
    if (!game || !IsWindow(game)) return;
    if (cursor_hidden) {
        if (GetCurrentThreadId() == window_thread) SetCursor(nullptr);
        else if (game == GetForegroundWindow())
            SendNotifyMessageW(game, WM_SETCURSOR, reinterpret_cast<WPARAM>(game), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
    }
}
}
