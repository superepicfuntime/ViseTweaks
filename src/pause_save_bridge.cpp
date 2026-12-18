#include "pause_save_bridge.hpp"
#include "shared.hpp"
#include <vise_natives.hpp>
#include <windows.h>
#include <atomic>
#include <cstring>
#include <mutex>

namespace vt::pause {
namespace {
constexpr uint8_t native_prefix[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00};
struct NativeCall { uint64_t* args; uint64_t* result; int32_t count; int32_t reserved; };
using Native = void (*)(NativeCall*);
struct Target { uint64_t rva, hash; int32_t args; Native fn; };
Target targets[] = {
    {0x04461180u, vise::natives::MISC::_REQUEST_SCRIPT_SAVE, 0, nullptr},
    {0x03E8EB30u, vise::natives::MISC::_PLM_QUEUE_SAVEGAME_OPERATION, 1, nullptr},
    {0x03E87D00u, vise::natives::MISC::_GET_STATUS_OF_SAVEGAME_OPERATION, 1, nullptr},
    {0u, 0u, 0, nullptr},
    {0x044600C0u, vise::natives::MISC::_IS_SAVE_IN_PROGRESS, 0, nullptr},
};
std::atomic<uint64_t> observed_writes;
bool resolved, available;
std::mutex resolve_mutex;

bool matches_native(const uint8_t* bytes, std::size_t size, uint64_t hash) noexcept {
    if (!bytes || size < 96 || std::memcmp(bytes, native_prefix, sizeof(native_prefix)) != 0) return false;
    for (std::size_t i = sizeof(native_prefix); i + sizeof(hash) <= 96; ++i) {
        if (std::memcmp(bytes + i, &hash, sizeof(hash)) == 0) return true;
    }
    return false;
}

bool resolve() noexcept {
    std::lock_guard lock(resolve_mutex);
    if (resolved) return available;
    const auto* host = shared::host();
    if (!host || host->size < offsetof(vise_host_api_v1, target_image) + sizeof(host->target_image) ||
        !host->target_image) return false;
    vise_target_image_info_v1 target{};
    target.size = sizeof(target);
    if (host->target_image(host->ctx, &target) != VISE_OK) return false;
    resolved = true;
    if (vise::view(target.build) != "1.0.2.1") return false;
    for (auto& entry : targets) {
        if (!entry.rva) continue;
        if (entry.rva + 96 > target.image_size) return false;
        auto* fn = reinterpret_cast<void*>(static_cast<uintptr_t>(target.base_address + entry.rva));
        uint8_t bytes[96]{};
        SIZE_T count = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), fn, bytes, sizeof(bytes), &count) ||
            count != sizeof(bytes) || !matches_native(bytes, count, entry.hash)) return false;
        entry.fn = reinterpret_cast<Native>(fn);
    }
    available = true;
    return true;
}

bool invoke(Native fn, NativeCall& call) noexcept {
    __try { fn(&call); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
}

bool native_matches(const uint8_t* bytes, std::size_t size, uint64_t hash) noexcept {
    return matches_native(bytes, size, hash);
}
bool enabled() noexcept {
    wchar_t value[16]{};
    const auto n = GetEnvironmentVariableW(L"VISETWEAKS_PAUSE_SAVE", value, 16);
    return !n || n >= 16 || (wcscmp(value, L"0") != 0 && _wcsicmp(value, L"false") != 0);
}
bool call(int action, uint64_t& out) noexcept {
    const auto module = GetModuleHandleW(L"vise_core.dll");
    if (module) {
        using Fn = int(__cdecl*)(int32_t, uint64_t*);
        const auto fn = reinterpret_cast<Fn>(GetProcAddress(module, "vise_core_pause_save"));
        if (fn && fn(action, &out)) return true;
    }
    if (action < ScriptSave || action > Busy || !resolve()) return false;
    if (action == Writes) { out = observed_writes.load(); return true; }
    const auto& target = targets[action];
    alignas(32) uint64_t args[1]{};
    alignas(32) uint64_t result[16]{};
    NativeCall call{args, result, target.args, 0};
    if (!invoke(target.fn, call)) return false;
    out = result[0];
    return true;
}

void observe_writes(uint64_t value) noexcept { observed_writes = value; }
}
