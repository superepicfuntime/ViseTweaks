#include "runner_gamepad.hpp"
#include "input_blocking.hpp"
#include <windows.h>
#include <atomic>
#include <mutex>
#include <vector>

namespace vt::gamepad {
namespace {
struct PadState { uint32_t buttons; float lt, rt, lx, ly, rx, ry; };
using PadFn = bool(__stdcall*)(void*, PadState*);
using KeyCountFn = uint32_t(__stdcall*)(void*);
using KeyStateFn = uint32_t(__stdcall*)(void*, uint32_t, void*);
struct Range { uintptr_t from, to; };

shared::Log logger;
std::atomic<uint32_t> injected, connected_calls, in_detour;
PadFn original_pad;
KeyCountFn original_key_count;
KeyStateFn original_key_state;
uintptr_t* pad_slot;
uintptr_t* key_count_slot;
uintptr_t* key_state_slot;
bool installed, table_checked;
std::mutex block_mutex;
InputBlock input_block;
bool key_blocked() noexcept {
    std::lock_guard lock(block_mutex);
    return input_block.blocked(shared::tick_ms());
}
uint32_t __stdcall key_count(void* self) {
    in_detour.fetch_add(1, std::memory_order_acq_rel);
    const auto fn = original_key_count;
    const auto result = key_blocked() ? 0u : (fn ? fn(self) : 0u);
    in_detour.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}
uint32_t __stdcall key_state(void* self, uint32_t n, void* out) {
    in_detour.fetch_add(1, std::memory_order_acq_rel);
    const auto fn = original_key_state;
    const auto result = key_blocked() ? 0u : (fn ? fn(self, n, out) : 0u);
    in_detour.fetch_sub(1, std::memory_order_acq_rel);
    return result;
}
bool __stdcall pad_state(void* self, PadState* out) {
    in_detour.fetch_add(1, std::memory_order_acq_rel);
    const auto fn = original_pad;
    const bool ok = fn ? fn(self, out) : false;
    if (out) {
        if (ok) connected_calls.fetch_add(1, std::memory_order_relaxed);
        const auto buttons = injected.load(std::memory_order_acquire);
        bool blocked = false;
        {
            std::lock_guard lock(block_mutex);
            const auto real = ok ? out->buttons : 0;
            const auto at = shared::tick_ms();
            const auto filtered = input_block.filter(real, at);
            blocked = input_block.blocked(at);
            if (blocked) {
                if (!ok) *out = {};
                out->buttons = 0;
                out->lt = out->rt = out->lx = out->ly = out->rx = out->ry = 0;
            } else if (ok) out->buttons = filtered;
        }
        // The mod's B fallback must pass through even while real controller input is blocked.
        if (buttons) { if (!ok) *out = {}; out->buttons |= buttons; }
        if (buttons || ok || blocked) { in_detour.fetch_sub(1, std::memory_order_acq_rel); return true; }
    }
    in_detour.fetch_sub(1, std::memory_order_acq_rel);
    return ok;
}
bool in_code(uintptr_t p, const std::vector<Range>& ranges) {
    for (const auto& r : ranges) if (p >= r.from && p < r.to) return true;
    return false;
}
bool reading_table(const uintptr_t* p, const std::vector<Range>& code) {
    // The runner's 25-entry input vtable has a distinctive repeated no-op pattern.
    const auto none = p[7];
    if (!in_code(none, code)) return false;
    for (int i = 7; i <= 13; ++i) if (p[i] != none) return false;
    for (int i = 16; i <= 21; ++i) if (p[i] != none) return false;
    if (p[23] != none || p[24] != none) return false;
    for (int i : {0, 3, 14, 15, 22}) if (p[i] == none || !in_code(p[i], code)) return false;
    return p[14] != p[15] && p[15] != p[22];
}
void install_table() {
    if (table_checked) return;
    table_checked = true;
    wchar_t path[MAX_PATH]{};
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return;
    const wchar_t* name = wcsrchr(path, L'\\'); name = name ? name + 1 : path;
    if (_wcsicmp(name, L"vodka.exe") != 0) return;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return;
    const auto* sec = IMAGE_FIRST_SECTION(nt);
    std::vector<Range> code, data;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const Range r{base + sec[i].VirtualAddress, base + sec[i].VirtualAddress + sec[i].Misc.VirtualSize};
        if (sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) code.push_back(r);
        else if (sec[i].Characteristics & IMAGE_SCN_MEM_READ) data.push_back(r);
    }
    std::vector<uintptr_t*> found;
    for (const auto& r : data)
        for (uintptr_t p = (r.from + 7) & ~uintptr_t(7); p + 25 * 8 <= r.to; p += 8)
            if (reading_table(reinterpret_cast<const uintptr_t*>(p), code)) found.push_back(reinterpret_cast<uintptr_t*>(p));
    if (found.size() != 1) { shared::log_if(logger, true, "ViseTweaks: could not identify a unique runner gamepad reading table"); return; }
    pad_slot = found[0] + 22;
    key_count_slot = found[0] + 14;
    key_state_slot = found[0] + 15;
    DWORD old = 0;
    if (!VirtualProtect(pad_slot, sizeof(*pad_slot), PAGE_READWRITE, &old)) {
        pad_slot = nullptr; shared::log_if(logger, true, "ViseTweaks: could not protect the runner gamepad reading table"); return;
    }
    original_pad = reinterpret_cast<PadFn>(*pad_slot);
    original_key_count = reinterpret_cast<KeyCountFn>(*key_count_slot);
    original_key_state = reinterpret_cast<KeyStateFn>(*key_state_slot);
    DWORD key_old = 0;
    if (VirtualProtect(key_count_slot, 2 * sizeof(*key_count_slot), PAGE_READWRITE, &key_old)) {
        InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(key_count_slot),
            reinterpret_cast<void*>(&key_count), reinterpret_cast<void*>(original_key_count));
        InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(key_state_slot),
            reinterpret_cast<void*>(&key_state), reinterpret_cast<void*>(original_key_state));
        VirtualProtect(key_count_slot, 2 * sizeof(*key_count_slot), key_old, &key_old);
    } else shared::log_if(logger, true, "ViseTweaks: could not protect runner keyboard reads; controller blocking remains available");
    if (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(pad_slot),
                                         reinterpret_cast<void*>(&pad_state), reinterpret_cast<void*>(original_pad)) !=
        reinterpret_cast<void*>(original_pad)) {
        VirtualProtect(pad_slot, sizeof(*pad_slot), old, &old); pad_slot = nullptr;
        shared::log_if(logger, true, "ViseTweaks: runner gamepad reading table changed during installation"); return;
    }
    VirtualProtect(pad_slot, sizeof(*pad_slot), old, &old);
    installed = true;
    shared::log_if(logger, false, "ViseTweaks: runner gamepad input connected");
}

