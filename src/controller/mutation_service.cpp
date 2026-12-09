#include "mutation_service.h"

#include <mutex>
#include <utility>

#include "loadout_manager.h"
#include "command_state.h"

namespace isaac_lens::controller {

const wchar_t* MutationService::ActivityPhaseLabel(
    ActivityPhase phase) noexcept {
    switch (phase) {
    case ActivityPhase::waiting_readback: return L"等待游戏回读";
    case ActivityPhase::batch_apply: return L"批量修改";
    case ActivityPhase::batch_rollback: return L"批量自动恢复";
    case ActivityPhase::value_apply: return L"数值修改";
    case ActivityPhase::value_rollback: return L"数值自动恢复";
    case ActivityPhase::value_undo: return L"撤销数值修改";
    case ActivityPhase::loadout_apply: return L"应用配装";
    case ActivityPhase::loadout_rollback: return L"恢复配装";
    case ActivityPhase::commands_stopped: return L"写入已停止";
    case ActivityPhase::idle:
    default: return L"空闲";
    }
}

bool MutationService::IsBusy() const {
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    return state_.pending_mutation.active || state_.batch.active ||
        state_.value_transaction.active || state_.loadout_plan.active;
}

bool MutationService::IsBatchActive() const {
    std::lock_guard lock(state_.batch_mutex);
    return state_.batch.active;
}

bool MutationService::IsValueTransactionActive() const {
    std::lock_guard lock(state_.value_transaction_mutex);
    return state_.value_transaction.active;
}

bool MutationService::IsPendingMutationActive() const {
    std::lock_guard lock(state_.pending_mutation_mutex);
    return state_.pending_mutation.active;
}

bool MutationService::CollectibleCommandPending() const noexcept {
    return state_.collectible_pending.load();
}

bool MutationService::BeginCollectiblePending() noexcept {
    return !state_.collectible_pending.exchange(true);
}

void MutationService::ClearCollectiblePending() noexcept {
    state_.collectible_pending.store(false);
}

bool MutationService::CommandsStopped() const noexcept {
    return state_.commands_stopped.load();
}

void MutationService::SetCommandsStopped(bool stopped) noexcept {
    state_.commands_stopped.store(stopped);
}

MutationService::StateSnapshot MutationService::Snapshot() const {
    StateSnapshot result;
    std::scoped_lock lock(state_.history_mutex,
                          state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    result.pending_active = state_.pending_mutation.active;
    result.batch_active = state_.batch.active;
    result.value_transaction_active = state_.value_transaction.active;
    result.loadout_plan_active = state_.loadout_plan.active;
    result.history = state_.history;
    return result;
}

MutationService::ActivitySnapshot MutationService::Activity() const {
    ActivitySnapshot result;
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    const PendingMutationState& pending = state_.pending_mutation;
    if (pending.active) {
        result.active = true;
        result.waiting_readback = true;
        result.request_id = pending.request_id;
        result.session_id = pending.session_id;
        result.player_index = pending.player_index;
    }
    if (state_.batch.active) {
        result.active = true;
        result.phase = state_.batch.loadout_rollback
            ? ActivityPhase::batch_rollback : ActivityPhase::batch_apply;
        result.player_index = state_.batch.player_index;
        result.completed_steps = state_.batch.next_index;
        result.total_steps = state_.batch.item_ids.size();
    } else if (state_.value_transaction.active) {
        result.active = true;
        result.player_index = state_.value_transaction.player_index;
        result.completed_steps = state_.value_transaction.next_index;
        result.total_steps = state_.value_transaction.steps.size();
        if (state_.value_transaction.loadout_plan) {
            result.phase = state_.value_transaction.mode == ValueTransactionMode::rollback
                ? ActivityPhase::loadout_rollback : ActivityPhase::loadout_apply;
        } else if (state_.value_transaction.mode == ValueTransactionMode::rollback) {
            result.phase = ActivityPhase::value_rollback;
        } else if (state_.value_transaction.mode == ValueTransactionMode::undo) {
            result.phase = ActivityPhase::value_undo;
        } else {
            result.phase = ActivityPhase::value_apply;
        }
    } else if (state_.loadout_plan.active) {
        result.active = true;
        result.player_index = state_.loadout_plan.player_index;
        result.completed_steps = state_.loadout_plan.next_group;
        result.total_steps = state_.loadout_plan.groups.size();
        result.phase = state_.loadout_plan.recovering
            ? ActivityPhase::loadout_rollback : ActivityPhase::loadout_apply;
    } else if (pending.active) {
        result.phase = ActivityPhase::waiting_readback;
    } else if (state_.commands_stopped.load()) {
        result.phase = ActivityPhase::commands_stopped;
    }
    return result;
}

history::HistoryEntries MutationService::HistorySnapshot() const {
    std::lock_guard lock(state_.history_mutex);
    return state_.history;
}

bool MutationService::ReadPendingMutation(PendingMutationState& result) const {
    std::lock_guard lock(state_.pending_mutation_mutex);
    if (!state_.pending_mutation.active) return false;
    result = state_.pending_mutation;
    return true;
}

bool MutationService::RegisterPendingMutation(
    const PendingMutationState& pending, bool value_transaction_step,
    std::wstring& error) {
    if (!pending.active || pending.request_id == 0 || pending.session_id == 0) {
        error = L"待回读命令状态无效";
        return false;
    }
    if (value_transaction_step) {
        std::scoped_lock lock(state_.pending_mutation_mutex,
                              state_.batch_mutex,
                              state_.value_transaction_mutex,
                              state_.loadout_plan_mutex);
        if (!state_.value_transaction.active ||
            state_.value_transaction.pending_request_id != 0 ||
            state_.pending_mutation.active || state_.batch.active) {
            error = L"数值事务状态已改变，未发送新的修改命令";
            return false;
        }
        const ValueTransactionState& transaction = state_.value_transaction;
        if (transaction.next_index >= transaction.steps.size()) {
            error = L"数值事务没有可发送的当前步骤";
            return false;
        }
        const ValueMutationStep& step = transaction.steps[transaction.next_index];
        const auto expected = value_transaction::PrepareSendStep(transaction, {});
        const auto allowed_flags = expected.command == isaac_lens::CommandType::run_set_property ||
            expected.command == isaac_lens::CommandType::run_set_speed
            ? isaac_lens::command_flag_pin_property : isaac_lens::command_flag_none;
        if (pending.purpose != value_transaction::PurposeForMode(transaction.mode) ||
            !expected.available || pending.command != expected.command ||
            pending.player_index != transaction.player_index ||
            pending.item_id != step.kind || pending.value != step.target ||
            pending.slot != step.target_aux || pending.aux != step.target_aux2 ||
            pending.undo_target_request_id != transaction.source_history_id ||
            (pending.flags & ~allowed_flags) != 0) {
            error = L"数值事务当前步骤与待发送命令不一致";
            return false;
        }
        state_.pending_mutation = pending;
        state_.value_transaction.pending_request_id = pending.request_id;
        return true;
    }
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    if (state_.pending_mutation.active) {
        error = L"已有修改命令正在等待游戏回读";
        return false;
    }
    if (pending.purpose == MutationPurpose::batch) {
        if (!state_.batch.active || state_.value_transaction.active) {
            error = L"批量事务状态已改变，未发送新的修改命令";
            return false;
        }
        const BatchCommandState& batch = state_.batch;
        if (batch.next_index >= batch.item_ids.size() ||
            batch.next_index >= batch.command_flags.size() ||
            (!batch.commands.empty() && batch.next_index >= batch.commands.size())) {
            error = L"批量事务没有可发送的当前项目";
            return false;
        }
        const isaac_lens::CommandType expected_command = batch.commands.empty()
            ? batch.command : batch.commands[batch.next_index];
        if (pending.command != expected_command ||
            pending.player_index != batch.player_index ||
            pending.item_id != batch.item_ids[batch.next_index] ||
            pending.flags != batch.command_flags[batch.next_index]) {
            error = L"批量事务当前项目与待发送命令不一致";
            return false;
        }
    } else if (state_.batch.active || state_.value_transaction.active ||
               state_.loadout_plan.active) {
        error = L"已有修改事务正在执行，请等待当前事务完成";
        return false;
    }
    state_.pending_mutation = pending;
    return true;
}

void MutationService::ClearPendingMutation(
    std::uint64_t request_id, bool value_transaction_step) noexcept {
    if (value_transaction_step) {
        std::scoped_lock lock(state_.pending_mutation_mutex,
                              state_.value_transaction_mutex);
        if (state_.pending_mutation.active &&
            state_.pending_mutation.request_id == request_id) {
            state_.pending_mutation = {};
            state_.collectible_pending.store(false);
        }
        if (state_.value_transaction.active &&
            state_.value_transaction.pending_request_id == request_id) {
            state_.value_transaction.pending_request_id = 0;
        }
        return;
    }
    std::lock_guard lock(state_.pending_mutation_mutex);
    if (state_.pending_mutation.active &&
        state_.pending_mutation.request_id == request_id) {
        state_.pending_mutation = {};
        state_.collectible_pending.store(false);
    }
}

agent_result::Route MutationService::PeekCommandResult(
    const isaac_lens::CommandResultPacket& packet,
    std::uint64_t active_session_id) noexcept {
    std::lock_guard lock(state_.pending_mutation_mutex);
    const auto route = agent_result::Classify(
        packet, state_.pending_mutation, active_session_id);
    if (route.in_progress) state_.pending_mutation.execution_in_progress = true;
    return route;
}

agent_result::Route MutationService::RouteCommandResult(
    const isaac_lens::CommandResultPacket& packet,
    std::uint64_t active_session_id) noexcept {
    std::lock_guard lock(state_.pending_mutation_mutex);
    const agent_result::Route route = agent_result::Classify(
        packet, state_.pending_mutation, active_session_id);
    if (route.in_progress) state_.pending_mutation.execution_in_progress = true;
    if (route.consumes_pending) {
        state_.pending_mutation = {};
        // Reservation ownership follows this exact request, not whether its
        // command happens to be supported by the history formatter.
        state_.collectible_pending.store(false);
    }
    return route;
}

batch_commands::SendStep MutationService::CurrentBatchSendStep() const {
    std::lock_guard lock(state_.batch_mutex);
    return batch_commands::CurrentSendStep(state_.batch);
}

void MutationService::SetBatchPendingRequest(std::uint64_t request_id) noexcept {
    std::lock_guard lock(state_.batch_mutex);
    batch_commands::SetPendingRequest(state_.batch, request_id);
}

bool MutationService::BeginLoadoutPlan(
    std::vector<LoadoutValuePlanGroup> groups,
    std::uint32_t player_index, const std::wstring& snapshot_name) {
    if (groups.empty()) return false;
    for (const auto& group : groups)
        if (!value_transaction::ValidPlan(group.command, player_index, group.steps)) return false;
    std::scoped_lock lock(state_.loadout_plan_mutex,
                          state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex);
    if (state_.loadout_plan.active || state_.pending_mutation.active ||
        state_.batch.active || state_.value_transaction.active) return false;
    state_.loadout_plan.active = true;
    state_.loadout_plan.player_index = player_index;
    state_.loadout_plan.groups = std::move(groups);
    state_.loadout_plan.snapshot_name = snapshot_name;
    return true;
}

MutationService::TimeoutResult MutationService::ExpirePendingMutation(
    ULONGLONG now_milliseconds, ULONGLONG timeout_milliseconds) noexcept {
    TimeoutResult result;
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    if (!state_.pending_mutation.active ||
        state_.pending_mutation.execution_in_progress) return result;
    if (now_milliseconds < state_.pending_mutation.started_milliseconds ||
        now_milliseconds - state_.pending_mutation.started_milliseconds <
        timeout_milliseconds) {
        return result;
    }
    result.expired = true;
    result.pending = state_.pending_mutation;
    // Capture the exact operation before resetting it so diagnostics can
    // explain which player and which step stopped responding.
    result.activity.active = true;
    result.activity.waiting_readback = true;
    result.activity.request_id = result.pending.request_id;
    result.activity.session_id = result.pending.session_id;
    result.activity.player_index = result.pending.player_index;
    result.batch_expired = state_.batch.active &&
        state_.batch.pending_request_id == result.pending.request_id;
    result.value_transaction_expired = state_.value_transaction.active &&
        state_.value_transaction.pending_request_id == result.pending.request_id;
    result.loadout_plan_expired = state_.loadout_plan.active;
    if (state_.batch.active) {
        result.activity.phase = state_.batch.loadout_rollback
            ? ActivityPhase::batch_rollback : ActivityPhase::batch_apply;
        result.activity.completed_steps = state_.batch.next_index;
        result.activity.total_steps = state_.batch.item_ids.size();
    } else if (state_.value_transaction.active) {
        result.activity.completed_steps = state_.value_transaction.next_index;
        result.activity.total_steps = state_.value_transaction.steps.size();
        if (state_.value_transaction.loadout_plan) {
            result.activity.phase = state_.value_transaction.mode == ValueTransactionMode::rollback
                ? ActivityPhase::loadout_rollback : ActivityPhase::loadout_apply;
        } else if (state_.value_transaction.mode == ValueTransactionMode::rollback) {
            result.activity.phase = ActivityPhase::value_rollback;
        } else if (state_.value_transaction.mode == ValueTransactionMode::undo) {
            result.activity.phase = ActivityPhase::value_undo;
        } else {
            result.activity.phase = ActivityPhase::value_apply;
        }
    } else {
        result.activity.phase = ActivityPhase::waiting_readback;
    }
    // A timeout is a terminal boundary for the whole active operation. Clear
    // every transient owner together; leaving only one of these structures
    // active previously kept the UI disabled indefinitely.
    state_.pending_mutation = {};
    state_.batch = {};
    state_.value_transaction = {};
    state_.loadout_plan = {};
    result.collectible_pending_cleared =
        state_.collectible_pending.exchange(false);
    return result;
}

MutationService::CancellationResult
MutationService::CancelActiveOperations() noexcept {
    CancellationResult result;
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    result.pending_cancelled = state_.pending_mutation.active;
    result.batch_cancelled = state_.batch.active;
    result.value_transaction_cancelled = state_.value_transaction.active;
    result.loadout_plan_cancelled = state_.loadout_plan.active;
    state_.pending_mutation = {};
    state_.batch = {};
    state_.value_transaction = {};
    state_.loadout_plan = {};
    state_.collectible_pending.store(false);
    return result;
}

void MutationService::ResetForNewSession() noexcept {
    static_cast<void>(CancelActiveOperations());
    {
        std::lock_guard lock(state_.history_mutex);
        state_.pending_undo_targets.clear();
    }
    state_.commands_stopped.store(false);
}

void MutationService::PopulateLoadoutTransactionContext(
    loadout::LoadoutTransactionContext& context) noexcept {
    context.plan_mutex = &state_.loadout_plan_mutex;
    context.plan = &state_.loadout_plan;
    context.pending_mutex = &state_.pending_mutation_mutex;
    context.pending = &state_.pending_mutation;
    context.batch_mutex = &state_.batch_mutex;
    context.batch = &state_.batch;
    context.value_mutex = &state_.value_transaction_mutex;
    context.value = &state_.value_transaction;
    context.commands_stopped = &state_.commands_stopped;
    context.history_mutex = &state_.history_mutex;
    context.history = &state_.history;
}

bool MutationService::CancelBatch() {
    std::scoped_lock lock(state_.pending_mutation_mutex, state_.batch_mutex);
    const bool active = state_.batch.active;
    if (active && state_.pending_mutation.active &&
        state_.pending_mutation.purpose == MutationPurpose::batch &&
        state_.pending_mutation.request_id == state_.batch.pending_request_id) {
        state_.pending_mutation = {};
    }
    if (active && !state_.pending_mutation.active) state_.collectible_pending.store(false);
    static_cast<void>(batch_commands::Cancel(state_.batch));
    return active;
}

bool MutationService::CancelValueTransaction() {
    std::scoped_lock lock(state_.pending_mutation_mutex,
                          state_.value_transaction_mutex);
    const bool active = state_.value_transaction.active;
    if (active && state_.pending_mutation.active &&
        state_.pending_mutation.request_id == state_.value_transaction.pending_request_id &&
        (state_.pending_mutation.purpose == MutationPurpose::value_apply ||
         state_.pending_mutation.purpose == MutationPurpose::value_rollback ||
         state_.pending_mutation.purpose == MutationPurpose::value_undo)) {
        state_.pending_mutation = {};
    }
    state_.value_transaction = {};
    if (active && !state_.pending_mutation.active) state_.collectible_pending.store(false);
    return active;
}

bool MutationService::IsPendingUndoRequest(std::uint64_t request_id) const {
    std::lock_guard lock(state_.history_mutex);
    return history::IsPendingUndoRequest(state_.pending_undo_targets, request_id);
}

bool MutationService::LatestHistory(CommandHistoryEntry& result) const {
    std::lock_guard lock(state_.history_mutex);
    return history::Latest(state_.history, result);
}

bool MutationService::FindLatestUndoable(
    std::uint64_t active_session_id, int selected_player_index,
    const std::function<int(int)>& current_collectible_count,
    CommandHistoryEntry& result) const {
    std::lock_guard lock(state_.history_mutex);
    return history::FindLatestUndoable(
        state_.history, active_session_id, selected_player_index,
        current_collectible_count, result);
}

bool MutationService::RecordCommandResult(
    const isaac_lens::CommandResultPacket& packet,
    std::uint64_t active_session_id, bool& undo_completed) {
    std::lock_guard lock(state_.history_mutex);
    return history::RecordCommandResult(
        state_.history, state_.pending_undo_targets, packet, active_session_id,
        undo_completed);
}

bool MutationService::MarkHistoryUndone(std::uint64_t request_id) {
    std::lock_guard lock(state_.history_mutex);
    return history::MarkEntryUndone(state_.history, request_id);
}

void MutationService::AppendHistory(CommandHistoryEntry entry) {
    std::lock_guard lock(state_.history_mutex);
    state_.history.push_back(std::move(entry));
    while (state_.history.size() > 100) state_.history.pop_front();
}

void MutationService::TrackUndoRequest(std::uint64_t request_id,
                                       std::uint64_t history_id) {
    std::lock_guard lock(state_.history_mutex);
    state_.pending_undo_targets[request_id] = history_id;
}

void MutationService::ClearUndoState() {
    std::lock_guard lock(state_.history_mutex);
    state_.pending_undo_targets.clear();
}

void MutationService::ExpireHistoryUndo() {
    std::lock_guard lock(state_.history_mutex);
    state_.pending_undo_targets.clear();
    for (auto& entry : state_.history) entry.undo_expired = true;
}

bool MutationService::BeginValueTransaction(
    isaac_lens::CommandType command, std::uint32_t player_index,
    std::vector<ValueMutationStep> steps, const RequestIdProvider& next_request_id,
    const std::wstring& busy_message, const std::wstring& start_message,
    std::uint64_t source_history_id,
    std::vector<ValueMutationStep> recovery_steps,
    ValueTransactionMode mode) {
    static_cast<void>(busy_message);
    static_cast<void>(start_message);
    if (!next_request_id || !value_transaction::ValidPlan(command, player_index, steps) ||
        (!recovery_steps.empty() && !value_transaction::ValidPlan(command, player_index, recovery_steps)) ||
        (mode != ValueTransactionMode::apply && mode != ValueTransactionMode::rollback && mode != ValueTransactionMode::undo) ||
        (mode == ValueTransactionMode::undo && source_history_id == 0)) return false;
    std::scoped_lock lock(state_.pending_mutation_mutex, state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    if (state_.pending_mutation.active || state_.batch.active ||
        state_.value_transaction.active || state_.loadout_plan.active) {
        return false;
    }
    const auto group_id = next_request_id();
    if (group_id == 0) return false;
    state_.value_transaction = {};
    state_.value_transaction.active = true;
    state_.value_transaction.mode = mode;
    state_.value_transaction.origin_mode = mode;
    state_.value_transaction.command = command;
    state_.value_transaction.player_index = player_index;
    state_.value_transaction.group_id = group_id;
    state_.value_transaction.source_history_id = source_history_id;
    state_.value_transaction.steps = std::move(steps);
    state_.value_transaction.recovery_steps = std::move(recovery_steps);
    return true;
}

bool MutationService::BeginBatchPlan(
    isaac_lens::CommandType command,
    std::vector<isaac_lens::CommandType> commands,
    std::uint32_t player_index,
    std::vector<int> item_ids,
    std::vector<std::uint32_t> command_flags,
    bool loadout_apply,
    const std::wstring& busy_message) {
    if (!batch_commands::ValidatePlan(command, commands, player_index, item_ids, command_flags)) return false;
    std::scoped_lock lock(state_.pending_mutation_mutex, state_.batch_mutex,
                          state_.value_transaction_mutex,
                          state_.loadout_plan_mutex);
    if (state_.pending_mutation.active || state_.batch.active ||
        state_.value_transaction.active || state_.loadout_plan.active) return false;
    state_.batch.active = true;
    state_.batch.command = command;
    state_.batch.commands = std::move(commands);
    state_.batch.player_index = player_index;
    state_.batch.item_ids = std::move(item_ids);
    state_.batch.command_flags = std::move(command_flags);
    state_.batch.next_index = 0;
    state_.batch.pending_request_id = 0;
    state_.batch.loadout_apply = loadout_apply;
    state_.batch.loadout_rollback = false;
    state_.batch.loadout_failure_reason.clear();
    static_cast<void>(busy_message);
    return true;
}

value_transaction::SendStep MutationService::PrepareValueSendStep(
    const PinStateReader& is_pinned) const {
    std::lock_guard lock(state_.value_transaction_mutex);
    return value_transaction::PrepareSendStep(state_.value_transaction, is_pinned);
}

value_transaction::SendFailureOutcome MutationService::ApplyValueSendFailure(
    const std::wstring& error) {
    std::lock_guard lock(state_.value_transaction_mutex);
    return value_transaction::ApplySendFailure(state_.value_transaction, error);
}

value_transaction::ResultOutcome MutationService::ApplyValueResult(
    const isaac_lens::CommandResultPacket& packet,
    const CommandResultDisposition& disposition,
    const ValueLabelProvider& value_label) {
    std::lock_guard lock(state_.value_transaction_mutex);
    return value_transaction::ApplyResult(
        state_.value_transaction, packet, disposition, value_label);
}

void MutationService::BeginValueRollback(const std::wstring& reason) {
    std::lock_guard lock(state_.value_transaction_mutex);
    value_transaction::BeginRollback(state_.value_transaction, reason);
}

batch_commands::ResultTransition MutationService::ApplyBatchResult(
    const isaac_lens::CommandResultPacket& packet,
    const CommandFlagsProvider& command_flags) {
    std::lock_guard lock(state_.batch_mutex);
    return batch_commands::ApplyResult(state_.batch, packet, command_flags);
}

bool MutationService::IsValueHistoryCommand(
    isaac_lens::CommandType command) noexcept {
    return command == isaac_lens::CommandType::set_resource ||
        command == isaac_lens::CommandType::set_health ||
        command == isaac_lens::CommandType::set_active_charge ||
        command == isaac_lens::CommandType::set_trinket ||
        command == isaac_lens::CommandType::set_card ||
        command == isaac_lens::CommandType::set_pill ||
        command == isaac_lens::CommandType::run_set_speed ||
        command == isaac_lens::CommandType::run_set_property ||
        command == isaac_lens::CommandType::run_set_max_hearts ||
        command == isaac_lens::CommandType::run_set_active_item ||
        command == isaac_lens::CommandType::run_add_life;
}

MutationService::UndoValuePlan MutationService::BuildUndoValuePlan(
    const CommandHistoryEntry& entry, std::uint64_t capabilities,
    std::uint32_t selected_player_index, std::uint32_t current_pocket_capacity,
    const CapabilityProvider& capability_for_kind) const {
    UndoValuePlan plan;
    plan.history = entry;
    if (!IsValueHistoryCommand(entry.command) || !CanUndoHistoryEntry(entry) ||
        entry.player_index < 0 ||
        static_cast<std::uint32_t>(entry.player_index) != selected_player_index) {
        plan.error = L"不是可整组撤销的数值事务";
        return plan;
    }

    const bool health = entry.command == isaac_lens::CommandType::set_health;
    const bool scalar = entry.command == isaac_lens::CommandType::run_set_speed ||
        entry.command == isaac_lens::CommandType::run_set_property ||
        entry.command == isaac_lens::CommandType::run_set_max_hearts;
    for (const auto& change : entry.value_changes) {
        const std::uint64_t capability =
            entry.command == isaac_lens::CommandType::run_set_speed
                ? mutation_capability_run_speed
                : capability_for_kind ? capability_for_kind(change.kind)
                                      : mutation_capability_none;
        if (capability == mutation_capability_none ||
            (capabilities & capability) != capability) {
            plan.error = L"解析能力已变化，请重新连接并核对状态";
            return plan;
        }
        if (value_transaction::IsPocketLayout(change.kind)) {
            if (!value_transaction::ValidPocketState(change.kind,
                    change.before_value, change.before_aux) ||
                !value_transaction::ValidPocketState(change.kind,
                    change.after_value, change.after_aux) ||
                current_pocket_capacity < 1 ||
                current_pocket_capacity > isaac_lens::kPocketSlotCount ||
                change.before_aux2 < 0 ||
                change.before_aux2 != change.after_aux2 ||
                static_cast<std::uint32_t>(change.before_aux2) >= current_pocket_capacity) {
                plan.error = L"口袋槽历史不完整或当前容量不匹配，未清空当前槽位";
                return plan;
            }
            const auto restore = value_transaction::PocketRestoreStep(change.kind,
                change.before_value, change.before_aux, change.before_aux2,
                static_cast<std::int32_t>(current_pocket_capacity));
            const auto restore_capability = restore.kind == mutation_card_layout
                ? mutation_capability_card_layout : mutation_capability_pill_layout;
            if ((capabilities & restore_capability) != restore_capability) {
                plan.error = L"原口袋物品的恢复能力不可用，未清空当前槽位";
                return plan;
            }
        }
    }

    const auto append = [&](const CommandHistoryEntry::ValueChange& change) {
        const bool pocket = change.kind == mutation_card_layout ||
            change.kind == mutation_pill_layout;
        if (pocket) {
            plan.steps.push_back(value_transaction::PocketRestoreStep(change.kind,
                change.before_value, change.before_aux, change.before_aux2,
                static_cast<std::int32_t>(current_pocket_capacity)));
            return;
        }
        plan.steps.push_back(ValueMutationStep{
            change.kind,
            change.before_value,
            scalar ? 0 : change.before_aux,
            scalar ? 0 : change.before_aux2,
        });
        if (health) {
            plan.recovery_steps.push_back(ValueMutationStep{
                change.kind, change.after_value, change.after_aux,
                change.after_aux2,
            });
        }
    };

    if (health) {
        for (const auto& change : entry.value_changes) append(change);
    } else {
        for (auto it = entry.value_changes.rbegin();
             it != entry.value_changes.rend(); ++it) append(*it);
    }
    plan.valid = !plan.steps.empty();
    if (!plan.valid) plan.error = L"历史记录没有可撤销的数值变化";
    return plan;
}

} // namespace isaac_lens::controller
