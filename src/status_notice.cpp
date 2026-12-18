#include "status_notice.hpp"
#include "shared.hpp"
#include <atomic>
#include <cmath>
#include <cstddef>

namespace vt::notice {
namespace {
std::atomic<Message> current;
std::atomic<int64_t> deadline;
}
void reset() noexcept { current = Message::None; deadline = 0; }
void show(Message message) noexcept { current = message; deadline = shared::now_ms() + 8000; }
void draw(const vise_draw_api_v1* draw) noexcept {
    if (shared::now_ms() >= deadline.load() || !draw ||
        draw->size < offsetof(vise_draw_api_v1, measure_text) + sizeof(draw->measure_text) ||
        !draw->draw_rect || !draw->draw_text || !draw->measure_text ||
        !std::isfinite(draw->viewport_width) || !std::isfinite(draw->viewport_height) ||
        draw->viewport_width <= 0 || draw->viewport_height <= 0) return;
    const auto current_notice = current.load();
    const char* message = current_notice == Message::SaveUnavailable
        ? "Save and Quit could not be verified\nThe game was not closed."
        : "Quit failed\nThe game is still running.";
    const auto text = vise::view(message);
    float width = 0, height = 0;
    draw->measure_text(draw->ctx, text, 1.0f, &width, &height);
    if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0) return;
    float scale = draw->viewport_height * 0.05f / height;
    const float padding = draw->viewport_height * 0.012f;
    const float available_width = draw->viewport_width * 0.92f - 2 * padding;
    if (available_width <= 0) return;
    if (width * scale > available_width) scale = available_width / width;
    const float box_width = width * scale + 2 * padding;
    const float box_height = height * scale + 2 * padding;
    const float x = (draw->viewport_width - box_width) * 0.5f;
    const float y = draw->viewport_height * 0.03f;
    draw->draw_rect(draw->ctx, x, y, box_width, box_height, 0, 0, 0, 0.85f, padding * 0.3f);
    draw->draw_text(draw->ctx, x + padding, y + padding, text, scale, 1, 1, 1, 1, 0);
}
}
