#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "protocol.h"

namespace isaac_lens::controller {

struct CommandHistoryEntry {
    std::uint64_t request_id = 0;
    std::uint64_t session_id = 0;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::int32_t player_index = -1;
    std::int32_t item_id = 0;
    std::int32_t before_count = -1;
    std::int32_t after_count = -1;
    std::uint32_t status = ERROR_NOT_SUPPORTED;
    std::uint32_t flags = isaac_lens::command_flag_none;
    bool undone = false;
    struct ValueChange {
        std::int32_t kind = 0;
        std::int32_t before_value = -1;
        std::int32_t after_value = -1;
        std::int32_t before_aux = -1;
        std::int32_t after_aux = -1;
        std::int32_t before_aux2 = -1;
        std::int32_t after_aux2 = -1;
    };
    std::vector<ValueChange> value_changes;
    // Retain history for reading, but never undo it in a different run.
    bool undo_expired = false;
};

struct BatchCommandState {
    bool active = false;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::vector<isaac_lens::CommandType> commands;
    std::uint32_t player_index = 0;
    std::vector<int> item_ids;
    std::vector<std::uint32_t> command_flags;
    std::size_t next_index = 0;
    std::uint64_t pending_request_id = 0;
    bool loadout_apply = false;
    bool loadout_rollback = false;
    std::wstring loadout_failure_reason;
};

enum class MutationPurpose {
    normal,
    batch,
    undo,
    value_apply,
    value_rollback,
    value_undo,
    property_pin,
};

struct PendingMutationState {
    bool active = false;
    std::uint64_t request_id = 0;
    std::uint64_t session_id = 0;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player_index = 0;
    std::int32_t item_id = 0;
    std::int32_t value = 0;
    std::int32_t slot = 0;
    std::int32_t aux = 0;
    std::uint32_t flags = isaac_lens::command_flag_none;
    ULONGLONG started_milliseconds = 0;
    MutationPurpose purpose = MutationPurpose::normal;
    std::uint64_t undo_target_request_id = 0;
    // An accepted game-thread task remains owned until its final reply.
    bool execution_in_progress = false;
};

struct CommandResultDisposition {
    PendingMutationState pending{};
    bool matched = false;
    bool payload_matches = false;
};

enum class ValueTransactionMode { apply, rollback, undo };

struct ValueMutationStep {
    std::int32_t kind = 0;
    std::int32_t target = 0;
    std::int32_t target_aux = 0;
    std::int32_t target_aux2 = 0;
    std::int32_t before_value = -1;
    std::int32_t after_value = -1;
    std::int32_t before_aux = -1;
    std::int32_t after_aux = -1;
    std::int32_t before_aux2 = -1;
    std::int32_t after_aux2 = -1;
};

struct ValueTransactionState {
    bool active = false;
    ValueTransactionMode mode = ValueTransactionMode::apply;
    ValueTransactionMode origin_mode = ValueTransactionMode::apply;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player_index = 0;
    std::uint64_t group_id = 0;
    std::uint64_t source_history_id = 0;
    std::vector<ValueMutationStep> steps;
    std::vector<ValueMutationStep> applied_steps;
    std::vector<ValueMutationStep> recovery_steps;
    std::size_t next_index = 0;
    std::uint64_t pending_request_id = 0;
    std::wstring failure_reason;
    bool loadout_plan = false;
    std::size_t loadout_group_index = 0;
};

struct LoadoutValuePlanGroup {
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::wstring label;
    std::vector<ValueMutationStep> steps;
    std::vector<ValueMutationStep> applied_steps;
};

struct LoadoutValuePlanState {
    bool active = false;
    bool recovering = false;
    std::uint32_t player_index = 0;
    std::size_t next_group = 0;
    std::size_t rollback_group = 0;
    std::vector<LoadoutValuePlanGroup> groups;
    std::wstring snapshot_name;
    std::wstring failure_reason;
};

} // namespace isaac_lens::controller
