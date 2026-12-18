#include "pause_save_bridge.hpp"
#include <windows.h>
namespace vt::pause {
bool enabled() noexcept {
    wchar_t value[16]{};
    const auto n = GetEnvironmentVariableW(L"VISETWEAKS_PAUSE_SAVE", value, 16);
    return !n || n >= 16 || (wcscmp(value, L"0") != 0 && _wcsicmp(value, L"false") != 0);
}
bool call(int action, uint64_t& out) noexcept {
    const auto module = GetModuleHandleW(L"vise_core.dll");
    if (!module) return false;
    using Fn = int(__cdecl*)(int32_t, uint64_t*);
    const auto fn = reinterpret_cast<Fn>(GetProcAddress(module, "vise_core_pause_save"));
    return fn && fn(action, &out) != 0;
}
}
