#include "save_natives.hpp"
#include "shared.hpp"
#include <vise_natives.hpp>
#include <vise_story.hpp>

namespace vt::save {
namespace {
bool native(uint64_t hash, vise::NativeCall& call) {
    const auto* host = shared::host();
    if (!host || host->size < offsetof(vise_host_api_v1, invoke_native) + sizeof(host->invoke_native) ||
        !host->invoke_native) return false;
    return host->invoke_native(host->ctx, hash, &call.ctx) == VISE_OK;
}
}
bool request(bool manual) noexcept {
    vise::NativeCall call;
    if (manual) call.push_i32(0);
    return native(manual ? vise::natives::MISC::_PLM_QUEUE_SAVEGAME_OPERATION :
                            vise::natives::MISC::_REQUEST_SCRIPT_SAVE, call) &&
           call.ctx.return_count && call.return_bool();
}
uint64_t writes() noexcept {
    vise::NativeCall call;
    return native(vise::story::save_write_count_hash, call) && call.ctx.return_count ? call.return_u64() : 0;
}
bool busy() noexcept {
    vise::NativeCall call;
    return native(vise::natives::MISC::_IS_SAVE_IN_PROGRESS, call) && call.ctx.return_count && call.return_bool();
}
bool status(int& out) noexcept {
    vise::NativeCall call;
    call.push_i32(0);
    if (!native(vise::natives::MISC::_GET_STATUS_OF_SAVEGAME_OPERATION, call) || !call.ctx.return_count) return false;
    out = call.return_i32();
    return true;
}
}
