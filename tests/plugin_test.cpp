#include "game_quit.hpp"
#include "input_module.hpp"
#include "title_screen.hpp"
#include "pause_save_bridge.hpp"
#include "pause_compatibility.hpp"
#include "pause_order.hpp"
#include "save_files.hpp"
#include "save_progress.hpp"
#include <vise.hpp>
#include <vise_natives.hpp>
#include <vise_story.hpp>

#include <windows.h>
#include <cstdio>
#include <chrono>
#include <filesystem>
#include <fstream>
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
    bool hooks = false;
    std::vector<uint64_t> hook_targets;
    bool fail_save = false;
    bool fail_hud = false;
    int quit_calls = 0;
    int back_calls = 0;
    int desktop_stops = 0;
    bool quit_result = true;
    bool native_save = false, busy = false;
    bool pause_bridge = false, pause_script = false, pause_manual = false, pause_busy = false;
    int pause_status = 0;
    uint64_t pause_writes = 0;
    int native_status = 0;
    uint64_t writes = 0;
    vise_status_t unregister_status = VISE_OK;
    int removed_rows = 0;
    float box_x{}, box_width{}, text_scale{};
    std::string last_log, drawn;
    std::vector<std::string> labels;
} fake;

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
    *present = (value == "pause_menu" && fake.pause_available) ||
               (value == "pause_menu_order" && fake.ordering) ||
               (value == "hooks" && fake.hooks);
    return VISE_OK;
}
vise_status_t VISE_CALL target_image(void*, vise_target_image_info_v1* target) {
    if (!fake.hooks) return VISE_ERR_UNAVAILABLE;
    target->base_address = 0x140000000;
    target->build = vise::view("1.0.2.1");
    return VISE_OK;
}
vise_status_t VISE_CALL register_hook(void*, const vise_hook_desc_v1* desc, vise_handle_t* out) {
    fake.hook_targets.push_back(desc->target_rva);
    *out = {static_cast<uint32_t>(fake.hook_targets.size() + 10), 1};
    return VISE_OK;
}
vise_status_t VISE_CALL unregister_hook(void*, vise_handle_t) { return VISE_OK; }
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
    if (fake.ordering && (desc->flags != vt::pause_order::flag ||
                          desc->size != sizeof(vt::pause_order::Descriptor)))
        return VISE_ERR_INVALID_ARG;
    if (fake.ordering) {
        const auto order = reinterpret_cast<const vt::pause_order::Descriptor*>(desc)->order;
        if (order != (label == "Save and Quit" ? (std::numeric_limits<int32_t>::max)() - 1 :
                                                  (std::numeric_limits<int32_t>::max)()))
            return VISE_ERR_INVALID_ARG;
    }
    if (!fake.ordering && desc->flags) return VISE_ERR_INVALID_ARG;
    fake.labels.emplace_back(label);
    if (label == "Quit") {
        fake.quit = desc->on_select;
        *out = {3, 1};
    } else if (label == "Save and Quit") {
        if (fake.fail_save) return VISE_ERR_UNAVAILABLE;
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
void VISE_CALL rect(void*, float x, float, float width, float, float, float, float, float, float) {
    fake.box_x = x;
    fake.box_width = width;
}
void VISE_CALL text(void*, float, float, vise_str_view_t message, float scale,
                    float, float, float, float, int32_t) {
    fake.drawn = std::string(vise::view(message));
    fake.text_scale = scale;
}
void VISE_CALL measure(void*, vise_str_view_t, float, float* width, float* height) {
    *width = 234;
    *height = 26;
}
}

namespace vt::desktop {
bool start(vt::shared::Log) noexcept { return true; }
void stop() noexcept { ++fake.desktop_stops; }
bool quit() noexcept { ++fake.quit_calls; return fake.quit_result; }
void check_timeout() noexcept {}
}
namespace vt::input {
bool start(vt::shared::Log) noexcept { return true; }
void stop() noexcept {}
void tick() noexcept {}
void request_back() noexcept { ++fake.back_calls; }
}
namespace vt::pause {
bool enabled() noexcept { return true; }
void observe_writes(uint64_t) noexcept {}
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
    SetEnvironmentVariableW(L"VISETWEAKS_SAVE_DIR", L"Z:\\ViseTweaks-does-not-exist");
    vise_host_api_v1 host{};
    host.size = sizeof(host);
    host.abi_major = 1;
    host.abi_minor = 9;
    host.log = log;
    host.query_capability = capability;
    host.target_image = target_image;
    host.register_hook = register_hook;
    host.unregister_hook = unregister_hook;
    host.register_tick = register_tick;
    host.unregister_tick = unregister_tick;
    host.register_hud = register_hud;
    host.unregister_hud = unregister_hud;
    host.register_pause_entry = add;
    host.unregister_pause_entry = remove;
    host.invoke_native = native;
    vise_plugin_info_v1 info{};

