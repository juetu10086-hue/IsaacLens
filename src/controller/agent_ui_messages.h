#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <memory>

#include "controller_context.h"
#include "controller_types.h"

namespace isaac_lens::controller::agent_ui {

struct MessageIds {
    UINT log = 0;
    UINT status = 0;
    UINT game_state = 0;
    UINT inventory = 0;
};

struct Context {
    ControllerContext* controller = nullptr;

    std::function<void(std::uint64_t)> on_agent_disconnected;
    std::function<void(const InventorySnapshot&)> apply_inventory;
    std::function<void(std::unique_ptr<InventorySnapshot>)> defer_inventory;
};

[[nodiscard]] bool IsMessage(UINT message, const MessageIds& ids) noexcept;

// Returns true when the message belonged to the Agent/UI message family and
// was consumed. Ownership of pointer payloads is always released here.
[[nodiscard]] bool Handle(HWND window, UINT message, LPARAM l_param,
                          const MessageIds& ids, Context& context);

} // namespace isaac_lens::controller::agent_ui
