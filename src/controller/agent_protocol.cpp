#include "agent_protocol.h"

#include <cmath>
#include <iomanip>
#include <sstream>

#include "game_labels.h"
#include "health_layout_rules.h"
#include "mutation_rules.h"
#include "room_operations.h"

namespace isaac_lens::controller::agent_protocol {

SnapshotValidationError ValidateGameState(const isaac_lens::GameStatePacket& packet) {
    if (packet.player_count > isaac_lens::kMaxPlayers ||
        packet.god_mode_override_active > 1 ||
        (packet.game_active == 0 && packet.god_mode_override_active != 0) ||
        packet.total_collectible_types > isaac_lens::kMaxCollectibleTypes ||
        packet.reported_collectible_count > isaac_lens::kMaxReportedCollectibles ||
        (packet.context_flags & ~(isaac_lens::game_context_floor_room |
                                  isaac_lens::game_context_difficulty_time |
                                  isaac_lens::game_context_alive_enemies |
                                  isaac_lens::game_context_previous_room |
                                  isaac_lens::game_context_room_entities)) != 0 ||
        packet.reported_room_entity_count > isaac_lens::kMaxReportedRoomEntityTypes ||
        (((packet.context_flags & isaac_lens::game_context_room_entities) == 0) &&
         (packet.reported_room_entity_count != 0 ||
          packet.total_room_entity_types != 0 || packet.total_room_entities != 0)) ||
        packet.total_room_entity_types < packet.reported_room_entity_count ||
        packet.total_room_entities < packet.total_room_entity_types ||
        packet.total_room_entities > 2048 ||
        ((packet.context_flags & isaac_lens::game_context_floor_room) != 0 &&
         (packet.stage < 0 || packet.stage > 100 || packet.stage_type < -10 ||
          packet.stage_type > 100 || packet.room_index < -20 ||
          packet.room_index > 168 || packet.room_type < 0 ||
          packet.room_type > 1000)) ||
        ((packet.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
         (packet.difficulty < 0 || packet.difficulty > 100)) ||
        ((packet.context_flags & isaac_lens::game_context_alive_enemies) != 0 &&
         (packet.alive_enemies < 0 || packet.alive_enemies > 2048)) ||
        ((packet.context_flags & isaac_lens::game_context_previous_room) != 0 &&
         (packet.previous_room_index < -20 || packet.previous_room_index > 168)) ||
        (packet.game_active != 0 &&
         (packet.player_count == 0 || packet.selected_player_index >= packet.player_count))) {
        return SnapshotValidationError::packet_bounds;
    }

    for (std::uint32_t index = 0; index < packet.reported_room_entity_count; ++index) {
        const auto& entity = packet.room_entities[index];
        if (entity.type < 0 || entity.type > 100000 || entity.variant < 0 ||
            entity.variant > 100000 || entity.subtype < 0 || entity.subtype > 1000000 ||
            entity.count <= 0 || entity.count > 2048) {
            return SnapshotValidationError::packet_bounds;
        }
    }

    for (std::uint32_t index = 0; index < packet.reported_collectible_count; ++index) {
        const auto& collectible = packet.collectibles[index];
        if (collectible.item_id <= 0 ||
            static_cast<std::uint32_t>(collectible.item_id) > isaac_lens::kMaxCollectibleTypes ||
            collectible.count <= 0) {
            return SnapshotValidationError::collectible_bounds;
        }
    }

    constexpr std::uint32_t valid_player_state_flags =
        isaac_lens::player_state_type | isaac_lens::player_state_health |
        isaac_lens::player_state_resources | isaac_lens::player_state_properties |
        isaac_lens::player_state_slots | isaac_lens::player_state_combat |
        isaac_lens::player_state_health_layout |
        isaac_lens::player_state_trinket_capacity |
        isaac_lens::player_state_pocket_capacity |
        isaac_lens::player_state_smelted_trinkets | isaac_lens::player_state_smelted_exact |
        isaac_lens::player_state_smelted_stale;
    for (std::uint32_t index = 0; index < packet.player_count; ++index) {
        const auto& state = packet.players[index];
        if (((state.flags & (isaac_lens::player_state_smelted_exact |
                            isaac_lens::player_state_smelted_stale)) != 0 &&
             (state.flags & isaac_lens::player_state_smelted_trinkets) == 0) ||
            state.smelted_trinkets[0] != 0 || state.smelted_trinkets[47] != 0)
            return SnapshotValidationError::player_state_bounds;
        if ((state.flags & ~valid_player_state_flags) != 0 ||
            (state.property_pin_mask & ~63u) != 0 ||
            ((state.flags & isaac_lens::player_state_type) != 0 &&
             (state.player_type < 0 || state.player_type > 4096)) ||
            ((state.flags & isaac_lens::player_state_health) != 0 &&
             (state.hearts < 0 || state.hearts > 4096 ||
              state.max_hearts < 0 || state.max_hearts > 4096 ||
              state.soul_hearts < 0 || state.soul_hearts > 64 ||
              state.black_hearts < 0 || state.black_hearts > state.soul_hearts ||
              state.bone_hearts < 0 || state.bone_hearts > 4096 ||
              state.rotten_hearts < 0 || state.rotten_hearts > 4096)) ||
            ((state.flags & isaac_lens::player_state_health_layout) != 0 &&
             (!isaac_lens::health_layout::RedValid(state.hearts, state.rotten_hearts) ||
              !isaac_lens::health_layout::NonRedValid(state.soul_hearts,
                  state.black_heart_mask, state.bone_heart_mask) ||
              isaac_lens::health_layout::Bits(state.bone_heart_mask) != state.bone_hearts)) ||
            ((state.flags & isaac_lens::player_state_resources) != 0 &&
             (state.coins < 0 || state.coins > 9999 || state.bombs < 0 ||
              state.bombs > 9999 || state.keys < 0 || state.keys > 9999)) ||
            ((state.flags & isaac_lens::player_state_properties) != 0 &&
             (!std::isfinite(state.damage) || !std::isfinite(state.move_speed) ||
              !std::isfinite(state.tear_range) || !std::isfinite(state.tear_height) ||
              !std::isfinite(state.shot_speed) || !std::isfinite(state.max_fire_delay) ||
              !std::isfinite(state.tear_falling_speed) || !std::isfinite(state.luck) ||
              state.damage < -100000.0f || state.damage > 100000.0f ||
              state.move_speed < -100000.0f || state.move_speed > 100000.0f ||
              state.tear_range < -100000.0f || state.tear_range > 100000.0f ||
              state.tear_height < -100000.0f || state.tear_height > 100000.0f ||
              state.shot_speed < -100000.0f || state.shot_speed > 100000.0f ||
              state.max_fire_delay < -100000.0f || state.max_fire_delay > 100000.0f ||
              state.tear_falling_speed < -100000.0f ||
              state.tear_falling_speed > 100000.0f ||
              state.luck < -100000.0f || state.luck > 100000.0f))) {
            return SnapshotValidationError::player_state_bounds;
        }
        if ((state.flags & isaac_lens::player_state_slots) != 0) {
            for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
                if (state.active_items[slot] < 0 ||
                    state.active_items[slot] > static_cast<int>(isaac_lens::kMaxCollectibleTypes) ||
                    state.active_charges[slot] < 0 || state.active_charges[slot] > 9999 ||
                    state.battery_charges[slot] < 0 || state.battery_charges[slot] > 9999) {
                    return SnapshotValidationError::player_state_bounds;
                }
            }
            for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
                if (state.cards[slot] < 0 || state.cards[slot] > 4096 ||
                    state.pills[slot] < 0 || state.pills[slot] > 4096) {
                    return SnapshotValidationError::player_state_bounds;
                }
            }
            for (std::size_t slot = 0; slot < isaac_lens::kTrinketSlotCount; ++slot) {
                if (!isaac_lens::IsValidTrinketValue(state.trinkets[slot])) {
                    return SnapshotValidationError::player_state_bounds;
                }
            }
        }
        if ((state.flags & isaac_lens::player_state_trinket_capacity) != 0 &&
            (state.max_trinkets < 1 ||
             state.max_trinkets > static_cast<int>(isaac_lens::kTrinketSlotCount) ||
             !isaac_lens::IsValidTrinketValue(state.trinkets[0]) ||
             !isaac_lens::IsValidTrinketValue(state.trinkets[1]) ||
             (state.max_trinkets < 2 && state.trinkets[1] != 0) ||
             (state.trinkets[0] == 0 && state.trinkets[1] != 0))) {
            return SnapshotValidationError::player_state_bounds;
        }
        if ((state.flags & isaac_lens::player_state_pocket_capacity) != 0 &&
            (state.max_pocket_items < 1 ||
             state.max_pocket_items > static_cast<int>(isaac_lens::kPocketSlotCount))) {
            return SnapshotValidationError::player_state_bounds;
        }
        constexpr std::uint32_t valid_combat_flags =
            isaac_lens::player_combat_can_fly | isaac_lens::player_combat_sub_player |
            isaac_lens::player_combat_coop_ghost;
        if ((state.flags & isaac_lens::player_state_combat) != 0 &&
            ((state.weapon_type_mask & ~0xFFFFu) != 0 ||
             (state.combat_flags & ~valid_combat_flags) != 0 ||
             state.extra_lives < 0 || state.extra_lives > 1000)) {
            return SnapshotValidationError::player_state_bounds;
        }
    }
    return SnapshotValidationError::none;
}

