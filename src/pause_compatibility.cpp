#include "pause_compatibility.hpp"
#include "pause_order.hpp"
#include "shared.hpp"
#include <windows.h>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <limits>
#include <mutex>
#include <string>

namespace vt::pause_compat {
namespace {
constexpr uint64_t copy_rva = 0x40786E0u, gain_rva = 0x230B790u, loss_rva = 0x230B540u;
constexpr uint64_t panel_rva = 0x593240u;
constexpr uint64_t row_vtable_rva = 0x6310470u;
constexpr uint64_t text_vtable_rva = 0x61A2C90u, derived_text_rva = 0x61A38E0u;
constexpr uint64_t text_lookup_rva = 0x37580D0u;
constexpr uint32_t settings_label = 0x2226FB22u;
constexpr uint32_t text_hash_first = 0x4C415251u;
constexpr char settings_name_text[] = "PREFAB_List_Item_Settings";
constexpr uint8_t copy_bytes[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20};
constexpr uint8_t gain_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38};
constexpr uint8_t loss_bytes[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x40};
constexpr uint8_t panel_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x7C, 0x24, 0x24};

using CopyFn = void* (*)(void*);
using GainFn = void (*)(void*);
using LossFn = void (*)(void*, uint8_t);
using PanelFn = void* (*)(void*);
CopyFn original_copy;
GainFn original_gain;
LossFn original_loss;
PanelFn original_panel;
vise_handle_t copy_hook, gain_hook, loss_hook, panel_hook;
std::atomic<uint64_t> image_base;
std::atomic<bool> started, warned, checked;
std::atomic<uint32_t> sequence;
Focus focus;
std::mutex focus_mutex;
std::mutex order_mutex;
pause_order::Order order;
void* order_parent;
void* order_array;
uint64_t last_order_tick;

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

bool is_text(void* widget) noexcept {
    void* vtable = nullptr;
    if (!field(widget, 0, vtable)) return false;
    const auto rva = reinterpret_cast<uintptr_t>(vtable) - image_base.load();
    return rva == text_vtable_rva || rva == derived_text_rva;
}

bool panel_type(void* widget) noexcept {
    void* vtable = nullptr;
    if (!field(widget, 0, vtable)) return false;
    const auto rva = reinterpret_cast<uintptr_t>(vtable) - image_base.load();
    return rva == row_vtable_rva || rva == 0x61A1AC0u || rva == 0x631AD00u ||
           rva == 0x63100A0u || rva == 0x61A0F90u || rva == 0x61A7660u;
}

bool children(void* node, void**& array, uint32_t& count) noexcept {
    if (!panel_type(node) || !field(node, 0x16c, count) || !field(node, 0x170, array)) return false;
    return count && count <= 12 && array;
}

bool label_text(void* address, std::string& label) noexcept {
    if (!address) return false;
    char text[256]{};
    for (std::size_t i = 0; i < sizeof(text); ++i) {
        if (!read(static_cast<uint8_t*>(address) + i, text + i, 1)) return false;
        if (!text[i]) {
            if (!i) return false;
            label.assign(text, i);
            return true;
        }
        const auto byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x20 || byte == 0x7f) return false;
    }
    return false;
}

bool from_core(void* address) noexcept {
    HMODULE owner = nullptr;
    return address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                         GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                         reinterpret_cast<LPCWSTR>(address), &owner) &&
           owner == GetModuleHandleW(L"vise_core.dll");
}

