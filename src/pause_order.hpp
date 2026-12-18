#pragma once
#include <vise.h>
#include <cstddef>
#include <array>
#include <string>
#include <string_view>

namespace vt::pause_order {
inline constexpr uint32_t flag = 1;
struct Descriptor {
    vise_pause_entry_desc_v1 entry;
    int32_t order;
};
static_assert(offsetof(Descriptor, order) == sizeof(vise_pause_entry_desc_v1));
static_assert(sizeof(Descriptor) >= offsetof(Descriptor, order) + sizeof(int32_t));

struct Row {
    void* widget = nullptr;
    std::string_view label;
};

class Order {
public:
    bool add(std::string_view label) noexcept;
    int priority(std::string_view label) const noexcept;
    void sort(Row* rows, std::size_t count) const noexcept;
    void reset() noexcept;
private:
    std::array<std::string, 12> labels_{};
    std::size_t count_ = 0;
};
}
