#include "background.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {
std::atomic<int> desktop_calls, input_calls, save_calls, notice_calls;
}
namespace vt::desktop { void check_timeout() noexcept { ++desktop_calls; } }
namespace vt::input { void tick_fallback() noexcept { ++input_calls; } }
namespace vt::save_quit { void background() noexcept { ++save_calls; } }
namespace vt::notice { void tick() noexcept { ++notice_calls; } }

int main() {
    if (!vt::background::start() || !vt::background::start()) return 1;
    for (int i = 0; i < 30 && (!desktop_calls || !input_calls || !save_calls || !notice_calls); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    vt::background::stop();
    if (!desktop_calls || !input_calls || !save_calls || !notice_calls) return 2;
    const auto at = desktop_calls.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    if (desktop_calls != at) return 3;
    std::puts("PASS ViseTweaks independent background worker");
    return 0;
}
