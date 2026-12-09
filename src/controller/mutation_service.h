#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "agent_result_router.h"
#include "batch_commands.h"
#include "command_state.h"
#include "history_manager.h"
#include "value_transaction.h"

namespace isaac_lens::controller {

namespace loadout {
struct LoadoutTransactionContext;
}

// Single owner and orchestration boundary for all controller-side mutations.
// UI code may provide transport and presentation callbacks, but it never needs
// to know which lock protects a transaction or an undo record.
class MutationService final {
public:
    using RequestIdProvider = std::function<std::uint64_t()>;
    using CapabilityProvider = std::function<std::uint64_t(std::int32_t)>;
    using PinStateReader = value_transaction::PinStateReader;
    using ValueLabelProvider = value_transaction::ValueLabelProvider;
    using CommandFlagsProvider = batch_commands::CommandFlagsProvider;

    struct UndoValuePlan {
        bool valid = false;
        CommandHistoryEntry history{};
        std::vector<ValueMutationStep> steps;
        std::vector<ValueMutationStep> recovery_steps;
        std::wstring error;
    };

    struct StateSnapshot {
        bool pending_active = false;
        bool batch_active = false;
        bool value_transaction_active = false;
        bool loadout_plan_active = false;
        std::deque<CommandHistoryEntry> history;
    };

    enum class ActivityPhase : std::uint8_t {
        idle = 0,
        waiting_readback,
        batch_apply,
        batch_rollback,
        value_apply,
        value_rollback,
        value_undo,
        loadout_apply,
        loadout_rollback,
        commands_stopped,
    };

    struct ActivitySnapshot {
        ActivityPhase phase = ActivityPhase::idle;
        bool active = false;
        bool waiting_readback = false;
        std::uint64_t request_id = 0;
        std::uint64_t session_id = 0;
        std::uint32_t player_index = 0;
        std::size_t completed_steps = 0;
        std::size_t total_steps = 0;

        [[nodiscard]] bool Busy() const noexcept { return active; }
    };

    [[nodiscard]] static const wchar_t* ActivityPhaseLabel(
        ActivityPhase phase) noexcept;

    struct TimeoutResult {
        bool expired = false;
        bool batch_expired = false;
        bool value_transaction_expired = false;
        bool loadout_plan_expired = false;
        bool collectible_pending_cleared = false;
        PendingMutationState pending{};
        ActivitySnapshot activity{};
    };

    struct CancellationResult {
        bool pending_cancelled = false;
        bool batch_cancelled = false;
        bool value_transaction_cancelled = false;
        bool loadout_plan_cancelled = false;

        [[nodiscard]] bool Any() const noexcept {
            return pending_cancelled || batch_cancelled ||
                value_transaction_cancelled || loadout_plan_cancelled;
        }
    };

    [[nodiscard]] bool IsBusy() const;
    [[nodiscard]] bool IsBatchActive() const;
    [[nodiscard]] bool IsValueTransactionActive() const;
    [[nodiscard]] bool IsPendingMutationActive() const;
    [[nodiscard]] bool CollectibleCommandPending() const noexcept;
    [[nodiscard]] bool BeginCollectiblePending() noexcept;
    void ClearCollectiblePending() noexcept;
    [[nodiscard]] bool CommandsStopped() const noexcept;
    void SetCommandsStopped(bool stopped) noexcept;
    [[nodiscard]] StateSnapshot Snapshot() const;
    [[nodiscard]] history::HistoryEntries HistorySnapshot() const;
    [[nodiscard]] ActivitySnapshot Activity() const;

    [[nodiscard]] bool ReadPendingMutation(PendingMutationState& result) const;
    [[nodiscard]] bool RegisterPendingMutation(
        const PendingMutationState& pending, bool value_transaction_step,
        std::wstring& error);
    void ClearPendingMutation(std::uint64_t request_id,
                              bool value_transaction_step) noexcept;
    [[nodiscard]] agent_result::Route PeekCommandResult(
        const isaac_lens::CommandResultPacket& packet,
        std::uint64_t active_session_id) noexcept;
    [[nodiscard]] agent_result::Route RouteCommandResult(
        const isaac_lens::CommandResultPacket& packet,
        std::uint64_t active_session_id) noexcept;

