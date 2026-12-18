#pragma once
#include "shared.hpp"
#include <cstdint>

namespace vt::gamepad {
inline constexpr uint32_t a = 4, b = 8;
void start(shared::Log log) noexcept;
void stop() noexcept;
void tick() noexcept;
bool connected() noexcept;
bool has_reads() noexcept;
void press(uint32_t buttons) noexcept;
void release() noexcept;
}
