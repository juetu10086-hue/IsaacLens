#pragma once

#include <cstdint>

#include "protocol.h"

namespace isaac_lens::runtime_resolver {

// Game global plus the player-vector offsets are sufficient to request a
// main-thread snapshot. GetPlayer/HasCollectible are only marker signatures;
// inventory getters and mutation methods must not gate health/resource reads.
inline constexpr std::uint32_t kRequiredSnapshotResolvers =
    resolver_game_global | resolver_get_num_players;

[[nodiscard]] constexpr std::uint32_t MissingSnapshotResolvers(
    std::uint32_t flags) noexcept {
    return kRequiredSnapshotResolvers & ~flags;
}

[[nodiscard]] constexpr bool HasSnapshotEntryPoint(std::uint32_t flags) noexcept {
    return MissingSnapshotResolvers(flags) == 0;
}

} // namespace isaac_lens::runtime_resolver
