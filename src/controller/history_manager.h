#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "command_types.h"
#include "protocol.h"

namespace isaac_lens::controller::history {

using HistoryEntries = std::deque<CommandHistoryEntry>;
using PendingUndoTargets = std::unordered_map<std::uint64_t, std::uint64_t>;

struct FormatCallbacks {
    std::function<std::wstring(int)> item_display_name;
    std::function<std::wstring(int)> trinket_display_label;
    std::function<std::wstring(int)> mutation_value_label;
};

bool IsUndoable(const CommandHistoryEntry& entry);
bool IsPendingUndoRequest(const PendingUndoTargets& pending,
                          std::uint64_t request_id);
bool Latest(const HistoryEntries& entries, CommandHistoryEntry& result);

using MutationValueReader = std::function<bool(
    int player, int kind, int slot, int& value, int& aux, int& aux2)>;
// Movement speed uses command kind 0 rather than a resource/property kind.
// The reader returns the same hundredths encoding as run_set_speed packets.
using MoveSpeedReader = std::function<bool(int player, int& encoded_speed)>;
// Shared by the button and execution path: never compare resource/property
// transactions with collectible counts or undo a different player's state.
bool MatchesCurrentState(const CommandHistoryEntry& entry,
                         std::uint64_t session_id, int selected_player,
                         std::uint64_t capabilities,
                         const std::function<int(int)>& collectible_count,
                         const MutationValueReader& read_value,
                         const MoveSpeedReader& read_speed = {});

std::wstring ValueLabel(isaac_lens::CommandType command, int kind,
                        const FormatCallbacks& callbacks = {});
std::wstring FormatValue(isaac_lens::CommandType command, int kind, int value,
                         const FormatCallbacks& callbacks = {});

bool RecordCommandResult(HistoryEntries& entries,
                         PendingUndoTargets& pending_undo_targets,
                         const isaac_lens::CommandResultPacket& packet,
                         std::uint64_t active_session_id,
                         bool& undo_completed);
bool MarkEntryUndone(HistoryEntries& entries, std::uint64_t request_id);

bool FindLatestUndoable(const HistoryEntries& entries,
                        std::uint64_t active_session_id,
                        int selected_player_index,
                        const std::function<int(int)>& current_collectible_count,
                        CommandHistoryEntry& result);

std::vector<std::wstring> FormatEntries(const HistoryEntries& entries,
                                        const FormatCallbacks& callbacks);

} // namespace isaac_lens::controller::history
