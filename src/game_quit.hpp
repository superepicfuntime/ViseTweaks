#pragma once
#include "shared.hpp"

namespace vt::desktop {
bool start(shared::Log log) noexcept;
void stop() noexcept;
bool quit() noexcept;
void check_timeout() noexcept;
}
