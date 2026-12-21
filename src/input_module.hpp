#pragma once
#include "shared.hpp"
namespace vt::input {
bool start(shared::Log log) noexcept;
void stop() noexcept;
void tick() noexcept;
void tick_fallback() noexcept;
void request_back() noexcept;
void block(bool on) noexcept;
}