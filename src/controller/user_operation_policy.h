#pragma once

#include "../shared/protocol.h"
#include "../shared/trinket_actions.h"

namespace isaac_lens::controller::user_operations {

inline constexpr bool LifeUsesSpawnFallback(std::uint64_t capabilities) noexcept {
    return (capabilities & mutation_capability_extra_lives) == 0 &&
        (capabilities & mutation_capability_room_spawn) != 0;
}

// Only a syntactically valid slot target may supersede a queued target.
// Invalid input must not erase a valid request from this or another editor.
inline constexpr int SlotTargetReplaceKey(CommandType command, int slot, int target) noexcept {
    if (slot < 0) return 0;
    switch (command) {
    case CommandType::set_active_charge:
        return slot < static_cast<int>(kActiveSlotCount) && target >= 0 && target <= 9999
            ? 2030 + slot : 0;
    case CommandType::set_card:
        return slot < static_cast<int>(kPocketSlotCount) && IsValidCardValue(target)
            ? 2050 + slot : 0;
    case CommandType::set_pill:
        return slot < static_cast<int>(kPocketSlotCount) && IsValidPillValue(target)
            ? 2060 + slot : 0;
    default:
        return 0;
    }
}

inline constexpr bool DirectCommandIsRoomBound(CommandType command, int action) noexcept {
    return command != CommandType::run_trinket_action ||
        action == static_cast<int>(trinket_actions::Action::spawn);
}

} // namespace isaac_lens::controller::user_operations
