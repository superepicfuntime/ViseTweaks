#include "pause_order.hpp"
#include <algorithm>

namespace vt::pause_order {
bool Order::add(std::string_view label) noexcept {
    if (label.empty() || label.size() > 255 || count_ == labels_.size()) return false;
    if (std::find(labels_.begin(), labels_.begin() + count_, label) != labels_.begin() + count_) return true;
    labels_[count_++].assign(label);
    return true;
}

int Order::priority(std::string_view label) const noexcept {
    for (std::size_t i = 0; i < count_; ++i)
        if (labels_[i] == label) return -1000 + static_cast<int>(i);
    if (label == "Save and Quit") return 1000;
    if (label == "Quit") return 1001;
    return 0;
}

void Order::sort(Row* rows, std::size_t count) const noexcept {
    if (!rows || count < 2) return;
    for (std::size_t i = 1; i < count; ++i) {
        const auto row = rows[i];
        auto j = i;
        while (j && priority(rows[j - 1].label) > priority(row.label)) {
            rows[j] = rows[j - 1];
            --j;
        }
        rows[j] = row;
    }
}

void Order::reset() noexcept {
    for (auto& label : labels_) label.clear();
    count_ = 0;
}
}
