#include "game_quit.hpp"
#include "background.hpp"
#include "config.hpp"
#include "input_module.hpp"
#include "pause_menu.hpp"
#include "save_and_quit.hpp"
#include "save_files.hpp"
#include "shared.hpp"
#include "status_notice.hpp"
#include "version.hpp"
#include <cstddef>
#include <cstdio>

namespace {
vise_handle_t tick_handle, hud_handle;

void VISE_CALL on_tick(void*, double dt) {
    vt::desktop::check_timeout();
    vt::input::tick_fallback();
    vt::save_quit::tick();
    vt::pause_menu::tick(dt);
    vt::notice::tick();
}

void VISE_CALL on_hud(void*, const vise_draw_api_v1* draw) {
    vt::desktop::check_timeout();
    vt::input::tick();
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
    const auto info_status = vise::fill_info(info, shared::name, shared::version, shared::author);
    if (info_status != VISE_OK) return info_status;
    info->abi_minor = 5;
    shared::set_host(api);
    config::load(config::module_path());
    const auto& settings = config::current();
    char modules[320]{};
    std::snprintf(modules, sizeof(modules),
                  "ViseTweaks: modules: quit=%s, save_and_quit=%s, startup_skip=%s, "
                  "startup_keyboard_fallback=%s, controller_cursor=%s, saving_prompt=%s, "
                  "block_input=%s, pause_save=%s",
                  settings.quit ? "enabled" : "disabled", settings.save_and_quit ? "enabled" : "disabled",
                  settings.startup_skip ? "enabled" : "disabled",
                  settings.startup_keyboard_fallback ? "enabled" : "disabled",
                  settings.controller_cursor ? "enabled" : "disabled",
                  settings.saving_prompt ? "enabled" : "disabled",
                  settings.block_input ? "enabled" : "disabled", settings.pause_save ? "enabled" : "disabled");
    shared::log(VISE_LOG_INFO, modules);
    notice::reset();
    save_quit::reset();
    pause_menu::reset();
    if (!desktop::start(shared::log_platform)) {
        shared::set_host(nullptr);
        return VISE_ERR_INTERNAL;
    }
    if (!input::start(shared::log_platform)) {
        desktop::stop();
        shared::set_host(nullptr);
        return VISE_ERR_INTERNAL;
    }
    if ((settings.quit || settings.save_and_quit) && !notice::platform_start())
        shared::log(VISE_LOG_WARN, "ViseTweaks: could not start the fallback prompt window");
    if ((settings.quit || settings.save_and_quit) && !background::start())
        shared::log(VISE_LOG_WARN, "ViseTweaks: could not start the background save and prompt worker");
    auto status = api->register_hud(api->ctx, on_hud, nullptr, &hud_handle);
    if (status == VISE_ERR_NOT_SUPPORTED || status == VISE_ERR_UNAVAILABLE) {
        shared::log(VISE_LOG_WARN, "ViseTweaks: HUD unavailable; using the fallback prompt window");
        hud_handle = {};
    } else if (status != VISE_OK) {
        shared::log(VISE_LOG_ERROR, "ViseTweaks: the status display could not be registered");
        background::stop();
        notice::platform_stop();
        input::stop();
        desktop::stop();
        shared::set_host(nullptr);
        return status;
    }
    status = api->register_tick(api->ctx, on_tick, nullptr, &tick_handle);
    if (status != VISE_OK) {
        shared::log(VISE_LOG_ERROR, "ViseTweaks: the registration tick could not be registered");
        if (hud_handle.id && api->unregister_hud(api->ctx, hud_handle) != VISE_OK)
            shared::log(VISE_LOG_ERROR, "ViseTweaks: the status display could not be unregistered");
        hud_handle = {};
        background::stop();
        notice::platform_stop();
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
    if (tick_handle.id)
        shared::report_unregister(api->unregister_tick(api->ctx, tick_handle),
                                  "ViseTweaks: could not remove registration tick");
    if (hud_handle.id)
        shared::report_unregister(api->unregister_hud(api->ctx, hud_handle),
                                  "ViseTweaks: could not remove status display");
    background::stop();
    desktop::stop();
    input::stop();
    notice::platform_stop();
    save::reset();
    save_quit::stop();
    tick_handle = {};
    hud_handle = {};
    shared::set_host(nullptr);
}
