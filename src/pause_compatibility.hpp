#pragma once
#include <cstddef>
#include <cstdint>

namespace vt::pause_compat {
struct Focus {
    void* previous = nullptr;
    bool gain(void* widget) noexcept;
    void loss(void* widget) noexcept;
};

bool clone_name(char* buffer, std::size_t size, uint32_t sequence) noexcept;
void start() noexcept;
void tick() noexcept;
void hud() noexcept;
void stop() noexcept;
}
