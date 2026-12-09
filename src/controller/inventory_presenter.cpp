#include "inventory_presenter.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "agent_service.h"
#include "game_state.h"
#include "mutation_rules.h"

namespace isaac_lens::controller {
namespace {

bool SameCollectibles(const std::vector<isaac_lens::CollectibleStack>& left,
                      const std::vector<isaac_lens::CollectibleStack>& right) {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (left[index].item_id != right[index].item_id ||
            left[index].count != right[index].count) return false;
    }
    return true;
}

bool SameRecommendationPlayerState(const isaac_lens::PlayerState& left,
                                   const isaac_lens::PlayerState& right) {
    constexpr std::uint32_t recommendation_flags =
        isaac_lens::player_state_type | isaac_lens::player_state_health |
        isaac_lens::player_state_resources | isaac_lens::player_state_properties |
        isaac_lens::player_state_combat | isaac_lens::player_state_slots;
    if ((left.flags & recommendation_flags) !=
        (right.flags & recommendation_flags)) return false;
    const auto player_type = [](const isaac_lens::PlayerState& player) {
        return (player.flags & isaac_lens::player_state_type) != 0
            ? player.player_type : -1;
    };
    if (player_type(left) != player_type(right) ||
        left.weapon_type_mask != right.weapon_type_mask ||
        left.combat_flags != right.combat_flags) return false;

    const auto recommendation_signals = [](const isaac_lens::PlayerState& player) {
        const bool properties =
            (player.flags & isaac_lens::player_state_properties) != 0;
        const float tear_rate = properties && player.max_fire_delay > -0.99f
            ? 30.0f / (player.max_fire_delay + 1.0f) : 0.0f;
        const bool health = (player.flags & isaac_lens::player_state_health) != 0;
        const bool resources =
            (player.flags & isaac_lens::player_state_resources) != 0;
        const bool slots = (player.flags & isaac_lens::player_state_slots) != 0;
        const int reserve =
            (std::max)(0, player.hearts) + (std::max)(0, player.soul_hearts) +
            (std::max)(0, player.bone_hearts) * 2;
        bool has_active = false;
        if (slots) {
            for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
                if (player.active_items[slot] > 0) has_active = true;
            }
        }
        // Match BuildContext/ScoreContext/RuleRiskForItem predicates exactly.
        // Arithmetic resource buckets miss 5->6 coins and 1->2 keys, while
        // charge increments and extra copies of active items do not affect
        // any current recommendation rule and need no refresh.
        return std::array<int, 17>{
            properties && player.damage < 3.5f,
            properties && tear_rate < 2.5f,
            properties && player.move_speed < 1.0f,
            properties &&
                mutation_rules::TearRangeDisplayValue(player.tear_range) < 7.5,
            properties && player.luck < 0.0f,
            health && reserve <= 4,
            properties && tear_rate >= 5.0f,
            properties && player.move_speed >= 1.9f,
            resources && player.coins <= 5,
            resources && player.coins >= 15,
            resources && player.coins >= 50,
            resources && player.bombs <= 2,
            resources && player.keys <= 1,
            properties ? (player.shot_speed < 0.8f ? -1 :
                player.shot_speed > 1.5f ? 1 : 0) : 0,
            has_active,
            slots && player.active_items[0] > 0,
            player.extra_lives > 0,
        };
    };
    return recommendation_signals(left) == recommendation_signals(right);
}

} // namespace

