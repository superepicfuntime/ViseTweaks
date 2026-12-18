#pragma once
#include <vise.hpp>
#include <cstdint>
#include <filesystem>
#include <windows.h>

namespace vt::shared {
using Log = void (*)(bool error, const char*);

const vise_host_api_v1* host() noexcept;
void set_host(const vise_host_api_v1* api) noexcept;
void log(vise_log_level_t level, const char* message) noexcept;
void log_if(Log logger, bool error, const char* message) noexcept;
void log_platform(bool error, const char* message) noexcept;
void report_unregister(vise_status_t status, const char* message) noexcept;
// Steady time for save progress; Windows uptime for input and close watchdogs.
int64_t now_ms() noexcept;
uint64_t tick_ms() noexcept;
HMODULE module_for(const void* address, bool pin = false) noexcept;
std::filesystem::path module_path(HMODULE module) noexcept;
}
