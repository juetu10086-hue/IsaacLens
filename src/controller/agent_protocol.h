#pragma once

#include <functional>
#include <string>

#include "controller_types.h"

namespace isaac_lens::controller::agent_protocol {

enum class SnapshotValidationError {
    none,
    packet_bounds,
    collectible_bounds,
    player_state_bounds,
};

SnapshotValidationError ValidateGameState(const isaac_lens::GameStatePacket& packet);
const wchar_t* ValidationErrorMessage(SnapshotValidationError error);

InventorySnapshot MakeInventorySnapshot(const isaac_lens::GameStatePacket& packet,
                                        std::uint64_t session_id);

using ItemNameProvider = std::function<std::wstring(int)>;
std::wstring BuildGameStateSummary(const isaac_lens::GameStatePacket& packet,
                                   const ItemNameProvider& item_name);

} // namespace isaac_lens::controller::agent_protocol