void ApplyInventorySnapshot(const InventorySnapshot& incoming,
                            const InventoryPresentationContext& context) {
    if (context.game_state == nullptr || context.agent == nullptr) return;
    GameStateStore& state = *context.game_state;
    InventorySnapshot snapshot = incoming;
    // Preserve a last-good list only for the same player/run/session. It is
    // explicitly marked unavailable, not presented as current count data.
    // Player switches, run restarts and disconnects must clear the old list.
    if (snapshot.active && !snapshot.run_time_rewound && !snapshot.collectibles_available && state.initialized &&
        state.active && snapshot.session_id == state.session_id &&
        snapshot.selected_player_index == state.selected_player &&
        snapshot.player_count == state.player_count &&
        snapshot.frame_count >= state.frame_count &&
        snapshot.selected_player_index < snapshot.player_count &&
        snapshot.players[snapshot.selected_player_index].player_type ==
            state.player_states[snapshot.selected_player_index].player_type) {
        snapshot.collectibles = state.collectibles;
    }
    const std::uint64_t active_session_id = context.agent->ActiveSessionId();
    const bool is_last_closed_session = active_session_id == 0 &&
        !snapshot.active && snapshot.session_id != 0 &&
        snapshot.session_id == context.agent->LastClosedSessionId();
    if (snapshot.session_id != 0 &&
        snapshot.session_id != active_session_id && !is_last_closed_session) {
        return;
    }
    // The pipe worker already rejects stale packets, but the UI message queue
    // can still contain an older payload when a refresh and a mutation result
    // arrive close together. Never let an older snapshot roll the controls
    // back after a newer one has been accepted.
    if (snapshot.snapshot_sequence != 0 && state.snapshot_sequence != 0 &&
        snapshot.session_id == state.session_id &&
        snapshot.snapshot_sequence <= state.snapshot_sequence) {
        return;
    }
    if (context.synchronize_pins) {
        context.synchronize_pins(snapshot.session_id, snapshot.active);
    }

    const bool same_inventory = state.initialized &&
        snapshot.session_id == state.session_id &&
        snapshot.active == state.active &&
        snapshot.collectibles_available == state.collectibles_available &&
        SameCollectibles(snapshot.collectibles, state.collectibles);
    bool same_trinkets = state.initialized && snapshot.active == state.active &&
        snapshot.session_id == state.session_id && snapshot.selected_player_index == state.selected_player;
    if (same_trinkets && snapshot.active && snapshot.selected_player_index < snapshot.player_count) {
        const auto& current = snapshot.players[snapshot.selected_player_index];
        const auto& previous = state.player_states[snapshot.selected_player_index];
        constexpr auto flags = player_state_slots | player_state_trinket_capacity |
            player_state_smelted_trinkets | player_state_smelted_exact |
            player_state_smelted_stale;
        same_trinkets = (current.flags & flags) == (previous.flags & flags) &&
            std::memcmp(current.trinkets, previous.trinkets, sizeof(current.trinkets)) == 0 &&
            std::memcmp(current.smelted_trinkets, previous.smelted_trinkets, sizeof(current.smelted_trinkets)) == 0;
    }
    const bool same_recommendation_context = state.initialized &&
        snapshot.active == state.active &&
        snapshot.player_count == state.player_count &&
        snapshot.selected_player_index == state.selected_player &&
        snapshot.stage == state.stage &&
        snapshot.stage_type == state.stage_type &&
        snapshot.room_type == state.room_type &&
        snapshot.difficulty == state.difficulty &&
        same_inventory &&
        (!snapshot.active ||
         snapshot.selected_player_index >= isaac_lens::kMaxPlayers ||
         SameRecommendationPlayerState(
             snapshot.players[snapshot.selected_player_index],
             state.player_states[snapshot.selected_player_index]));
    bool same_player_context = state.initialized &&
        snapshot.player_count == state.player_count &&
        snapshot.selected_player_index == state.selected_player &&
        snapshot.context_flags == state.context_flags &&
        snapshot.stage == state.stage && snapshot.stage_type == state.stage_type &&
        snapshot.room_index == state.room_index &&
        snapshot.previous_room_index == state.previous_room_index &&
        snapshot.room_type == state.room_type &&
        snapshot.difficulty == state.difficulty &&
        snapshot.alive_enemies == state.alive_enemies;
    if (same_player_context && snapshot.active &&
        snapshot.selected_player_index < snapshot.player_count) {
        same_player_context = std::memcmp(
            &snapshot.players[snapshot.selected_player_index],
            &state.player_states[snapshot.selected_player_index],
            sizeof(isaac_lens::PlayerState)) == 0;
    }

    if (same_inventory && same_player_context && !snapshot.run_time_rewound) {
        if (context.apply_player_selector) context.apply_player_selector(snapshot);
        // Unchanged selected-player controls do not imply an unchanged
        // snapshot: other players and room entities can change independently.
        // Keep the complete accepted sample without scheduling a repaint.
        // snapshot already includes the same-session last-good inventory
        // fallback above, still explicitly marked unavailable.
        state.StoreSnapshot(snapshot);
        return;
    }
    // The inactive-player UI callback also resets the model. Observe the
    // accepted transition first, while the previous run still exists, so its
    // final event is recorded once before the next snapshot replaces it.
    const bool events_changed = context.record_game_events &&
        context.record_game_events(state, snapshot);
    if (context.apply_player_selector) context.apply_player_selector(snapshot);
    state.StoreSnapshot(snapshot);
    // History is changed by command-result handling, not by ordinary state
    // readbacks.  Rebuilding that list for every changed player value can
    // cause an avoidable paint pulse while a mutation is being confirmed.
    UiDirty dirty = UiDirty::state_surface | UiDirty::mutation_controls;
    if (!same_trinkets) dirty |= UiDirty::owned_items | UiDirty::details;
    if (events_changed) dirty |= UiDirty::game_events;
    if (same_inventory) {
        if (!same_recommendation_context) {
            dirty |= UiDirty::recommendations | UiDirty::search_results;
        }
    } else {
        dirty |= UiDirty::owned_items | UiDirty::recommendations |
            UiDirty::search_results;
    }
    if (context.request_refresh) context.request_refresh(dirty);
}

} // namespace isaac_lens::controller
