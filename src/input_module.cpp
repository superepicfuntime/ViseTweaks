#include "input_module.hpp"
#include "config.hpp"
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

void send_key(WORD key) {
    INPUT in[2]{};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = key;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    if (SendInput(2, in, sizeof(INPUT)) != 2)
        shared::log_if(logger, true, "ViseTweaks: could not send the fallback startup key");
}
}

bool start(shared::Log log) noexcept {
    if (!log || running.exchange(true)) return false;
    logger = log; title = {}; input_started = false;
    next_tick = next_window = 0; back_until = next_back = 0; back_pending = false;
    if (config::current().startup_skip || config::current().save_and_quit) gamepad::start(log);
    if (config::current().controller_cursor) cursor::start(log);
    return true;
}
void stop() noexcept {
    if (!running.exchange(false)) return;
    gamepad::release();
    cursor::stop();
    gamepad::stop();
    game = nullptr; logger = nullptr;
}
void request_back() noexcept { if (!back_pending.exchange(true)) next_back = shared::tick_ms() + 1500; }
void block(bool on) noexcept {
    if (on && (!config::current().save_and_quit || !config::current().block_input)) return;
    gamepad::block(on);
}
void tick() noexcept {
    const auto now = shared::tick_ms();
    if (!running || now < next_tick) return;
    next_tick = now + 50;
    const auto& settings = config::current();
    if (!settings.startup_skip && !settings.controller_cursor && !settings.save_and_quit) return;
    if ((!game || !IsWindow(game)) && now >= next_window) { game = window::find(); next_window = now + 1000; }
    if (!window::available(game)) return;
    const bool focused = window::foreground(game);
    if (settings.startup_skip || settings.save_and_quit) gamepad::tick();
    if (settings.controller_cursor) {
        cursor::tick(game);
        LASTINPUTINFO keyboard{sizeof(keyboard), 0}; GetLastInputInfo(&keyboard);
        const auto controller_state = controller::signature();
        const bool keyboard_changed = focused && input_started && keyboard.dwTime != last_keyboard;
        const bool controller_changed = input_started && controller_state != last_pad;
        if (!input_started) { input_started = true; last_keyboard = keyboard.dwTime; last_pad = controller_state; }
        else {
            if (focused && controller_changed && !keyboard_changed) cursor::show(false);
            else if (keyboard_changed && !controller_changed) cursor::show(true);
            last_keyboard = keyboard.dwTime; last_pad = controller_state;
        }
    }
    const bool title_flat = (settings.startup_skip || settings.controller_cursor) && window::flat(game);
    if (settings.controller_cursor && focused) {
        if (title_flat) cursor::show(false);
        cursor::refresh();
    }
    if (back_pending.load() && now >= next_back.load()) {
        if (gamepad::connected()) {
            gamepad::press(gamepad::button_b); back_until = now + 200; back_pending = false;
            shared::log_if(logger, false, "ViseTweaks: sent controller B to resume the game for saving");
        } else if (now >= next_back.load() + 2000) back_pending = false;
    }
    if (back_until.load() && now >= back_until.load()) { back_until = 0; gamepad::release(); }
    if (settings.startup_skip && title.tick(now, title_flat, focused)) {
        if (gamepad::connected()) { gamepad::press(gamepad::button_a); shared::log_if(logger, false, "ViseTweaks: sent controller A to skip the title screen"); }
        if (settings.startup_keyboard_fallback && focused && !gamepad::has_reads() &&
            (!gamepad::connected() || title.tries > 4)) {
            send_key(VK_SHIFT);
            shared::log_if(logger, false, "ViseTweaks: sent Shift to skip the title screen (controller input unavailable)");
        }
    } else if (!title.held() && !back_until.load()) gamepad::release();
}
}
