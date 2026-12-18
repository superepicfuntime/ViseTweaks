#pragma once
#include <cstdint>

namespace vt::gamepad {
struct InputBlock {
    bool active = false;
    uint32_t held = 0;
    uint64_t release_at = 0;

    void start() noexcept { active = true; held = 0; release_at = 0; }
    void stop(uint64_t now) noexcept { active = false; release_at = now + 250; }
    bool blocked(uint64_t now) const noexcept { return active || (release_at && now < release_at); }
    uint32_t filter(uint32_t real, uint64_t now) noexcept {
        if (blocked(now)) {
            held |= real;
            return 0;
        }
        // Do not replay buttons that were held when blocking ended, until they are released.
        held &= real;
        return real & ~held;
    }
    void reset() noexcept { *this = {}; }
};
}
