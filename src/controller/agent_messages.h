#pragma once

#include <Windows.h>

#include <cstdint>

#include "controller_types.h"

namespace isaac_lens::controller {

class AgentMessageDispatcher {
public:
    AgentMessageDispatcher() = default;
    AgentMessageDispatcher(const AgentMessageDispatcher&) = delete;
    AgentMessageDispatcher& operator=(const AgentMessageDispatcher&) = delete;

    void Attach(HWND window, UINT status_message_id, UINT inventory_message_id) noexcept;
    void Detach() noexcept;
    void PostStatus(std::uint32_t status, std::uint64_t session_id = 0,
                    ULONGLONG heartbeat_milliseconds = 0) const;
    void PostInactiveInventory(std::uint64_t session_id = 0) const;

private:
    HWND window_ = nullptr;
    UINT status_message_id_ = 0;
    UINT inventory_message_id_ = 0;
};

} // namespace isaac_lens::controller
