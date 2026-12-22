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
static_assert(sizeof(LegacyEntry) == 48 && sizeof(LegacyOrdered) == 56);
struct OrderedDesc { vise_pause_entry_desc_v1 entry; int32_t order; };
constexpr uint32_t ordered_flag = 1u;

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
    case config::Icon::Quit: index = 6; return true;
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
        }
    }
    if (ordered) {
        OrderedDesc extended{};
        extended.entry = desc;
        extended.entry.size = sizeof(extended);
        extended.entry.flags = ordered_flag;
        extended.order = order;
        const auto result = host->register_pause_entry(host->ctx, &extended.entry, out);
        if (icon == config::Icon::Quit && host->abi_minor == 9 &&
            (result == VISE_ERR_INVALID_ARG || result == VISE_ERR_NOT_SUPPORTED)) {
            extended.entry.icon_kind = VISE_PAUSE_ICON_DEFAULT;
            extended.entry.icon_index = 0;
            return host->register_pause_entry(host->ctx, &extended.entry, out);
        }
        return result;
    }
#endif
    const auto result = host->register_pause_entry(host->ctx, &desc, out);
    if (icon == config::Icon::Quit && host->abi_minor == 9 &&
        (result == VISE_ERR_INVALID_ARG || result == VISE_ERR_NOT_SUPPORTED)) {
        desc.icon_kind = VISE_PAUSE_ICON_DEFAULT;
        desc.icon_index = 0;
        return host->register_pause_entry(host->ctx, &desc, out);
    }
    return result;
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
        status = add_row("Quit Game", save_quit::on_quit, &quit_handle,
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
                                  "ViseTweaks: could not remove Quit Game row");
    if (save_handle.id)
        shared::report_unregister(host->unregister_pause_entry(host->ctx, save_handle),
                                  "ViseTweaks: could not remove Save and Quit row");
    reset();
}
}
