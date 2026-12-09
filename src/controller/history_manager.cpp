#include "history_manager.h"

#include <utility>

#include "command_state.h"
#include "mutation_rules.h"
#include "../shared/collectible_readback.h"

namespace isaac_lens::controller::history {

bool IsUndoable(const CommandHistoryEntry& entry) {
    return CanUndoHistoryEntry(entry);
}

bool MatchesCurrentState(const CommandHistoryEntry& entry,
                         std::uint64_t session_id, int selected_player,
                         std::uint64_t capabilities,
                         const std::function<int(int)>& collectible_count,
                         const MutationValueReader& read_value,
                         const MoveSpeedReader& read_speed) {
    if (!IsUndoable(entry) || session_id == 0 || entry.session_id != session_id ||
        entry.player_index != selected_player) return false;
    if (entry.value_changes.empty())
        return collectible_count && collectible_count(entry.item_id) == entry.after_count;
    if (entry.command == isaac_lens::CommandType::run_set_speed) {
        int speed = -1;
        return read_speed &&
            (capabilities & isaac_lens::mutation_capability_run_speed) != 0 &&
            read_speed(entry.player_index, speed) &&
            speed == entry.value_changes.front().after_value;
    }
    if (!read_value) return false;
    const bool scalar = entry.command == isaac_lens::CommandType::run_set_property ||
        entry.command == isaac_lens::CommandType::run_set_max_hearts;
    for (const auto& change : entry.value_changes) {
        const bool pocket = change.kind == isaac_lens::mutation_card_layout ||
            change.kind == isaac_lens::mutation_pill_layout;
        const int slot = pocket ? change.after_aux2 :
            change.kind == isaac_lens::mutation_active_charge ? change.after_aux : 0;
        int value = -1, aux = -1, aux2 = -1;
        const auto capability = mutation_rules::MutationCapabilityForKind(change.kind);
        if (capability == 0 || (capabilities & capability) != capability ||
            !read_value(entry.player_index, change.kind, slot, value, aux, aux2) ||
            value != change.after_value || (!scalar && aux != change.after_aux) ||
            (!scalar && !pocket && aux2 != change.after_aux2)) return false;
    }
    return true;
}

std::wstring ValueLabel(isaac_lens::CommandType command, int kind,
                        const FormatCallbacks& callbacks) {
    if (command == isaac_lens::CommandType::run_set_speed && kind == 0)
        return L"移速";
    if (callbacks.mutation_value_label) {
        const auto label = callbacks.mutation_value_label(kind);
        if (!label.empty()) return label;
    }
    return mutation_rules::MutationValueLabel(kind);
}

std::wstring FormatValue(isaac_lens::CommandType command, int kind, int value,
                         const FormatCallbacks& callbacks) {
    if ((command == isaac_lens::CommandType::run_set_speed && kind == 0) ||
        (command == isaac_lens::CommandType::run_set_property &&
         kind >= isaac_lens::mutation_damage && kind <= isaac_lens::mutation_luck)) {
        return mutation_rules::FormatModifierNumber(value / 100.0);
    }
    if (kind == isaac_lens::mutation_red_hearts ||
        kind == isaac_lens::mutation_soul_hearts ||
        kind == isaac_lens::mutation_black_hearts ||
        kind == isaac_lens::mutation_soul_black_layout ||
        kind == isaac_lens::mutation_health_layout ||
        kind == isaac_lens::mutation_red_rotten_layout ||
        kind == isaac_lens::mutation_red_max) {
        return mutation_rules::FormatHalfHearts(value);
    }
    if (command == isaac_lens::CommandType::run_set_active_item) {
        if (value == 0) return L"空";
        if (value < 0) return L"—";
        return callbacks.item_display_name ? callbacks.item_display_name(value)
                                           : L"#" + std::to_wstring(value);
    }
    return value < 0 ? L"—" : std::to_wstring(value);
}

bool IsPendingUndoRequest(const PendingUndoTargets& pending,
                          std::uint64_t request_id) {
    return pending.find(request_id) != pending.end();
}

bool Latest(const HistoryEntries& entries, CommandHistoryEntry& result) {
    if (entries.empty()) return false;
    result = entries.back();
    return true;
}

bool RecordCommandResult(HistoryEntries& entries,
                         PendingUndoTargets& pending_undo_targets,
                         const isaac_lens::CommandResultPacket& packet,
                         std::uint64_t active_session_id,
                         bool& undo_completed) {
    undo_completed = false;
    const bool collectible_command =
        packet.command == isaac_lens::CommandType::add_collectible ||
        packet.command == isaac_lens::CommandType::remove_collectible;
    const bool value_command =
        packet.command == isaac_lens::CommandType::set_resource ||
        packet.command == isaac_lens::CommandType::set_health ||
        packet.command == isaac_lens::CommandType::set_active_charge ||
        packet.command == isaac_lens::CommandType::run_set_speed ||
        packet.command == isaac_lens::CommandType::run_add_life;
    if ((!collectible_command && !value_command) || packet.status == ERROR_IO_PENDING ||
        packet.request_id == 0 || active_session_id == 0 || packet.player_index < 0 ||
        packet.player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers)) return false;
    const auto pending_undo = pending_undo_targets.find(packet.request_id);
    if (pending_undo != pending_undo_targets.end()) {
        CommandHistoryEntry* target = nullptr;
        for (auto& entry : entries) {
            if (entry.request_id == pending_undo->second) {
                target = &entry;
                break;
            }
        }
        if (target == nullptr || target->session_id != active_session_id ||
            target->player_index != packet.player_index || target->item_id != packet.item_id ||
            !IsUndoable(*target)) return false;
        const auto inverse = target->command == isaac_lens::CommandType::add_collectible
            ? isaac_lens::CommandType::remove_collectible
            : target->command == isaac_lens::CommandType::remove_collectible
            ? isaac_lens::CommandType::add_collectible : target->command;
        if (packet.command != inverse) return false;
        if (packet.status == ERROR_SUCCESS && packet.before_count >= 0 && packet.after_count >= 0 &&
            packet.before_count == target->after_count && packet.after_count == target->before_count &&
            (!collectible_command || isaac_lens::collectible_readback::Verified(
                packet.command, packet.before_count, packet.after_count))) {
            target->undone = true;
            undo_completed = true;
        }
        // Only a final reply from the intended target may retire this mapping.
        pending_undo_targets.erase(pending_undo);
    } else if (packet.status == ERROR_SUCCESS) {
        if (collectible_command && (packet.item_id <= 0 ||
            packet.item_id > isaac_lens::kMaxSupportedCollectibleId ||
            !isaac_lens::collectible_readback::Verified(packet.command,
                packet.before_count, packet.after_count))) return false;
        for (const auto& entry : entries) {
            if (entry.request_id == packet.request_id && entry.session_id == active_session_id)
                return false;
        }
        CommandHistoryEntry entry{
            packet.request_id,
            active_session_id,
            packet.command,
            packet.player_index,
            packet.item_id,
            packet.before_count,
            packet.after_count,
            packet.status,
            packet.flags,
            false,
        };
        if ((packet.command == isaac_lens::CommandType::set_resource ||
             packet.command == isaac_lens::CommandType::run_set_speed) &&
            packet.before_count >= 0 && packet.after_count >= 0) {
            entry.value_changes.push_back({packet.item_id, packet.before_count,
                packet.after_count, packet.before_aux, packet.after_aux,
                packet.before_aux2, packet.after_aux2});
        }
        entries.push_back(std::move(entry));
        while (entries.size() > 100) entries.pop_front();
    }
    return true;
}

