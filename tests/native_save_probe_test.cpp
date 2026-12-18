#include "pause_save_bridge.hpp"
#include <vise_natives.hpp>
#include <cstdio>
#include <cstring>

#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
    uint8_t bytes[96]{0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00};
    const auto hash = vise::natives::MISC::_REQUEST_SCRIPT_SAVE;
    std::memcpy(bytes + 64, &hash, sizeof(hash));
    REQUIRE(vt::pause::native_matches(bytes, sizeof(bytes), hash));
    REQUIRE(!vt::pause::native_matches(bytes, 95, hash));
    REQUIRE(!vt::pause::native_matches(bytes, sizeof(bytes), vise::natives::MISC::_PLM_QUEUE_SAVEGAME_OPERATION));
    bytes[0] = 0;
    REQUIRE(!vt::pause::native_matches(bytes, sizeof(bytes), hash));
    REQUIRE(!vt::pause::native_matches(nullptr, sizeof(bytes), hash));
    std::puts("PASS standalone native verification");
}
