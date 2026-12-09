#pragma once

#include <cstdint>

#include "agent_protocol.h"

namespace isaac_lens::controller::agent_state {

// A decision is deliberately separate from the packet itself.  The pipe
// worker can therefore discard stale/invalid packets without touching UI or
// game-state globals, while the existing UI update order stays unchanged.
struct Decision {
    agent_protocol::SnapshotValidationError validation_error =
        agent_protocol::SnapshotValidationError::none;
    bool accepted = false;
    bool stale = false;
    bool same_visible = false;
    bool same_inventory = false;
    bool game_inactive = false;
    bool run_time_rewound = false;
};

class Tracker {
public:
    Tracker() = default;

    [[nodiscard]] Decision Evaluate(const isaac_lens::GameStatePacket& packet) noexcept;
    void Reset() noexcept;

private:
    std::uint64_t last_snapshot_sequence_ = 0;
    bool have_valid_frame_count_ = false;
    std::uint32_t last_valid_frame_count_ = 0;
    bool have_visible_game_state_ = false;
    isaac_lens::GameStatePacket last_visible_game_state_{};
};

} // namespace isaac_lens::controller::agent_state
