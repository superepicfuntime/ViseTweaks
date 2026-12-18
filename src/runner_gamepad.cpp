#include "runner_gamepad.hpp"
#include <windows.h>
#include <atomic>
#include <vector>

namespace vt::gamepad {
namespace {
struct PadState { uint32_t buttons; float lt, rt, lx, ly, rx, ry; };
using PadFn = bool(__stdcall*)(void*, PadState*);
struct Range { uintptr_t from, to; };

shared::Log logger;
std::atomic<uint32_t> injected, connected_calls, in_detour;
PadFn original;
uintptr_t* slot;
bool patching, tried_table;
void log(bool error, const char* text) { if (logger) logger(error, text); }
uint64_t now() { return GetTickCount64(); }
bool __stdcall pad_state(void* self, PadState* out) {
    in_detour.fetch_add(1, std::memory_order_acq_rel);
    const auto fn = original;
    const bool ok = fn ? fn(self, out) : false;
    if (out) {
        if (ok) connected_calls.fetch_add(1, std::memory_order_relaxed);
        const auto buttons = injected.load(std::memory_order_acquire);
        if (buttons) { if (!ok) *out = {}; out->buttons |= buttons; }
        if (buttons || ok) { in_detour.fetch_sub(1, std::memory_order_acq_rel); return true; }
    }
    in_detour.fetch_sub(1, std::memory_order_acq_rel);
    return ok;
}
bool in_code(uintptr_t p, const std::vector<Range>& ranges) {
    for (const auto& r : ranges) if (p >= r.from && p < r.to) return true;
    return false;
}
bool reading_table(const uintptr_t* p, const std::vector<Range>& code) {
    const auto none = p[7];
    if (!in_code(none, code)) return false;
    for (int i = 7; i <= 13; ++i) if (p[i] != none) return false;
    for (int i = 16; i <= 21; ++i) if (p[i] != none) return false;
    if (p[23] != none || p[24] != none) return false;
    for (int i : {0, 3, 14, 15, 22}) if (p[i] == none || !in_code(p[i], code)) return false;
    return p[14] != p[15] && p[15] != p[22];
}
void install_table() {
    if (tried_table) return;
    tried_table = true;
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
    if (found.size() != 1) { log(true, "ViseTweaks: could not identify a unique runner gamepad reading table"); return; }
    slot = found[0] + 22;
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) {
        slot = nullptr; log(true, "ViseTweaks: could not protect the runner gamepad reading table"); return;
    }
    original = reinterpret_cast<PadFn>(*slot);
    if (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(slot),
                                         reinterpret_cast<void*>(&pad_state), reinterpret_cast<void*>(original)) !=
        reinterpret_cast<void*>(original)) {
        VirtualProtect(slot, sizeof(*slot), old, &old); slot = nullptr;
        log(true, "ViseTweaks: runner gamepad reading table changed during installation"); return;
    }
    VirtualProtect(slot, sizeof(*slot), old, &old);
    patching = true;
    log(false, "ViseTweaks: runner gamepad input connected");
}

void stop_patch() {
    if (!slot) return;
    DWORD old = 0;
    if (!VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old)) {
        log(true, "ViseTweaks: could not restore the runner gamepad reading table"); return;
    }
    if (InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(slot),
                                         reinterpret_cast<void*>(original), reinterpret_cast<void*>(&pad_state)) !=
        reinterpret_cast<void*>(&pad_state)) {
        VirtualProtect(slot, sizeof(*slot), old, &old);
        log(true, "ViseTweaks: runner gamepad reading table changed; leaving it untouched"); return;
    }
    VirtualProtect(slot, sizeof(*slot), old, &old);
    if (in_detour.load(std::memory_order_acquire)) {
        const auto until = now() + 2000;
        while (in_detour.load(std::memory_order_acquire) && now() < until) Sleep(1);
        if (in_detour.load(std::memory_order_acquire)) {
            HMODULE module = nullptr;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              reinterpret_cast<LPCWSTR>(&pad_state), &module);
            log(true, "ViseTweaks: a runner input call outlived shutdown; module pinned for process safety");
        }
    }
    slot = nullptr; patching = false;
}
}
void start(shared::Log log) noexcept { logger = log; tried_table = false; injected = 0; connected_calls = 0; }
void stop() noexcept { injected = 0; stop_patch(); logger = nullptr; }
void tick() noexcept { if (!patching) install_table(); }
bool connected() noexcept { return patching; }
bool has_reads() noexcept { return connected_calls.load() != 0; }
void press(uint32_t buttons) noexcept { injected = buttons; }
void release() noexcept { injected = 0; }
}
