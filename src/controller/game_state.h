#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "controller_types.h"

namespace isaac_lens {
struct GameStatePacket;
}

namespace isaac_lens::controller {

// Owns the latest game snapshot.  The compatibility references in main.cpp
// are temporary and will be removed as state consumers move behind this API.
struct GameStateStore {
    std::uint64_t session_id = 0;
    std::vector<isaac_lens::CollectibleStack> collectibles;
    std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers> player_states{};
    std::unique_ptr<InventorySnapshot> deferred_inventory;
    std::uint32_t player_count = 0;
    std::uint32_t selected_player = 0;
    std::uint32_t context_flags = 0;
    std::int32_t stage = 0;
    std::int32_t stage_type = 0;
    std::int32_t room_index = 0;
    std::int32_t previous_room_index = -1;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    std::uint32_t frame_count = 0;
    std::uint64_t snapshot_sequence = 0;
    std::uint64_t snapshot_milliseconds = 0;
    std::int32_t alive_enemies = -1;
    std::uint32_t total_room_entity_types = 0;
    std::uint32_t total_room_entities = 0;
    std::vector<isaac_lens::RoomEntityStack> room_entities;
    bool active = false;
    bool collectibles_available = false;
    bool initialized = false;

    void Reset() noexcept;
    void StoreSnapshot(const InventorySnapshot& snapshot) noexcept;
};

// Snapshot comparisons are kept beside the state owner so the pipe worker and
// UI can share the same change-detection semantics.
bool SameInventoryGameState(const isaac_lens::GameStatePacket& left,
                            const isaac_lens::GameStatePacket& right);
bool SameVisibleGameState(const isaac_lens::GameStatePacket& left,
                          const isaac_lens::GameStatePacket& right);

int ResourceValue(const GameStateStore& state, std::int32_t player_index,
                  std::int32_t kind);
bool ReadMutationValue(const GameStateStore& state, std::int32_t player_index,
                       std::int32_t kind, std::int32_t& value,
                       std::int32_t& aux, std::int32_t& aux2,
                       std::int32_t context_slot = 0);

} // namespace isaac_lens::controller
