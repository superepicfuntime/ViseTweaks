#pragma once
#include <cstddef>
#include <cstdint>
namespace vt::pause {
enum Action { ScriptSave, ManualSave, ManualStatus, Writes, Busy };
bool call(int action, uint64_t& out) noexcept;
bool enabled() noexcept;
void observe_writes(uint64_t value) noexcept;
bool native_matches(const uint8_t* bytes, std::size_t size, uint64_t hash) noexcept;
}
