#include "pause_compatibility.hpp"
#include "shared.hpp"
#include <windows.h>
#include <atomic>
#include <cstring>
#include <limits>
#include <mutex>

namespace vt::pause_compat {
namespace {
constexpr uint64_t copy_rva = 0x40786E0u, gain_rva = 0x230B790u, loss_rva = 0x230B540u;
constexpr uint64_t row_vtable_rva = 0x6310470u;
constexpr char settings_name_text[] = "PREFAB_List_Item_Settings";
constexpr uint8_t copy_bytes[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20};
constexpr uint8_t gain_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38};
constexpr uint8_t loss_bytes[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40};

using CopyFn = void* (*)(void*);
using GainFn = void (*)(void*);
using LossFn = void (*)(void*, uint8_t);
CopyFn original_copy;
GainFn original_gain;
LossFn original_loss;
vise_handle_t copy_hook, gain_hook, loss_hook;
std::atomic<uint64_t> image_base;
std::atomic<bool> started, warned, checked;
std::atomic<uint32_t> sequence;
Focus focus;
std::mutex focus_mutex;

bool read(void* address, void* output, std::size_t size) noexcept {
    if (!address || !output || !size) return false;
    SIZE_T count = 0;
    return ReadProcessMemory(GetCurrentProcess(), address, output, size, &count) && count == size;
}

template <class T> bool field(void* node, std::size_t offset, T& value) noexcept {
    if (!node) return false;
    return read(static_cast<uint8_t*>(node) + offset, &value, sizeof(value));
}

bool is_row(void* widget) noexcept {
    void* vtable = nullptr;
    return field(widget, 0, vtable) && reinterpret_cast<uintptr_t>(vtable) == image_base.load() + row_vtable_rva;
}

struct Name { void* bytes; uint32_t size, capacity; };
Name name_node(void* row) noexcept {
    void* node = nullptr;
    if (!field(row, 0x48, node)) return {};
    for (unsigned i = 0; node && i < 64; ++i) {
        void* tag = nullptr;
        if (!field(node, 0, tag) || !tag) return {};
        char text[5]{};
        if (!read(tag, text, sizeof(text))) return {};
        if (std::memcmp(text, "Name", 5) == 0) {
            uint8_t flags = 0;
            Name value{};
            if (!field(node, 0x1a, flags) || !(flags & 0x20) ||
                !field(node, 0x50, value.bytes) || !field(node, 0x58, value.size) ||
                !field(node, 0x5c, value.capacity))
                return {};
            return value;
        }
        if (!field(node, 0x30, node)) return {};
    }
    return {};
}

bool is_settings_name(const Name& name) noexcept {
    if (!name.bytes || name.size != sizeof(settings_name_text) + 1 || name.capacity < name.size) return false;
    char text[sizeof(settings_name_text)]{};
    return read(name.bytes, text, sizeof(text)) && std::memcmp(text, settings_name_text, sizeof(text)) == 0;
}

void* copy_detour(void* source) {
    void* copy = original_copy ? original_copy(source) : nullptr;
    if (!copy || !is_settings_name(name_node(source))) return copy;
    const auto source_name = name_node(source);
    const auto copy_name = name_node(copy);
    if (copy_name.bytes == source_name.bytes || !is_settings_name(copy_name)) return copy;
    char text[sizeof(settings_name_text) + 1]{};
    if (!read(copy_name.bytes, text, sizeof(text))) return copy;
    const auto id = sequence.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!clone_name(text, sizeof(text), id)) return copy;
    SIZE_T written = 0;
    if (!WriteProcessMemory(GetCurrentProcess(), copy_name.bytes, text, sizeof(settings_name_text) - 1, &written) ||
        written != sizeof(settings_name_text) - 1) {
        if (!warned.exchange(true))
            shared::log(VISE_LOG_WARN, "ViseTweaks: could not give a copied pause row its own identity");
    }
    return copy;
}

void gain_detour(void* widget) {
    if (is_row(widget)) {
        void* stale = nullptr;
        {
            std::lock_guard lock(focus_mutex);
            stale = focus.previous;
            if (!focus.gain(widget)) stale = nullptr;
        }
        if (stale && original_loss)
            original_loss(stale, 0);
    }
    if (original_gain) original_gain(widget);
}

