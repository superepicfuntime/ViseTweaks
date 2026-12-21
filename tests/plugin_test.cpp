#include "game_quit.hpp"
#include "background.hpp"
#include "config.hpp"
#include "input_module.hpp"
#include "input_blocking.hpp"
#include "runner_gamepad.hpp"
#include "title_screen.hpp"
#include "pause_save_bridge.hpp"
#include "save_and_quit.hpp"
#include "save_files.hpp"
#include "save_progress.hpp"
#include "status_notice.hpp"
#include "version.hpp"
#include <vise.hpp>
#include <vise_natives.hpp>
#include <vise_story.hpp>

#include <windows.h>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#define REQUIRE(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

extern "C" vise_status_t VISE_CALL vise_plugin_init(const vise_host_api_v1*, vise_plugin_info_v1*);
extern "C" void VISE_CALL vise_plugin_shutdown(const vise_host_api_v1*);

namespace {
struct Fake {
    vise_tick_fn tick{};
    vise_hud_fn hud{};
    vise_pause_select_fn quit{};
    vise_pause_select_fn save{};
    bool pause_available = true;
    bool ordering = true;
    bool icons = true;
    bool quit_texture = true;
    bool fail_save = false;
    bool fail_hud = false;
    int quit_calls = 0;
    int back_calls = 0;
    int fallback_ticks = 0;
    bool blocked = false;
    int desktop_stops = 0;
    int platform_starts = 0, platform_stops = 0;
    int background_starts = 0, background_stops = 0;
    vt::notice::Message platform_message = vt::notice::Message::None;
    bool quit_result = true;
    bool native_save = false, busy = false;
    bool pause_bridge = false, pause_script = false, pause_manual = false, pause_busy = false;
    int pause_status = 0;
    uint64_t pause_writes = 0;
    int native_status = 0;
    uint64_t writes = 0;
    vise_status_t unregister_status = VISE_OK;
    int removed_rows = 0;
    float box_x{}, box_y{}, box_width{}, box_height{}, text_scale{}, text_y{};
    float subtitle_x{}, subtitle_right{};
    int box_count = 0;
    std::string last_log, drawn;
    std::vector<std::string> labels;
    uint32_t quit_icon = 0, save_icon = 0;
} fake;

std::filesystem::path config_file;
void write_config(const std::string& options) {
    std::ofstream file(config_file, std::ios::binary | std::ios::trunc);
    file << "[ViseTweaks]\n" << options;
}
std::string read_file(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
std::string normalized(std::string text) {
    std::string out;
    for (char c : text) if (c != '\r') out += c;
    return out;
}

void VISE_CALL log(void*, vise_log_level_t, vise_str_view_t message) {
    fake.last_log = std::string(vise::view(message));
}
vise_status_t VISE_CALL native(void*, uint64_t hash, vise_native_ctx_v1* call) {
    call->return_count = 1;
    if (hash == vise::natives::MISC::_REQUEST_SCRIPT_SAVE) call->returns[0] = fake.native_save;
    else if (hash == vise::natives::MISC::_PLM_QUEUE_SAVEGAME_OPERATION) call->returns[0] = 0;
    else if (hash == vise::natives::MISC::_IS_SAVE_IN_PROGRESS) call->returns[0] = fake.busy;
    else if (hash == vise::natives::MISC::_GET_STATUS_OF_SAVEGAME_OPERATION) call->returns[0] = fake.native_status;
    else if (hash == vise::story::save_write_count_hash) call->returns[0] = fake.writes;
    else return VISE_ERR_NOT_SUPPORTED;
    return VISE_OK;
}
vise_status_t VISE_CALL capability(void*, vise_str_view_t name, int32_t* present) {
    const auto value = vise::view(name);
    if ((value == "pause_menu_order" && !fake.ordering) ||
        (value == "pause_menu_icon" && !fake.icons) ||
        (value == "pause_menu_quit_icon" && !fake.quit_texture))
        return VISE_ERR_NOT_SUPPORTED;
    *present = (value == "pause_menu" && fake.pause_available) ||
               (value == "pause_menu_order" && fake.ordering) ||
               (value == "pause_menu_icon" && fake.icons) ||
               (value == "pause_menu_quit_icon" && fake.quit_texture);
    return VISE_OK;
}
vise_status_t VISE_CALL register_tick(void*, vise_tick_fn fn, void*, vise_handle_t* out) {
    fake.tick = fn;
    *out = {1, 1};
    return VISE_OK;
}
vise_status_t VISE_CALL unregister_tick(void*, vise_handle_t) { return fake.unregister_status; }
vise_status_t VISE_CALL register_hud(void*, vise_hud_fn fn, void*, vise_handle_t* out) {
    if (fake.fail_hud) return VISE_ERR_UNAVAILABLE;
    fake.hud = fn;
    *out = {2, 1};
    return VISE_OK;
}
vise_status_t VISE_CALL unregister_hud(void*, vise_handle_t) { return fake.unregister_status; }
vise_status_t VISE_CALL add(void*, const vise_pause_entry_desc_v1* desc, vise_handle_t* out) {
    const auto label = vise::view(desc->label);
    const auto expected_icon = label == "Quit" ? vt::config::current().quit_icon :
                                                 vt::config::current().save_icon;
    const auto minor = vt::shared::host()->abi_minor;
    const bool legacy_icon = fake.icons && expected_icon != vt::config::Icon::Default;
    const bool legacy_order = minor < 11 && fake.ordering && !legacy_icon;
    if (legacy_icon && (desc->flags != (2u | (fake.ordering ? 1u : 0u)) ||
                        desc->size != (minor < 11 ? 64u : sizeof(vise_pause_entry_icon_desc_v1))))
        return VISE_ERR_INVALID_ARG;
    if (legacy_order && (desc->flags != 1u || desc->size != 56u))
        return VISE_ERR_INVALID_ARG;
    if (!legacy_icon && !legacy_order && fake.ordering &&
        (desc->flags != 1u || desc->size != sizeof(vise_pause_entry_ordered_desc_v1)))
        return VISE_ERR_INVALID_ARG;
    if (!legacy_icon && !legacy_order && !fake.ordering && (desc->flags != 0u || desc->size != 64u))
        return VISE_ERR_INVALID_ARG;
    if (desc->flags & 1u) {
        const auto offset = minor < 11 ? 48u : offsetof(vise_pause_entry_ordered_desc_v1, order);
        int32_t order = 0;
        std::memcpy(&order, reinterpret_cast<const uint8_t*>(desc) + offset, sizeof(order));
        if (order != (label == "Save and Quit" ? (std::numeric_limits<int32_t>::max)() - 1 :
                                                  (std::numeric_limits<int32_t>::max)()))
            return VISE_ERR_INVALID_ARG;
    }
    uint32_t icon = 0;
    if (legacy_icon) {
        const auto offset = minor < 11 ? 56u : offsetof(vise_pause_entry_icon_desc_v1, icon);
        std::memcpy(&icon, reinterpret_cast<const uint8_t*>(desc) + offset, sizeof(icon));
    } else if (!legacy_order && desc->size >= 64u) {
        if (desc->icon_kind == VISE_PAUSE_ICON_STOCK) {
            switch (desc->icon_index) {
            case 0: icon = static_cast<uint32_t>(vt::config::Icon::Map); break;
            case 1: icon = static_cast<uint32_t>(vt::config::Icon::Game); break;
            case 2: icon = static_cast<uint32_t>(vt::config::Icon::Store); break;
            case 3: icon = static_cast<uint32_t>(vt::config::Icon::Help); break;
            case 4: icon = static_cast<uint32_t>(vt::config::Icon::Photo); break;
            case 5: icon = static_cast<uint32_t>(vt::config::Icon::Settings); break;
            default: return VISE_ERR_INVALID_ARG;
            }
        } else if (desc->icon_kind == VISE_PAUSE_ICON_QUIT_TEXTURE) icon = static_cast<uint32_t>(vt::config::Icon::Quit);
        else if (desc->icon_kind != VISE_PAUSE_ICON_DEFAULT) return VISE_ERR_INVALID_ARG;
    }
    const auto expected = expected_icon == vt::config::Icon::Quit && !fake.quit_texture && !legacy_icon
        ? vt::config::Icon::Default : expected_icon;
    if (icon != static_cast<uint32_t>(expected)) return VISE_ERR_INVALID_ARG;
    fake.labels.emplace_back(label);
    if (label == "Quit") {
        fake.quit_icon = icon;
        fake.quit = desc->on_select;
        *out = {3, 1};
    } else if (label == "Save and Quit") {
        if (fake.fail_save) return VISE_ERR_UNAVAILABLE;
        fake.save_icon = icon;
        fake.save = desc->on_select;
        *out = {4, 1};
    } else {
        return VISE_ERR_INVALID_ARG;
    }
    return VISE_OK;
}
vise_status_t VISE_CALL remove(void*, vise_handle_t) {
    ++fake.removed_rows;
    return fake.unregister_status;
}
void VISE_CALL rect(void*, float x, float y, float width, float height, float, float, float, float, float) {
    ++fake.box_count;
    if (fake.box_count != 1) return;
    fake.box_x = x;
    fake.box_y = y;
    fake.box_width = width;
    fake.box_height = height;
}
void VISE_CALL text(void*, float, float y, vise_str_view_t message, float scale,
                    float, float, float, float, int32_t) {
    const auto value = std::string(vise::view(message));
    if ((value == "The game will close after saving." && fake.drawn == "Saving game...") ||
        (value == "The game will close shortly." && fake.drawn == "Quitting game...")) fake.drawn += "\n" + value;
    else fake.drawn = value;
    fake.text_y = y;
    fake.text_scale = scale;
}
void VISE_CALL measure(void*, vise_str_view_t, float, float* width, float* height) {
    *width = 234;
    *height = 26;
}
void VISE_CALL measure_px(void*, vise_str_view_t message, float size, int32_t, float* width, float* height) {
    *width = static_cast<float>(vise::view(message).size()) * size * 0.58f;
    *height = size;
}
void VISE_CALL text_px(void*, float x, float y, vise_str_view_t message, float size, int32_t weight,
                       float r, float g, float b, float a, int32_t align) {
    const auto value = vise::view(message);
    if (value == "The game will close after saving.") {
        float width = 0, height = 0;
        measure_px(nullptr, message, size, weight, &width, &height);
        fake.subtitle_x = x;
        fake.subtitle_right = x + width;
    }
    text(nullptr, x, y, message, size / 13.0f, r, g, b, a, align);
}
}

namespace vt::desktop {
bool start(vt::shared::Log) noexcept { return true; }
void stop() noexcept { ++fake.desktop_stops; }
bool quit() noexcept { ++fake.quit_calls; return fake.quit_result; }
void check_timeout() noexcept {}
}
namespace vt::background {
bool start() noexcept { ++fake.background_starts; return true; }
void stop() noexcept { ++fake.background_stops; }
}
namespace vt::config {
std::filesystem::path module_path() noexcept { return config_file; }
}
namespace vt::input {
bool start(vt::shared::Log) noexcept { return true; }
void stop() noexcept {}
void tick() noexcept {}
void tick_fallback() noexcept { ++fake.fallback_ticks; }
void request_back() noexcept { ++fake.back_calls; }
void block(bool on) noexcept { fake.blocked = on; }
}
namespace vt::notice {
bool platform_start() noexcept { ++fake.platform_starts; return true; }
void platform_stop() noexcept { ++fake.platform_stops; fake.platform_message = Message::None; }
void platform_show(Message message) noexcept { fake.platform_message = message; }
void platform_hide() noexcept { fake.platform_message = Message::None; }
}
namespace vt::pause {
bool enabled() noexcept { return vt::config::current().pause_save; }
bool call(int action, uint64_t& out) noexcept {
    if (!fake.pause_bridge) return false;
    switch (action) {
    case ScriptSave: out = fake.pause_script; break;
    case ManualSave: out = fake.pause_manual; break;
    case ManualStatus: out = fake.pause_status; break;
    case Writes: out = fake.pause_writes; break;
    case Busy: out = fake.pause_busy; break;
    default: return false;
    }
    return true;
}
}

int main() {
    const auto config_dir = std::filesystem::temp_directory_path() / L"ViseTweaks-tests-config";
    std::filesystem::remove_all(config_dir);
    std::filesystem::create_directories(config_dir);
    config_file = config_dir / L"ViseTweaks.ini";
    REQUIRE(vt::config::load(config_file));
    REQUIRE(std::filesystem::exists(config_file));
    REQUIRE(vt::config::current().quit && vt::config::current().save_and_quit &&
            vt::config::current().startup_skip && vt::config::current().startup_keyboard_fallback &&
            vt::config::current().controller_cursor && vt::config::current().saving_prompt &&
            vt::config::current().block_input && vt::config::current().pause_save &&
            vt::config::current().save_directory.empty());
    REQUIRE(vt::config::current().quit_icon == vt::config::Icon::Quit &&
            vt::config::current().save_icon == vt::config::Icon::Game);
    const auto template_path = std::filesystem::path(__FILE__).parent_path().parent_path() / L"ViseTweaks.ini";
    REQUIRE(normalized(read_file(config_file)) == normalized(read_file(template_path)));
    REQUIRE(vt::config::load(config_file));
    const std::string legacy = "[ViseTweaks]\nQuit=false\nSaveAndQuit=0\nQuitIcon=help\nStartupSkip=off\n"
                               "SaveDirectory=\"../old saves\"\nFutureOption=keep\n";
    { std::ofstream file(config_file, std::ios::binary | std::ios::trunc); file << legacy; }
    REQUIRE(!vt::config::load(config_file));
    REQUIRE(!vt::config::current().quit && !vt::config::current().save_and_quit &&
            !vt::config::current().startup_skip);
    REQUIRE(vt::config::current().quit_icon == vt::config::Icon::Help &&
            vt::config::current().save_icon == vt::config::Icon::Game);
    REQUIRE(vt::config::current().save_directory == config_dir.parent_path() / L"old saves");
    const auto upgraded = read_file(config_file);
    REQUIRE(upgraded.find("[pause_menu]") != std::string::npos);
    REQUIRE(upgraded.find("[startup]") != std::string::npos);
    REQUIRE(upgraded.find("config_version=2") != std::string::npos);
    REQUIRE(upgraded.find("quit=false") != std::string::npos);
    REQUIRE(upgraded.find("save_and_quit=0") != std::string::npos);
    REQUIRE(upgraded.find("save_directory=\"../old saves\"") != std::string::npos);
    REQUIRE(upgraded.find("[unrecognized]") != std::string::npos);
    REQUIRE(upgraded.find("FutureOption=keep") != std::string::npos);
    REQUIRE(read_file(config_dir / L"ViseTweaks.ini.v0.bak") == legacy);
    REQUIRE(vt::config::load(config_file));
    REQUIRE(read_file(config_file) == upgraded);
    const std::string version_one = "[ViseTweaks]\nConfigVersion=1\n[PauseMenu]\nQuit=false\n"
                                     "SaveAndQuit=0\nQuitIcon=help\n[Startup]\nStartupSkip=off\n";
    { std::ofstream file(config_file, std::ios::binary | std::ios::trunc); file << version_one; }
    REQUIRE(vt::config::load(config_file));
    REQUIRE(!vt::config::current().quit && !vt::config::current().save_and_quit &&
            !vt::config::current().startup_skip);
    REQUIRE(vt::config::current().quit_icon == vt::config::Icon::Help);
    REQUIRE(read_file(config_dir / L"ViseTweaks.ini.v1.bak") == version_one);
    const auto snake = read_file(config_file);
    REQUIRE(snake.find("config_version=2") != std::string::npos);
    REQUIRE(snake.find("quit=false") != std::string::npos);
    REQUIRE(snake.find("save_and_quit=0") != std::string::npos);
    REQUIRE(snake.find("startup_skip=off") != std::string::npos);
    REQUIRE(vt::config::load(config_file));
    REQUIRE(read_file(config_file) == snake);
    { std::ofstream file(config_file, std::ios::binary | std::ios::trunc);
      file << "[OldCategory]\nQuit=false\nSaveAndQuit=true\n"; }
    REQUIRE(!vt::config::load(config_file));
    REQUIRE(!vt::config::current().quit && vt::config::current().save_and_quit);
    REQUIRE(read_file(config_file).find("[pause_menu]") != std::string::npos);
    const std::string future = "[ViseTweaks]\nConfigVersion=99\n[PauseMenu]\nQuit=false\nFutureOption=keep\n";
    { std::ofstream file(config_file, std::ios::binary | std::ios::trunc); file << future; }
    REQUIRE(!vt::config::load(config_file));
    REQUIRE(!vt::config::current().quit);
    REQUIRE(read_file(config_file) == future);
    write_config("Quit=false\nStartupSkip=off\nControllerCursor=no\nSavingPrompt=0\n"
                 "BlockInputWhileSaving=false\nPauseSave=0\nQuitIcon=help\nSaveAndQuitIcon=photo\n"
                 "SaveDirectory=\"folder ; # name\" ; comment\n");
    REQUIRE(vt::config::load(config_file));
    REQUIRE(!vt::config::current().quit && !vt::config::current().startup_skip &&
            !vt::config::current().controller_cursor && !vt::config::current().saving_prompt &&
            !vt::config::current().block_input && !vt::config::current().pause_save);
    REQUIRE(vt::config::current().quit_icon == vt::config::Icon::Help &&
            vt::config::current().save_icon == vt::config::Icon::Photo);
    REQUIRE(vt::config::current().save_directory == config_dir / L"folder ; # name");
    write_config("Quit=invalid\nSaveAndQuit=false\n");
    REQUIRE(!vt::config::load(config_file));
    REQUIRE(vt::config::current().quit && !vt::config::current().save_and_quit);
    write_config("QuitIcon=unknown\nSaveAndQuitIcon=offers\n");
    REQUIRE(!vt::config::load(config_file));
    REQUIRE(vt::config::current().quit_icon == vt::config::Icon::Quit &&
            vt::config::current().save_icon == vt::config::Icon::Store);
    write_config("SaveDirectory=Z:\\ViseTweaks-does-not-exist\n");
    vise_host_api_v1 host{};
    host.size = sizeof(host);
    host.abi_major = 1;
    host.abi_minor = 11;
    host.log = log;
    host.query_capability = capability;
    host.register_tick = register_tick;
    host.unregister_tick = unregister_tick;
    host.register_hud = register_hud;
    host.unregister_hud = unregister_hud;
    host.register_pause_entry = add;
    host.unregister_pause_entry = remove;
    host.invoke_native = native;
    vise_plugin_info_v1 info{};

    fake.fail_hud = true;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    REQUIRE(fake.last_log == "ViseTweaks: HUD unavailable; using the fallback prompt window");
    REQUIRE(fake.platform_starts == 1);
    REQUIRE(fake.background_starts == 1);
    vise_plugin_shutdown(&host);
    REQUIRE(fake.desktop_stops == 1 && fake.platform_stops == 1 && fake.background_stops == 1);
    fake.fail_hud = false;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    REQUIRE(fake.last_log.find("modules: quit=enabled, save_and_quit=enabled, startup_skip=enabled") != std::string::npos);
    REQUIRE(vise::view(info.name) == "ViseTweaks");
    REQUIRE(vise::view(info.version) == vt::shared::version);
    REQUIRE(vise::view(info.author) == "SuperEpicFuntime");
    REQUIRE(info.abi_major == 1 && info.abi_minor == 5);
    REQUIRE(vise_plugin_init(&host, &info) == VISE_ERR_ALREADY_REGISTERED);
    REQUIRE(fake.tick && fake.hud);
    REQUIRE(fake.platform_starts == 2);
    REQUIRE(fake.background_starts == 2);

    fake.pause_available = false;
    fake.tick(nullptr, 0.1);
    REQUIRE(!fake.quit && !fake.save);
    fake.pause_available = true;
    fake.fail_save = true;
    fake.tick(nullptr, 2.1);
    REQUIRE(fake.quit && !fake.save);
    REQUIRE(fake.last_log == "ViseTweaks: could not register the enabled pause-menu rows");
    REQUIRE(fake.labels == std::vector<std::string>({"Save and Quit", "Quit"}));
    fake.fail_save = false;
    fake.tick(nullptr, 2.1);
    REQUIRE(fake.save);
    REQUIRE(fake.quit_icon == VISE_PAUSE_ICON_QUIT && fake.save_icon == VISE_PAUSE_ICON_GAME);

    vise_draw_api_v1 draw{};
    draw.size = sizeof(draw);
    draw.viewport_width = 1920;
    draw.viewport_height = 1080;
    draw.draw_rect = rect;
    draw.draw_text = text;
    draw.measure_text = measure;
    fake.box_count = 0;
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.quit_calls == 0);
    REQUIRE(fake.back_calls == 1);
    REQUIRE(fake.blocked);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    REQUIRE(fake.box_y > draw.viewport_height * 0.35f);
    REQUIRE(fake.box_y + fake.box_height < draw.viewport_height * 0.65f);
    REQUIRE(fake.box_x + fake.box_width * 0.5f == draw.viewport_width * 0.5f);
    REQUIRE(fake.box_width >= 500 && fake.box_height >= 150);
    REQUIRE(fake.text_scale * 13 >= 22);
    draw.draw_text_px = text_px;
    draw.measure_text_px = measure_px;
    fake.box_count = 0;
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    REQUIRE(fake.subtitle_x >= fake.box_x && fake.subtitle_right <= fake.box_x + fake.box_width);
    draw.viewport_width = 320;
    draw.viewport_height = 720;
    fake.box_count = 0;
    fake.hud(nullptr, &draw);
    REQUIRE(fake.subtitle_x >= fake.box_x && fake.subtitle_right <= fake.box_x + fake.box_width);
    draw.viewport_width = 1920;
    draw.viewport_height = 1080;
    draw.draw_text_px = nullptr;
    draw.measure_text_px = nullptr;
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.last_log == "ViseTweaks: save was not verified; the game was not closed");
    REQUIRE(!fake.blocked);
    REQUIRE(fake.fallback_ticks > 0);
    fake.box_count = 0;
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Save and Quit could not be verified\nThe game was not closed.");
    REQUIRE(fake.text_scale * 13 >= 26 && fake.text_scale * 13 <= 28);
    REQUIRE(fake.box_x >= 0 && fake.box_x + fake.box_width <= draw.viewport_width);
    draw.viewport_width = 320;
    draw.viewport_height = 720;
    fake.box_count = 0;
    fake.hud(nullptr, &draw);
    REQUIRE(fake.box_x >= 0 && fake.box_x + fake.box_width <= draw.viewport_width);
    fake.drawn.clear();
    std::this_thread::sleep_for(std::chrono::milliseconds(8100));
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn.empty());

    fake.quit_result = false;
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit_calls == 1);
    REQUIRE(!fake.blocked);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Quit failed\nThe game is still running.");
    fake.quit_result = true;
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.blocked);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Quitting game...\nThe game will close shortly.");
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit_calls == 2);
    REQUIRE(fake.blocked);
    fake.unregister_status = VISE_ERR_NOT_FOUND;
    const auto last_log = fake.last_log;
    vise_plugin_shutdown(&host);
    REQUIRE(fake.removed_rows == 2 && fake.desktop_stops == 2);
    REQUIRE(fake.last_log == last_log);

    fake = {};
    fake.ordering = false;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && fake.save);
    REQUIRE(fake.labels == std::vector<std::string>({"Save and Quit", "Quit"}));
    fake.unregister_status = VISE_ERR_UNAVAILABLE;
    vise_plugin_shutdown(&host);
    REQUIRE(fake.removed_rows == 2);
    REQUIRE(fake.last_log == "ViseTweaks: could not remove status display");
    fake = {};
    fake.ordering = false;
    fake.native_save = true;
    const auto temp = std::filesystem::temp_directory_path() / L"ViseTweaks-tests-save";
    std::filesystem::remove_all(temp);
    const auto story = temp / L"SARC0001" / L"v1";
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    write_config("SaveDirectory=../ViseTweaks-tests-save\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.blocked);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit_calls == 0);
    REQUIRE(fake.blocked);
    REQUIRE(fake.last_log == "ViseTweaks: story save requested");
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    fake.busy = true; fake.native_status = 1; ++fake.writes;
    { std::ofstream file(story / L"0"); file << "new-data"; }
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    fake.busy = false; fake.native_status = 0;
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit_calls == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit_calls == 1);
    REQUIRE(fake.blocked);
    fake.drawn.clear();
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit_calls == 1 && fake.blocked);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    vise_plugin_shutdown(&host);
    REQUIRE(!fake.blocked);
    std::filesystem::remove_all(temp);
    fake = {};
    fake.ordering = false;
    fake.pause_bridge = true;
    fake.pause_script = true;
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.blocked);
    REQUIRE(fake.back_calls == 0);
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    fake.pause_busy = true;
    ++fake.pause_writes;
    { std::ofstream file(story / L"0"); file << "new-data"; }
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    fake.pause_busy = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 1 && fake.back_calls == 0);
    REQUIRE(fake.blocked);
    fake.drawn.clear();
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Saving game...\nThe game will close after saving.");
    vise_plugin_shutdown(&host);
    std::filesystem::remove_all(temp);
    fake = {};
    fake.ordering = false;
    fake.pause_bridge = true;
    fake.pause_script = true;
    fake.quit_result = false;
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.blocked);
    fake.pause_busy = true;
    ++fake.pause_writes;
    { std::ofstream file(story / L"0"); file << "new-data"; }
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    fake.pause_busy = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 0 && fake.blocked);
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 1 && !fake.blocked);
    REQUIRE(fake.drawn == "Quit failed\nThe game is still running.");
    vise_plugin_shutdown(&host);
    std::filesystem::remove_all(temp);
    fake = {};
    fake.ordering = false;
    fake.pause_bridge = true;
    fake.pause_manual = true;
    fake.pause_status = 2;
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.back_calls == 0);
    REQUIRE(fake.blocked);
    fake.tick(nullptr, 0.1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.back_calls == 1 && fake.quit_calls == 0);
    REQUIRE(fake.blocked);
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.blocked);
    vise_plugin_shutdown(&host);
    std::filesystem::remove_all(temp);
    fake = {};
    fake.ordering = false;
    fake.pause_bridge = true;
    fake.pause_script = true;
    fake.fail_hud = true;
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    REQUIRE(!fake.hud);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.blocked && fake.back_calls == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    vt::save_quit::background();
    vt::notice::tick();
    REQUIRE(fake.platform_message == vt::notice::Message::SaveStarted);
    fake.pause_busy = true;
    ++fake.pause_writes;
    { std::ofstream file(story / L"0"); file << "new-data"; }
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    vt::save_quit::background();
    vt::notice::tick();
    fake.pause_busy = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    vt::save_quit::background();
    REQUIRE(fake.quit_calls == 0 && fake.blocked);
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    vt::save_quit::background();
    REQUIRE(fake.quit_calls == 1 && fake.blocked);
    REQUIRE(fake.platform_message == vt::notice::Message::SaveStarted);
    vise_plugin_shutdown(&host);
    REQUIRE(fake.platform_message == vt::notice::Message::None);
    std::filesystem::remove_all(temp);
    vt::input::Title title;
    vt::gamepad::InputBlock blocking;
    REQUIRE(vt::gamepad::sdl_button_mask(0, vt::gamepad::button_a));
    REQUIRE(vt::gamepad::sdl_button_mask(1, vt::gamepad::button_b));
    REQUIRE(!vt::gamepad::sdl_button_mask(0, vt::gamepad::button_b));
    REQUIRE(!vt::gamepad::sdl_button_mask(2, vt::gamepad::button_a));
    blocking.start();
    REQUIRE(blocking.filter(4, 10) == 0);
    REQUIRE(blocking.filter(8, 20) == 0);
    blocking.stop(30);
    REQUIRE(blocking.filter(12, 100) == 0);
    REQUIRE(blocking.filter(0, 300) == 0);
    REQUIRE(blocking.filter(4, 400) == 4);
    REQUIRE(!title.tick(1, false, true));
    REQUIRE(!title.tick(500, true, false));
    REQUIRE(!title.tick(501, true, true));
    REQUIRE(!title.tick(600, true, true));
    REQUIRE(title.tick(601, true, true));
    REQUIRE(title.held());
    REQUIRE(!title.tick(750, true, true));
    REQUIRE(title.held());
    REQUIRE(!title.tick(751, true, true));
    REQUIRE(!title.held());
    REQUIRE(!title.tick(1100, true, true));
    REQUIRE(title.tick(1101, true, true));
    REQUIRE(title.held());
    REQUIRE(!title.tick(1250, true, true));
    REQUIRE(!title.tick(1251, true, true));
    REQUIRE(!title.held());
    REQUIRE(!title.tick(1300, false, true));
    REQUIRE(!title.tick(1700, true, false));
    REQUIRE(!title.tick(1800, true, true));
    REQUIRE(title.tick(1900, true, true));
    title = {};
    REQUIRE(!title.tick(1, false, true));
    REQUIRE(!title.tick(1000, false, true));
    REQUIRE(!title.tick(1001, true, true));
    REQUIRE(!title.tick(1100, true, true));
    REQUIRE(title.tick(1101, true, true));
    REQUIRE(!title.tick(1600, true, true));
    REQUIRE(title.tick(1601, true, true));
    title = {};
    REQUIRE(!title.tick(0, true, true));
    REQUIRE(!title.tick(99, true, true));
    REQUIRE(title.tick(100, true, true));
    REQUIRE(!title.tick(599, true, true));
    REQUIRE(title.tick(600, true, true));
    title = {};
    REQUIRE(!title.tick(1, true, true));
    REQUIRE(!title.tick(50, false, true));
    REQUIRE(!title.tick(200, true, false));
    REQUIRE(!title.tick(300, true, true));
    REQUIRE(title.tick(400, true, true));
    title = {};
    REQUIRE(!title.tick(0, true, true));
    for (int i = 0; i < 24; ++i) {
        const auto at = static_cast<uint64_t>(i * 500 + 100);
        REQUIRE(title.tick(at, true, true));
    }
    REQUIRE(!title.tick(12100, true, true));
    REQUIRE(vt::input::fallback_key(1) == vt::input::FallbackKey::Shift);
    REQUIRE(vt::input::fallback_key(6) == vt::input::FallbackKey::Shift);
    REQUIRE(vt::input::fallback_key(10) == vt::input::FallbackKey::Enter);
    REQUIRE(vt::input::fallback_key(14) == vt::input::FallbackKey::Space);
    REQUIRE(vt::input::fallback_key(18) == vt::input::FallbackKey::Shift);
    REQUIRE(vt::input::fallback_key(22) == vt::input::FallbackKey::Enter);
    vt::save::Progress progress;
    REQUIRE(progress.select(1));
    REQUIRE(!progress.select(2));
    progress.state = vt::save::State::Saving;
    progress.baseline = 2;
    progress.poll(1000, false, 0, true, 2, true);
    REQUIRE(progress.state == vt::save::State::Saving);
    progress.poll(1500, true, 1, true, 3, true);
    progress.poll(2000, false, 0, true, 3, true);
    progress.poll(3600, false, 0, true, 3, true);
    REQUIRE(progress.state == vt::save::State::Complete);
    progress.reset();
    REQUIRE(progress.select(1));
    progress.state = vt::save::State::Saving;
    progress.poll(31000, false, 0, true, 0, false);
    REQUIRE(progress.state == vt::save::State::Failed);
    fake = {};
    write_config("Quit=false\nSaveAndQuit=false\nStartupSkip=false\nControllerCursor=false\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    REQUIRE(fake.last_log.find("modules: quit=disabled, save_and_quit=disabled, startup_skip=disabled") != std::string::npos);
    REQUIRE(fake.last_log.find("controller_cursor=disabled") != std::string::npos);
    fake.tick(nullptr, 0.1);
    REQUIRE(!fake.quit && !fake.save && fake.labels.empty());
    REQUIRE(vt::save_quit::on_quit(nullptr, {}) == 1 && fake.quit_calls == 0);
    vise_plugin_shutdown(&host);
    fake = {};
    write_config("Quit=true\nSaveAndQuit=false\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && !fake.save);
    REQUIRE(fake.labels == std::vector<std::string>({"Quit"}));
    vise_plugin_shutdown(&host);
    fake = {};
    fake.pause_bridge = true;
    fake.pause_script = true;
    write_config("Quit=false\nSaveAndQuit=true\nSavingPrompt=false\nBlockInputWhileSaving=false\nPauseSave=false\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(!fake.quit && fake.save);
    REQUIRE(fake.labels == std::vector<std::string>({"Save and Quit"}));
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.back_calls == 1 && !fake.blocked);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn.empty());
    vise_plugin_shutdown(&host);
    fake = {};
    fake.icons = false;
    fake.quit_texture = false;
    write_config("QuitIcon=quit\nSaveAndQuitIcon=game\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && fake.save && fake.quit_icon == 0 && fake.save_icon == VISE_PAUSE_ICON_GAME);
    vise_plugin_shutdown(&host);
    fake = {};
    fake.quit_texture = false;
    host.abi_minor = 10;
    write_config("QuitIcon=quit\nSaveAndQuitIcon=game\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && fake.save && fake.quit_icon == VISE_PAUSE_ICON_QUIT &&
            fake.save_icon == VISE_PAUSE_ICON_GAME);
    vise_plugin_shutdown(&host);
    fake = {};
    fake.icons = false;
    fake.quit_texture = false;
    fake.ordering = false;
    host.abi_minor = 10;
    write_config("QuitIcon=quit\nSaveAndQuitIcon=game\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && fake.save && fake.quit_icon == 0 && fake.save_icon == VISE_PAUSE_ICON_GAME);
    vise_plugin_shutdown(&host);
    host.abi_minor = 11;
    fake = {};
    fake.ordering = false;
    write_config("QuitIcon=help\nSaveAndQuitIcon=default\n");
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit && fake.save && fake.quit_icon == VISE_PAUSE_ICON_HELP && fake.save_icon == 0);
    vise_plugin_shutdown(&host);
    std::filesystem::remove_all(config_dir);
    std::puts("PASS VISE lifecycle, native rows, safe save failure and quit");
}
