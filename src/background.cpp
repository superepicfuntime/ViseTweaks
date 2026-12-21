#include "background.hpp"
#include "game_quit.hpp"
#include "input_module.hpp"
#include "save_and_quit.hpp"
#include "status_notice.hpp"
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>

namespace vt::background {
namespace {
std::mutex mutex;
std::condition_variable wake;
std::thread worker;
bool running;

void loop() {
    std::unique_lock lock(mutex);
    while (running) {
        lock.unlock();
        desktop::check_timeout();
        input::tick_fallback();
        save_quit::background();
        notice::tick();
        lock.lock();
        if (running) wake.wait_for(lock, std::chrono::milliseconds(50));
    }
}
}

bool start() noexcept {
    std::lock_guard lock(mutex);
    if (running) return true;
    try {
        running = true;
        worker = std::thread(loop);
        return true;
    } catch (const std::system_error&) {
        running = false;
        return false;
    }
}
void stop() noexcept {
    {
        std::lock_guard lock(mutex);
        running = false;
    }
    wake.notify_all();
    if (worker.joinable()) worker.join();
}
}
