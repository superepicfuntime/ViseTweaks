#include "config.hpp"
#include "shared.hpp"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <string_view>
#include <vector>

namespace vt::config {
namespace {
Settings settings;

std::string trim(std::string_view value) {
    const auto start = value.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) return {};
    return std::string(value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1));
}
std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}
bool boolean(std::string_view value, bool& out) {
    const auto key = lower(trim(value));
    if (key == "true" || key == "1" || key == "yes" || key == "on") { out = true; return true; }
    if (key == "false" || key == "0" || key == "no" || key == "off") { out = false; return true; }
    return false;
}
std::string without_comment(std::string value) {
    if (value.empty() || value.front() == ';' || value.front() == '#') return {};
    if (value.front() == '"') {
        const auto end = value.find('"', 1);
        if (end != std::string::npos) return value.substr(1, end - 1);
    }
    for (std::size_t i = 1; i < value.size(); ++i)
        if ((value[i] == ';' || value[i] == '#') && (value[i - 1] == ' ' || value[i - 1] == '\t'))
            return trim(value.substr(0, i));
    return value;
}
bool to_wide(std::string_view value, std::wstring& out) {
    if (value.empty()) { out.clear(); return true; }
    if (value.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        return false;
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (!length) return false;
    out.resize(static_cast<std::size_t>(length));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                               out.data(), length) == length;
}
void warn(const std::string& message) {
    shared::log(VISE_LOG_WARN, message.c_str());
}
bool known_key(std::string_view key) {
    return key == "quit" || key == "saveandquit" || key == "startupskip" ||
           key == "startupkeyboardfallback" || key == "controllercursor" ||
           key == "savingprompt" || key == "blockinputwhilesaving" ||
           key == "pausesave" || key == "savedirectory";
}
void apply_setting(Settings& out, const std::string& key, const std::string& value,
         const std::filesystem::path& base, bool& ok) {
    if (key == "savedirectory") {
        const auto raw = without_comment(value);
        if (raw.empty()) { out.save_directory.clear(); return; }
        std::wstring path;
        if (!to_wide(raw, path)) { warn("ViseTweaks: invalid UTF-8 in SaveDirectory; keeping the default"); ok = false; return; }
        out.save_directory = path;
        // Relative paths belong to the INI, not the game's working directory.
        if (out.save_directory.is_relative()) out.save_directory = (base / out.save_directory).lexically_normal();
        return;
    }
    bool enabled = false;
    if (!boolean(without_comment(value), enabled)) {
        warn("ViseTweaks: invalid boolean for " + key + "; keeping the default");
        ok = false;
        return;
    }
    if (key == "quit") out.quit = enabled;
    else if (key == "saveandquit") out.save_and_quit = enabled;
    else if (key == "startupskip") out.startup_skip = enabled;
    else if (key == "startupkeyboardfallback") out.startup_keyboard_fallback = enabled;
    else if (key == "controllercursor") out.controller_cursor = enabled;
    else if (key == "savingprompt") out.saving_prompt = enabled;
    else if (key == "blockinputwhilesaving") out.block_input = enabled;
    else if (key == "pausesave") out.pause_save = enabled;
}
bool generate(const std::filesystem::path& path, const Settings& out) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file << "; ViseTweaks configuration. Keep beside ViseTweaks.asi; restart the game after editing.\n"
         << "[ViseTweaks]\n"
         << "; Native pause-menu rows.\n"
         << "Quit=" << (out.quit ? "true" : "false") << "\n"
         << "SaveAndQuit=" << (out.save_and_quit ? "true" : "false") << "\n"
         << "\n; Startup and controller behavior.\n"
         << "StartupSkip=" << (out.startup_skip ? "true" : "false") << "\n"
         << "StartupKeyboardFallback=" << (out.startup_keyboard_fallback ? "true" : "false") << "\n"
         << "ControllerCursor=" << (out.controller_cursor ? "true" : "false") << "\n"
         << "\n; Save and Quit feedback and input safety.\n"
         << "SavingPrompt=" << (out.saving_prompt ? "true" : "false") << "\n"
         << "BlockInputWhileSaving=" << (out.block_input ? "true" : "false") << "\n"
         << "\n; Optional matching VISE core integration; false uses the controller-B fallback.\n"
         << "PauseSave=" << (out.pause_save ? "true" : "false") << "\n"
         << "\n; Leave empty to discover the runner story-save directory automatically.\n"
         << "; Relative paths are resolved beside this INI; quote paths containing spaces or # or ;.\n"
         << "SaveDirectory=\n";
    file.close();
    return bool(file);
}
}
const Settings& current() noexcept { return settings; }
bool load(const std::filesystem::path& path) noexcept {
    settings = {};
    if (path.empty()) { warn("ViseTweaks: could not locate the plugin configuration path; using defaults"); return false; }
    const auto base = path.parent_path();
    bool ok = true;
    std::error_code error;
    const auto exists = std::filesystem::exists(path, error);
    if (error) { warn("ViseTweaks: could not check ViseTweaks.ini; using defaults"); return false; }
    if (!exists) {
        if (!generate(path, settings)) {
            warn("ViseTweaks: could not create ViseTweaks.ini; using defaults");
            return false;
        }
        return ok;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) { warn("ViseTweaks: could not read ViseTweaks.ini; using defaults"); return false; }
    std::string line, section;
    std::vector<std::string> found;
    bool first = true;
    while (std::getline(file, line)) {
        if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        first = false;
        line = trim(line);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            const auto end = line.find(']');
            if (end == std::string::npos) { warn("ViseTweaks: invalid INI section; using defaults for that section"); ok = false; continue; }
            section = lower(trim(line.substr(1, end - 1)));
            if (section != "visetweaks") { warn("ViseTweaks: unknown INI section: " + section); ok = false; }
            continue;
        }
        const auto equal = line.find('=');
        if (equal == std::string::npos) { warn("ViseTweaks: invalid INI line; expected key=value"); ok = false; continue; }
        const auto key = lower(trim(line.substr(0, equal)));
        if (section != "visetweaks" || !known_key(key)) {
            warn("ViseTweaks: unknown INI setting: " + key);
            ok = false;
            continue;
        }
        if (std::find(found.begin(), found.end(), key) != found.end()) {
            warn("ViseTweaks: duplicate INI setting: " + key);
            ok = false;
        } else found.push_back(key);
        apply_setting(settings, key, trim(line.substr(equal + 1)), base, ok);
    }
    if (file.bad()) { warn("ViseTweaks: could not finish reading ViseTweaks.ini"); ok = false; }
    return ok;
}
}
