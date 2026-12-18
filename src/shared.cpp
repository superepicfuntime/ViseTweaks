#include "shared.hpp"
#include <chrono>

namespace vt::shared {
namespace {
const vise_host_api_v1* current;
}

const vise_host_api_v1* host() noexcept { return current; }
void set_host(const vise_host_api_v1* api) noexcept { current = api; }
void log(vise_log_level_t level, const char* message) noexcept {
    if (current && current->log) current->log(current->ctx, level, vise::view(message));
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
}
