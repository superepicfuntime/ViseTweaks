#pragma once
#include <filesystem>
#include <string>

namespace vt::config {
struct Settings {
    bool quit = true;
    bool save_and_quit = true;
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
}
