#include "controller_state.hpp"
#include <windows.h>
#include <xinput.h>

namespace vt::controller {
namespace {
using List = int*(*)(int*);
using From = void*(*)(int);
using Button = bool(*)(void*, int);
using Axis = int16_t(*)(void*, int);
using Free = void(*)(void*);
struct Sdl { List list; From from; Button button; Axis axis; Free free; };
const Sdl& sdl() {
    static Sdl f{};
    if (f.list) return f;
    const HMODULE m = GetModuleHandleW(L"SDL3.dll");
    if (!m) return f;
    f.list = reinterpret_cast<List>(GetProcAddress(m, "SDL_GetGamepads"));
    f.from = reinterpret_cast<From>(GetProcAddress(m, "SDL_GetGamepadFromID"));
    f.button = reinterpret_cast<Button>(GetProcAddress(m, "SDL_GetGamepadButton"));
    f.axis = reinterpret_cast<Axis>(GetProcAddress(m, "SDL_GetGamepadAxis"));
    f.free = reinterpret_cast<Free>(GetProcAddress(m, "SDL_free"));
    return f;
}
int quantize(int value) { return value > 9000 || value < -9000 ? value / 4096 : 0; }
uint64_t read_signature() {
    uint64_t value = 1469598103934665603ull;
    const auto mix = [&](uint64_t part) { value = (value ^ part) * 1099511628211ull; };
    for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) != ERROR_SUCCESS) continue;
        const auto& p = state.Gamepad;
        mix(p.wButtons);
        mix(quantize(p.sThumbLX) + 100); mix(quantize(p.sThumbLY) + 100);
        mix(quantize(p.sThumbRX) + 100); mix(quantize(p.sThumbRY) + 100);
        mix(p.bLeftTrigger > 60); mix(p.bRightTrigger > 60);
    }
    const auto& f = sdl();
    if (!f.list || !f.from || !f.button || !f.axis || !f.free) return value;
    int n = 0;
    int* ids = f.list(&n);
    for (int i = 0; ids && i < n; ++i) {
        void* p = f.from(ids[i]);
        if (!p) continue;
        for (int b = 0; b <= 20; ++b) mix(f.button(p, b));
        for (int a = 0; a <= 5; ++a) mix(quantize(f.axis(p, a)) + 100);
    }
    if (ids) f.free(ids);
    return value;
}
}
uint64_t signature() noexcept { return read_signature(); }
}