void loss_detour(void* widget, uint8_t reason) {
    if (is_row(widget)) {
        std::lock_guard lock(focus_mutex);
        focus.loss(widget);
    }
    if (original_loss) original_loss(widget, reason);
}

bool register_hook(uint64_t rva, void* detour, void** original, const uint8_t* expected,
                   uint32_t size, vise_handle_t& handle) noexcept {
    const auto* host = shared::host();
    if (handle.id || !host || host->size < offsetof(vise_host_api_v1, register_hook) + sizeof(host->register_hook) ||
        !host->register_hook) return false;
    vise_hook_desc_v1 desc{sizeof(desc), 0, rva, detour, original, expected, size, 0};
    return host->register_hook(host->ctx, &desc, &handle) == VISE_OK;
}

void unregister(vise_handle_t& handle) noexcept {
    const auto* host = shared::host();
    if (host && handle.id && host->size >= offsetof(vise_host_api_v1, unregister_hook) + sizeof(host->unregister_hook) &&
        host->unregister_hook) host->unregister_hook(host->ctx, handle);
    handle = {};
}
}

bool clone_name(char* buffer, std::size_t size, uint32_t id) noexcept {
    constexpr char prefix[] = "PREFAB_List_Item_";
    if (!buffer || size < sizeof(settings_name_text) || id == 0) return false;
    std::memcpy(buffer, prefix, sizeof(prefix) - 1);
    constexpr char hex[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < 8; ++i)
        buffer[sizeof(prefix) - 1 + i] = hex[(id >> (28 - i * 4)) & 15];
    buffer[sizeof(settings_name_text) - 1] = '\0';
    return true;
}

bool Focus::gain(void* widget) noexcept {
    if (!widget || previous == widget) return false;
    const bool stale = previous != nullptr;
    previous = widget;
    return stale;
}
void Focus::loss(void* widget) noexcept { if (previous == widget) previous = nullptr; }

void start() noexcept {
    if (started.exchange(true)) return;
    checked = false;
    sequence = 0;
    { std::lock_guard lock(focus_mutex); focus = {}; }
}

void tick() noexcept {
    if (!started || checked) return;
    const auto* host = shared::host();
    if (!host || !host->query_capability || !host->target_image) return;
    int32_t hooks = 0, ordered = 0;
    host->query_capability(host->ctx, vise::view("hooks"), &hooks);
    host->query_capability(host->ctx, vise::view("pause_menu_order"), &ordered);
    if (!hooks || ordered) { checked = true; return; }
    vise_target_image_info_v1 target{};
    target.size = sizeof(target);
    if (host->target_image(host->ctx, &target) != VISE_OK) return;
    if (vise::view(target.build) != "1.0.2.1") { checked = true; return; }
    image_base = target.base_address;
    const bool copy = register_hook(copy_rva, reinterpret_cast<void*>(&copy_detour),
                                    reinterpret_cast<void**>(&original_copy), copy_bytes, sizeof(copy_bytes), copy_hook);
    const bool gain = register_hook(gain_rva, reinterpret_cast<void*>(&gain_detour),
                                    reinterpret_cast<void**>(&original_gain), gain_bytes, sizeof(gain_bytes), gain_hook);
    const bool loss = register_hook(loss_rva, reinterpret_cast<void*>(&loss_detour),
                                    reinterpret_cast<void**>(&original_loss), loss_bytes, sizeof(loss_bytes), loss_hook);
    checked = copy && gain && loss;
    if (!checked && !warned.exchange(true))
        shared::log(VISE_LOG_WARN, "ViseTweaks: standalone pause-menu compatibility hooks were unavailable");
    if (checked) shared::log(VISE_LOG_INFO, "ViseTweaks: standalone pause-menu identity and focus hooks installed");
}

void stop() noexcept {
    if (!started.exchange(false)) return;
    unregister(copy_hook);
    unregister(gain_hook);
    unregister(loss_hook);
    { std::lock_guard lock(focus_mutex); focus = {}; }
    checked = false;
    warned = false;
}
}
