#include "agent_messages.h"

#include <memory>

namespace isaac_lens::controller {

void AgentMessageDispatcher::Attach(HWND window, UINT status_message_id,
                                    UINT inventory_message_id) noexcept {
    window_ = window;
    status_message_id_ = status_message_id;
    inventory_message_id_ = inventory_message_id;
}

void AgentMessageDispatcher::Detach() noexcept {
    window_ = nullptr;
    status_message_id_ = 0;
    inventory_message_id_ = 0;
}

void AgentMessageDispatcher::PostStatus(std::uint32_t status,
                                        std::uint64_t session_id,
                                        ULONGLONG heartbeat_milliseconds) const {
    if (window_ == nullptr || status_message_id_ == 0) return;
    auto message = std::make_unique<AgentStatusMessage>();
    message->session_id = session_id;
    message->status = status;
    message->heartbeat_milliseconds = heartbeat_milliseconds;
    if (PostMessageW(window_, status_message_id_, 0,
                     reinterpret_cast<LPARAM>(message.get())) != FALSE) {
        message.release();
    }
}

void AgentMessageDispatcher::PostInactiveInventory(std::uint64_t session_id) const {
    if (window_ == nullptr || inventory_message_id_ == 0) return;
    auto inventory = std::make_unique<InventorySnapshot>();
    inventory->session_id = session_id;
    if (PostMessageW(window_, inventory_message_id_, 0,
                     reinterpret_cast<LPARAM>(inventory.get())) != FALSE) {
        inventory.release();
    }
}

} // namespace isaac_lens::controller
