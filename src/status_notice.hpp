#pragma once
#include <vise.hpp>

namespace vt::notice {
enum class Message { None, SaveUnavailable, QuitFailed, SaveStarted, QuitStarted };
void reset() noexcept;
void show(Message message) noexcept;
void clear(Message message) noexcept;
void draw(const vise_draw_api_v1* draw) noexcept;
}
