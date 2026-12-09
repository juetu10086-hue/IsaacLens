#pragma once

#include <cstdint>
#include <functional>

#include "controller_types.h"
#include "ui_refresh_scheduler.h"

namespace isaac_lens::controller {

class AgentService;
struct GameStateStore;

struct InventoryPresentationContext {
    GameStateStore* game_state = nullptr;
    AgentService* agent = nullptr;
    std::function<void(std::uint64_t, bool)> synchronize_pins;
    std::function<void(const InventorySnapshot&)> apply_player_selector;
    std::function<bool(const GameStateStore&, const InventorySnapshot&)>
        record_game_events;
    std::function<void(UiDirty)> request_refresh;
};

void ApplyInventorySnapshot(const InventorySnapshot& snapshot,
                            const InventoryPresentationContext& context);

} // namespace isaac_lens::controller
