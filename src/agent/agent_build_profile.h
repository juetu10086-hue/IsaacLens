#pragma once

#include <cstdint>
#include "../shared/game_build_catalog.h"

namespace isaac_lens::agent_build {

// The executable image facts used by the fail-closed resolver live here so
// adding a known build does not require hunting through command handlers.
// This table is intentionally read-only; unknown builds remain unsupported.
struct Profile {
    const char* label;
    std::uint32_t image_timestamp;
    std::uint32_t image_size;
};

inline constexpr Profile kRepentancePlus19717{
    "Repentance+ 1.9.7.17", game_build::kRepentancePlus19717.image_timestamp,
    game_build::kRepentancePlus19717.image_size};

} // namespace isaac_lens::agent_build
