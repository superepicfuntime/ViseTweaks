#include "save_files.hpp"
#include "config.hpp"
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <cstdint>

namespace vt::save {
namespace {
std::filesystem::path root;
using Snapshot = std::map<std::wstring, std::pair<uint64_t, int64_t>>;
Snapshot initial;
Snapshot last;
std::mutex mutex;
bool story(const std::wstring& name) { return name.starts_with(L"SARC"); }
bool story_path(const std::filesystem::path& path) {
    auto p = path.parent_path();
    for (int i = 0; i < 3 && p != root; ++i, p = p.parent_path()) if (story(p.filename().wstring())) return true;
    return false;
}
bool collect(Snapshot& out) {
    out.clear();
    std::error_code error;
    if (root.empty()) return false;
    std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, error), end;
    if (error) return false;
    bool any = false;
    while (it != end) {
        const auto entry = *it;
        if (entry.is_regular_file(error) && !error && story_path(entry.path())) {
            WIN32_FILE_ATTRIBUTE_DATA data{};
            if (!GetFileAttributesExW(entry.path().c_str(), GetFileExInfoStandard, &data)) return false;
            const auto stamp = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
            out[entry.path().wstring()] = {uint64_t(data.nFileSizeHigh) << 32 | data.nFileSizeLow, int64_t(stamp)};
            any = true;
        }
        it.increment(error);
        if (error) return false;
    }
    return any;
}
}
bool find_root() noexcept {
    std::lock_guard lock(mutex);
    wchar_t path[MAX_PATH]{};
    const auto& configured = config::current().save_directory;
    if (!configured.empty()) {
        if (GetFileAttributesW(configured.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
        root = configured;
        return true;
    }
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA | CSIDL_FLAG_CREATE, nullptr, 0, path))) return false;
    const auto base = std::filesystem::path(path) / L"app.skuza.vodka" / L"data";
    std::error_code error;
    std::filesystem::directory_iterator it(base, error), end;
    int found = 0;
    std::filesystem::path candidate;
    for (; !error && it != end; it.increment(error)) {
        const auto p = it->path() / L"saves";
        if (std::filesystem::is_directory(p, error) && !error) { candidate = p; ++found; }
    }
    if (found != 1) return false;
    root = candidate;
    return true;
}
bool snapshot() noexcept { std::lock_guard lock(mutex); return collect(initial); }
bool changed() noexcept {
    std::lock_guard lock(mutex);
    Snapshot current;
    if (!collect(current)) return false;
    // Two matching observations avoid treating an in-progress write as a completed save.
    const bool stable = current == last;
    last = current;
    if (!stable) return false;
    for (const auto& [path, value] : current) {
        const auto it = initial.find(path);
        if (it == initial.end() || it->second != value) return true;
    }
    return false;
}
void reset() noexcept { std::lock_guard lock(mutex); root.clear(); initial.clear(); last.clear(); }
}
