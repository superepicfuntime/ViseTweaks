#include "game_quit.hpp"

#include <windows.h>
#include <atomic>

namespace vt::desktop {
namespace {
std::atomic<ULONGLONG> close_deadline;
shared::Log logger;
}

bool start(shared::Log log) noexcept {
    if (!log || logger) return false;
    logger = log;
    close_deadline = 0;
    return true;
}

void stop() noexcept {
    close_deadline = 0;
    logger = nullptr;
}

void check_timeout() noexcept {
    const auto deadline = close_deadline.load();
    if (deadline && shared::tick_ms() >= deadline) {
        // The watchdog is deliberately HUD-driven; it cannot run once rendering stops.
        shared::log_if(logger, true, "ViseTweaks: the game did not close; ending the process");
        ExitProcess(0);
    }
}

bool quit() noexcept {
    HWND window = GetForegroundWindow();
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid) ||
        pid != GetCurrentProcessId() || IsIconic(window)) {
        shared::log_if(logger, true, "ViseTweaks: cannot quit because the game window is not in front");
        return false;
    }
    if (!PostMessageW(window, WM_CLOSE, 0, 0)) {
        shared::log_if(logger, true, "ViseTweaks: could not send the game window a close request");
        return false;
    }
    close_deadline = shared::tick_ms() + 10000;
    shared::log_if(logger, false, "ViseTweaks: closing the game window");
    return true;
}
}
