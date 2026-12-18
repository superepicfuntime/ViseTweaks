#pragma once
#include <filesystem>
#include <string>

namespace vt::config {
enum class Icon { Default = 0, Settings = 1, Map = 2, Game = 3, Store = 4, Help = 5, Photo = 6, Quit = 7 };
struct Settings {
    bool quit = true;
    bool save_and_quit = true;
    Icon quit_icon = Icon::Quit;
    Icon save_icon = Icon::Game;
    bool startup_skip = true;
    bool startup_keyboard_fallback = true;
    bool controller_cursor = true;
    bool saving_prompt = true;
    bool block_input = true;
    bool pause_save = true;
    std::filesystem::path save_directory;
};

std::filesystem::path module_path() noexcept;
const Settings& current() noexcept;
bool load(const std::filesystem::path& path) noexcept;
const char* icon_name(Icon icon) noexcept;
}
