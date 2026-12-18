#include "input_module.hpp"
#include "controller_cursor.hpp"
#include "controller_state.hpp"
#include "game_window.hpp"
#include "runner_gamepad.hpp"
#include "title_screen.hpp"
#include <windows.h>
#include <atomic>

namespace vt::input {
namespace {
shared::Log logger;
Title title;
HWND game;
std::atomic<bool> running, back_pending;
std::atomic<uint64_t> back_until, next_back;
bool input_started;
uint64_t next_tick, next_window, last_pad;
DWORD last_keyboard;

void log(bool error, const char* text) { if (logger) logger(error, text); }
uint64_t now() { return GetTickCount64(); }
void send_key(WORD key) {
    INPUT in[2]{};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = key;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (SendInput(2, in, sizeof(INPUT)) != 2) log(true, "ViseTweaks: could not send the fallback startup key");
}
}

bool start(shared::Log log) noexcept {
    if (!log || running.exchange(true)) return false;
    logger = log; title = {}; input_started = false;
    next_tick = next_window = 0; back_until = next_back = 0; back_pending = false;
    gamepad::start(log);
    cursor::start(log);
    return true;
}
void stop() noexcept {
    if (!running.exchange(false)) return;
    gamepad::release();
    cursor::stop();
    gamepad::stop();
    game = nullptr; logger = nullptr;
}
void request_back() noexcept { if (!back_pending.exchange(true)) next_back = now() + 1500; }
void tick() noexcept {
    const auto at = now();
    if (!running || at < next_tick) return;
    next_tick = at + 100;
    if ((!game || !IsWindow(game)) && at >= next_window) { game = window::find(); next_window = at + 1000; }
    if (!game || !window::foreground(game)) return;
    gamepad::tick();
    cursor::tick(game);
    LASTINPUTINFO keyboard{sizeof(keyboard), 0}; GetLastInputInfo(&keyboard);
    const auto pad = controller::signature();
    const bool kbm = input_started && keyboard.dwTime != last_keyboard;
    const bool moved = input_started && pad != last_pad;
    if (!input_started) { input_started = true; last_keyboard = keyboard.dwTime; last_pad = pad; }
    else {
        if (moved && !kbm) cursor::show(false);
        else if (kbm && !moved) cursor::show(true);
        last_keyboard = keyboard.dwTime; last_pad = pad;
    }
    const bool up = window::flat(game);
    if (up) cursor::show(false);
    if (back_pending.load() && at >= next_back.load()) {
        if (gamepad::connected()) {
            gamepad::press(gamepad::b); back_until = at + 200; back_pending = false;
            log(false, "ViseTweaks: sent controller B to resume the game for saving");
        } else if (at >= next_back.load() + 2000) back_pending = false;
    }
    if (back_until.load() && at >= back_until.load()) { back_until = 0; gamepad::release(); }
    if (title.tick(at, up, true)) {
        if (gamepad::connected()) { gamepad::press(gamepad::a); log(false, "ViseTweaks: sent controller A to skip the title screen"); }
        if (!gamepad::has_reads() && (!gamepad::connected() || title.tries > 4)) {
            send_key(VK_SHIFT);
            log(false, "ViseTweaks: sent Shift to skip the title screen (controller input unavailable)");
        }
    } else if (!title.held() && !back_until.load()) gamepad::release();
}
}
