#include "config.hpp"
#include "shared.hpp"

namespace vt::config {
std::filesystem::path module_path() noexcept {
    return shared::module_path(shared::module_for(reinterpret_cast<const void*>(&module_path))).replace_extension(L".ini");
}
}
