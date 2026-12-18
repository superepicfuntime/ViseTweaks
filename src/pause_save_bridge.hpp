#pragma once
#include <cstdint>
namespace vt::pause {
enum Action { ScriptSave, ManualSave, ManualStatus, Writes, Busy };
bool call(int action, uint64_t& out) noexcept;
bool enabled() noexcept;
}