void* lookup(uint32_t hash) noexcept {
    if (hash < text_hash_first || hash >= text_hash_first + 256 || !image_base.load()) return nullptr;
    auto* address = reinterpret_cast<void*>(static_cast<uintptr_t>(image_base.load() + text_lookup_rva));
    uint8_t prefix[6]{};
    if (!read(address, prefix, sizeof(prefix)) || prefix[0] != 0xff || prefix[1] != 0x25) return nullptr;
    void* detour = nullptr;
    if (!field(address, 6, detour) || !from_core(detour)) return nullptr;
    using Lookup = void* (*)(void*, uint32_t, uint8_t, void*);
    const auto fn = reinterpret_cast<Lookup>(address);
    __try { return fn(nullptr, hash, 0, nullptr); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

bool text_label(void* node, std::string& label, unsigned depth = 0) noexcept {
    if (!node || depth > 8) return false;
    if (is_text(node)) {
        uint32_t hash = 0;
        if (field(node, 0x198, hash)) {
            void* entry = lookup(hash);
            void* vtable = nullptr;
            void* text = nullptr;
            if (entry && field(entry, 0, vtable) && from_core(vtable) &&
                field(entry, 8, text) && label_text(text, label)) return true;
        }
        void* resolved = nullptr;
        if (field(node, 0x190, resolved) && resolved) {
            void* candidates[] = {resolved, nullptr, nullptr};
            field(resolved, 8, candidates[1]);
            field(resolved, 0x18, candidates[2]);
            for (auto* candidate : candidates) {
                if (label_text(candidate, label)) return true;
            }
        }
        return false;
    }
    void** array = nullptr;
    uint32_t count = 0;
    if (!children(node, array, count)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        void* child = nullptr;
        if (read(array + i, &child, sizeof(child)) && text_label(child, label, depth + 1)) return true;
    }
    return false;
}

bool stock_settings(void* node, unsigned depth = 0) noexcept {
    if (!node || depth > 8) return false;
    if (is_text(node)) {
        uint32_t label = 0;
        return field(node, 0x198, label) && label == settings_label;
    }
    void** array = nullptr;
    uint32_t count = 0;
    if (!children(node, array, count)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        void* child = nullptr;
        if (read(array + i, &child, sizeof(child)) && stock_settings(child, depth + 1)) return true;
    }
    return false;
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

void* panel_detour(void* widget) {
    void* result = original_panel ? original_panel(widget) : nullptr;
    if (!result) return result;
    void** array = nullptr;
    uint32_t count = 0;
    if (!children(widget, array, count) || count < 7) return result;
    unsigned row = 0;
    for (uint32_t i = 0; i < count; ++i) {
        void* child = nullptr;
        if (!read(array + i, &child, sizeof(child)) || !is_row(child)) continue;
        if (row++ == 5 && stock_settings(child)) {
            std::lock_guard lock(order_mutex);
            if (order_parent != widget || order_array != array) {
                order_parent = widget;
                order_array = array;
                last_order_tick = 0;
            }
            break;
        }
    }
    return result;
}

bool register_hook(uint64_t rva, void* detour, void** original, const uint8_t* expected,
                   uint32_t size, vise_handle_t& handle) noexcept {
    const auto* host = shared::host();
    if (handle.id || !host || host->size < offsetof(vise_host_api_v1, register_hook) + sizeof(host->register_hook) ||
        !host->register_hook) return false;
    vise_hook_desc_v1 desc{sizeof(desc), 0, rva, detour, original, expected, size, 0};
    return host->register_hook(host->ctx, &desc, &handle) == VISE_OK;
}

void configure_order() noexcept {
    order.reset();
    wchar_t path[MAX_PATH]{};
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&start), &module) &&
        GetModuleFileNameW(module, path, MAX_PATH)) {
        auto* separator = wcsrchr(path, L'\\');
        if (separator) {
            wcscpy_s(separator + 1, MAX_PATH - static_cast<size_t>(separator + 1 - path), L"ViseTweaks-pause-order.ini");
            std::ifstream file(path);
            std::string line;
            while (std::getline(file, line)) {
                const auto leading = line.find_first_not_of(" \t\r");
                if (leading == std::string::npos || line[leading] == '#' || line[leading] == ';' ||
                    line[leading] == '[') continue;
                const auto equals = line.find('=');
                if (equals != std::string::npos) line.erase(0, equals + 1);
                std::size_t from = 0;
                for (;;) {
                    const auto comma = line.find(',', from);
                    auto label = line.substr(from, comma == std::string::npos ? comma : comma - from);
                    const auto first = label.find_first_not_of(" \t\r");
                    const auto last = label.find_last_not_of(" \t\r");
                    if (first != std::string::npos) order.add(label.substr(first, last - first + 1));
                    if (comma == std::string::npos) break;
                    from = comma + 1;
                }
            }
        }
    }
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
    { std::lock_guard lock(order_mutex); order_parent = order_array = nullptr; configure_order(); }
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
    const bool panel = register_hook(panel_rva, reinterpret_cast<void*>(&panel_detour),
                                     reinterpret_cast<void**>(&original_panel), panel_bytes, sizeof(panel_bytes), panel_hook);
    checked = copy && gain && loss && panel;
    if (!checked && !warned.exchange(true))
        shared::log(VISE_LOG_WARN, "ViseTweaks: standalone pause-menu compatibility hooks were unavailable");
    if (checked) shared::log(VISE_LOG_INFO, "ViseTweaks: standalone pause-menu identity, focus and ordering hooks installed");
}

void hud() noexcept {
    if (!started || !panel_hook.id) return;
    const auto now = GetTickCount64();
    std::lock_guard lock(order_mutex);
    if (!order_parent || !order_array || (last_order_tick && now - last_order_tick < 200)) return;
    last_order_tick = now;
    auto* array = static_cast<void**>(order_array);
    uint32_t count = 0;
    void** current_array = nullptr;
    if (!field(order_parent, 0x16c, count) || count > 12 ||
        !field(order_parent, 0x170, current_array) || current_array != array) return;
    std::array<void*, 12> original{};
    std::array<std::size_t, 12> slots{};
    std::array<pause_order::Row, 12> rows{};
    std::array<std::string, 12> labels{};
    std::size_t row_count = 0, mod_count = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (!read(array + i, &original[i], sizeof(void*))) return;
        if (!is_row(original[i])) continue;
        if (row_count++ < 6) {
            if (row_count == 6 && !stock_settings(original[i])) return;
            continue;
        }
        if (!text_label(original[i], labels[mod_count])) return;
        slots[mod_count] = i;
        rows[mod_count] = {original[i], labels[mod_count]};
        ++mod_count;
    }
    if (mod_count < 2) return;
    order.sort(rows.data(), mod_count);
    for (std::size_t i = 0; i < mod_count; ++i) {
        if (original[slots[i]] == rows[i].widget) continue;
        SIZE_T written = 0;
        if (!WriteProcessMemory(GetCurrentProcess(), array + slots[i], &rows[i].widget, sizeof(void*), &written) ||
            written != sizeof(void*)) return;
    }
}

void stop() noexcept {
    if (!started.exchange(false)) return;
    unregister(copy_hook);
    unregister(gain_hook);
    unregister(loss_hook);
    unregister(panel_hook);
    { std::lock_guard lock(focus_mutex); focus = {}; }
    { std::lock_guard lock(order_mutex); order_parent = order_array = nullptr; order.reset(); }
    checked = false;
    warned = false;
}
}
