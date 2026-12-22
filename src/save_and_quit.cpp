#include "save_and_quit.hpp"
#include "config.hpp"
#include "game_quit.hpp"
#include "input_module.hpp"
#include "pause_save_bridge.hpp"
#include "save_files.hpp"
#include "save_natives.hpp"
#include "save_progress.hpp"
#include "shared.hpp"
#include "status_notice.hpp"
#include <atomic>
#include <mutex>

namespace vt::save_quit {
namespace {
using namespace vt;
std::atomic<bool> quitting, save_queued, save_active;
vt::save::Progress saving;
bool save_snapshot_ready, fallback_pending;
std::mutex pause_mutex;
enum class PauseMode { None, Script, Manual };
bool pause_save_active, pause_saw_busy, pause_saw_submission, fallback_accepted;
PauseMode pause_mode = PauseMode::None;
int64_t pause_started_at, pause_last_poll, pause_changed_at;
uint64_t pause_baseline, fallback_baseline;

void release_save_ui() {
    save_active = false;
    vt::input::block(false);
    notice::clear(notice::Message::SaveStarted);
}

void close_verified_save(const char* message) {
    if (quitting.exchange(true)) return;
    if (!vt::desktop::quit()) {
        quitting = false;
        release_save_ui();
        notice::show(notice::Message::QuitFailed);
    } else shared::log(VISE_LOG_INFO, message);
}

void fallback(bool preserve) {
    // The script path can continue verification if the pause path already saw a game-side save signal.
    if (preserve && (pause_saw_busy || pause_saw_submission)) {
        fallback_accepted = true;
        fallback_baseline = pause_baseline;
    } else fallback_accepted = false;
    pause_save_active = false;
    pause_mode = PauseMode::None;
    save_queued = true;
    vt::input::request_back();
}

bool start_pause_save() {
    if (!vt::pause::enabled()) return false;
    uint64_t value = 0;
    if (!vt::pause::call(vt::pause::Writes, value)) return false;
    if (!vt::save::find_root() || !vt::save::snapshot()) return false;
    pause_baseline = value;
    if (vt::pause::call(vt::pause::ScriptSave, value) && value) {
        pause_mode = PauseMode::Script;
        shared::log(VISE_LOG_INFO, "ViseTweaks: pause-menu script save requested");
    } else if (vt::pause::call(vt::pause::ManualSave, value) && value) {
        pause_mode = PauseMode::Manual;
        shared::log(VISE_LOG_INFO, "ViseTweaks: pause-menu manual save requested");
    } else return false;
    pause_save_active = true;
    pause_started_at = shared::now_ms();
    pause_last_poll = pause_changed_at = 0;
    pause_saw_busy = pause_saw_submission = false;
    return true;
}

void poll_pause_save() {
    bool complete = false, failed = false;
    {
        std::lock_guard lock(pause_mutex);
        if (!pause_save_active) return;
        const auto now = shared::now_ms();
        if (now - pause_last_poll < 500) return;
        pause_last_poll = now;
        uint64_t value = 0;
        if (vt::pause::call(vt::pause::Busy, value) && value) pause_saw_busy = true;
        if (vt::pause::call(vt::pause::Writes, value) && value > pause_baseline) pause_saw_submission = true;
        bool status_ok = false;
        if (pause_mode == PauseMode::Manual && vt::pause::call(vt::pause::ManualStatus, value)) {
            status_ok = true;
            if (value == 1) pause_saw_busy = true;
            if (value == 2) failed = true;
        }
        const bool disk = vt::save::changed();
        if (disk && (pause_saw_busy || pause_saw_submission)) {
            if (!pause_changed_at) pause_changed_at = now;
            if (now - pause_changed_at >= 1500 && (!status_ok || value == 0) &&
                (!vt::pause::call(vt::pause::Busy, value) || !value)) {
                complete = true;
                pause_save_active = false;
            }
        } else if (disk) pause_changed_at = 0;
        if (failed || (!complete && now - pause_started_at >= 8000)) {
            shared::log(VISE_LOG_INFO, failed ? "ViseTweaks: pause-menu save was refused; using controller fallback" :
                                         "ViseTweaks: pause-menu save did not finish; using controller fallback");
            fallback(!failed);
        }
    }
    if (complete) close_verified_save("ViseTweaks: pause-menu story save verified; closing the game");
}

int32_t VISE_CALL quit_selection(void*, vise_handle_t) noexcept {
    if (!config::current().quit || quitting.load()) return 1;
    shared::log(VISE_LOG_INFO, "ViseTweaks: Quit Game selected");
    release_save_ui();
    {
        std::lock_guard lock(pause_mutex);
        pause_save_active = false;
    }
    if (quitting.exchange(true)) return 1;
    notice::show(notice::Message::QuitStarted);
    if (config::current().block_input) vt::input::block(true);
    if (!vt::desktop::quit()) {
        quitting = false;
        vt::input::block(false);
        notice::clear(notice::Message::QuitStarted);
        notice::show(notice::Message::QuitFailed);
    }
    return 1;
}

int32_t VISE_CALL save_selection(void*, vise_handle_t) noexcept {
    if (!config::current().save_and_quit || quitting.load() || save_active.exchange(true)) return 1;
    std::lock_guard lock(pause_mutex);
    if (pause_save_active || save_queued.load()) return 1;
    notice::show(notice::Message::SaveStarted);
    if (config::current().block_input) vt::input::block(true);
    if (!start_pause_save()) fallback(false);
    shared::log(VISE_LOG_INFO, "ViseTweaks: Save and Quit selected; waiting for the script thread");
    return 1;
}

void process_tick() {
    if (fallback_pending) {
        const auto now = shared::now_ms();
        if (saving.state == vt::save::State::Queued) {
            if (now - saving.started >= 10000) {
                shared::log(VISE_LOG_ERROR, "ViseTweaks: the game did not become ready to save");
                saving.state = vt::save::State::Failed;
            }
            if (!save_snapshot_ready && saving.state == vt::save::State::Queued) {
                if (!vt::save::find_root() || !vt::save::snapshot()) {
                    shared::log(VISE_LOG_ERROR, "ViseTweaks: could not locate a unique, readable runner story save");
                    saving.state = vt::save::State::Failed;
                } else save_snapshot_ready = true;
            }
            if (save_snapshot_ready && saving.state == vt::save::State::Queued) {
                if (save::busy()) return;
                saving.baseline = save::writes();
                if (save::request(false)) {
                    saving.state = vt::save::State::Saving;
                    shared::log(VISE_LOG_INFO, "ViseTweaks: story save requested");
                } else if (save::request(true)) {
                    saving.state = vt::save::State::Saving;
                    shared::log(VISE_LOG_INFO, "ViseTweaks: manual story save requested");
                } else if (now - saving.started >= 10000) {
                    shared::log(VISE_LOG_ERROR, "ViseTweaks: the game did not accept a save request");
                    saving.state = vt::save::State::Failed;
                }
            }
        } else if (saving.state == vt::save::State::Saving && now - saving.last_poll >= 500) {
            saving.last_poll = now;
            int status = -1;
            const bool status_ok = save::status(status);
            saving.poll(now, save::busy(), status, status_ok, save::writes(), vt::save::changed());
        }
        if (saving.state == vt::save::State::Complete) {
            fallback_pending = false;
            close_verified_save("ViseTweaks: story save verified; closing the game");
        } else if (saving.state == vt::save::State::Failed) {
            fallback_pending = false;
            release_save_ui();
            notice::show(notice::Message::SaveUnavailable);
            shared::log(VISE_LOG_WARN, "ViseTweaks: save was not verified; the game was not closed");
        }
    }
}
}
int32_t VISE_CALL on_quit(void* user, vise_handle_t handle) noexcept { return quit_selection(user, handle); }
int32_t VISE_CALL on_save(void* user, vise_handle_t handle) noexcept { return save_selection(user, handle); }
void reset() noexcept {
    quitting = false;
    save_queued = false;
    save_active = false;
    vt::input::block(false);
    saving.reset();
    save_snapshot_ready = fallback_pending = false;
    std::lock_guard lock(pause_mutex);
    pause_save_active = pause_saw_busy = pause_saw_submission = fallback_accepted = false;
    pause_mode = PauseMode::None;
    pause_started_at = pause_last_poll = pause_changed_at = 0;
    pause_baseline = fallback_baseline = 0;
}
void stop() noexcept { reset(); }
void background() noexcept { poll_pause_save(); }
void tick() noexcept {
    background();
    if (save_queued.exchange(false) && saving.select(shared::now_ms())) {
        std::lock_guard lock(pause_mutex);
        fallback_pending = true;
        if (fallback_accepted) {
            save_snapshot_ready = true;
            saving.baseline = fallback_baseline;
            saving.state = save::State::Saving;
            saving.saw_busy = pause_saw_busy;
            saving.saw_submission = pause_saw_submission;
        } else {
            save_snapshot_ready = false;
            save::reset();
        }
        fallback_accepted = false;
    }
    process_tick();
}
}
