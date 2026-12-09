#include "command_messages.h"

#include <algorithm>

#include "mutation_rules.h"

namespace isaac_lens::controller::command_messages {
namespace {

bool IsCountedNativeSpawn(isaac_lens::CommandType command) {
    // Player-foot spawning uses the console and reports accepted requests,
    // not independently observed entity counts. Do not infer its outcome.
    return command == isaac_lens::CommandType::room_spawn_enemy ||
        command == isaac_lens::CommandType::room_spawn_basic_pickup ||
        command == isaac_lens::CommandType::room_spawn_pickup;
}

bool HasReliableSpawnCount(const isaac_lens::CommandResultPacket& packet) {
    const int requested = packet.command == isaac_lens::CommandType::room_spawn_pickup &&
        packet.aux == 0 ? 1 : packet.aux;
    return requested >= 1 && requested <= 16 && packet.before_count == requested &&
        packet.after_count >= 0 && packet.after_count <= requested;
}

} // namespace

ResultMessage FormatResult(const isaac_lens::CommandResultPacket& packet,
                           bool mutation_result) {
    ResultMessage result;
    result.action = L"命令";
    if (packet.command == isaac_lens::CommandType::run_trinket_action) {
        result.action = packet.value == 1 ? L"吞下饰品" : packet.value == 0 ? L"装备饰品" : L"生成饰品";
        if (packet.status == ERROR_SUCCESS)
            result.detail = L"：游戏已确认完成，目标饰品 T" + std::to_wstring(packet.item_id & isaac_lens::kTrinketIdMask) +
                (packet.value == 1 ? L"，永久效果已增加；原装备饰品已恢复。" : L"。 ");
        else if (packet.status == ERROR_INSUFFICIENT_BUFFER)
            result.detail = L"：没有空余饰品槽，未替换已有饰品。";
        else if (packet.status == ERROR_PARTIAL_COPY)
            result.detail = L"：原装备饰品恢复未获确认；永久效果可能已生效，请查看游戏，不要重复吞下。";
        else if (packet.status == ERROR_NOT_READY || packet.status == ERROR_INVALID_DATA)
            result.detail = L"：未确认效果增加（重复饰品不一定叠加），请查看游戏状态，勿重复提交。";
        else result.detail = L"：未完成，状态码 " + std::to_wstring(packet.status) + L"。";
        return result;
    }
    if (packet.command == isaac_lens::CommandType::room_teleport) result.action = L"房间传送";
    if (packet.command == isaac_lens::CommandType::shutdown) result.action = L"安全卸载";
    if (packet.command == isaac_lens::CommandType::refresh_state) result.action = L"刷新游戏状态";
    if (packet.command == isaac_lens::CommandType::add_collectible) result.action = L"添加道具";
    if (packet.command == isaac_lens::CommandType::remove_collectible) result.action = L"移除道具";
    if (packet.command == isaac_lens::CommandType::room_spawn_enemy) result.action = L"生成怪物";
    if (packet.command == isaac_lens::CommandType::room_spawn_basic_pickup) result.action = L"生成基础掉落";
    if (packet.command == isaac_lens::CommandType::room_spawn_pickup) result.action = L"生成道具底座";
    if (packet.command == isaac_lens::CommandType::select_player) result.action = L"切换玩家";
    if (packet.command == isaac_lens::CommandType::run_use_active_item) result.action = L"使用主动道具";
    if (packet.command == isaac_lens::CommandType::run_full_charge_active) result.action = L"充满主动道具";
    if (packet.command == isaac_lens::CommandType::run_use_card) result.action = L"使用卡牌";
    if (packet.command == isaac_lens::CommandType::run_use_pill) result.action = L"使用胶囊";
    if (packet.command == isaac_lens::CommandType::run_drop_pocket_item) result.action = L"丢弃口袋物品";
    if (packet.command == isaac_lens::CommandType::run_drop_trinket) result.action = L"丢弃饰品";
    if (packet.status != ERROR_SUCCESS) {
        if (IsCountedNativeSpawn(packet.command) &&
            (packet.status == ERROR_PARTIAL_COPY || packet.status == ERROR_CANCELLED ||
             (packet.status == ERROR_NOT_FOUND && HasReliableSpawnCount(packet)))) {
            if (HasReliableSpawnCount(packet)) {
                result.detail = packet.status == ERROR_CANCELLED ? L"：已取消后续生成" :
                    packet.after_count > 0 ? L"：部分完成" : L"：未生成";
                result.detail += L"，本次已生成 " + std::to_wstring(packet.after_count) +
                    L"/" + std::to_wstring(packet.before_count) + L" 个。";
                result.detail += packet.after_count > 0
                    ? L"已生成的不会撤销；请核对游戏，不要整批重发，以免重复。"
                    : L"本次未生成任何实体，未完成部分不会自动补发。";
            } else {
                result.detail = packet.status == ERROR_CANCELLED ? L"：已取消后续生成" : L"：生成未完全确认";
                result.detail += L"，实际生成数量未知。请核对游戏，不要整批重发，以免重复。";
            }
            result.detail += L"（状态码 " + std::to_wstring(packet.status) + L"）";
            return result;
        }
        if (packet.command == isaac_lens::CommandType::room_teleport) {
            if (packet.status == ERROR_NOT_FOUND) {
                result.detail = L"：本层当前维度没有找到目标房间，未传送。";
                return result;
            }
            if (packet.status == ERROR_INVALID_STATE) {
                result.detail = L"：当前章节与目标布局不符，请等待楼层回读后重试。";
                return result;
            }
            if (packet.status == ERROR_INVALID_DATA) {
                result.detail = L"：游戏未接受目标或房间状态不可用，请检查目标编码与游戏版本。";
                return result;
            }
        }
        if (packet.status == ERROR_NOT_READY &&
            packet.command == isaac_lens::CommandType::run_use_active_item) {
            result.detail = L"：未确认主动道具被消耗或移除，请查看游戏内状态后重试。";
            return result;
        }
        if (packet.status == ERROR_NOT_READY &&
            (packet.command == isaac_lens::CommandType::run_use_card ||
             packet.command == isaac_lens::CommandType::run_use_pill)) {
            result.detail = L"：未确认口袋物品被消耗，已按失败处理；请查看游戏内状态后重试。";
            return result;
        }
        result.detail = L"：失败，状态码 " + std::to_wstring(packet.status) + L"。";
        return result;
    }

    result.detail = packet.command == isaac_lens::CommandType::room_teleport &&
        packet.after_count == -1000 ? L"：已执行指令" : L"：成功";
    if (packet.command == isaac_lens::CommandType::add_collectible ||
        packet.command == isaac_lens::CommandType::remove_collectible) {
        if (packet.before_count >= 0 && packet.after_count >= 0) {
            result.detail += L"，玩家 " + std::to_wstring(packet.player_index + 1) +
                L" 的道具 #" + std::to_wstring(packet.item_id) + L" 数量 " +
                std::to_wstring(packet.before_count) + L" → " +
                std::to_wstring(packet.after_count);
        } else result.detail += L"，但数量回读不可用";
    } else if (packet.command == isaac_lens::CommandType::room_clear &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，活跃敌人 " + std::to_wstring(packet.before_count) + L" → " +
            std::to_wstring(packet.after_count) + L"，命中 " +
            std::to_wstring((std::max)(0, packet.before_aux));
    } else if (packet.command == isaac_lens::CommandType::room_previous &&
               packet.before_count >= -20 && packet.after_count >= -20) {
        result.detail += L"，房间 #" + std::to_wstring(packet.before_count) + L" → #" +
            std::to_wstring(packet.after_count);
    } else if (packet.command == isaac_lens::CommandType::room_open_doors &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，检测到 " + std::to_wstring(packet.before_count) +
            L" 扇门，成功请求 " + std::to_wstring(packet.after_count) + L" 扇";
    } else if (packet.command == isaac_lens::CommandType::room_spawn_enemy &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，请求 " + std::to_wstring(packet.before_count) + L" 个，成功生成 " +
            std::to_wstring(packet.after_count) + L" 个";
    } else if ((packet.command == isaac_lens::CommandType::room_spawn_basic_pickup ||
                packet.command == isaac_lens::CommandType::room_spawn_player_pickup) &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，请求 " + std::to_wstring(packet.before_count) + L" 个，成功生成 " +
            std::to_wstring(packet.after_count) + L" 个（变体 " +
            std::to_wstring(packet.item_id) + L"，子类型 " +
            std::to_wstring(packet.value) + L"）";
    } else if (packet.command == isaac_lens::CommandType::room_spawn_pickup &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，请求 " + std::to_wstring(packet.before_count) + L" 个，成功生成 " +
            std::to_wstring(packet.after_count) + L" 个";
    } else if ((packet.command == isaac_lens::CommandType::run_set_speed ||
                packet.command == isaac_lens::CommandType::run_restore_speed) &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，移动速度 " + std::to_wstring(packet.before_count / 100.0f) +
            L" → " + std::to_wstring(packet.after_count / 100.0f);
    } else if ((packet.command == isaac_lens::CommandType::run_set_property ||
                packet.command == isaac_lens::CommandType::run_restore_property) &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，" + std::wstring(mutation_rules::MutationValueLabel(packet.item_id)) +
            L" " + std::to_wstring(packet.before_count / 100.0f) + L" → " +
            std::to_wstring(packet.after_count / 100.0f);
    } else if (packet.command == isaac_lens::CommandType::run_set_max_hearts &&
               packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，红心上限 " + std::to_wstring(packet.before_count / 2.0f) +
            L" → " + std::to_wstring(packet.after_count / 2.0f);
    } else if (packet.command == isaac_lens::CommandType::run_add_broken_hearts &&
               packet.after_count >= 1) {
        result.detail += L"，已通过隐藏 Lua AddBrokenHearts 增加 " +
            std::to_wstring(packet.after_count) + L" 个（不可自动撤销）";
    } else if (packet.command == isaac_lens::CommandType::run_use_active_item ||
               packet.command == isaac_lens::CommandType::run_full_charge_active) {
        result.detail += L"，主动槽 " + std::to_wstring(packet.slot + 1) +
            L" 主充能 " + std::to_wstring(packet.before_aux) + L" → " +
            std::to_wstring(packet.after_aux) + L"，备用充能 " +
            std::to_wstring(packet.before_aux2) + L" → " +
            std::to_wstring(packet.after_aux2);
    } else if (packet.command == isaac_lens::CommandType::run_use_card ||
               packet.command == isaac_lens::CommandType::run_use_pill) {
        result.detail += L"，槽位 " + std::to_wstring(packet.slot + 1) +
            L" 已触发，口袋布局回读已变化";
    } else if (packet.command == isaac_lens::CommandType::run_drop_pocket_item ||
               packet.command == isaac_lens::CommandType::run_drop_trinket) {
        result.detail += L"，槽位 " + std::to_wstring(packet.slot + 1) + L" 已移出并掉落到角色脚边";
    } else if (packet.command == isaac_lens::CommandType::run_set_god_mode) {
        result.detail += packet.value != 0
            ? (packet.before_count != 0
                ? L"，游戏原本已开启免伤标志；原生状态回读为开启"
                : L"，游戏原生全局免伤标志已开启并回读确认，无需受伤冷却续期")
            : (packet.after_count != 0
                ? L"，修改器覆盖已结束；游戏原本开启的免伤标志已保留"
                : L"，游戏原生全局免伤标志已恢复为关闭并回读确认");
    } else if (packet.command == isaac_lens::CommandType::room_reroll &&
               packet.before_count >= 0 && packet.before_count <= 2) {
        const wchar_t* mode = packet.before_count == 0 ? L"收藏品" :
            packet.before_count == 1 ? L"掉落物" : L"收藏品与掉落物";
        result.detail += L"，已调用游戏原生本层重掷（" + std::wstring(mode) + L"）";
    } else if (packet.command == isaac_lens::CommandType::room_reset &&
               packet.before_count >= -20 && packet.after_count >= -20) {
        result.detail += L"，房间 #" + std::to_wstring(packet.before_count) +
            L" 已重新进入，回读 #" + std::to_wstring(packet.after_count);
    } else if (packet.command == isaac_lens::CommandType::room_teleport &&
               packet.after_count == -1000) {
        result.detail += L"，传送指令已执行，实际抵达位置请以游戏和后续状态回读为准";
    } else if (packet.command == isaac_lens::CommandType::room_teleport &&
               packet.before_count >= -20 && packet.after_count >= -20) {
        result.detail += L"，房间 #" + std::to_wstring(packet.before_count) + L" → #" +
            std::to_wstring(packet.after_count);
    } else if (mutation_result && packet.before_count >= 0 && packet.after_count >= 0) {
        result.detail += L"，玩家 " + std::to_wstring(packet.player_index + 1) + L" 的" +
            std::wstring(mutation_rules::MutationValueLabel(packet.item_id)) + L" " +
            std::to_wstring(packet.before_count) + L" → " +
            std::to_wstring(packet.after_count);
    }
    result.detail += L"。";
    return result;
}

} // namespace isaac_lens::controller::command_messages