    [[nodiscard]] batch_commands::SendStep CurrentBatchSendStep() const;
    void SetBatchPendingRequest(std::uint64_t request_id) noexcept;
    [[nodiscard]] bool BeginLoadoutPlan(
        std::vector<LoadoutValuePlanGroup> groups,
        std::uint32_t player_index, const std::wstring& snapshot_name);
    [[nodiscard]] TimeoutResult ExpirePendingMutation(
        ULONGLONG now_milliseconds, ULONGLONG timeout_milliseconds) noexcept;
    // Cancels every transient operation as one lock-ordered action. History is
    // retained, but no pending request from a closed session can block the
    // next connection.
    [[nodiscard]] CancellationResult CancelActiveOperations() noexcept;
    // Establishes clean write state for a freshly-created pipe session.
    void ResetForNewSession() noexcept;

    // Fills the transient loadout coordinator context without exposing the
    // service's state or locks to the UI layer.
    void PopulateLoadoutTransactionContext(
        loadout::LoadoutTransactionContext& context) noexcept;

    bool CancelBatch();
    bool CancelValueTransaction();
    bool IsPendingUndoRequest(std::uint64_t request_id) const;
    bool LatestHistory(CommandHistoryEntry& result) const;
    bool FindLatestUndoable(std::uint64_t active_session_id,
                            int selected_player_index,
                            const std::function<int(int)>& current_collectible_count,
                            CommandHistoryEntry& result) const;
    bool RecordCommandResult(const isaac_lens::CommandResultPacket& packet,
                             std::uint64_t active_session_id,
                             bool& undo_completed);
    bool MarkHistoryUndone(std::uint64_t request_id);
    void AppendHistory(CommandHistoryEntry entry);
    void TrackUndoRequest(std::uint64_t request_id, std::uint64_t history_id);
    void ClearUndoState();
    void ExpireHistoryUndo();

    bool BeginValueTransaction(isaac_lens::CommandType command,
                               std::uint32_t player_index,
                               std::vector<ValueMutationStep> steps,
                               const RequestIdProvider& next_request_id,
                               const std::wstring& busy_message,
                               const std::wstring& start_message,
                               std::uint64_t source_history_id = 0,
                               std::vector<ValueMutationStep> recovery_steps = {},
                               ValueTransactionMode mode = ValueTransactionMode::apply);

    bool BeginBatchPlan(isaac_lens::CommandType command,
                        std::vector<isaac_lens::CommandType> commands,
                        std::uint32_t player_index,
                        std::vector<int> item_ids,
                        std::vector<std::uint32_t> command_flags,
                        bool loadout_apply,
                        const std::wstring& busy_message);

    value_transaction::SendStep PrepareValueSendStep(
        const PinStateReader& is_pinned) const;
    value_transaction::SendFailureOutcome ApplyValueSendFailure(
        const std::wstring& error);
    value_transaction::ResultOutcome ApplyValueResult(
        const isaac_lens::CommandResultPacket& packet,
        const CommandResultDisposition& disposition,
        const ValueLabelProvider& value_label);
    void BeginValueRollback(const std::wstring& reason);

    batch_commands::ResultTransition ApplyBatchResult(
        const isaac_lens::CommandResultPacket& packet,
        const CommandFlagsProvider& command_flags);

    UndoValuePlan BuildUndoValuePlan(const CommandHistoryEntry& history,
                                     std::uint64_t capabilities,
                                     std::uint32_t selected_player_index,
                                     std::uint32_t current_pocket_capacity,
                                     const CapabilityProvider& capability_for_kind) const;

private:
    static bool IsValueHistoryCommand(isaac_lens::CommandType command) noexcept;

    CommandStateStore state_;
};

} // namespace isaac_lens::controller
