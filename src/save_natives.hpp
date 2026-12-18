#pragma once
#include <cstdint>

namespace vt::save {
bool request(bool manual) noexcept;
uint64_t writes() noexcept;
bool busy() noexcept;
bool status(int& out) noexcept;
}
