#include "value_transaction.h"
#include "health_layout_rules.h"
#include "equipment_command_rules.h"
#include "resource_command_rules.h"

#include <Windows.h>

#include <utility>

namespace isaac_lens::controller::value_transaction {

bool IsPocketLayout(std::int32_t kind) noexcept {
    return kind == isaac_lens::mutation_card_layout ||
        kind == isaac_lens::mutation_pill_layout;
}

bool ValidPocketState(std::int32_t kind, std::int32_t value,
                      std::int32_t other) noexcept {
    if (!IsPocketLayout(kind) || (value != 0 && other != 0)) return false;
    return kind == isaac_lens::mutation_card_layout
        ? isaac_lens::IsValidCardValue(value) && isaac_lens::IsValidPillValue(other)
        : isaac_lens::IsValidPillValue(value) && isaac_lens::IsValidCardValue(other);
}

ValueMutationStep PocketRestoreStep(std::int32_t kind, std::int32_t value,
                                    std::int32_t other, std::int32_t slot,
                                    std::int32_t capacity) noexcept {
    if (other > 0) {
        return ValueMutationStep{
            kind == isaac_lens::mutation_card_layout
                ? isaac_lens::mutation_pill_layout : isaac_lens::mutation_card_layout,
            other, slot, capacity};
    }
    return ValueMutationStep{kind, value, slot, capacity};
}

isaac_lens::CommandType CommandForStep(isaac_lens::CommandType command,
    const ValueMutationStep& step) noexcept {
    if (command == isaac_lens::CommandType::set_card || command == isaac_lens::CommandType::set_pill) {
        if (step.kind == isaac_lens::mutation_card_layout) return isaac_lens::CommandType::set_card;
        if (step.kind == isaac_lens::mutation_pill_layout) return isaac_lens::CommandType::set_pill;
    }
    return command;
}

bool ValidStep(isaac_lens::CommandType command, const ValueMutationStep& step) noexcept {
    command = CommandForStep(command, step);
    if (isaac_lens::resource_commands::Handles(command))
        return isaac_lens::resource_commands::Validate(command, step.kind, step.target,
            step.target_aux, step.target_aux2, 0) == isaac_lens::resource_commands::Error::none;
    if (command == isaac_lens::CommandType::set_trinket || command == isaac_lens::CommandType::set_card ||
        command == isaac_lens::CommandType::set_pill) {
        return isaac_lens::equipment_commands::Validate(command, step.kind, step.target,
            step.target_aux, step.target_aux2, 0) == isaac_lens::equipment_commands::Error::none &&
            (!IsPocketLayout(step.kind) || step.target_aux < step.target_aux2) &&
            (command != isaac_lens::CommandType::set_trinket || step.target_aux == 0 || step.target_aux2 >= 2);
    }
    if (command == isaac_lens::CommandType::set_health) {
        if (isaac_lens::health_layout::Handles(command, step.kind))
            return isaac_lens::health_layout::Validate(command, step.kind, step.target,
                step.target_aux, step.target_aux2, 0);
        return (step.kind == isaac_lens::mutation_red_hearts || step.kind == isaac_lens::mutation_soul_hearts ||
            step.kind == isaac_lens::mutation_bone_hearts || step.kind == isaac_lens::mutation_rotten_hearts) &&
            step.target >= 0 && step.target <= 4096 && step.target_aux == 0 && step.target_aux2 == 0;
    }
    if (step.target_aux2 != 0) return false;
    if (command == isaac_lens::CommandType::run_set_active_item)
        return step.kind >= isaac_lens::mutation_active_item_one && step.kind <= isaac_lens::mutation_active_item_three &&
            step.target_aux == step.kind - isaac_lens::mutation_active_item_one &&
            step.target >= 0 && step.target <= isaac_lens::kMaxSupportedCollectibleId;
    if (step.target_aux != 0) return false;
    if (command == isaac_lens::CommandType::run_set_speed)
        return step.kind == 0 && step.target >= 10 && step.target <= 500;
    if (command == isaac_lens::CommandType::run_set_max_hearts)
        return step.kind == isaac_lens::mutation_red_max && step.target >= 0 && step.target <= 4096;
    if (command == isaac_lens::CommandType::run_set_property) {
        if (step.kind < isaac_lens::mutation_damage || step.kind > isaac_lens::mutation_luck) return false;
        const int limit = step.kind == isaac_lens::mutation_range
            ? static_cast<int>(10000000.0 / isaac_lens::kTearRangeInternalUnitsPerDisplayUnit) : 10000000;
        return step.kind == isaac_lens::mutation_fire_rate
            ? step.target >= 1 && step.target <= 3000 : step.target >= -limit && step.target <= limit;
    }
    return false;
}

bool ValidPlan(isaac_lens::CommandType command, std::uint32_t player,
    const std::vector<ValueMutationStep>& steps) noexcept {
    if (player >= isaac_lens::kMaxPlayers || steps.empty()) return false;
    for (const auto& step : steps) if (!ValidStep(command, step)) return false;
    return true;
}

ValueMutationStep RestoreStep(isaac_lens::CommandType command,
    const ValueMutationStep& completed) noexcept {
    if (IsPocketLayout(completed.kind)) return PocketRestoreStep(completed.kind,
        completed.before_value, completed.before_aux, completed.target_aux, completed.before_aux2);
    const bool scalar = command == isaac_lens::CommandType::run_set_speed ||
        command == isaac_lens::CommandType::run_set_property || command == isaac_lens::CommandType::run_set_max_hearts;
    return {completed.kind, completed.before_value, scalar ? 0 : completed.before_aux,
        scalar ? 0 : completed.before_aux2};
}

namespace {
bool ValidReadback(isaac_lens::CommandType command, const ValueMutationStep& step,
    int value, int aux, int aux2) noexcept {
    if (IsPocketLayout(step.kind)) return ValidPocketState(step.kind, value, aux) &&
        aux2 == step.target_aux2;
    if (command == isaac_lens::CommandType::set_trinket)
        return isaac_lens::IsValidTrinketValue(value) && isaac_lens::IsValidTrinketValue(aux) &&
            (value != 0 || aux == 0) && aux2 == step.target_aux2;
    if (command == isaac_lens::CommandType::set_active_charge || command == isaac_lens::CommandType::run_set_active_item)
        return aux == step.target_aux && aux2 == 0 && ValidStep(command, {step.kind, value, aux, aux2});
    if (isaac_lens::health_layout::Handles(command, step.kind))
        return ValidStep(command, {step.kind, value, aux, aux2});
    const bool scalar = command == isaac_lens::CommandType::run_set_speed ||
        command == isaac_lens::CommandType::run_set_property || command == isaac_lens::CommandType::run_set_max_hearts;
    const bool unused = (aux == 0 && aux2 == 0) || (scalar && aux == -1 && aux2 == -1);
    return unused && ValidStep(command, {step.kind, value, 0, 0});
}
} // namespace

MutationPurpose PurposeForMode(ValueTransactionMode mode) noexcept {
    switch (mode) {
    case ValueTransactionMode::apply: return MutationPurpose::value_apply;
    case ValueTransactionMode::rollback: return MutationPurpose::value_rollback;
    case ValueTransactionMode::undo: return MutationPurpose::value_undo;
    }
    return MutationPurpose::value_apply;
}

SendStep PrepareSendStep(const ValueTransactionState& state,
                         const PinStateReader& is_pinned) {
    SendStep result;
    if (!state.active || state.pending_request_id != 0 ||
        state.next_index >= state.steps.size()) return result;
    result.available = true;
    result.command = CommandForStep(state.command, state.steps[state.next_index]);
    result.player_index = state.player_index;
    result.step = state.steps[state.next_index];
    result.purpose = PurposeForMode(state.mode);
    result.history_id = state.source_history_id;
    if ((result.command == isaac_lens::CommandType::run_set_property ||
         result.command == isaac_lens::CommandType::run_set_speed) && is_pinned &&
        is_pinned(result.command, result.player_index, result.step.kind)) {
        result.flags |= isaac_lens::command_flag_pin_property;
    }
    return result;
}

void BeginRollback(ValueTransactionState& state, const std::wstring& reason) {
    state.origin_mode = state.mode;
    state.failure_reason = reason;
    if (!state.recovery_steps.empty()) {
        state.steps = state.recovery_steps;
    } else {
        state.steps.clear();
        for (auto step = state.applied_steps.rbegin();
             step != state.applied_steps.rend(); ++step) {
            state.steps.push_back(RestoreStep(state.command, *step));
        }
    }
    state.applied_steps.clear();
    state.next_index = 0;
    state.pending_request_id = 0;
    state.mode = ValueTransactionMode::rollback;
}

SendFailureOutcome ApplySendFailure(ValueTransactionState& state,
                                    const std::wstring& error) {
    SendFailureOutcome result;
    if (!state.active || state.pending_request_id != 0) return result;
    result.handled = true;
    result.failed_loadout_plan = state.loadout_plan;
    result.loadout_group_index = state.loadout_group_index;
    state.pending_request_id = 0;
    if (state.mode != ValueTransactionMode::rollback &&
        !state.applied_steps.empty()) {
        BeginRollback(state, L"后续步骤发送失败：" + error);
        result.retry_as_rollback = true;
        result.failed_loadout_plan = false;
        result.message = L"数值事务发送中断，开始自动恢复已完成的步骤。";
        return result;
    }
    result.critical = state.mode == ValueTransactionMode::rollback;
    result.message = result.critical
        ? L"自动恢复命令无法发送：" + error + L"。已停止新的写入，请检查当前数值。"
        : L"数值事务未开始：" + error + L"。";
    state = {};
    return result;
}

ResultOutcome ApplyResult(ValueTransactionState& state,
                          const isaac_lens::CommandResultPacket& packet,
                          const CommandResultDisposition& disposition,
                          const ValueLabelProvider& value_label) {
    ResultOutcome result;
    const bool value_purpose = disposition.pending.purpose == MutationPurpose::value_apply ||
        disposition.pending.purpose == MutationPurpose::value_rollback ||
        disposition.pending.purpose == MutationPurpose::value_undo;
    if (!disposition.matched || !disposition.payload_matches || !value_purpose || !state.active ||
        state.pending_request_id == 0 || packet.status == ERROR_IO_PENDING ||
        state.pending_request_id != packet.request_id ||
        state.next_index >= state.steps.size()) {
        return result;
    }
    const auto& expected = state.steps[state.next_index];
    const auto expected_command = CommandForStep(state.command, expected);
    const auto& pending = disposition.pending;
    const auto allowed_flags = expected_command == isaac_lens::CommandType::run_set_property ||
        expected_command == isaac_lens::CommandType::run_set_speed
        ? isaac_lens::command_flag_pin_property : isaac_lens::command_flag_none;
    if (!pending.active || pending.session_id == 0 || pending.request_id != packet.request_id ||
        pending.purpose != PurposeForMode(state.mode) || pending.command != expected_command ||
        pending.player_index != state.player_index || pending.item_id != expected.kind ||
        pending.value != expected.target || pending.slot != expected.target_aux || pending.aux != expected.target_aux2 ||
        pending.undo_target_request_id != state.source_history_id || (pending.flags & ~allowed_flags) != 0 ||
        packet.command != pending.command || packet.player_index != static_cast<std::int32_t>(pending.player_index) ||
        packet.item_id != pending.item_id || packet.value != pending.value || packet.slot != pending.slot ||
        packet.aux != pending.aux || packet.flags != pending.flags) return result;
    result.handled = true;
    state.pending_request_id = 0;
    auto& step = state.steps[state.next_index];
    if (disposition.payload_matches && packet.command == isaac_lens::CommandType::run_add_life &&
        (packet.status == ERROR_EXCEPTION_IN_SERVICE ||
         (packet.before_count >= 0 && packet.after_count < 0))) {
        result.critical_failure = true;
        result.failed_loadout_plan = state.loadout_plan;
        result.message = L"生命修改后的数值无法确认，已停止后续写入，请核对游戏内额外生命。";
        state = {};
        return result;
    }
    if (disposition.payload_matches &&
        isaac_lens::health_layout::Handles(packet.command, step.kind) &&
        (packet.status == ERROR_PARTIAL_COPY || packet.status == ERROR_EXCEPTION_IN_SERVICE)) {
        result.critical_failure = true;
        result.failed_loadout_plan = state.loadout_plan;
        result.message = L"心量布局修改或恢复未能确认完整结果，已停止后续写入，请核对游戏内心量。";
        state = {};
        return result;
    }
    const bool loadout_plan = state.loadout_plan;
    const std::size_t plan_group_index = state.loadout_group_index;
    const bool pocket_layout = IsPocketLayout(step.kind);
    const bool pocket_before_valid = !pocket_layout ||
        (ValidPocketState(step.kind, packet.before_count, packet.before_aux) &&
         packet.before_aux2 == step.target_aux2 && step.target_aux >= 0 &&
         step.target_aux < step.target_aux2 && step.target_aux2 >= 1 &&
         step.target_aux2 <= static_cast<int>(isaac_lens::kPocketSlotCount));
    const bool pocket_after_valid = !pocket_layout ||
        (ValidPocketState(step.kind, packet.after_count, packet.after_aux) &&
         packet.after_aux2 == step.target_aux2);
    // A failed native call may have started changing the layout. Without both
    // complete reads there is no safe inverse, and it must not report success.
    if (disposition.payload_matches && pocket_layout &&
        (packet.status == ERROR_EXCEPTION_IN_SERVICE ||
         ((packet.before_count >= 0 || packet.after_count >= 0 ||
           packet.status == ERROR_SUCCESS || packet.status == ERROR_PARTIAL_COPY) &&
          (!pocket_before_valid || !pocket_after_valid)))) {
        result.critical_failure = true;
        result.failed_loadout_plan = loadout_plan;
        result.message = L"口袋槽修改或恢复后的完整状态无法确认，已停止后续写入，请核对卡牌和胶囊槽。";
        state = {};
        return result;
    }
    const bool layout_verified =
        (step.kind != isaac_lens::mutation_health_layout &&
         step.kind != isaac_lens::mutation_red_rotten_layout &&
         step.kind != isaac_lens::mutation_trinket_layout &&
         step.kind != isaac_lens::mutation_card_layout &&
         step.kind != isaac_lens::mutation_pill_layout) ||
        (step.kind == isaac_lens::mutation_card_layout ||
         step.kind == isaac_lens::mutation_pill_layout
            ? packet.after_aux == 0 && packet.after_aux2 == step.target_aux2
            : packet.after_aux == step.target_aux && packet.after_aux2 == step.target_aux2);
    const bool before_available = ValidReadback(packet.command, step,
        packet.before_count, packet.before_aux, packet.before_aux2);
    const bool after_available = ValidReadback(packet.command, step,
        packet.after_count, packet.after_aux, packet.after_aux2);
    const bool property_missing_pair = packet.command == isaac_lens::CommandType::run_set_property &&
        packet.status != ERROR_SUCCESS && packet.before_count == -1 && packet.after_count == -1;
    // An inverse needs both complete, typed states. Never build it from an
    // unknown slot or from an unreadable post-write result.
    if (packet.status == ERROR_EXCEPTION_IN_SERVICE || packet.status == ERROR_PARTIAL_COPY ||
        (packet.status == ERROR_SUCCESS && (!before_available || !after_available)) ||
        (packet.status == ERROR_INVALID_DATA && before_available && !property_missing_pair &&
            (!after_available || (packet.command == isaac_lens::CommandType::run_set_property && packet.after_count == -1)))) {
        result.critical_failure = true;
        result.failed_loadout_plan = loadout_plan;
        result.message = L"数值或槽位修改后的完整状态无法确认，已停止后续写入；请核对当前玩家状态。";
        state = {};
        return result;
    }
    const bool verified = disposition.payload_matches && packet.status == ERROR_SUCCESS &&
        before_available && after_available && pocket_before_valid && pocket_after_valid &&
        packet.after_count == step.target && layout_verified;
    if (verified) {
        step.before_value = packet.before_count;
        step.after_value = packet.after_count;
        step.before_aux = packet.before_aux;
        step.after_aux = packet.after_aux;
        step.before_aux2 = packet.before_aux2;
        step.after_aux2 = packet.after_aux2;
        state.applied_steps.push_back(step);
        ++state.next_index;
        if (state.next_index < state.steps.size()) {
            result.send_next = true;
            return result;
        }
        result.group_id = state.group_id;
        result.source_history_id = state.source_history_id;
        result.player_index = state.player_index;
        result.completed_command = state.command;
        result.rollback_origin = state.origin_mode;
        result.completed_steps = state.applied_steps;
        result.completed_apply = state.mode == ValueTransactionMode::apply;
        result.completed_undo = state.mode == ValueTransactionMode::undo;
        result.completed_rollback = state.mode == ValueTransactionMode::rollback;
        result.completed_loadout_apply = result.completed_apply && loadout_plan;
        result.completed_loadout_rollback = result.completed_rollback && loadout_plan;
        result.loadout_group_index = plan_group_index;
        if (result.completed_rollback) result.message = state.failure_reason;
        state = {};
        return result;
    }

    std::wstring reason = (value_label ? value_label(step.kind) : L"数值") +
        L" 未通过回读验证（状态码 " + std::to_wstring(packet.status) + L"）";
    if (pocket_layout && packet.status == ERROR_NOT_SUPPORTED && packet.before_aux >= 0) {
        const std::uint32_t guard = static_cast<std::uint32_t>(packet.before_aux);
        std::wstring missing;
        const auto append = [&](std::uint32_t bit, const wchar_t* label) {
            if ((guard & bit) == 0) return;
            if (!missing.empty()) missing += L"、";
            missing += label;
        };
        append(1u << 0, L"命令标志");
        append(1u << 1, L"槽位范围");
        append(1u << 2, L"数值范围");
        append(1u << 3, L"GetCard");
        append(1u << 4, L"GetPill");
        append(1u << 5, L"AddCard");
        append(1u << 6, L"AddPill");
        append(1u << 7, L"DropPocketItem");
        append(1u << 8, L"GetMaxPocketItems");
        result.diagnostic_message = L"口袋槽解析诊断：" +
            (missing.empty() ? L"未知保护条件" : missing) +
            L"；原始容量=" + std::to_wstring(packet.before_aux2) + L"。";
    } else if (pocket_layout && packet.status == ERROR_INVALID_DATA &&
               packet.before_aux2 >= 0) {
        result.diagnostic_message = L"口袋槽回读诊断：游戏报告容量=" +
            std::to_wstring(packet.before_aux2) + L"，布局校验已安全停止。";
    }
    if (pocket_layout && packet.status == ERROR_NOT_SUPPORTED &&
        packet.before_aux >= 0x10000000) {
        result.diagnostic_message = L"口袋槽分支诊断：已进入 Agent 卡牌/胶囊分支；item_id=" +
            std::to_wstring(packet.before_aux & 0xFFFF) + L"，flags=" +
            std::to_wstring(packet.before_aux2) + L"。";
    }
    if (pocket_layout) {
        reason += L" [回读辅助=" + std::to_wstring(packet.before_aux) +
            L"," + std::to_wstring(packet.before_aux2) + L"]";
    }
    if (disposition.payload_matches && before_available && after_available && !property_missing_pair &&
        (packet.after_count != packet.before_count ||
         packet.after_aux != packet.before_aux ||
         packet.after_aux2 != packet.before_aux2)) {
        step.before_value = packet.before_count;
        step.after_value = packet.after_count;
        step.before_aux = packet.before_aux;
        step.after_aux = packet.after_aux;
        step.before_aux2 = packet.before_aux2;
        step.after_aux2 = packet.after_aux2;
        state.applied_steps.push_back(step);
    }
    if (state.mode == ValueTransactionMode::rollback) {
        result.critical_failure = true;
        result.failed_loadout_plan = state.loadout_plan;
        result.message = L"自动恢复失败：" + reason +
            L"。已停止新的写入，请根据状态栏核对当前值。";
        state = {};
    } else if (state.applied_steps.empty()) {
        result.failed_loadout_plan = state.loadout_plan;
        result.message = L"数值事务已停止：" + reason +
            L"；没有已确认完成的步骤，请重新同步并核对游戏内实际数值。";
        state = {};
    } else {
        BeginRollback(state, reason);
        result.message = L"数值事务在中途失败，正在逆序恢复已完成的步骤。";
        result.send_next = true;
    }
    return result;
}

} // namespace isaac_lens::controller::value_transaction
