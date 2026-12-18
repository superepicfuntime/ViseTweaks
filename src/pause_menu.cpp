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
vise_status_t add_row(const char* label, vise_pause_select_fn callback, vise_handle_t* out,
                      int32_t order, config::Icon icon) {
    vise_pause_entry_desc_v1 desc{sizeof(desc), 0, vise::view(label), callback, nullptr, nullptr};
#if VISE_ABI_MINOR >= 9
    int32_t ordered = 0;
    const auto status = shared::host()->query_capability(shared::host()->ctx, vise::view("pause_menu_order"), &ordered);
    if (status != VISE_OK && status != VISE_ERR_NOT_SUPPORTED && status != VISE_ERR_NOT_FOUND) return status;
    if (status != VISE_OK) ordered = 0;
#if VISE_ABI_MINOR >= 10
    int32_t icons = 0;
    const auto icon_status = shared::host()->query_capability(shared::host()->ctx, vise::view("pause_menu_icon"), &icons);
    if (icon_status != VISE_OK && icon_status != VISE_ERR_NOT_SUPPORTED && icon_status != VISE_ERR_NOT_FOUND) return icon_status;
    if (icon_status != VISE_OK) icons = 0;
    if (icons && icon != config::Icon::Default) {
        vise_pause_entry_icon_desc_v1 extended{};
        extended.ordered.entry = desc;
        extended.ordered.entry.size = sizeof(extended);
        extended.ordered.entry.flags = VISE_PAUSE_ENTRY_ICON | (ordered ? VISE_PAUSE_ENTRY_ORDERED : 0u);
        extended.ordered.order = ordered ? order : 0;
        extended.icon = static_cast<uint32_t>(icon);
        return shared::host()->register_pause_entry(shared::host()->ctx, &extended.ordered.entry, out);
    }
#endif
    if (ordered) {
        vise_pause_entry_ordered_desc_v1 extended{};
        extended.entry = desc;
        extended.entry.size = sizeof(extended);
        extended.entry.flags = VISE_PAUSE_ENTRY_ORDERED;
        extended.order = order;
        return shared::host()->register_pause_entry(shared::host()->ctx, &extended.entry, out);
    }
#endif
    return shared::host()->register_pause_entry(shared::host()->ctx, &desc, out);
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
