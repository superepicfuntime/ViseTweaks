#pragma once
#include "shared.hpp"
#include <cstdint>

namespace vt::gamepad {
inline constexpr uint32_t button_a = 4, button_b = 8;
inline bool sdl_button_mask(int button, uint32_t mask) noexcept {
    return (button == 0 && (mask & button_a)) || (button == 1 && (mask & button_b));
}
void start(shared::Log log) noexcept;
void stop() noexcept;
void tick() noexcept;
bool connected() noexcept;
bool has_reads() noexcept;
void press(uint32_t buttons) noexcept;
void release() noexcept;
void block(bool on) noexcept;
}
