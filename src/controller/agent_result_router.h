#pragma once

#include <cstdint>

#include "command_types.h"
#include "protocol.h"

namespace isaac_lens::controller::agent_result {

// The pipe worker receives several kinds of command results.  Keeping the
// classification and pending-request comparison here makes the worker a
// transport loop instead of a second command-state implementation.
enum class CommandResultKind : std::uint8_t {
    ordinary,
    mutation,
    refresh_state,
};

struct Route {
    CommandResultDisposition disposition{};
    CommandResultKind kind = CommandResultKind::ordinary;
    bool consumes_pending = false;
    bool clears_state_refresh = false;
    bool in_progress = false;
};

[[nodiscard]] bool IsMutationCommand(isaac_lens::CommandType command) noexcept;

[[nodiscard]] Route Classify(const isaac_lens::CommandResultPacket& packet,
                             const PendingMutationState& pending,
                             std::uint64_t active_session_id) noexcept;

} // namespace isaac_lens::controller::agent_result
