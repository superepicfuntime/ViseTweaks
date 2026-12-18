#pragma once
namespace vt::save {
bool find_root() noexcept;
bool snapshot() noexcept;
bool changed() noexcept;
void reset() noexcept;
}
