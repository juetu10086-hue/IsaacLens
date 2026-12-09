#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <unordered_map>

#include "command_types.h"

namespace isaac_lens::controller {

enum class WriteGateState : std::uint8_t {
    ready = 0,
    disconnected,
    unsupported_build,
    state_refresh_pending,
    resolver_pending,
    dispatcher_pending,
    commands_stopped,
    inventory_unavailable,
    player_unavailable,
    resolver_missing,
    capability_missing,
    snapshot_unavailable,
};

struct WriteGateContext {
    bool pipe_connected_to_target = false;
    bool supported_build = false;
    bool state_refresh_pending = false;
    bool resolver_report_received = false;
    bool dispatcher_ready = false;
    bool commands_stopped = false;
    bool inventory_active = false;
    std::uint32_t selected_player_index = 0;
    std::uint32_t player_count = 0;
    std::uint32_t resolver_flags = 0;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    bool snapshot_usable = true;
};

struct WriteGateRequirement {
    std::uint32_t resolver_flags = 0;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    bool require_inventory = false;
    bool require_player = false;
    bool respect_commands_stopped = true;
};

struct WriteGateResult {
    WriteGateState state = WriteGateState::disconnected;
    bool allowed = false;
    std::wstring reason;
};

std::uint32_t RequiredResolverFlagForCommand(
    isaac_lens::CommandType type) noexcept;
WriteGateResult EvaluateWriteGate(
    const WriteGateContext& context,
    const WriteGateRequirement& requirement = {});

// Central ownership for controller-side command and transaction state.
// Locks remain externally accessible during the compatibility phase so the
// existing lock ordering and worker-thread behavior stay unchanged.
struct CommandStateStore {
    mutable std::mutex history_mutex;
    std::deque<CommandHistoryEntry> history;
    std::unordered_map<std::uint64_t, std::uint64_t> pending_undo_targets;
    std::atomic<bool> collectible_pending{false};
    mutable std::mutex batch_mutex;
    BatchCommandState batch;
    mutable std::mutex pending_mutation_mutex;
    PendingMutationState pending_mutation;
    mutable std::mutex value_transaction_mutex;
    ValueTransactionState value_transaction;
    mutable std::mutex loadout_plan_mutex;
    LoadoutValuePlanState loadout_plan;
    std::atomic<bool> commands_stopped{false};
};

bool CanUndoHistoryEntry(const CommandHistoryEntry& entry);

} // namespace isaac_lens::controller
