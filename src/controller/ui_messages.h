#pragma once

#include <Windows.h>
#include <array>

namespace isaac_lens::controller::window_messages {
// Messages delivered to the controller share one namespace, including those
// handled before ui_window::Handle. Keep that ownership visible in one place.
inline constexpr UINT kMessageLog = WM_APP + 1;
inline constexpr UINT kMessageAgentStatus = WM_APP + 2;
inline constexpr UINT kMessageGameState = WM_APP + 3;
inline constexpr UINT kMessageInventory = WM_APP + 4;
inline constexpr UINT kMessageSearchGridRefresh = WM_APP + 20;
inline constexpr UINT kMessageFocusSearch = WM_APP + 21;
inline constexpr UINT kMessageUiRefresh = WM_APP + 24;
inline constexpr UINT kMessageCommandResult = WM_APP + 25;
inline constexpr UINT kMessageOfflineStart = WM_APP + 26;
inline constexpr UINT kMessageOfflineDone = WM_APP + 27;
inline constexpr UINT kMessageItemLink = WM_APP + 28;
inline constexpr UINT kMessageUserOperations = WM_APP + 29;
inline constexpr UINT kMessageScrollPortrait = WM_APP + 30;
inline constexpr UINT kMessageWheelPortrait = WM_APP + 31;
inline constexpr UINT kMessageImagesReady = WM_APP + 32;
inline constexpr UINT kMessageTargetProcessExited = WM_APP + 33;

consteval bool ControllerMessagesAreUnique() {
    constexpr std::array messages{
        kMessageLog, kMessageAgentStatus, kMessageGameState, kMessageInventory,
        kMessageSearchGridRefresh, kMessageFocusSearch, kMessageUiRefresh,
        kMessageCommandResult, kMessageOfflineStart, kMessageOfflineDone,
        kMessageItemLink, kMessageUserOperations, kMessageScrollPortrait,
        kMessageWheelPortrait, kMessageImagesReady, kMessageTargetProcessExited};
    for (std::size_t i = 0; i < messages.size(); ++i)
        for (std::size_t j = i + 1; j < messages.size(); ++j)
            if (messages[i] == messages[j]) return false;
    return true;
}
static_assert(ControllerMessagesAreUnique(), "Controller message IDs must be unique");
} // namespace isaac_lens::controller::window_messages
