#include "input_module.hpp"
#include "config.hpp"
#include "controller_cursor.hpp"
#include "controller_state.hpp"
#include "game_window.hpp"
#include "runner_gamepad.hpp"
#include "title_screen.hpp"
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <system_error>
#include <thread>

namespace vt::input {
namespace {
shared::Log logger;
Title title;
HWND game;
std::atomic<bool> running, back_pending;
std::atomic<uint64_t> back_until, next_back;
std::atomic<WORD> held_key;
std::atomic<uint64_t> release_key_at;
std::thread startup_thread;
bool input_started;
uint64_t next_tick, next_window, last_pad;
DWORD last_keyboard;

void send_key(WORD key, bool down) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = key;
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    if (SendInput(1, &in, sizeof(in)) != 1)
        shared::log_if(logger, true, "ViseTweaks: could not send the fallback startup key");
}
const char* key_name(WORD key) noexcept {
    if (key == VK_RETURN) return "Enter";
    if (key == VK_SPACE) return "Space";
    return "Shift";
}
void startup_loop() noexcept {
    HWND window = nullptr;
    uint64_t next_search = 0;
    bool saw_window = false, saw_flat = false;
    while (running.load()) {
        const auto now = shared::tick_ms();
        if ((!window || !IsWindow(window)) && now >= next_search) {
            window = window::find();
            next_search = now + 1000;
            if (window && !saw_window) {
                saw_window = true;
                shared::log_if(logger, false, "ViseTweaks: startup controller polling found the game window");
            }
        }
        if (window::available(window)) {
            const bool focused = window::foreground(window);
            const bool flat = window::flat(window);
            if (flat != saw_flat) {
                saw_flat = flat;
                if (flat) shared::log_if(logger, false, "ViseTweaks: startup title-color detection active");
            }
            if (held_key.load() && now >= release_key_at.load()) {
                const auto key = held_key.exchange(0);
                if (key) send_key(key, false);
            }
            if (!back_pending.load() && !back_until.load() &&
                title.tick(now, flat, focused)) {
                if (gamepad::connected()) {
                    gamepad::press(gamepad::button_a);
                    shared::log_if(logger, false, "ViseTweaks: sent controller A to skip the title screen");
                }
                if (config::current().startup_keyboard_fallback && focused && !gamepad::has_reads() &&
                    (!gamepad::connected() || title.tries > 4) &&
                    (title.tries < 6 || (title.tries - 6) % 4 == 0)) {
                    const auto choice = fallback_key(title.tries);
                    const WORD key = choice == FallbackKey::Enter ? VK_RETURN :
                                     choice == FallbackKey::Space ? VK_SPACE : VK_SHIFT;
                    if (!held_key.load()) {
                        held_key = key; release_key_at = now + 150;
                        send_key(key, true);
                        char message[128]{};
                        std::snprintf(message, sizeof(message),
                                      "ViseTweaks: sent %s to skip the title screen (controller fallback)", key_name(key));
                        shared::log_if(logger, false, message);
                    }
                }
            } else if (!title.held() && !back_pending.load() && !back_until.load()) gamepad::release();
        }
        if (title.done && !title.held()) { gamepad::release(); break; }
        Sleep(50);
    }
}
}

bool start(shared::Log log) noexcept {
    if (!log || running.exchange(true)) return false;
    logger = log; title = {}; input_started = false;
    next_tick = next_window = 0; back_until = next_back = 0; back_pending = false;
    held_key = 0; release_key_at = 0;
    if (config::current().startup_skip || config::current().save_and_quit || config::current().quit) {
        gamepad::start(log);
        gamepad::tick();
    }
    if (config::current().controller_cursor) cursor::start(log);
    if (config::current().startup_skip) {
        try { startup_thread = std::thread(startup_loop); }
        catch (const std::system_error&) {
            shared::log_if(logger, true, "ViseTweaks: could not start the startup controller polling thread");
        }
    }
    return true;
}
void stop() noexcept {
    if (!running.exchange(false)) return;
    if (startup_thread.joinable()) startup_thread.join();
    gamepad::release();
    const auto key = held_key.exchange(0);
    if (key) send_key(key, false);
    release_key_at = 0;
    cursor::stop();
    gamepad::stop();
    game = nullptr; logger = nullptr;
}
void request_back() noexcept { if (!back_pending.exchange(true)) next_back = shared::tick_ms() + 1500; }
void block(bool on) noexcept {
    if (on && !config::current().block_input) return;
    gamepad::block(on);
}
void tick_fallback() noexcept {
    const auto now = shared::tick_ms();
    if (back_pending.load() && now >= next_back.load()) {
        if (gamepad::connected()) {
            gamepad::press(gamepad::button_b); back_until = now + 200; back_pending = false;
            shared::log_if(logger, false, "ViseTweaks: sent controller B to resume the game for saving");
        } else if (now >= next_back.load() + 2000) back_pending = false;
    }
    if (back_until.load() && now >= back_until.load()) { back_until = 0; gamepad::release(); }
}
void tick() noexcept {
    const auto now = shared::tick_ms();
    if (!running || now < next_tick) return;
    next_tick = now + 50;
    tick_fallback();
    const auto& settings = config::current();
    if (!settings.startup_skip && !settings.controller_cursor && !settings.save_and_quit && !settings.quit) return;
    if ((!game || !IsWindow(game)) && now >= next_window) { game = window::find(); next_window = now + 1000; }
    if (!window::available(game)) return;
    const bool focused = window::foreground(game);
    if (settings.startup_skip || settings.save_and_quit || settings.quit) gamepad::tick();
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
}
}
