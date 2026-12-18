#pragma once
#include <cstdint>
namespace vt::save {
enum class State { Idle, Queued, Saving, Complete, Failed };
struct Progress {
    State state = State::Idle;
    int64_t started = 0, changed_at = 0, last_poll = 0;
    bool saw_busy = false, saw_submission = false, request_sent = false, manual_attempted = false;
    int last_status = -1;
    uint64_t baseline = 0;
    bool select(int64_t now) noexcept;
    void reset() noexcept;
    void poll(int64_t now, bool busy, int status, bool status_ok, uint64_t writes, bool disk_changed) noexcept;
};
}
