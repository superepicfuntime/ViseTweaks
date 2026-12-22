#include "config.hpp"
#include "shared.hpp"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string_view>
#include <vector>

namespace vt::config {
namespace {
Settings settings;
constexpr int config_version = 2;
struct Option { const char* key; const char* section; const char* name; const char* fallback; };
constexpr Option options[] = {
    {"quit", "pausemenu", "quit", "true"},
    {"saveandquit", "pausemenu", "save_and_quit", "true"},
    {"quiticon", "pausemenu", "quit_icon", "quit"},
    {"saveandquiticon", "pausemenu", "save_and_quit_icon", "game"},
    {"startupskip", "startup", "startup_skip", "true"},
    {"startupkeyboardfallback", "startup", "startup_keyboard_fallback", "true"},
    {"controllercursor", "input", "controller_cursor", "true"},
    {"blockinputwhilesaving", "input", "block_input_while_saving", "true"},
    {"savingprompt", "saving", "saving_prompt", "true"},
    {"pausesave", "advanced", "pause_save", "true"},
    {"savedirectory", "advanced", "save_directory", ""},
};
struct Parsed {
    int version = 0;
    bool saw_version = false, rewrite = false;
    std::map<std::string, std::string> values;
    std::vector<std::string> archived;
};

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
std::string normalized_key(std::string_view value) {
    auto key = lower(trim(value));
    key.erase(std::remove(key.begin(), key.end(), '_'), key.end());
    return key;
}
bool boolean(std::string_view value, bool& out) {
    const auto key = lower(trim(value));
    if (key == "true" || key == "1" || key == "yes" || key == "on") { out = true; return true; }
    if (key == "false" || key == "0" || key == "no" || key == "off") { out = false; return true; }
    return false;
}
bool icon(std::string_view value, Icon& out) {
    const auto key = lower(trim(value));
    if (key == "default") out = Icon::Default;
    else if (key == "settings") out = Icon::Settings;
    else if (key == "map") out = Icon::Map;
    else if (key == "game") out = Icon::Game;
    else if (key == "store" || key == "offers") out = Icon::Store;
    else if (key == "help") out = Icon::Help;
    else if (key == "photo" || key == "photomode") out = Icon::Photo;
    else if (key == "quit") out = Icon::Quit;
    else return false;
    return true;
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
const Option* option(std::string_view key) {
    for (const auto& item : options) if (key == item.key) return &item;
    return nullptr;
}
bool known_section(std::string_view section) {
    return section.empty() || section == "visetweaks" || section == "pausemenu" ||
           section == "startup" || section == "input" || section == "saving" || section == "advanced";
}
const char* section_name(std::string_view section) {
    if (section == "visetweaks") return "vise_tweaks";
    if (section == "pausemenu") return "pause_menu";
    if (section == "startup") return "startup";
    if (section == "input") return "input";
    if (section == "saving") return "saving";
    if (section == "advanced") return "advanced";
    return "unrecognized";
}
bool apply_setting(Settings& out, const std::string& key, const std::string& value,
         const std::filesystem::path& base, bool& ok) {
    if (key == "savedirectory") {
        const auto raw = without_comment(value);
        if (raw.empty()) { out.save_directory.clear(); return true; }
        std::wstring path;
        if (!to_wide(raw, path)) { warn("ViseTweaks: invalid UTF-8 in save_directory; keeping the default"); ok = false; return false; }
        out.save_directory = path;
        // Relative paths belong to the INI, not the game's working directory.
        if (out.save_directory.is_relative()) out.save_directory = (base / out.save_directory).lexically_normal();
        return true;
    }
    if (key == "quiticon" || key == "saveandquiticon") {
        Icon selected = Icon::Default;
        if (!icon(without_comment(value), selected)) {
            warn("ViseTweaks: invalid stock icon for " + key + "; keeping the default");
            ok = false;
            return false;
        }
        if (key == "quiticon") out.quit_icon = selected;
        else out.save_icon = selected;
        return true;
    }
    bool enabled = false;
    if (!boolean(without_comment(value), enabled)) {
        warn("ViseTweaks: invalid boolean for " + key + "; keeping the default");
        ok = false;
        return false;
    }
    if (key == "quit") out.quit = enabled;
    else if (key == "saveandquit") out.save_and_quit = enabled;
    else if (key == "startupskip") out.startup_skip = enabled;
    else if (key == "startupkeyboardfallback") out.startup_keyboard_fallback = enabled;
    else if (key == "controllercursor") out.controller_cursor = enabled;
    else if (key == "savingprompt") out.saving_prompt = enabled;
    else if (key == "blockinputwhilesaving") out.block_input = enabled;
    else if (key == "pausesave") out.pause_save = enabled;
    return true;
}
std::string value(const Parsed& parsed, const char* key) {
    const auto it = parsed.values.find(key);
    if (it != parsed.values.end()) return it->second;
    const auto* item = option(key);
    return item ? item->fallback : "";
}
std::string render(const Parsed& parsed) {
    std::ostringstream out;
    out << "; ViseTweaks configuration. Keep this file beside ViseTweaks.asi.\n"
        << "; Restart the game after editing. Boolean values accept true/false, 1/0, yes/no, or on/off.\n"
        << "; Older INIs are upgraded automatically; existing settings are preserved.\n\n"
        << "[vise_tweaks]\n"
        << "; Configuration format version. Do not change this unless instructed.\n"
        << "config_version=" << config_version << "\n\n"
        << "[pause_menu]\n"
        << "; Add the native Quit Game row to the pause menu. It closes without confirmation;\n"
        << "; unsaved progress can be lost.\n"
        << "quit=" << value(parsed, "quit") << "\n"
        << "; Add the native Save and Quit row. It verifies the save before closing the game.\n"
        << "save_and_quit=" << value(parsed, "saveandquit") << "\n"
        << "; Stock icons for each row: default, settings, map, game, store, help, photo, quit.\n"
        << "; Default keeps the cloned Settings icon. Stock VISE 0.9.5 supports Quit; older cores fall back to Settings.\n"
        << "quit_icon=" << value(parsed, "quiticon") << "\n"
        << "; The Game icon is used for Save and Quit; there is no verified stock Save icon.\n"
        << "save_and_quit_icon=" << value(parsed, "saveandquiticon") << "\n\n"
        << "[startup]\n"
        << "; Skip the title screen while the game window is focused. It does not run in the background.\n"
        << "startup_skip=" << value(parsed, "startupskip") << "\n"
        << "; Send Shift, Enter, or Space only when controller input cannot be read.\n"
        << "; This only applies when startup_skip is enabled.\n"
        << "startup_keyboard_fallback=" << value(parsed, "startupkeyboardfallback") << "\n\n"
        << "[input]\n"
        << "; Hide the cursor for controller input and restore it for keyboard/mouse input.\n"
        << "controller_cursor=" << value(parsed, "controllercursor") << "\n"
        << "; Block controller and keyboard input while saving and closing, including Quit Game. The mod's own\n"
        << "; controller-B fallback still works; input is restored if saving or closing fails.\n"
        << "block_input_while_saving=" << value(parsed, "blockinputwhilesaving") << "\n\n"
        << "[saving]\n"
        << "; Show the centered saving and quitting prompts until the game closes. Failure messages are always shown.\n"
        << "saving_prompt=" << value(parsed, "savingprompt") << "\n\n"
        << "[advanced]\n"
        << "; Try the optional matching VISE core save bridge. False, or an unavailable bridge,\n"
        << "; uses controller B to leave the pause menu before requesting the save.\n"
        << "pause_save=" << value(parsed, "pausesave") << "\n"
        << "; Leave empty for automatic runner save discovery. Set an explicit saves directory if\n"
        << "; discovery is ambiguous. Relative paths resolve beside this INI. Quote paths containing\n"
        << "; spaces, #, or ;. The mod never modifies save files itself.\n"
        << "save_directory=" << value(parsed, "savedirectory") << "\n";
    if (!parsed.archived.empty()) {
        out << "\n[unrecognized]\n"
            << "; Values not recognized by this version are kept here for reference.\n";
        for (const auto& line : parsed.archived) out << line << "\n";
    }
    return out.str();
}
bool write_config(const std::filesystem::path& path, const std::string& content, bool replace) {
    auto temporary = path;
    temporary += L".tmp." + std::to_wstring(GetCurrentProcessId());
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.close();
    if (!file) { std::error_code error; std::filesystem::remove(temporary, error); return false; }
    if (MoveFileExW(temporary.c_str(), path.c_str(), replace ? MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH : MOVEFILE_WRITE_THROUGH))
        return true;
    std::error_code error;
    std::filesystem::remove(temporary, error);
    return false;
}
bool backup(const std::filesystem::path& path, int version) {
    auto target = path;
    target += L".v" + std::to_wstring(version) + L".bak";
    const auto attributes = GetFileAttributesW(target.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) return (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    return CopyFileW(path.c_str(), target.c_str(), TRUE) != 0;
}
}
const Settings& current() noexcept { return settings; }
const char* icon_name(Icon value) noexcept {
    switch (value) {
    case Icon::Settings: return "settings";
    case Icon::Map: return "map";
    case Icon::Game: return "game";
    case Icon::Store: return "store";
    case Icon::Help: return "help";
    case Icon::Photo: return "photo";
    case Icon::Quit: return "quit";
    default: return "default";
    }
}
bool load(const std::filesystem::path& path) noexcept {
    settings = {};
    if (path.empty()) { warn("ViseTweaks: could not locate the plugin configuration path; using defaults"); return false; }
    const auto base = path.parent_path();
    bool ok = true;
    std::error_code error;
    const auto exists = std::filesystem::exists(path, error);
    if (error) { warn("ViseTweaks: could not check ViseTweaks.ini; using defaults"); return false; }
    Parsed parsed;
    if (!exists) {
        if (!write_config(path, render(parsed), false)) {
            warn("ViseTweaks: could not create ViseTweaks.ini; using defaults");
            return false;
        }
        return ok;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) { warn("ViseTweaks: could not read ViseTweaks.ini; using defaults"); return false; }
    std::string line, section;
    bool first = true;
    while (std::getline(file, line)) {
        if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        first = false;
        line = trim(line);
        if (line.empty() || line.front() == ';' || line.front() == '#') continue;
        if (line.front() == '[') {
            const auto end = line.find(']');
            if (end == std::string::npos) { warn("ViseTweaks: invalid INI section; using defaults for that section"); ok = false; continue; }
            const auto spelling = trim(line.substr(1, end - 1));
            section = normalized_key(spelling);
            if ((known_section(section) || section == "unrecognized") &&
                spelling != section_name(section)) parsed.rewrite = true;
            if (!known_section(section) && section != "unrecognized") {
                warn("ViseTweaks: unknown INI section: " + section);
                parsed.archived.push_back("; Original section: [" + section + "]");
                ok = false;
            }
            continue;
        }
        if (section == "unrecognized") { parsed.archived.push_back(line); continue; }
        const auto equal = line.find('=');
        if (equal == std::string::npos) { warn("ViseTweaks: invalid INI line; expected key=value"); ok = false; continue; }
        const auto spelling = trim(line.substr(0, equal));
        const auto key = normalized_key(spelling);
        const auto raw = trim(line.substr(equal + 1));
        if (key == "configversion" && (section.empty() || section == "visetweaks")) {
            const auto text = without_comment(raw);
            int version = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), version);
            if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || version < 0) {
                warn("ViseTweaks: invalid config_version; treating the file as legacy");
                parsed.archived.push_back("; Previous invalid config_version: " + raw);
                ok = false;
            } else parsed.version = version;
            parsed.saw_version = true;
            if (section.empty() || spelling != "config_version") parsed.rewrite = true;
            continue;
        }
        const auto* item = option(key);
        if (!item) {
            warn("ViseTweaks: unknown INI setting: " + key);
            parsed.archived.push_back(line);
            ok = false;
            continue;
        }
        if (parsed.values.find(key) != parsed.values.end()) {
            warn("ViseTweaks: duplicate INI setting: " + key);
            parsed.archived.push_back("; Earlier value for " + std::string(item->name) + ": " + parsed.values[key]);
            ok = false;
        }
        if (apply_setting(settings, key, raw, base, ok)) parsed.values[key] = raw;
        else parsed.archived.push_back("; Previous invalid value for " + std::string(item->name) + ": " + raw);
        if (section != item->section || spelling != item->name) parsed.rewrite = true;
    }
    if (file.bad()) { warn("ViseTweaks: could not finish reading ViseTweaks.ini"); ok = false; }
    file.close();
    if (parsed.version > config_version) {
        warn("ViseTweaks: configuration is newer than this plugin; leaving it unchanged");
        return false;
    }
    if (!parsed.saw_version || parsed.version < config_version) parsed.rewrite = true;
    for (const auto& item : options)
        if (parsed.values.find(item.key) == parsed.values.end()) parsed.rewrite = true;
    if (parsed.rewrite) {
        if (!backup(path, parsed.version)) {
            warn("ViseTweaks: could not back up ViseTweaks.ini; leaving it unchanged");
            return false;
        }
        if (!write_config(path, render(parsed), true)) {
            warn("ViseTweaks: could not upgrade ViseTweaks.ini; keeping the existing file");
            return false;
        }
        shared::log(VISE_LOG_INFO, "ViseTweaks: upgraded ViseTweaks.ini and preserved existing settings");
    }
    return ok;
}
}