bool MarkEntryUndone(HistoryEntries& entries, std::uint64_t request_id) {
    for (auto& entry : entries) {
        if (entry.request_id == request_id && !entry.undone) {
            entry.undone = true;
            return true;
        }
    }
    return false;
}

bool FindLatestUndoable(const HistoryEntries& entries,
                        std::uint64_t active_session_id,
                        int selected_player_index,
                        const std::function<int(int)>& current_collectible_count,
                        CommandHistoryEntry& result) {
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (!IsUndoable(*it)) continue;
        if (it->session_id != 0 && it->session_id != active_session_id) continue;
        if ((it->command == isaac_lens::CommandType::add_collectible ||
             it->command == isaac_lens::CommandType::remove_collectible) &&
            current_collectible_count(it->item_id) != it->after_count) {
            continue;
        }
        if (selected_player_index >= 0 && it->player_index != selected_player_index) continue;
        result = *it;
        return true;
    }
    return false;
}

std::vector<std::wstring> FormatEntries(const HistoryEntries& entries,
                                        const FormatCallbacks& callbacks) {
    std::vector<std::wstring> lines;
    if (entries.empty()) {
        lines.emplace_back(L"暂无可撤销的游戏内操作");
        return lines;
    }
    const auto item_name = [&](int id) {
        return callbacks.item_display_name ? callbacks.item_display_name(id)
                                            : std::to_wstring(id);
    };
    const auto trinket_label = [&](int value) {
        return callbacks.trinket_display_label ? callbacks.trinket_display_label(value)
                                                : std::to_wstring(value);
    };
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        const auto& entry = *it;
        const auto mutation_label = [&](int kind) {
            return ValueLabel(entry.command, kind, callbacks);
        };
        const auto value = [&](int kind, int encoded) {
            return FormatValue(entry.command, kind, encoded, callbacks);
        };
        const std::wstring status_prefix = entry.undone ? L"[已撤销] " :
            entry.undo_expired ? L"[已执行·撤销已失效] " : L"[已执行] ";
        if (entry.command == isaac_lens::CommandType::set_health) {
            std::wstring line = status_prefix + L"心状态";
            line += L" · 玩家 " + std::to_wstring(entry.player_index + 1) + L" · ";
            for (std::size_t index = 0; index < entry.value_changes.size(); ++index) {
                if (index != 0) line += L" ｜ ";
                const auto& change = entry.value_changes[index];
                line += mutation_label(change.kind) + L" " +
                    value(change.kind, change.before_value) + L"→" +
                    value(change.kind, change.after_value);
            }
            lines.push_back(std::move(line));
            continue;
        }
        if (entry.command == isaac_lens::CommandType::set_active_charge) {
            std::wstring line = status_prefix + L"主动充能";
            line += L" · 玩家 " + std::to_wstring(entry.player_index + 1) + L" · ";
            for (std::size_t index = 0; index < entry.value_changes.size(); ++index) {
                if (index != 0) line += L" ｜ ";
                const auto& change = entry.value_changes[index];
                line += L"槽位 " + std::to_wstring(change.after_aux) + L" " +
                    std::to_wstring(change.before_value) + L"→" +
                    std::to_wstring(change.after_value);
            }
            lines.push_back(std::move(line));
            continue;
        }
        if (entry.command == isaac_lens::CommandType::set_trinket) {
            std::wstring line = status_prefix + L"饰品布局";
            line += L" · 玩家 " + std::to_wstring(entry.player_index + 1);
            if (!entry.value_changes.empty()) {
                const auto& change = entry.value_changes.front();
                line += L" · 槽 0 " + trinket_label(change.before_value) + L"→" +
                    trinket_label(change.after_value) + L" ｜ 槽 1 " +
                    trinket_label(change.before_aux) + L"→" +
                    trinket_label(change.after_aux);
            }
            lines.push_back(std::move(line));
            continue;
        }
        if (entry.command == isaac_lens::CommandType::set_card ||
            entry.command == isaac_lens::CommandType::set_pill) {
            const bool card = entry.command == isaac_lens::CommandType::set_card;
            std::wstring line = status_prefix;
            line += card ? L"卡牌槽位" : L"胶囊槽位";
            line += L" · 玩家 " + std::to_wstring(entry.player_index + 1);
            if (!entry.value_changes.empty()) {
                const auto& change = entry.value_changes.front();
                line += L" · 槽位 " + std::to_wstring(change.after_aux2) + L" " +
                    std::to_wstring(change.before_value) + L"→" +
                    std::to_wstring(change.after_value);
            }
            lines.push_back(std::move(line));
            continue;
        }
        if (entry.command == isaac_lens::CommandType::set_resource ||
            entry.command == isaac_lens::CommandType::run_set_speed ||
            entry.command == isaac_lens::CommandType::run_set_property ||
            entry.command == isaac_lens::CommandType::run_set_max_hearts ||
            entry.command == isaac_lens::CommandType::run_set_active_item ||
            entry.command == isaac_lens::CommandType::run_add_life) {
            const wchar_t* group = entry.command == isaac_lens::CommandType::set_resource
                ? L"资源" : entry.command == isaac_lens::CommandType::run_set_speed
                ? L"移速" : entry.command == isaac_lens::CommandType::run_set_property
                ? L"角色属性" : entry.command == isaac_lens::CommandType::run_set_max_hearts
                ? L"红心上限" : entry.command == isaac_lens::CommandType::run_set_active_item
                ? L"主动道具" : L"额外生命";
            std::wstring line = status_prefix;
            line += group;
            line += L" · 玩家 " + std::to_wstring(entry.player_index + 1) + L" · ";
            for (std::size_t index = 0; index < entry.value_changes.size(); ++index) {
                if (index != 0) line += L" ｜ ";
                const auto& change = entry.value_changes[index];
                if (change.kind == isaac_lens::mutation_red_rotten_layout) {
                    line += L"红心 " + value(change.kind, change.before_value) + L"→" +
                        value(change.kind, change.after_value) + L" / 腐心 " +
                        std::to_wstring(change.before_aux) + L"→" +
                        std::to_wstring(change.after_aux);
                } else {
                    line += mutation_label(change.kind) + L" " +
                        value(change.kind, change.before_value) + L"→" +
                        value(change.kind, change.after_value);
                }
            }
            lines.push_back(std::move(line));
            continue;
        }
        const bool valid_counts = entry.before_count >= 0 && entry.after_count >= 0;
        const wchar_t* action = entry.command == isaac_lens::CommandType::add_collectible
            ? L"添加" : entry.command == isaac_lens::CommandType::remove_collectible
                ? L"移除" : L"命令";
        std::wstring line = status_prefix;
        line += std::wstring(action) + L" · 玩家 " +
            std::to_wstring(entry.player_index + 1) + L" · " +
            item_name(entry.item_id) + L" (#" + std::to_wstring(entry.item_id) + L")";
        if (valid_counts) {
            line += L" · " + std::to_wstring(entry.before_count) + L" → " +
                std::to_wstring(entry.after_count);
        } else {
            line += L" · 回读不可用";
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

} // namespace isaac_lens::controller::history
