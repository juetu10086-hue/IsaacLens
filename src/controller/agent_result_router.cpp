#include "agent_result_router.h"

namespace isaac_lens::controller::agent_result {

bool IsMutationCommand(isaac_lens::CommandType command) noexcept {
    switch (command) {
    case isaac_lens::CommandType::add_collectible:
    case isaac_lens::CommandType::remove_collectible:
    case isaac_lens::CommandType::set_resource:
    case isaac_lens::CommandType::set_health:
    case isaac_lens::CommandType::set_active_charge:
    case isaac_lens::CommandType::run_add_life:
        return true;
    default:
        return false;
    }
}

Route Classify(const isaac_lens::CommandResultPacket& packet,
               const PendingMutationState& pending,
               std::uint64_t active_session_id) noexcept {
    Route route;
    route.kind = packet.command == isaac_lens::CommandType::refresh_state
        ? CommandResultKind::refresh_state
        : IsMutationCommand(packet.command) ? CommandResultKind::mutation
                                             : CommandResultKind::ordinary;
    route.clears_state_refresh = route.kind == CommandResultKind::refresh_state &&
        packet.status != ERROR_IO_PENDING;

    if (!pending.active || pending.request_id != packet.request_id ||
        pending.session_id != active_session_id) {
        return route;
    }

    route.disposition.pending = pending;
    route.disposition.matched = true;
    route.disposition.payload_matches =
        packet.command == pending.command &&
        packet.player_index == static_cast<std::int32_t>(pending.player_index) &&
        packet.item_id == pending.item_id && packet.value == pending.value &&
        packet.slot == pending.slot && packet.aux == pending.aux &&
        packet.flags == pending.flags;
    route.in_progress = route.disposition.payload_matches &&
        packet.status == ERROR_IO_PENDING;
    route.consumes_pending = !route.in_progress;
    return route;
}

} // namespace isaac_lens::controller::agent_result
