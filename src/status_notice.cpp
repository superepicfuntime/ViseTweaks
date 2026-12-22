#include "status_notice.hpp"
#include "config.hpp"
#include "shared.hpp"
#include <atomic>
#include <cmath>
#include <cstddef>
#include <algorithm>

namespace vt::notice {
namespace {
std::atomic<Message> current;
std::atomic<int64_t> deadline, last_hud;
std::atomic<Message> platform_message;
}
const char* title(Message message) noexcept {
    switch (message) {
    case Message::SaveStarted: return "Saving game...";
    case Message::QuitStarted: return "Quitting game...";
    case Message::SaveUnavailable: return "Save and Quit could not be verified";
    case Message::QuitFailed: return "Quit Game failed";
    default: return "";
    }
}
const char* detail(Message message) noexcept {
    switch (message) {
    case Message::SaveStarted: return "The game will close after saving.";
    case Message::QuitStarted: return "The game will close shortly.";
    case Message::SaveUnavailable: return "The game was not closed.";
    case Message::QuitFailed: return "The game is still running.";
    default: return "";
    }
}
void reset() noexcept {
    current = platform_message = Message::None;
    deadline = last_hud = 0;
}
void show(Message message) noexcept {
    const auto now = shared::now_ms();
    if (message == Message::SaveStarted || message == Message::QuitStarted) {
        if (!config::current().saving_prompt) return;
        deadline = 0;
        current = message;
        return;
    }
    deadline = now + 8000;
    current = message;
}
void clear(Message message) noexcept {
    auto expected = message;
    if (current.compare_exchange_strong(expected, Message::None)) {
        deadline = 0;
        if (platform_message.exchange(Message::None) != Message::None) platform_hide();
    }
}
void tick() noexcept {
    const auto message = current.load();
    if (message == Message::None) return;
    const auto now = shared::now_ms();
    const bool progress = message == Message::SaveStarted || message == Message::QuitStarted;
    if (!progress && now >= deadline.load()) {
        clear(message);
        return;
    }
    const auto hud = last_hud.load();
    if ((!hud || now - hud >= 500) && platform_message.exchange(message) != message)
        platform_show(message);
}
void draw_progress(const vise_draw_api_v1* draw, Message message) noexcept {
    const float vw = draw->viewport_width, vh = draw->viewport_height;
    const float scale = std::min(vw / 1920.0f, vh / 1080.0f);
    const float unit = std::max(0.65f, std::min(1.5f, scale));
    const float box_width = std::min(vw * 0.90f, 560.0f * unit);
    const float box_height = std::min(vh * 0.45f, 176.0f * unit);
    const float x = (vw - box_width) * 0.5f, y = (vh - box_height) * 0.5f;
    const float pad = std::min(28.0f * unit, box_width * 0.08f);
    const float accent = std::min(5.0f * unit, box_width * 0.02f);
    draw->draw_rect(draw->ctx, x, y, box_width, box_height, 0.035f, 0.045f, 0.075f, 0.96f, 4.0f * unit);
    if (draw->draw_rect_outline)
        draw->draw_rect_outline(draw->ctx, x, y, box_width, box_height, 0.72f, 0.76f, 0.85f, 0.65f, 4.0f * unit, unit);
    draw->draw_rect(draw->ctx, x, y, accent, box_height, 0.82f, 0.18f, 0.40f, 1.0f, 2.0f * unit);
    const auto title_text = vise::view(title(message));
    const auto subtitle = vise::view(detail(message));
    const float title_size = std::min(36.0f * unit, box_height * 0.29f);
    const float subtitle_size = std::min(23.0f * unit, box_height * 0.20f);
    if (draw->size >= offsetof(vise_draw_api_v1, measure_text_px) + sizeof(draw->measure_text_px) &&
        draw->draw_text_px && draw->measure_text_px) {
        float title_w = 0, title_h = 0, subtitle_w = 0, subtitle_h = 0;
        draw->measure_text_px(draw->ctx, title_text, title_size, VISE_TEXT_WEIGHT_BOLD, &title_w, &title_h);
        draw->measure_text_px(draw->ctx, subtitle, subtitle_size, VISE_TEXT_WEIGHT_REGULAR, &subtitle_w, &subtitle_h);
        if (title_w > 0 && subtitle_w > 0) {
            const float gap = 12.0f * unit;
            const float total = title_h + subtitle_h + gap;
            const float top = y + (box_height - total) * 0.5f;
            draw->draw_text_px(draw->ctx, x + pad + (box_width - 2 * pad - title_w) * 0.5f, top,
                               title_text, title_size, VISE_TEXT_WEIGHT_BOLD, 1, 1, 1, 1, VISE_TEXT_ALIGN_LEFT);
            draw->draw_text_px(draw->ctx, x + pad + (box_width - 2 * pad - subtitle_w) * 0.5f, top + title_h + gap,
                               subtitle, subtitle_size, VISE_TEXT_WEIGHT_REGULAR, 0.78f, 0.82f, 0.90f, 1, VISE_TEXT_ALIGN_LEFT);
            return;
        }
    }
    // Older VISE hosts expose only legacy scaled text, not pixel-sized measurement.
    const float title_scale = title_size / 13.0f, subtitle_scale = subtitle_size / 13.0f;
    const float top = y + box_height * 0.27f;
    draw->draw_text(draw->ctx, x + box_width * 0.5f, top, title_text, title_scale, 1, 1, 1, 1, VISE_TEXT_ALIGN_CENTER);
    draw->draw_text(draw->ctx, x + box_width * 0.5f, top + box_height * 0.34f, subtitle, subtitle_scale,
                    0.78f, 0.82f, 0.90f, 1, VISE_TEXT_ALIGN_CENTER);
}
void draw(const vise_draw_api_v1* draw) noexcept {
    if (!draw ||
        draw->size < offsetof(vise_draw_api_v1, measure_text) + sizeof(draw->measure_text) ||
        !draw->draw_rect || !draw->draw_text || !draw->measure_text ||
        !std::isfinite(draw->viewport_width) || !std::isfinite(draw->viewport_height) ||
        draw->viewport_width <= 0 || draw->viewport_height <= 0) return;
    last_hud = shared::now_ms();
    if (platform_message.exchange(Message::None) != Message::None) platform_hide();
    const auto current_notice = current.load();
    if (current_notice == Message::None) return;
    const bool progress = current_notice == Message::SaveStarted || current_notice == Message::QuitStarted;
    if (!progress && shared::now_ms() >= deadline.load()) return;
    if (progress) { draw_progress(draw, current_notice); return; }
    const char* message = current_notice == Message::SaveUnavailable
        ? "Save and Quit could not be verified\nThe game was not closed."
        : "Quit Game failed\nThe game is still running.";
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
