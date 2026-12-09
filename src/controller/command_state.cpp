#include "command_state.h"

#include "mutation_rules.h"
#include "../shared/collectible_readback.h"

namespace isaac_lens::controller {

std::uint32_t RequiredResolverFlagForCommand(
    isaac_lens::CommandType type) noexcept {
    switch (type) {
    case isaac_lens::CommandType::add_collectible:
        // A collectible write needs a real before/after count, otherwise an
        // applied mutation can appear to fail and trigger an unsafe retry.
        return isaac_lens::resolver_add_collectible |
               isaac_lens::resolver_get_collectible_num;
    case isaac_lens::CommandType::remove_collectible:
        return isaac_lens::resolver_remove_collectible |
               isaac_lens::resolver_get_collectible_num;
    case isaac_lens::CommandType::set_resource:
    case isaac_lens::CommandType::set_health:
        // Each resource/health kind publishes its own getter+writer capability.
        // Requiring the legacy all-resources/all-hearts flag hides usable kinds
        // when an unrelated method is missing from a compatible game build.
        return 0;
    case isaac_lens::CommandType::set_active_charge:
        return isaac_lens::resolver_set_active_charge;
    case isaac_lens::CommandType::set_trinket:
        return isaac_lens::resolver_trinket_mutation;
    case isaac_lens::CommandType::set_card:
    case isaac_lens::CommandType::set_pill:
        return isaac_lens::resolver_card_pill_mutation;
    case isaac_lens::CommandType::room_clear:
        return isaac_lens::resolver_room_clear;
    case isaac_lens::CommandType::room_previous:
        return isaac_lens::resolver_room_previous;
    case isaac_lens::CommandType::room_open_doors:
        return isaac_lens::resolver_room_doors;
    case isaac_lens::CommandType::room_reset:
    case isaac_lens::CommandType::room_teleport:
    case isaac_lens::CommandType::room_reroll:
    case isaac_lens::CommandType::room_spawn_pickup:
    case isaac_lens::CommandType::room_spawn_enemy:
    case isaac_lens::CommandType::room_spawn_basic_pickup:
        return isaac_lens::resolver_room_change;
    case isaac_lens::CommandType::room_spawn_player_pickup:
        // This route uses the validated hidden-console binding and is gated by
        // mutation_capability_player_pickup_spawn. It does not call ChangeRoom.
        return 0;
    case isaac_lens::CommandType::run_set_speed:
    case isaac_lens::CommandType::run_restore_speed:
    case isaac_lens::CommandType::run_set_property:
    case isaac_lens::CommandType::run_restore_property:
    case isaac_lens::CommandType::run_set_max_hearts:
    case isaac_lens::CommandType::run_set_active_item:
    case isaac_lens::CommandType::run_add_broken_hearts:
        return isaac_lens::resolver_player_properties;
    case isaac_lens::CommandType::run_add_life:
        return isaac_lens::resolver_player_combat;
    case isaac_lens::CommandType::run_set_god_mode:
        // The verified native game debug flag is independent of editable
        // player stat-property registrations.
        return 0;
    default:
        return 0;
    }
}

WriteGateResult EvaluateWriteGate(
    const WriteGateContext& context,
    const WriteGateRequirement& requirement) {
    WriteGateResult result;
    if (!context.pipe_connected_to_target) {
        result.state = WriteGateState::disconnected;
        result.reason = L"代理尚未连接到当前游戏";
        return result;
    }
    if (!context.supported_build) {
        result.state = WriteGateState::unsupported_build;
        result.reason = L"当前游戏版本尚未通过校验";
        return result;
    }
    if (context.state_refresh_pending) {
        result.state = WriteGateState::state_refresh_pending;
        result.reason = L"正在读取当前游戏状态";
        return result;
    }
    if (!context.resolver_report_received) {
        result.state = WriteGateState::resolver_pending;
        result.reason = L"正在确认当前版本的修改接口";
        return result;
    }
    if (!context.dispatcher_ready) {
        result.state = WriteGateState::dispatcher_pending;
        result.reason = L"游戏线程写入调度器尚未就绪";
        return result;
    }
    if (requirement.respect_commands_stopped && context.commands_stopped) {
        result.state = WriteGateState::commands_stopped;
        result.reason = L"写入命令已被停止，请先解除紧急停止";
        return result;
    }
    if (!context.snapshot_usable) {
        result.state = WriteGateState::snapshot_unavailable;
        result.reason = L"当前游戏数据尚未同步，请等待回读或重新刷新";
        return result;
    }
    if (requirement.require_inventory &&
        (!context.inventory_active || context.player_count == 0)) {
        result.state = WriteGateState::inventory_unavailable;
        result.reason = L"当前没有可用的游戏状态或玩家";
        return result;
    }
    if (requirement.require_player &&
        context.selected_player_index >= context.player_count) {
        result.state = WriteGateState::player_unavailable;
        result.reason = L"当前选中的玩家不可用";
        return result;
    }
    if (requirement.resolver_flags != 0 &&
        (context.resolver_flags & requirement.resolver_flags) !=
            requirement.resolver_flags) {
        result.state = WriteGateState::resolver_missing;
        result.reason = L"当前版本未提供该写入接口";
        return result;
    }
    if (requirement.capabilities != isaac_lens::mutation_capability_none &&
        (context.capabilities & requirement.capabilities) !=
            requirement.capabilities) {
        result.state = WriteGateState::capability_missing;
        result.reason = L"当前版本未提供该操作能力";
        return result;
    }
    result.state = WriteGateState::ready;
    result.allowed = true;
    result.reason = L"可执行";
    return result;
}

bool CanUndoHistoryEntry(const CommandHistoryEntry& entry) {
    if (entry.status != ERROR_SUCCESS || entry.undone || entry.undo_expired ||
        entry.player_index < 0 || entry.player_index >= static_cast<int>(isaac_lens::kMaxPlayers)) return false;
    if (entry.command == isaac_lens::CommandType::add_collectible ||
        entry.command == isaac_lens::CommandType::remove_collectible) {
        return entry.item_id > 0 && entry.item_id <= isaac_lens::kMaxSupportedCollectibleId &&
            isaac_lens::collectible_readback::Verified(
            entry.command, entry.before_count, entry.after_count);
    }
    if (entry.command == isaac_lens::CommandType::run_set_speed) {
        if (entry.value_changes.size() != 1) return false;
        const auto& change = entry.value_changes.front();
        // Never reinterpret kind 0 as a resource, and only offer reversals the
        // Agent can accept. Agent 36 leaves unused scalar auxiliaries at -1;
        // accept that complete sentinel set, never mixed or meaningful fields.
        const bool unused_aux =
            (change.before_aux == 0 && change.after_aux == 0 &&
             change.before_aux2 == 0 && change.after_aux2 == 0) ||
            (change.before_aux == -1 && change.after_aux == -1 &&
             change.before_aux2 == -1 && change.after_aux2 == -1);
        return change.kind == 0 && change.before_value >= 10 &&
            change.before_value <= 500 && change.after_value >= 10 &&
            change.after_value <= 500 && unused_aux;
    }
    if (entry.command == isaac_lens::CommandType::run_set_property ||
        entry.command == isaac_lens::CommandType::run_set_max_hearts) {
        if (entry.value_changes.empty()) return false;
        for (const auto& change : entry.value_changes) {
            const bool unused_aux =
                (change.before_aux == 0 && change.after_aux == 0 &&
                 change.before_aux2 == 0 && change.after_aux2 == 0) ||
                (change.before_aux == -1 && change.after_aux == -1 &&
                 change.before_aux2 == -1 && change.after_aux2 == -1);
            if (!unused_aux) return false;
            if (entry.command == isaac_lens::CommandType::run_set_max_hearts) {
                if (change.kind != isaac_lens::mutation_red_max ||
                    change.before_value < 0 || change.before_value > 4096 ||
                    change.after_value < 0 || change.after_value > 4096) return false;
            } else {
                if (change.kind < isaac_lens::mutation_damage ||
                    change.kind > isaac_lens::mutation_luck) return false;
                const int minimum = change.kind == isaac_lens::mutation_fire_rate
                    ? 1 : -10000000;
                const int maximum = change.kind == isaac_lens::mutation_fire_rate
                    ? 3000 : 10000000;
                // Negative luck is a real game value, not missing readback.
                // Availability is established by the successful typed reply.
                if (change.before_value < minimum || change.before_value > maximum ||
                    change.after_value < minimum || change.after_value > maximum) return false;
            }
        }
        return true;
    }
    if ((entry.command == isaac_lens::CommandType::set_resource ||
         entry.command == isaac_lens::CommandType::set_health ||
         entry.command == isaac_lens::CommandType::set_active_charge ||
         entry.command == isaac_lens::CommandType::set_trinket ||
         entry.command == isaac_lens::CommandType::set_card ||
         entry.command == isaac_lens::CommandType::set_pill ||
         entry.command == isaac_lens::CommandType::run_set_active_item ||
         entry.command == isaac_lens::CommandType::run_add_life) &&
        !entry.value_changes.empty()) {
        for (const auto& change : entry.value_changes) {
            if (entry.command == isaac_lens::CommandType::run_add_life &&
                (entry.value_changes.size() != 1 || change.kind != isaac_lens::mutation_extra_lives ||
                 change.before_value > 1000 || change.after_value > 1000 ||
                 change.before_aux != 0 || change.after_aux != 0 ||
                 change.before_aux2 != 0 || change.after_aux2 != 0)) return false;
            if (mutation_rules::MutationCapabilityForKind(change.kind) ==
                    isaac_lens::mutation_capability_none ||
                change.before_value < 0 || change.after_value < 0) {
                return false;
            }
        }
        return true;
    }
    return false;
}

} // namespace isaac_lens::controller
