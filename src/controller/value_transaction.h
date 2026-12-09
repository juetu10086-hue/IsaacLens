#pragma once

#include <functional>
#include <string>
#include <vector>

#include "command_types.h"

namespace isaac_lens::controller::value_transaction {

MutationPurpose PurposeForMode(ValueTransactionMode mode) noexcept;

bool IsPocketLayout(std::int32_t kind) noexcept;
bool ValidPocketState(std::int32_t kind, std::int32_t value,
                      std::int32_t other) noexcept;
// Cards and pills share a physical slot. Restore its occupied type, not just
// the value belonging to the command that originally replaced it.
ValueMutationStep PocketRestoreStep(std::int32_t kind, std::int32_t value,
                                    std::int32_t other, std::int32_t slot,
                                    std::int32_t capacity) noexcept;
// Single-step, grouped and cross-group recovery share these contracts.
isaac_lens::CommandType CommandForStep(isaac_lens::CommandType command,
    const ValueMutationStep& step) noexcept;
bool ValidStep(isaac_lens::CommandType command, const ValueMutationStep& step) noexcept;
bool ValidPlan(isaac_lens::CommandType command, std::uint32_t player,
    const std::vector<ValueMutationStep>& steps) noexcept;
ValueMutationStep RestoreStep(isaac_lens::CommandType command,
    const ValueMutationStep& completed) noexcept;

struct SendStep {
    bool available = false;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player_index = 0;
    ValueMutationStep step{};
    MutationPurpose purpose = MutationPurpose::value_apply;
    std::uint64_t history_id = 0;
    std::uint32_t flags = isaac_lens::command_flag_none;
};

using PinStateReader = std::function<bool(isaac_lens::CommandType, std::uint32_t,
                                          std::int32_t)>;

SendStep PrepareSendStep(const ValueTransactionState& state,
                         const PinStateReader& is_pinned);

struct SendFailureOutcome {
    bool handled = false;
    bool retry_as_rollback = false;
    bool critical = false;
    bool failed_loadout_plan = false;
    std::size_t loadout_group_index = 0;
    std::wstring message;
};

SendFailureOutcome ApplySendFailure(ValueTransactionState& state,
                                    const std::wstring& error);

void BeginRollback(ValueTransactionState& state, const std::wstring& reason);

struct ResultOutcome {
    bool handled = false;
    bool send_next = false;
    bool completed_apply = false;
    bool completed_undo = false;
    bool completed_rollback = false;
    bool critical_failure = false;
    bool failed_loadout_plan = false;
    bool completed_loadout_apply = false;
    bool completed_loadout_rollback = false;
    std::wstring diagnostic_message;
    std::uint64_t group_id = 0;
    std::uint64_t source_history_id = 0;
    std::uint32_t player_index = 0;
    isaac_lens::CommandType completed_command = isaac_lens::CommandType::none;
    ValueTransactionMode rollback_origin = ValueTransactionMode::apply;
    std::vector<ValueMutationStep> completed_steps;
    std::wstring message;
    std::size_t loadout_group_index = 0;
};

using ValueLabelProvider = std::function<std::wstring(std::int32_t)>;

ResultOutcome ApplyResult(ValueTransactionState& state,
                          const isaac_lens::CommandResultPacket& packet,
                          const CommandResultDisposition& disposition,
                          const ValueLabelProvider& value_label);

} // namespace isaac_lens::controller::value_transaction
