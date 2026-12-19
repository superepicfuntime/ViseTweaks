#include "pause_menu.hpp"
#include "config.hpp"
#include "save_and_quit.hpp"
#include "shared.hpp"
#include <limits>

namespace vt::pause_menu {
namespace {
vise_handle_t quit_handle, save_handle;
bool warned_unavailable, warned_registration;
double retry_seconds;
struct LegacyEntry {
    uint32_t size, flags;
    vise_str_view_t label;
    vise_pause_select_fn on_select;
    vise_pause_command_fn on_command;
    void* user;
};
struct LegacyOrdered { LegacyEntry entry; int32_t order; };
struct LegacyIcon { LegacyOrdered ordered; uint32_t icon; };
static_assert(sizeof(LegacyEntry) == 48 && sizeof(LegacyOrdered) == 56 && sizeof(LegacyIcon) == 64);
constexpr uint32_t ordered_flag = 1u, legacy_icon_flag = 2u, quit_texture_kind = 8u;

vise_status_t capability(const char* name, int32_t& present) noexcept {
    const auto status = shared::host()->query_capability(shared::host()->ctx, vise::view(name), &present);
    if (status == VISE_ERR_NOT_SUPPORTED || status == VISE_ERR_NOT_FOUND) { present = 0; return VISE_OK; }
    return status;
}

bool stock_icon(config::Icon icon, uint32_t& index) noexcept {
    switch (icon) {
    case config::Icon::Settings: index = 5; return true;
    case config::Icon::Map: index = 0; return true;
    case config::Icon::Game: index = 1; return true;
    case config::Icon::Store: index = 2; return true;
    case config::Icon::Help: index = 3; return true;
    case config::Icon::Photo: index = 4; return true;
    default: return false;
    }
}

vise_status_t add_row(const char* label, vise_pause_select_fn callback, vise_handle_t* out,
                      int32_t order, config::Icon icon) {
    const auto* host = shared::host();
    vise_pause_entry_desc_v1 desc{};
    desc.size = host->abi_minor >= 9 ? sizeof(desc) : 48u;
    desc.label = vise::view(label);
    desc.on_select = callback;
#if VISE_ABI_MINOR >= 9
    int32_t ordered = 0;
    auto status = capability("pause_menu_order", ordered);
    if (status != VISE_OK) return status;
    int32_t legacy_icons = 0, quit_texture = 0;
    status = capability("pause_menu_icon", legacy_icons);
    if (status != VISE_OK) return status;
    status = capability("pause_menu_quit_icon", quit_texture);
    if (status != VISE_OK) return status;
    if (legacy_icons && icon != config::Icon::Default) {
        if (host->abi_minor < 11) {
            LegacyEntry legacy{sizeof(LegacyEntry), 0, desc.label, callback, nullptr, nullptr};
            LegacyIcon extended{};
            extended.ordered.entry = legacy;
            extended.ordered.entry.size = sizeof(extended);
            extended.ordered.entry.flags = legacy_icon_flag | (ordered ? ordered_flag : 0u);
            extended.ordered.order = ordered ? order : 0;
            extended.icon = static_cast<uint32_t>(icon);
            return host->register_pause_entry(host->ctx, reinterpret_cast<const vise_pause_entry_desc_v1*>(&extended), out);
        }
        struct Ordered { vise_pause_entry_desc_v1 entry; int32_t order; };
        struct Icon { Ordered ordered; uint32_t icon; };
        Icon extended{};
        extended.ordered.entry = desc;
        extended.ordered.entry.size = sizeof(extended);
        extended.ordered.entry.flags = legacy_icon_flag | (ordered ? ordered_flag : 0u);
        extended.ordered.order = ordered ? order : 0;
        extended.icon = static_cast<uint32_t>(icon);
        return host->register_pause_entry(host->ctx, &extended.ordered.entry, out);
    }
    if (host->abi_minor < 11 && ordered) {
        LegacyEntry legacy{sizeof(LegacyEntry), 0, desc.label, callback, nullptr, nullptr};
        LegacyOrdered extended{legacy, order};
        extended.entry.size = sizeof(extended);
        extended.entry.flags = ordered_flag;
        return host->register_pause_entry(host->ctx, reinterpret_cast<const vise_pause_entry_desc_v1*>(&extended), out);
    }
    if (host->abi_minor >= 9) {
        uint32_t index = 5;
        if (stock_icon(icon, index)) {
            desc.icon_kind = VISE_PAUSE_ICON_STOCK;
            desc.icon_index = index;
        } else if (icon == config::Icon::Quit) {
            if (quit_texture) desc.icon_kind = quit_texture_kind;
        }
    }
    if (ordered) {
        struct Ordered { vise_pause_entry_desc_v1 entry; int32_t order; };
        Ordered extended{};
        extended.entry = desc;
        extended.entry.size = sizeof(extended);
        extended.entry.flags = ordered_flag;
        extended.order = order;
        return host->register_pause_entry(host->ctx, &extended.entry, out);
    }
#endif
    return host->register_pause_entry(host->ctx, &desc, out);
}

void register_rows() {
    const auto& settings = config::current();
    if ((!settings.quit || quit_handle.id) && (!settings.save_and_quit || save_handle.id)) return;
    if (retry_seconds > 0) return;
    retry_seconds = 2.0;
    int32_t available = 0;
    auto status = shared::host()->query_capability(shared::host()->ctx, vise::view("pause_menu"), &available);
    if (status != VISE_OK || !available) {
        if (!warned_unavailable)
            shared::log(VISE_LOG_WARN, "ViseTweaks: native pause menu is not available yet");
        warned_unavailable = true;
        return;
    }
    warned_unavailable = false;
    if (settings.save_and_quit && !save_handle.id)
        status = add_row("Save and Quit", save_quit::on_save, &save_handle,
                         (std::numeric_limits<int32_t>::max)() - 1, settings.save_icon);
    const auto save_status = status;
    if (settings.quit && !quit_handle.id)
        status = add_row("Quit", save_quit::on_quit, &quit_handle,
                         (std::numeric_limits<int32_t>::max)(), settings.quit_icon);
    if (save_status != VISE_OK) status = save_status;
    if (status != VISE_OK) {
        if (!warned_registration)
            shared::log(VISE_LOG_ERROR, "ViseTweaks: could not register the enabled pause-menu rows");
        warned_registration = true;
        return;
    }
    warned_registration = false;
    shared::log(VISE_LOG_INFO, "ViseTweaks: pause-menu rows registered");
}
}
void reset() noexcept {
    quit_handle = {};
    save_handle = {};
    retry_seconds = 0;
    warned_unavailable = warned_registration = false;
}
void tick(double dt) noexcept {
    if (dt > 0 && retry_seconds > 0) retry_seconds -= dt;
    register_rows();
}
void stop() noexcept {
    const auto* host = shared::host();
    if (quit_handle.id)
        shared::report_unregister(host->unregister_pause_entry(host->ctx, quit_handle),
                                  "ViseTweaks: could not remove Quit row");
    if (save_handle.id)
        shared::report_unregister(host->unregister_pause_entry(host->ctx, save_handle),
                                  "ViseTweaks: could not remove Save and Quit row");
    reset();
}
}