const wchar_t* ValidationErrorMessage(SnapshotValidationError error) {
    switch (error) {
    case SnapshotValidationError::packet_bounds:
        return L"状态包校验失败：玩家或道具数量越界，已丢弃本次快照。";
    case SnapshotValidationError::collectible_bounds:
        return L"状态包校验失败：收藏品 ID 或数量越界，已丢弃本次快照。";
    case SnapshotValidationError::player_state_bounds:
        return L"状态包校验失败：角色状态越界，已丢弃本次快照。";
    default:
        return L"";
    }
}

InventorySnapshot MakeInventorySnapshot(const isaac_lens::GameStatePacket& packet,
                                        std::uint64_t session_id) {
    InventorySnapshot inventory;
    inventory.session_id = session_id;
    inventory.snapshot_sequence = packet.snapshot_sequence;
    inventory.monotonic_milliseconds = packet.monotonic_milliseconds;
    inventory.active = packet.game_active != 0;
    inventory.collectibles_available = !inventory.active || packet.total_collectible_types > 0;
    inventory.player_count = packet.player_count;
    inventory.selected_player_index = packet.selected_player_index;
    inventory.context_flags = packet.context_flags;
    inventory.stage = packet.stage;
    inventory.stage_type = packet.stage_type;
    inventory.room_index = packet.room_index;
    inventory.previous_room_index =
        (packet.context_flags & isaac_lens::game_context_previous_room) != 0
        ? packet.previous_room_index : -1;
    inventory.room_type = packet.room_type;
    inventory.difficulty = packet.difficulty;
    inventory.frame_count = packet.frame_count;
    inventory.alive_enemies =
        (packet.context_flags & isaac_lens::game_context_alive_enemies) != 0
        ? packet.alive_enemies : -1;
    inventory.total_room_entity_types = packet.total_room_entity_types;
    inventory.total_room_entities = packet.total_room_entities;
    for (std::uint32_t index = 0;
         index < packet.player_count && index < isaac_lens::kMaxPlayers; ++index) {
        inventory.players[index] = packet.players[index];
    }
    inventory.collectibles.reserve(packet.reported_collectible_count);
    for (std::uint32_t index = 0;
         index < packet.reported_collectible_count &&
         index < isaac_lens::kMaxReportedCollectibles; ++index) {
        inventory.collectibles.push_back(packet.collectibles[index]);
    }
    inventory.room_entities.reserve(packet.reported_room_entity_count);
    for (std::uint32_t index = 0;
         index < packet.reported_room_entity_count &&
         index < isaac_lens::kMaxReportedRoomEntityTypes; ++index) {
        inventory.room_entities.push_back(packet.room_entities[index]);
    }
    return inventory;
}

