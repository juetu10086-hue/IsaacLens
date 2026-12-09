#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "command_types.h"

namespace isaac_lens::controller::batch_commands {

struct SendStep {
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player_index = 0;
    int item_id = 0;
    std::uint32_t flags = isaac_lens::command_flag_none;
    bool available = false;
};

struct ResultTransition {
    bool matched = false;
    bool completed = false;
    bool loadout_completed = false;
    bool rollback_completed = false;
    bool rollback_started = false;
    // Unlike rollback_started, remains true for every continuation step.
    bool rollback_active = false;
    bool critical_failure = false;
    std::wstring failure;
    // Captured before the queue is retired, so a failed send retains the
    // original failure, confirmed recovery count and outstanding inverse steps.
    std::wstring rollback_context;
    std::size_t completed_steps = 0;
    std::size_t total_steps = 0;
    SendStep next;
};

using CommandFlagsProvider = std::function<std::uint32_t(isaac_lens::CommandType, int)>;

bool ParseCollectibleIds(std::wstring text, std::vector<int>& item_ids,
                         std::wstring& error);

bool Cancel(BatchCommandState& state) noexcept;
bool ValidatePlan(isaac_lens::CommandType command,
    const std::vector<isaac_lens::CommandType>& commands, std::uint32_t player_index,
    const std::vector<int>& item_ids, const std::vector<std::uint32_t>& command_flags) noexcept;
void BeginCollectibleBatch(BatchCommandState& state,
                           isaac_lens::CommandType command,
                           std::uint32_t player_index,
                           const std::vector<int>& item_ids,
                           const std::vector<std::uint32_t>& command_flags);
void SetPendingRequest(BatchCommandState& state, std::uint64_t request_id) noexcept;

// Returns the next item in a started batch when no request is currently
// pending. The caller owns synchronization around the state.
SendStep CurrentSendStep(const BatchCommandState& state) noexcept;

ResultTransition ApplyResult(BatchCommandState& state,
                             const isaac_lens::CommandResultPacket& packet,
                             CommandFlagsProvider command_flags);

} // namespace isaac_lens::controller::batch_commands
