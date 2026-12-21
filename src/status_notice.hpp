#pragma once
#include <vise.hpp>

namespace vt::notice {
enum class Message { None, SaveUnavailable, QuitFailed, SaveStarted, QuitStarted };
void reset() noexcept;
void show(Message message) noexcept;
void clear(Message message) noexcept;
void tick() noexcept;
void draw(const vise_draw_api_v1* draw) noexcept;
const char* title(Message message) noexcept;
const char* detail(Message message) noexcept;
bool platform_start() noexcept;
void platform_stop() noexcept;
void platform_show(Message message) noexcept;
void platform_hide() noexcept;
}
