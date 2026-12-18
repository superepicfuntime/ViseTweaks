#include "shared.hpp"
#include <chrono>
#include <iterator>

namespace vt::shared {
namespace {
const vise_host_api_v1* current;
}

const vise_host_api_v1* host() noexcept { return current; }
void set_host(const vise_host_api_v1* api) noexcept { current = api; }
void log(vise_log_level_t level, const char* message) noexcept {
    if (current && current->log) current->log(current->ctx, level, vise::view(message));
}
void log_if(Log logger, bool error, const char* message) noexcept {
    if (logger) logger(error, message);
}
void log_platform(bool error, const char* message) noexcept {
    log(error ? VISE_LOG_ERROR : VISE_LOG_INFO, message);
}
void report_unregister(vise_status_t status, const char* message) noexcept {
    if (status != VISE_OK && status != VISE_ERR_NOT_FOUND) log(VISE_LOG_WARN, message);
}
int64_t now_ms() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
uint64_t tick_ms() noexcept { return GetTickCount64(); }
HMODULE module_for(const void* address, bool pin) noexcept {
    HMODULE module = nullptr;
    const auto flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       (pin ? GET_MODULE_HANDLE_EX_FLAG_PIN : GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT);
    return GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(address), &module) ? module : nullptr;
}
std::filesystem::path module_path(HMODULE module) noexcept {
    if (!module) return {};
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    return length && length < std::size(path) ? std::filesystem::path(path) : std::filesystem::path{};
}
}