std::wstring BuildGameStateSummary(const isaac_lens::GameStatePacket& packet,
                                   const ItemNameProvider& item_name) {
    std::wostringstream summary;
    if (packet.game_active == 0) {
        summary << L"局内状态：主菜单 / 未检测到活动玩家";
        return summary.str();
    }
    summary << L"局内状态：玩家 " << (packet.selected_player_index + 1) << L" / "
            << packet.player_count << L"，持有 " << packet.reported_collectible_count
            << L" 类道具，已扫描 " << packet.total_collectible_types << L" | ";
    if ((packet.context_flags & isaac_lens::game_context_floor_room) != 0) {
        summary << L"进度 第" << packet.stage << L"层 / 分支" << packet.stage_type <<
            L" · " << room::RoomTypeLabel(packet.room_type) << L" (#" << packet.room_index
            << L") | ";
        if ((packet.context_flags & isaac_lens::game_context_previous_room) != 0) {
            summary << (packet.previous_room_index >= -20 && packet.previous_room_index <= 168
                ? L"上一房间 #" + std::to_wstring(packet.previous_room_index) + L" | "
                : L"上一房间 无 | ");
        }
    }
    if ((packet.context_flags & isaac_lens::game_context_alive_enemies) != 0) {
        summary << L"活跃敌人 " << packet.alive_enemies << L" | ";
    }
    if ((packet.context_flags & isaac_lens::game_context_difficulty_time) != 0) {
        summary << L"难度 " << labels::Difficulty(packet.difficulty) << L" · 时间 "
                << labels::RunTime(packet.frame_count) << L" | ";
    }
    const auto& player = packet.players[packet.selected_player_index];
    if ((player.flags & isaac_lens::player_state_type) != 0) {
        summary << L"角色 " << labels::PlayerType(player.player_type) << L" (#"
                << player.player_type << L") | ";
    }
    if ((player.flags & isaac_lens::player_state_health) != 0) {
        summary << L"血 " << player.hearts << L"/" << player.max_hearts << L" 魂 "
                << player.soul_hearts << L" 黑 " << player.black_hearts << L" 骨 "
                << player.bone_hearts << L" 腐 " << player.rotten_hearts << L" | ";
    }
    if ((player.flags & isaac_lens::player_state_resources) != 0) {
        summary << L"资源 ¤" << player.coins << L" 轰 " << player.bombs << L" 钥 "
                << player.keys << L" | ";
    }
    if ((player.flags & isaac_lens::player_state_properties) != 0) {
        const float tear_rate = player.max_fire_delay > -0.99f
            ? 30.0f / (player.max_fire_delay + 1.0f) : 0.0f;
        summary << std::fixed << std::setprecision(2) << L"属性 伤 " << player.damage
                << L" 射 " << tear_rate << L" 射程 "
                << mutation_rules::TearRangeDisplayValue(player.tear_range) << L" 弹速 "
                << player.shot_speed << L" 移 " << player.move_speed << L" 幸运 "
                << player.luck << L" | " << std::defaultfloat;
    }
    if ((player.flags & isaac_lens::player_state_combat) != 0) {
        summary << L"战斗 " << labels::WeaponMask(player.weapon_type_mask);
        if ((player.combat_flags & isaac_lens::player_combat_can_fly) != 0) summary << L" · 飞行";
        if ((player.combat_flags & isaac_lens::player_combat_sub_player) != 0) summary << L" · 子玩家";
        if ((player.combat_flags & isaac_lens::player_combat_coop_ghost) != 0) summary << L" · 联机幽灵";
        if (player.extra_lives != 0) summary << L" · 额外生命 " << player.extra_lives;
        summary << L" | ";
    }
    if ((player.flags & isaac_lens::player_state_slots) != 0) {
        summary << L"槽位 ";
        bool any_slot = false;
        constexpr const wchar_t* active_labels[isaac_lens::kActiveSlotCount] = {
            L"主动", L"备用", L"口袋主动",
        };
        for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
            if (player.active_items[slot] == 0) continue;
            if (any_slot) summary << L"；";
            summary << active_labels[slot] << L" " << item_name(player.active_items[slot])
                    << L" " << player.active_charges[slot];
            if (player.battery_charges[slot] != 0) summary << L"+" << player.battery_charges[slot];
            any_slot = true;
        }
        for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
            if (player.cards[slot] == 0 && player.pills[slot] == 0) continue;
            if (any_slot) summary << L"；";
            summary << L"口袋" << (slot + 1) << L" ";
            if (player.cards[slot] != 0) summary << L"卡牌 #" << player.cards[slot];
            if (player.pills[slot] != 0) summary << L"胶囊 #" << player.pills[slot];
            any_slot = true;
        }
        for (std::size_t slot = 0; slot < isaac_lens::kTrinketSlotCount; ++slot) {
            if (player.trinkets[slot] == 0) continue;
            if (any_slot) summary << L"；";
            summary << L"饰品" << (slot + 1) << L" #" << player.trinkets[slot];
            any_slot = true;
        }
        if (!any_slot) summary << L"空";
        summary << L" | ";
    }
    summary << L"持有物见下方列表";
    return summary.str();
}

} // namespace isaac_lens::controller::agent_protocol
