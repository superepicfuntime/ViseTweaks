#pragma once
#include <cstdint>
namespace vt::input {
struct Title {
    int tries = 0;
    uint64_t flat_since = 0, last_try = 0, release_at = 0;
    bool done = false, flat_seen = false;
    bool tick(uint64_t now, bool flat, bool foreground) noexcept {
        if (release_at && now >= release_at) release_at = 0;
        if (!flat || !foreground || done) { flat_since = 0; flat_seen = false; return false; }
        if (!flat_seen) { flat_since = now; flat_seen = true; }
        // The title's flat color is only sampled while focused; retries are bounded to avoid gameplay input.
        if (now - flat_since < 100 || (tries && now - last_try < 500) || tries >= 12) return false;
        last_try = now; release_at = now + 150;
        if (++tries == 12) done = true;
        return true;
    }
    bool held() const noexcept { return release_at != 0; }
};
}