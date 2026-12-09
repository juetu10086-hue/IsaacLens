#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::room {

// Room labels are presentation rules shared by the status cards and room log.
std::wstring RoomTypeLabel(std::int32_t room_type);
std::wstring PreviousRoomLabel(std::uint32_t context_flags,
                               std::int32_t previous_room_index);

// Keep the same range and strictness as the original edit control handlers.
bool ParseRoomTarget(std::wstring_view text, int& target);

// The game accepts a room index, not a globally stable room-type id.  Keep a
// complete, user-facing index catalogue so the UI can offer every valid code
// without pretending that a number always means "shop", "treasure room", etc.
struct TeleportRoomPreset {
    int code = 0;
    std::wstring label;
};

const std::vector<TeleportRoomPreset>& TeleportRoomPresets();

// Parse the Spawn entity tuple without touching UI or transport state.
bool ParseEnemySpawnParameters(std::wstring text, int& type, int& variant,
                               int& subtype, int& count);

} // namespace isaac_lens::controller::room
