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
    static Sdl functions{};
    if (functions.list) return functions;
    const HMODULE module = GetModuleHandleW(L"SDL3.dll");
    if (!module) return functions;
    functions.list = reinterpret_cast<List>(GetProcAddress(module, "SDL_GetGamepads"));
    functions.from = reinterpret_cast<From>(GetProcAddress(module, "SDL_GetGamepadFromID"));
    functions.button = reinterpret_cast<Button>(GetProcAddress(module, "SDL_GetGamepadButton"));
    functions.axis = reinterpret_cast<Axis>(GetProcAddress(module, "SDL_GetGamepadAxis"));
    functions.free = reinterpret_cast<Free>(GetProcAddress(module, "SDL_free"));
    return functions;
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
    const auto& functions = sdl();
    if (!functions.list || !functions.from || !functions.button || !functions.axis || !functions.free) return value;
    int count = 0;
    int* ids = functions.list(&count);
    for (int i = 0; ids && i < count; ++i) {
        void* pad = functions.from(ids[i]);
        if (!pad) continue;
        for (int button = 0; button <= 20; ++button) mix(functions.button(pad, button));
        for (int axis = 0; axis <= 5; ++axis) mix(quantize(functions.axis(pad, axis)) + 100);
    }
    if (ids) functions.free(ids);
    return value;
}
}
uint64_t signature() noexcept { return read_signature(); }
}
