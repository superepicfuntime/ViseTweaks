#include "save_progress.hpp"

namespace vt::save {
bool Progress::select(int64_t now) noexcept {
    if (state != State::Idle && state != State::Failed) return false;
    reset(); state = State::Queued; started = now; return true;
}
void Progress::reset() noexcept { *this = {}; }
void Progress::poll(int64_t now, bool busy, int status, bool status_ok, uint64_t writes, bool disk_changed) noexcept {
    if (state != State::Saving) return;
    if (busy || (status_ok && status == 1)) saw_busy = true;
    if (writes > baseline) saw_submission = true;
    // A disk change alone is not proof: require a game-side save signal and stable completion.
    if (disk_changed && (saw_busy || saw_submission)) {
        if (!changed_at) changed_at = now;
        if (now - changed_at >= 1500 && !busy && (!status_ok || status == 0)) {
            state = State::Complete; return;
        }
    } else if (disk_changed) {
        changed_at = 0;
    }
    if (now - started >= 30000) state = State::Failed;
}
}
