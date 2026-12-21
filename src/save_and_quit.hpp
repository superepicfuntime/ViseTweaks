#pragma once
#include <vise.hpp>

namespace vt::save_quit {
void reset() noexcept;
void stop() noexcept;
void tick() noexcept;
void background() noexcept;
int32_t VISE_CALL on_quit(void*, vise_handle_t) noexcept;
int32_t VISE_CALL on_save(void*, vise_handle_t) noexcept;
}
