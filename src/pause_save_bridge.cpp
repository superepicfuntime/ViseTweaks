#include "pause_save_bridge.hpp"
#include "config.hpp"
#include <windows.h>
namespace vt::pause {
bool enabled() noexcept { return config::current().pause_save; }
bool call(int action, uint64_t& out) noexcept {
    // Optional export in the matching VISE core; older cores safely use the controller fallback.
    const auto module = GetModuleHandleW(L"vise_core.dll");
    if (!module) return false;
    using Fn = int(__cdecl*)(int32_t, uint64_t*);
    const auto fn = reinterpret_cast<Fn>(GetProcAddress(module, "vise_core_pause_save"));
    return fn && fn(action, &out) != 0;
}
}