    fake.fail_hud = true;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_ERR_UNAVAILABLE);
    REQUIRE(fake.desktop_stops == 1);
    fake.fail_hud = false;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    REQUIRE(vise_plugin_init(&host, &info) == VISE_ERR_ALREADY_REGISTERED);
    REQUIRE(fake.tick && fake.hud);

    fake.pause_available = false;
    fake.tick(nullptr, 0.1);
    REQUIRE(!fake.quit && !fake.save);
    fake.pause_available = true;
    fake.fail_save = true;
    fake.tick(nullptr, 2.1);
    REQUIRE(fake.quit && !fake.save);
    REQUIRE(fake.last_log == "ViseTweaks: could not register both pause-menu rows");
    REQUIRE(fake.labels == std::vector<std::string>({"Save and Quit", "Quit"}));
    fake.fail_save = false;
    fake.tick(nullptr, 2.1);
    REQUIRE(fake.save);

    vise_draw_api_v1 draw{};
    draw.size = sizeof(draw);
    draw.viewport_width = 1920;
    draw.viewport_height = 1080;
    draw.draw_rect = rect;
    draw.draw_text = text;
    draw.measure_text = measure;
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    REQUIRE(fake.quit_calls == 0);
    REQUIRE(fake.back_calls == 1);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.last_log == "ViseTweaks: save was not verified; the game was not closed");
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Save and Quit could not be verified\nThe game was not closed.");
    REQUIRE(fake.text_scale * 13 >= 26 && fake.text_scale * 13 <= 28);
    REQUIRE(fake.box_x >= 0 && fake.box_x + fake.box_width <= draw.viewport_width);
    draw.viewport_width = 320;
    draw.viewport_height = 720;
    fake.hud(nullptr, &draw);
    REQUIRE(fake.box_x >= 0 && fake.box_x + fake.box_width <= draw.viewport_width);
    fake.drawn.clear();
    std::this_thread::sleep_for(std::chrono::milliseconds(8100));
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn.empty());

    fake.quit_result = false;
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit_calls == 1);
    fake.hud(nullptr, &draw);
    REQUIRE(fake.drawn == "Quit failed\nThe game is still running.");
    fake.quit_result = true;
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit(nullptr, {3, 1}) == 1);
    REQUIRE(fake.quit_calls == 2);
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
    fake.hooks = true;
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.hook_targets == std::vector<uint64_t>({0x40786e0, 0x230b790, 0x230b540, 0x593240}));
    REQUIRE(fake.last_log == "ViseTweaks: standalone pause-menu identity, focus and ordering hooks installed");
    vise_plugin_shutdown(&host);
    vt::pause_order::Order order;
    int quit = 0, other = 0, save = 0, radio = 0;
    vt::pause_order::Row rows[] = {{&quit, "Quit"}, {&other, "Other"}, {&save, "Save and Quit"}, {&radio, "Radio"}};
    order.sort(rows, 4);
    REQUIRE(rows[0].widget == &other && rows[1].widget == &radio &&
            rows[2].widget == &save && rows[3].widget == &quit);
    REQUIRE(order.add("Quit") && order.add("Radio") && order.add("Quit"));
    order.sort(rows, 4);
    REQUIRE(rows[0].widget == &quit && rows[1].widget == &radio &&
            rows[2].widget == &other && rows[3].widget == &save);
    fake = {};
    fake.ordering = false;
    fake.native_save = true;
    const auto temp = std::filesystem::temp_directory_path() / L"ViseTweaks-tests-save";
    std::filesystem::remove_all(temp);
    const auto story = temp / L"SARC0001" / L"v1";
    std::filesystem::create_directories(story);
    { std::ofstream file(story / L"0"); file << "old"; }
    SetEnvironmentVariableW(L"VISETWEAKS_SAVE_DIR", temp.c_str());
    REQUIRE(vise_plugin_init(&host, &info) == VISE_OK);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.save(nullptr, {4, 1}) == 1);
    fake.tick(nullptr, 0.1);
    REQUIRE(fake.quit_calls == 0);
    REQUIRE(fake.last_log == "ViseTweaks: story save requested");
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
    vise_plugin_shutdown(&host);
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
    REQUIRE(fake.back_calls == 0);
    fake.pause_busy = true;
    ++fake.pause_writes;
    { std::ofstream file(story / L"0"); file << "new-data"; }
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.hud(nullptr, &draw);
    fake.pause_busy = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(550));
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1600));
    fake.hud(nullptr, &draw);
    REQUIRE(fake.quit_calls == 1 && fake.back_calls == 0);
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
    fake.hud(nullptr, &draw);
    REQUIRE(fake.back_calls == 1 && fake.quit_calls == 0);
    vise_plugin_shutdown(&host);
    std::filesystem::remove_all(temp);
    char clone[27]{};
    REQUIRE(vt::pause_compat::clone_name(clone, sizeof(clone), 0x1234abcd));
    REQUIRE(std::strcmp(clone, "PREFAB_List_Item_1234ABCD") == 0);
    REQUIRE(!vt::pause_compat::clone_name(clone, 8, 1));
    REQUIRE(!vt::pause_compat::clone_name(clone, sizeof(clone), 0));
    vt::pause_compat::Focus focus;
    int first = 0, second = 0;
    REQUIRE(!focus.gain(&first));
    REQUIRE(!focus.gain(&first));
    REQUIRE(focus.gain(&second) && focus.previous == &second);
    focus.loss(&first);
    REQUIRE(focus.previous == &second);
    focus.loss(&second);
    REQUIRE(!focus.previous);
    vt::input::Title title;
    REQUIRE(!title.tick(1, true, true));
    REQUIRE(!title.tick(500, true, true));
    REQUIRE(title.tick(501, true, true));
    REQUIRE(title.held());
    REQUIRE(!title.tick(651, true, true));
    REQUIRE(!title.held());
    REQUIRE(!title.tick(1000, true, true));
    REQUIRE(title.tick(1001, true, true));
    REQUIRE(!title.tick(1100, false, true));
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
    std::puts("PASS VISE lifecycle, native rows, safe save failure and quit");
}
