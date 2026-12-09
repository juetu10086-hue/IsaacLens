#pragma once

#include <cstdint>
#include <string>

#include "game_state.h"
#include "loadout_manager.h"

namespace isaac_lens::controller::test_checkpoint {

enum class Origin : std::uint8_t {
    automatic = 0,
    manual,
};

enum class RestorePhase : std::uint8_t {
    idle = 0,
    collectibles,
    values,
};

struct State {
    bool valid = false;
    bool automatic_capture = true;
    Origin origin = Origin::automatic;
    RestorePhase restore_phase = RestorePhase::idle;
    std::uint64_t session_id = 0;
    std::uint32_t player_index = 0;
    std::int32_t player_type = -1;
    std::int32_t stage = 0;
    std::int32_t room_index = 0;
    bool has_valid_frame_count = false;
    std::uint32_t last_valid_frame_count = 0;
    std::wstring created_local;
    loadout::LoadoutSnapshotData snapshot;
    std::vector<LoadoutValuePlanGroup> pending_value_groups;
    std::vector<std::wstring> pending_skipped;
};

struct CaptureResult {
    bool captured = false;
    bool preserved_manual = false;
    std::wstring message;
};

CaptureResult Capture(State& state, const GameStateStore& game,
                      std::uint32_t selected_player_index,
                      const std::wstring& game_sha256, Origin origin,
                      const loadout::RestoreScope& scope = {});
void Clear(State& state) noexcept;
void SynchronizeSession(State& state, std::uint64_t session_id,
                        bool game_active, std::uint32_t context_flags = 0,
                        std::uint32_t frame_count = 0) noexcept;
bool ValidateRestoreTarget(const State& state, const GameStateStore& game,
                           std::uint32_t selected_player_index,
                           std::wstring& error);
std::wstring CoverageText(const State& state);
std::wstring StatusText(const State& state);

} // namespace isaac_lens::controller::test_checkpoint
