#pragma once
#include <vise.h>
#include <cstddef>

namespace vt::pause_order {
inline constexpr uint32_t flag = 1;
struct Descriptor {
    vise_pause_entry_desc_v1 entry;
    int32_t order;
};
static_assert(offsetof(Descriptor, order) == sizeof(vise_pause_entry_desc_v1));
static_assert(sizeof(Descriptor) >= offsetof(Descriptor, order) + sizeof(int32_t));
}
