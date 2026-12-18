#pragma once
#include <windows.h>

namespace vt::window {
HWND find() noexcept;
bool foreground(HWND window) noexcept;
bool available(HWND window) noexcept;
bool flat(HWND window) noexcept;
}
