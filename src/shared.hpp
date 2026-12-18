#pragma once
#include <vise.hpp>
#include <cstdint>

namespace vt::shared {
using Log = void (*)(bool error, const char*);

const vise_host_api_v1* host() noexcept;
void set_host(const vise_host_api_v1* api) noexcept;
void log(vise_log_level_t level, const char* message) noexcept;
void log_platform(bool error, const char* message) noexcept;
void report_unregister(vise_status_t status, const char* message) noexcept;
int64_t now_ms() noexcept;
}
