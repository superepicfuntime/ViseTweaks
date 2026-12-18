#pragma once
#include "shared.hpp"
#include <windows.h>

namespace vt::cursor {
void start(shared::Log log) noexcept;
void stop() noexcept;
void tick(HWND window) noexcept;
void show(bool visible) noexcept;
void refresh() noexcept;
}