void stop_patch() {
    if (!pad_slot) return;
    if (key_count_slot && key_state_slot) {
        DWORD old = 0;
        if (VirtualProtect(key_count_slot, 2 * sizeof(*key_count_slot), PAGE_READWRITE, &old)) {
            InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(key_count_slot),
                reinterpret_cast<void*>(original_key_count), reinterpret_cast<void*>(&key_count));
            InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(key_state_slot),
                reinterpret_cast<void*>(original_key_state), reinterpret_cast<void*>(&key_state));
            VirtualProtect(key_count_slot, 2 * sizeof(*key_count_slot), old, &old);
        }
        key_count_slot = key_state_slot = nullptr;
    }
    DWORD old = 0;
    if (!VirtualProtect(pad_slot, sizeof(*pad_slot), PAGE_READWRITE, &old)) {
        shared::log_if(logger, true, "ViseTweaks: could not restore the runner gamepad reading table"); return;
    }
    if (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(pad_slot),
                                         reinterpret_cast<void*>(original_pad), reinterpret_cast<void*>(&pad_state)) !=
        reinterpret_cast<void*>(&pad_state)) {
        VirtualProtect(pad_slot, sizeof(*pad_slot), old, &old);
        shared::log_if(logger, true, "ViseTweaks: runner gamepad reading table changed; leaving it untouched"); return;
    }
    VirtualProtect(pad_slot, sizeof(*pad_slot), old, &old);
    if (in_detour.load(std::memory_order_acquire)) {
        const auto until = shared::tick_ms() + 2000;
        while (in_detour.load(std::memory_order_acquire) && shared::tick_ms() < until) Sleep(1);
        if (in_detour.load(std::memory_order_acquire)) {
            // A live detour cannot be unloaded, even if shutdown has already restored the table.
            if (shared::module_for(reinterpret_cast<const void*>(&pad_state), true))
                shared::log_if(logger, true, "ViseTweaks: a runner input call outlived shutdown; module pinned for process safety");
            else shared::log_if(logger, true, "ViseTweaks: could not pin the module after a runner input call outlived shutdown");
        }
    }
    pad_slot = nullptr; installed = false;
}
}
void start(shared::Log log) noexcept {
    logger = log; table_checked = false; injected = 0; connected_calls = 0;
    std::lock_guard lock(block_mutex);
    input_block.reset();
}
void stop() noexcept { injected = 0; block(false); stop_patch(); logger = nullptr; }
void tick() noexcept { if (!installed) install_table(); }
bool connected() noexcept { return installed; }
bool has_reads() noexcept { return connected_calls.load() != 0; }
void press(uint32_t buttons) noexcept { injected = buttons; }
void release() noexcept { injected = 0; }
void block(bool on) noexcept {
    std::lock_guard lock(block_mutex);
    if (on) input_block.start();
    else input_block.stop(shared::tick_ms());
}
}
