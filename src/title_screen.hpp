#pragma once
#include <cstdint>
namespace vt::input {
struct Title {
    int tries = 0;
    uint64_t flat_since = 0, last_try = 0, release_at = 0;
    bool done = false;
    bool tick(uint64_t now, bool flat, bool foreground) noexcept {
        if (release_at && now >= release_at) release_at = 0;
        if (!flat || !foreground || done) { flat_since = 0; return false; }
        if (!flat_since) flat_since = now;
        if (now - flat_since < 500 || (last_try && now - last_try < 500) || tries >= 12) return false;
        last_try = now; release_at = now + 150;
        if (++tries == 12) done = true;
        return true;
    }
    bool held() const noexcept { return release_at != 0; }
};
}