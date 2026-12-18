#pragma once
#include <vise.hpp>

namespace vt::pause_menu {
void reset() noexcept;
void tick(double dt) noexcept;
void stop() noexcept;
}
