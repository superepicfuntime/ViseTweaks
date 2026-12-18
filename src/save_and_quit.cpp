#include "save_and_quit.hpp"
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
std::atomic<bool> quitting, save_selected, save_active;
vt::save::Progress saving;
bool save_ready, save_pending;
std::mutex pause_mutex;
enum class PauseMode { None, Script, Manual };
bool pause_experiment, pause_busy, pause_submission, fallback_accepted;
PauseMode pause_mode = PauseMode::None;
int64_t pause_started, pause_poll, pause_changed;
uint64_t pause_baseline, fallback_baseline;
int64_t last_observed_writes;

void fallback(bool preserve) {
    if (preserve && (pause_busy || pause_submission)) {
        fallback_accepted = true;
        fallback_baseline = pause_baseline;
    } else fallback_accepted = false;
    pause_experiment = false;
    pause_mode = PauseMode::None;
    save_selected = true;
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
    pause_experiment = true;
    pause_started = shared::now_ms();
    pause_poll = pause_changed = 0;
    pause_busy = pause_submission = false;
    return true;
}

void poll_pause_save() {
    bool complete = false, failed = false;
    {
        std::lock_guard lock(pause_mutex);
        if (!pause_experiment) return;
        const auto now = shared::now_ms();
        if (now - pause_poll < 500) return;
        pause_poll = now;
        uint64_t value = 0;
        if (vt::pause::call(vt::pause::Busy, value) && value) pause_busy = true;
        if (vt::pause::call(vt::pause::Writes, value) && value > pause_baseline) pause_submission = true;
        bool status_ok = false;
        if (pause_mode == PauseMode::Manual && vt::pause::call(vt::pause::ManualStatus, value)) {
            status_ok = true;
            if (value == 1) pause_busy = true;
            if (value == 2) failed = true;
        }
        const bool disk = vt::save::changed();
        if (disk && (pause_busy || pause_submission)) {
            if (!pause_changed) pause_changed = now;
            if (now - pause_changed >= 1500 && (!status_ok || value == 0) &&
                (!vt::pause::call(vt::pause::Busy, value) || !value)) {
                complete = true;
                pause_experiment = false;
            }
        } else if (disk) pause_changed = 0;
        if (failed || (!complete && now - pause_started >= 8000)) {
            shared::log(VISE_LOG_INFO, failed ? "ViseTweaks: pause-menu save was refused; using controller fallback" :
                                         "ViseTweaks: pause-menu save did not finish; using controller fallback");
            fallback(!failed);
        }
    }
    if (complete) {
        save_active = false;
        if (!quitting.exchange(true) && !vt::desktop::quit()) {
            quitting = false;
            notice::show(notice::Message::QuitFailed);
        } else shared::log(VISE_LOG_INFO, "ViseTweaks: pause-menu story save verified; closing the game");
    }
}

int32_t VISE_CALL quit_selection(void*, vise_handle_t) noexcept {
    save_active = false;
    {
        std::lock_guard lock(pause_mutex);
        pause_experiment = false;
    }
    if (!quitting.exchange(true) && !vt::desktop::quit()) {
        quitting = false;
        notice::show(notice::Message::QuitFailed);
    }
    return 1;
}

int32_t VISE_CALL save_selection(void*, vise_handle_t) noexcept {
    if (quitting.load() || save_active.exchange(true)) return 1;
    std::lock_guard lock(pause_mutex);
    if (pause_experiment || save_selected.load()) return 1;
    if (!start_pause_save()) fallback(false);
    shared::log(VISE_LOG_INFO, "ViseTweaks: Save and Quit selected; waiting for the script thread");
    return 1;
}

void process_tick() {
    if (save_pending) {
        const auto now = shared::now_ms();
        if (saving.state == vt::save::State::Queued) {
            if (now - saving.started >= 10000) {
                shared::log(VISE_LOG_ERROR, "ViseTweaks: the game did not become ready to save");
                saving.state = vt::save::State::Failed;
            }
            if (!save_ready && saving.state == vt::save::State::Queued) {
                if (!vt::save::find_root() || !vt::save::snapshot()) {
                    shared::log(VISE_LOG_ERROR, "ViseTweaks: could not locate a unique, readable runner story save");
                    saving.state = vt::save::State::Failed;
                } else save_ready = true;
            }
            if (save_ready && saving.state == vt::save::State::Queued) {
                if (save::busy()) return;
                saving.baseline = save::writes();
                if (save::request(false)) {
                    saving.request_sent = true;
                    saving.state = vt::save::State::Saving;
                    shared::log(VISE_LOG_INFO, "ViseTweaks: story save requested");
                } else if (save::request(true)) {
                    saving.manual_attempted = true;
                    saving.request_sent = true;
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
            save_pending = false;
            save_active = false;
            if (!quitting.exchange(true) && !vt::desktop::quit()) {
                quitting = false;
                notice::show(notice::Message::QuitFailed);
            } else shared::log(VISE_LOG_INFO, "ViseTweaks: story save verified; closing the game");
        } else if (saving.state == vt::save::State::Failed) {
            save_pending = false;
            save_active = false;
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
    save_selected = false;
    save_active = false;
    saving.reset();
    save_ready = save_pending = false;
    std::lock_guard lock(pause_mutex);
    pause_experiment = pause_busy = pause_submission = fallback_accepted = false;
    pause_mode = PauseMode::None;
    pause_started = pause_poll = pause_changed = 0;
    pause_baseline = fallback_baseline = 0;
    last_observed_writes = 0;
}
void stop() noexcept { reset(); }
void tick() noexcept {
    const auto now = shared::now_ms();
    if (!last_observed_writes || now - last_observed_writes >= 1000) {
        last_observed_writes = now;
        const auto writes = save::writes();
        if (writes) pause::observe_writes(writes);
    }
    if (save_selected.exchange(false) && saving.select(shared::now_ms())) {
        std::lock_guard lock(pause_mutex);
        save_pending = true;
        if (fallback_accepted) {
            save_ready = true;
            saving.baseline = fallback_baseline;
            saving.state = save::State::Saving;
            saving.request_sent = true;
            saving.saw_busy = pause_busy;
            saving.saw_submission = pause_submission;
        } else {
            save_ready = false;
            save::reset();
        }
        fallback_accepted = false;
    }
    process_tick();
}
void hud() noexcept { poll_pause_save(); }
}
