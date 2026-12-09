#include "batch_commands.h"

#include <algorithm>
#include <cwchar>
#include <cerrno>
#include <sstream>
#include <utility>
#include "../shared/collectible_readback.h"

namespace isaac_lens::controller::batch_commands {
namespace {

isaac_lens::CommandType CommandAt(const BatchCommandState& state,
                                  std::size_t index) {
    return state.commands.empty() ? state.command : state.commands[index];
}

SendStep StepAt(const BatchCommandState& state, std::size_t index) {
    SendStep step{};
    if (index >= state.item_ids.size() || index >= state.command_flags.size() ||
        (!state.commands.empty() && index >= state.commands.size())) {
        return step;
    }
    step.command = CommandAt(state, index);
    step.player_index = state.player_index;
    step.item_id = state.item_ids[index];
    step.flags = state.command_flags[index];
    if (!isaac_lens::collectible_readback::IsCommand(step.command) ||
        step.player_index >= isaac_lens::kMaxPlayers || step.item_id <= 0 ||
        step.item_id > isaac_lens::kMaxSupportedCollectibleId ||
        (step.flags & ~isaac_lens::command_flag_allow_protected_collectible) != 0) return {};
    step.available = true;
    return step;
}

void CaptureRollbackContext(const BatchCommandState& state,
                            ResultTransition& result) {
    if (!state.loadout_rollback) return;
    result.rollback_active = true;
    result.rollback_context = state.loadout_failure_reason;
    if (!result.rollback_context.empty()) result.rollback_context += L"\r\n";
    const std::size_t completed = (std::min)(state.next_index, state.item_ids.size());
    result.rollback_context += L"自动恢复已确认 " + std::to_wstring(completed) +
        L"/" + std::to_wstring(state.item_ids.size()) + L" 项；尚未恢复 " +
        std::to_wstring(state.item_ids.size() - completed) + L" 项";
    for (std::size_t index = completed; index < state.item_ids.size(); ++index) {
        const auto step = StepAt(state, index);
        result.rollback_context += index == completed ? L"：" : L"、";
        result.rollback_context += step.available
            ? step.command == isaac_lens::CommandType::add_collectible
                ? L"添加 #" : L"移除 #"
            : L"指令上下文缺失 #";
        result.rollback_context += std::to_wstring(state.item_ids[index]);
    }
    result.rollback_context += L"。";
}

} // namespace

bool ParseCollectibleIds(std::wstring text, std::vector<int>& item_ids,
                         std::wstring& error) {
    error.clear();
    if (text.empty() || text.size() > 4096) {
        error = L"请输入不超过 4096 字符的道具编号列表";
        return false;
    }
    std::vector<int> parsed;
    parsed.reserve(64);
    for (wchar_t& ch : text) {
        if (ch == L',' || ch == L';' || ch == L'，' || ch == L'；' ||
            ch == L'\r' || ch == L'\n') {
            ch = L' ';
        }
    }
    std::wistringstream stream(text);
    std::wstring token;
    while (stream >> token) {
        wchar_t* end = nullptr;
        errno = 0;
        const long item_id = std::wcstol(token.c_str(), &end, 10);
        if (end == token.c_str() || end != token.c_str() + token.size() || errno == ERANGE || item_id <= 0 ||
            item_id > isaac_lens::kMaxSupportedCollectibleId) {
            error = L"无效收藏品 ID：“" + token + L"”";
            return false;
        }
        parsed.push_back(static_cast<int>(item_id));
        if (parsed.size() > 64) {
            error = L"单次批量操作最多 64 项";
            return false;
        }
    }
    if (parsed.empty()) {
        error = L"没有识别到收藏品 ID";
        return false;
    }
    item_ids = std::move(parsed);
    return true;
}

bool ValidatePlan(isaac_lens::CommandType command,
    const std::vector<isaac_lens::CommandType>& commands, std::uint32_t player_index,
    const std::vector<int>& item_ids, const std::vector<std::uint32_t>& command_flags) noexcept {
    if (!isaac_lens::collectible_readback::IsCommand(command) || player_index >= isaac_lens::kMaxPlayers ||
        item_ids.empty() || command_flags.size() != item_ids.size() ||
        (!commands.empty() && commands.size() != item_ids.size())) return false;
    for (std::size_t i = 0; i < item_ids.size(); ++i) {
        if (item_ids[i] <= 0 || item_ids[i] > isaac_lens::kMaxSupportedCollectibleId ||
            (command_flags[i] & ~isaac_lens::command_flag_allow_protected_collectible) != 0 ||
            (!commands.empty() && !isaac_lens::collectible_readback::IsCommand(commands[i]))) return false;
    }
    return true;
}

bool Cancel(BatchCommandState& state) noexcept {
    const bool was_active = state.active;
    state = {};
    return was_active;
}

void BeginCollectibleBatch(BatchCommandState& state,
                           isaac_lens::CommandType command,
                           std::uint32_t player_index,
                           const std::vector<int>& item_ids,
                           const std::vector<std::uint32_t>& command_flags) {
    if (!ValidatePlan(command, {}, player_index, item_ids, command_flags)) return;
    state.active = true;
    state.command = command;
    state.commands.clear();
    state.player_index = player_index;
    state.item_ids = item_ids;
    state.command_flags = command_flags;
    state.next_index = 0;
    state.pending_request_id = 0;
    state.loadout_apply = false;
    state.loadout_rollback = false;
    state.loadout_failure_reason.clear();
}

void SetPendingRequest(BatchCommandState& state, std::uint64_t request_id) noexcept {
    if (state.active) state.pending_request_id = request_id;
}

SendStep CurrentSendStep(const BatchCommandState& state) noexcept {
    if (!state.active || state.pending_request_id != 0 ||
        state.next_index >= state.item_ids.size()) {
        return {};
    }
    return StepAt(state, state.next_index);
}

ResultTransition ApplyResult(BatchCommandState& state,
                             const isaac_lens::CommandResultPacket& packet,
                             CommandFlagsProvider command_flags) {
    ResultTransition result{};
    if (!state.active) return result;
    if (state.pending_request_id == 0 || packet.request_id != state.pending_request_id) return result;
    const auto expected_step = StepAt(state, state.next_index);
    if (!expected_step.available || state.command_flags.size() != state.item_ids.size() ||
        (!state.commands.empty() && state.commands.size() != state.item_ids.size())) {
        // Never retire an executing task based on a progress notification.
        if (packet.status == ERROR_IO_PENDING) return result;
        result.matched = true;
        result.failure = L"批量事务上下文损坏，无法确认当前项目；剩余操作未发送。";
        result.critical_failure = state.loadout_apply || state.loadout_rollback;
        CaptureRollbackContext(state, result);
        state = {};
        return result;
    }
    if (packet.command != expected_step.command ||
        packet.player_index != static_cast<std::int32_t>(expected_step.player_index) ||
        packet.item_id != expected_step.item_id || packet.flags != expected_step.flags ||
        packet.value != 0 || packet.slot != 0 || packet.aux != 0) return result;
    if (packet.status == ERROR_IO_PENDING) return result;
    result.matched = true;
    result.completed_steps = state.next_index;
    result.total_steps = state.item_ids.size();
    state.pending_request_id = 0; // A duplicate final reply cannot advance another step.

    const bool changed_in_expected_direction = isaac_lens::collectible_readback::Verified(
        packet.command, packet.before_count, packet.after_count);
    if (packet.status != ERROR_SUCCESS || !changed_in_expected_direction) {
        const std::size_t remaining = state.item_ids.size() - state.next_index - 1;
        result.failure = L"批量事务在第 " + std::to_wstring(state.next_index + 1) +
            L" 项停止，剩余 " + std::to_wstring(remaining) +
            L" 项未发送；执行结果未通过回读验证。";
        if (!state.loadout_apply && !state.loadout_rollback) {
            result.failure += L"\r\n已确认 " + std::to_wstring(state.next_index) + L" / " +
                std::to_wstring(state.item_ids.size()) + L" 项；当前项 #" +
                std::to_wstring(state.item_ids[state.next_index]) + L" 的结果需核对。";
            if (remaining != 0) {
                result.failure += L"\r\n未发送的道具编号：";
                for (std::size_t index = state.next_index + 1; index < state.item_ids.size(); ++index) {
                    if (index != state.next_index + 1) result.failure += L"、";
                    result.failure += L"#" + std::to_wstring(state.item_ids[index]);
                }
            }
            result.failure += L"\r\n原输入仍保留；不要整批重发，已完成项目不会自动撤销。";
        }
        if (state.loadout_apply && !state.loadout_rollback && state.next_index > 0) {
            std::vector<int> rollback_ids;
            std::vector<isaac_lens::CommandType> rollback_commands;
            std::vector<std::uint32_t> rollback_flags;
            rollback_ids.reserve(state.next_index);
            rollback_commands.reserve(state.next_index);
            rollback_flags.reserve(state.next_index);
            for (std::size_t index = state.next_index; index > 0; --index) {
                const std::size_t applied_index = index - 1;
                const isaac_lens::CommandType applied_command =
                    CommandAt(state, applied_index);
                const isaac_lens::CommandType inverse =
                    applied_command == isaac_lens::CommandType::add_collectible
                    ? isaac_lens::CommandType::remove_collectible
                    : isaac_lens::CommandType::add_collectible;
                const int item_id = state.item_ids[applied_index];
                rollback_ids.push_back(item_id);
                rollback_commands.push_back(inverse);
                rollback_flags.push_back(command_flags ? command_flags(inverse, item_id)
                    : state.command_flags[applied_index]);
            }
            state.commands = std::move(rollback_commands);
            state.command = state.commands.front();
            state.item_ids = std::move(rollback_ids);
            state.command_flags = std::move(rollback_flags);
            state.next_index = 0;
            state.pending_request_id = 0;
            state.loadout_rollback = true;
            state.loadout_failure_reason = result.failure;
            result.failure.clear();
            result.rollback_started = true;
            CaptureRollbackContext(state, result);
            result.next = StepAt(state, 0);
        } else {
            result.critical_failure = state.loadout_rollback;
            if (state.loadout_rollback) {
                CaptureRollbackContext(state, result);
                result.failure = result.rollback_context +
                    L"\r\n当前恢复步骤未通过回读，实际状态未确认；已停止新的写入，请核对游戏内道具。";
            }
            state = {};
        }
        return result;
    }

    ++state.next_index;
    result.completed_steps = state.next_index;
    if (state.next_index >= state.item_ids.size()) {
        result.completed = true;
        result.loadout_completed = state.loadout_apply && !state.loadout_rollback;
        result.rollback_completed = state.loadout_rollback;
        state = {};
        return result;
    }

    if (state.next_index >= state.command_flags.size() ||
        (!state.commands.empty() && state.next_index >= state.commands.size())) {
        result.failure = L"批量事务安全标志上下文损坏，剩余项目未发送。";
        if (state.loadout_rollback) {
            CaptureRollbackContext(state, result);
            result.critical_failure = true;
            result.failure = result.rollback_context + L"\r\n" + result.failure +
                L"自动恢复未完成，已停止新的写入。";
        }
        state = {};
        return result;
    }
    CaptureRollbackContext(state, result);
    result.next = StepAt(state, state.next_index);
    return result;
}

} // namespace isaac_lens::controller::batch_commands
