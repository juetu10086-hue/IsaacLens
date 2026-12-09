#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <string>

#include "protocol.h"

namespace isaac_lens::controller::command_transport {

bool WriteCommandPacket(HANDLE pipe,
                        const isaac_lens::CommandPacket& command,
                        std::atomic<ULONGLONG>& last_send_milliseconds,
                        ULONGLONG minimum_interval_milliseconds,
                        std::wstring& error);

bool ValidateMutationCommand(isaac_lens::CommandType type,
                             std::uint32_t player_index,
                             std::uint32_t flags,
                             std::wstring& error);

} // namespace isaac_lens::controller::command_transport
