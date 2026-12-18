#include "game_quit.hpp"
#include "input_module.hpp"
#include "pause_menu.hpp"
#include "pause_compatibility.hpp"
#include "save_and_quit.hpp"
#include "save_files.hpp"
#include "shared.hpp"
#include "status_notice.hpp"
#include <cstddef>

namespace {
vise_handle_t tick_handle, hud_handle;

void VISE_CALL on_tick(void*, double dt) {
    vt::save_quit::tick();
    vt::pause_menu::tick(dt);
    vt::pause_compat::tick();
}

void VISE_CALL on_hud(void*, const vise_draw_api_v1* draw) {
    vt::desktop::check_timeout();
    vt::input::tick();
    vt::save_quit::hud();
    vt::pause_compat::hud();
    vt::notice::draw(draw);
}
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* api, vise_plugin_info_v1* info) {
    using namespace vt;
    if (!api || api->abi_major != 1 || api->abi_minor < 5 ||
        api->size < offsetof(vise_host_api_v1, return_to_pause_entry) + sizeof(api->return_to_pause_entry) ||
        !api->log || !api->query_capability || !api->register_tick || !api->unregister_tick ||
        !api->register_hud || !api->unregister_hud || !api->register_pause_entry ||
        !api->unregister_pause_entry)
        return VISE_ERR_ABI_MISMATCH;
    if (shared::host()) return VISE_ERR_ALREADY_REGISTERED;
    const auto info_status = vise::fill_info(info, "vise-tweaks", "0.1.0", "ViseTweaks");
    if (info_status != VISE_OK) return info_status;
    info->abi_minor = 5;
    shared::set_host(api);
    notice::reset();
    save_quit::reset();
    pause_menu::reset();
    pause_compat::start();
    if (!desktop::start(shared::log_platform)) {
        shared::set_host(nullptr);
        return VISE_ERR_INTERNAL;
    }
    if (!input::start(shared::log_platform)) {
        desktop::stop();
        shared::set_host(nullptr);
        return VISE_ERR_INTERNAL;
    }
    auto status = api->register_hud(api->ctx, on_hud, nullptr, &hud_handle);
    if (status != VISE_OK) {
        shared::log(VISE_LOG_ERROR, "ViseTweaks: the status display could not be registered");
        input::stop();
        desktop::stop();
        shared::set_host(nullptr);
        return status;
    }
    status = api->register_tick(api->ctx, on_tick, nullptr, &tick_handle);
    if (status != VISE_OK) {
        shared::log(VISE_LOG_ERROR, "ViseTweaks: the registration tick could not be registered");
        if (api->unregister_hud(api->ctx, hud_handle) != VISE_OK)
            shared::log(VISE_LOG_ERROR, "ViseTweaks: the status display could not be unregistered");
        hud_handle = {};
        input::stop();
        desktop::stop();
        shared::set_host(nullptr);
        return status;
    }
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    using namespace vt;
    if (shared::host() != api) return;
    pause_menu::stop();
    pause_compat::stop();
    if (tick_handle.id)
        shared::report_unregister(api->unregister_tick(api->ctx, tick_handle),
                                  "ViseTweaks: could not remove registration tick");
    if (hud_handle.id)
        shared::report_unregister(api->unregister_hud(api->ctx, hud_handle),
                                  "ViseTweaks: could not remove status display");
    desktop::stop();
    input::stop();
    save::reset();
    save_quit::stop();
    tick_handle = {};
    hud_handle = {};
    shared::set_host(nullptr);
}
