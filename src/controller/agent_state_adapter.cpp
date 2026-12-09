#include "agent_state_adapter.h"

#include "game_state.h"

namespace isaac_lens::controller::agent_state {

Decision Tracker::Evaluate(const isaac_lens::GameStatePacket& packet) noexcept {
    Decision decision;
    if (packet.snapshot_sequence == 0 ||
        packet.snapshot_sequence <= last_snapshot_sequence_) {
        decision.stale = true;
        return decision;
    }

    // Preserve the existing worker semantics: the sequence is consumed before
    // validation, so a malformed packet is logged once and cannot be retried
    // forever when the agent repeats that sequence.
    last_snapshot_sequence_ = packet.snapshot_sequence;
    decision.validation_error = agent_protocol::ValidateGameState(packet);
    if (decision.validation_error != agent_protocol::SnapshotValidationError::none) {
        return decision;
    }

    decision.accepted = true;
    decision.game_inactive = packet.game_active == 0;
    if (decision.game_inactive) {
        have_valid_frame_count_ = false;
        last_valid_frame_count_ = 0;
    } else if ((packet.context_flags & isaac_lens::game_context_difficulty_time) != 0) {
        // Track every valid packet, independently of visual/inventory dedup.
        // Unknown time must not erase the last confirmed run-time baseline.
        decision.run_time_rewound = have_valid_frame_count_ &&
            packet.frame_count < last_valid_frame_count_;
        have_valid_frame_count_ = true;
        last_valid_frame_count_ = packet.frame_count;
    }
    if (have_visible_game_state_) {
        decision.same_visible = isaac_lens::controller::SameVisibleGameState(
            packet, last_visible_game_state_);
        decision.same_inventory = isaac_lens::controller::SameInventoryGameState(
            packet, last_visible_game_state_);
    }
    if (decision.run_time_rewound) {
        decision.same_visible = false;
        decision.same_inventory = false;
    }
    if (!decision.same_visible) {
        last_visible_game_state_ = packet;
        have_visible_game_state_ = true;
    }
    return decision;
}

void Tracker::Reset() noexcept {
    last_snapshot_sequence_ = 0;
    have_valid_frame_count_ = false;
    last_valid_frame_count_ = 0;
    have_visible_game_state_ = false;
    last_visible_game_state_ = {};
}

} // namespace isaac_lens::controller::agent_state
