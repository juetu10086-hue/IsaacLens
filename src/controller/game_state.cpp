#include "game_state.h"

#include <cmath>
#include <cstring>

#include "mutation_rules.h"

namespace isaac_lens::controller {

void GameStateStore::Reset() noexcept {
    session_id = 0;
    collectibles.clear();
    player_states = {};
    deferred_inventory.reset();
    player_count = 0;
    selected_player = 0;
    context_flags = 0;
    stage = 0;
    stage_type = 0;
    room_index = 0;
    previous_room_index = -1;
    room_type = 0;
    difficulty = 0;
    frame_count = 0;
    snapshot_sequence = 0;
    snapshot_milliseconds = 0;
    alive_enemies = -1;
    total_room_entity_types = 0;
    total_room_entities = 0;
    room_entities.clear();
    active = false;
    collectibles_available = false;
    initialized = false;
}

void GameStateStore::StoreSnapshot(const InventorySnapshot& snapshot) noexcept {
    session_id = snapshot.session_id;
    initialized = true;
    active = snapshot.active;
    collectibles_available = snapshot.collectibles_available;
    player_count = snapshot.player_count;
    selected_player = snapshot.selected_player_index;
    context_flags = snapshot.context_flags;
    stage = snapshot.stage;
    stage_type = snapshot.stage_type;
    room_index = snapshot.room_index;
    previous_room_index = snapshot.previous_room_index;
    room_type = snapshot.room_type;
    difficulty = snapshot.difficulty;
    frame_count = snapshot.frame_count;
    snapshot_sequence = snapshot.snapshot_sequence;
    snapshot_milliseconds = snapshot.monotonic_milliseconds;
    alive_enemies = snapshot.alive_enemies;
    total_room_entity_types = snapshot.total_room_entity_types;
    total_room_entities = snapshot.total_room_entities;
    room_entities = snapshot.room_entities;
    player_states = snapshot.players;
    collectibles = snapshot.collectibles;
}

bool SameInventoryGameState(const isaac_lens::GameStatePacket& left,
                            const isaac_lens::GameStatePacket& right) {
    if (left.game_active != right.game_active ||
        left.player_count != right.player_count ||
        left.selected_player_index != right.selected_player_index ||
        left.reported_collectible_count != right.reported_collectible_count ||
        left.total_collectible_types != right.total_collectible_types ||
        left.context_flags != right.context_flags || left.stage != right.stage ||
        left.stage_type != right.stage_type || left.room_index != right.room_index ||
        left.previous_room_index != right.previous_room_index ||
        left.room_type != right.room_type || left.difficulty != right.difficulty ||
        left.alive_enemies != right.alive_enemies ||
        left.reported_room_entity_count != right.reported_room_entity_count ||
        left.total_room_entity_types != right.total_room_entity_types ||
        left.total_room_entities != right.total_room_entities) {
        return false;
    }
    for (std::uint32_t index = 0;
         index < left.player_count && index < isaac_lens::kMaxPlayers; ++index) {
        if (std::memcmp(&left.players[index], &right.players[index],
                        sizeof(isaac_lens::PlayerState)) != 0) {
            return false;
        }
    }
    for (std::uint32_t index = 0; index < left.reported_collectible_count; ++index) {
        if (left.collectibles[index].item_id != right.collectibles[index].item_id ||
            left.collectibles[index].count != right.collectibles[index].count) {
            return false;
        }
    }
    for (std::uint32_t index = 0; index < left.reported_room_entity_count; ++index) {
        if (std::memcmp(&left.room_entities[index], &right.room_entities[index],
                        sizeof(isaac_lens::RoomEntityStack)) != 0) {
            return false;
        }
    }
    return true;
}

bool SameVisibleGameState(const isaac_lens::GameStatePacket& left,
                          const isaac_lens::GameStatePacket& right) {
    // The UI formats run time in whole seconds. Frame-level differences are
    // heartbeat noise and must not enqueue a new status redraw.
    return left.frame_count / 30u == right.frame_count / 30u &&
        SameInventoryGameState(left, right);
}

int ResourceValue(const GameStateStore& state, std::int32_t player_index,
                  std::int32_t kind) {
    if (!state.active || player_index < 0 ||
        static_cast<std::uint32_t>(player_index) >= state.player_count ||
        static_cast<std::uint32_t>(player_index) >= isaac_lens::kMaxPlayers) {
        return -1;
    }
    const auto& player = state.player_states[static_cast<std::size_t>(player_index)];
    if ((player.flags & isaac_lens::player_state_resources) == 0) return -1;
    switch (kind) {
    case isaac_lens::mutation_coins: return player.coins;
    case isaac_lens::mutation_bombs: return player.bombs;
    case isaac_lens::mutation_keys: return player.keys;
    default: return -1;
    }
}

bool ReadMutationValue(const GameStateStore& state, std::int32_t player_index,
                       std::int32_t kind, std::int32_t& value,
                       std::int32_t& aux, std::int32_t& aux2,
                       std::int32_t context_slot) {
    value = -1;
    aux = -1;
    aux2 = -1;
    if (!state.active || player_index < 0 ||
        static_cast<std::uint32_t>(player_index) >= state.player_count ||
        static_cast<std::uint32_t>(player_index) >= isaac_lens::kMaxPlayers) return false;
    const auto& player = state.player_states[static_cast<std::size_t>(player_index)];
    if (kind == isaac_lens::mutation_extra_lives) {
        if ((player.flags & isaac_lens::player_state_combat) == 0 ||
            player.extra_lives < 0 || player.extra_lives > 1000) return false;
        value = player.extra_lives;
        aux = aux2 = 0;
        return true;
    }
    if (kind == isaac_lens::mutation_active_charge) {
        if ((player.flags & isaac_lens::player_state_slots) == 0 ||
            context_slot < 0 ||
            context_slot >= static_cast<std::int32_t>(isaac_lens::kActiveSlotCount)) {
            return false;
        }
        value = player.active_charges[context_slot];
        aux = context_slot;
        aux2 = 0;
        return value >= 0 && value <= 9999;
    }
    if (kind == isaac_lens::mutation_trinket_layout) {
        if ((player.flags & isaac_lens::player_state_slots) == 0 ||
            (player.flags & isaac_lens::player_state_trinket_capacity) == 0 ||
            !isaac_lens::IsValidTrinketValue(player.trinkets[0]) ||
            !isaac_lens::IsValidTrinketValue(player.trinkets[1]) ||
            player.max_trinkets < 1 ||
            player.max_trinkets > static_cast<int>(isaac_lens::kTrinketSlotCount)) {
            return false;
        }
        value = player.trinkets[0];
        aux = player.trinkets[1];
        aux2 = player.max_trinkets;
        return !(aux2 < 2 && aux != 0) && !(value == 0 && aux != 0);
    }
    if (kind == isaac_lens::mutation_coins || kind == isaac_lens::mutation_bombs ||
        kind == isaac_lens::mutation_keys) {
        value = ResourceValue(state, player_index, kind);
        aux = 0;
        aux2 = 0;
        return value >= 0;
    }
    if (kind == isaac_lens::mutation_card_layout ||
        kind == isaac_lens::mutation_pill_layout) {
        if ((player.flags & isaac_lens::player_state_slots) == 0 ||
            (player.flags & isaac_lens::player_state_pocket_capacity) == 0 ||
            context_slot < 0 ||
            context_slot >= static_cast<std::int32_t>(isaac_lens::kPocketSlotCount) ||
            context_slot >= player.max_pocket_items) return false;
        value = kind == isaac_lens::mutation_card_layout
            ? player.cards[context_slot] : player.pills[context_slot];
        aux = kind == isaac_lens::mutation_card_layout
            ? player.pills[context_slot] : player.cards[context_slot];
        aux2 = player.max_pocket_items;
        return kind == isaac_lens::mutation_card_layout
            ? isaac_lens::IsValidCardValue(value) && isaac_lens::IsValidPillValue(aux)
            : isaac_lens::IsValidPillValue(value) && isaac_lens::IsValidCardValue(aux);
    }
    if (kind == isaac_lens::mutation_red_max) {
        if ((player.flags & isaac_lens::player_state_health) == 0) return false;
        value = player.max_hearts;
        aux = 0;
        aux2 = 0;
        return value >= 0 && value <= 4096;
    }
    if (kind == isaac_lens::mutation_active_item_one ||
        kind == isaac_lens::mutation_active_item_two ||
        kind == isaac_lens::mutation_active_item_three) {
        if ((player.flags & isaac_lens::player_state_slots) == 0) return false;
        const int slot = kind - isaac_lens::mutation_active_item_one;
        if (slot < 0 || slot >= static_cast<int>(isaac_lens::kActiveSlotCount)) return false;
        value = player.active_items[slot];
        aux = slot;
        aux2 = 0;
        return value >= 0 && value <= isaac_lens::kMaxSupportedCollectibleId;
    }
    if (kind == isaac_lens::mutation_damage ||
        kind == isaac_lens::mutation_fire_rate ||
        kind == isaac_lens::mutation_range ||
        kind == isaac_lens::mutation_shot_speed ||
        kind == isaac_lens::mutation_luck) {
        if ((player.flags & isaac_lens::player_state_properties) == 0) return false;
        double shown = 0.0;
        switch (kind) {
        case isaac_lens::mutation_damage: shown = player.damage; break;
        case isaac_lens::mutation_fire_rate:
            if (!std::isfinite(player.max_fire_delay) || player.max_fire_delay <= -0.999) {
                return false;
            }
            shown = 30.0 / (static_cast<double>(player.max_fire_delay) + 1.0);
            break;
        case isaac_lens::mutation_range:
            shown = mutation_rules::TearRangeDisplayValue(player.tear_range);
            break;
        case isaac_lens::mutation_shot_speed: shown = player.shot_speed; break;
        case isaac_lens::mutation_luck: shown = player.luck; break;
        default: return false;
        }
        if (!std::isfinite(shown) || shown < -100000.0 || shown > 100000.0) return false;
        value = static_cast<std::int32_t>(std::lround(shown * 100.0));
        aux = 0;
        aux2 = 0;
        return true;
    }
    if ((player.flags & isaac_lens::player_state_health) == 0) return false;
    switch (kind) {
    case isaac_lens::mutation_red_rotten_layout:
        value = player.hearts;
        aux = player.rotten_hearts;
        aux2 = 0;
        return true;
    case isaac_lens::mutation_red_hearts:
        value = player.hearts;
        aux = 0;
        aux2 = 0;
        return true;
    case isaac_lens::mutation_rotten_hearts:
        value = player.rotten_hearts;
        aux = player.hearts;
        aux2 = 0;
        return true;
    case isaac_lens::mutation_health_layout:
        if ((player.flags & isaac_lens::player_state_health_layout) == 0) return false;
        value = player.soul_hearts;
        aux = static_cast<std::int32_t>(player.black_heart_mask);
        aux2 = static_cast<std::int32_t>(player.bone_heart_mask);
        return true;
    default:
        return false;
    }
}

} // namespace isaac_lens::controller
