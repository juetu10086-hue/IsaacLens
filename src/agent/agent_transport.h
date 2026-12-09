#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>

#include "protocol.h"

namespace isaac_lens::agent_transport {

inline HANDLE ConnectToController(std::uint32_t process_id) noexcept {
    const std::wstring pipe_name = isaac_lens::PipeNameForProcess(process_id);
    for (int attempt = 0; attempt < 100; ++attempt) {
        HANDLE pipe = CreateFileW(pipe_name.c_str(), GENERIC_READ | GENERIC_WRITE,
            0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) return pipe;
        WaitNamedPipeW(pipe_name.c_str(), 100);
        Sleep(50);
    }
    return INVALID_HANDLE_VALUE;
}

inline bool ReadExact(HANDLE pipe, void* buffer, DWORD bytes) noexcept {
    if (pipe == nullptr || pipe == INVALID_HANDLE_VALUE || buffer == nullptr) return false;
    auto* target = static_cast<std::uint8_t*>(buffer);
    DWORD remaining = bytes;
    while (remaining != 0) {
        DWORD read = 0;
        if (!ReadFile(pipe, target, remaining, &read, nullptr) || read == 0) return false;
        target += read;
        remaining -= read;
    }
    return true;
}

template <typename Packet>
bool WritePacket(HANDLE pipe, const Packet& packet) noexcept {
    if (pipe == nullptr || pipe == INVALID_HANDLE_VALUE) return false;
    const auto* source = reinterpret_cast<const std::uint8_t*>(&packet);
    DWORD remaining = static_cast<DWORD>(sizeof(packet));
    while (remaining != 0) {
        DWORD written = 0;
        if (!WriteFile(pipe, source, remaining, &written, nullptr) || written == 0) return false;
        source += written;
        remaining -= written;
    }
    return true;
}

inline bool TryReadCommand(HANDLE pipe, isaac_lens::CommandPacket& command) noexcept {
    DWORD available = 0;
    if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr) ||
        available < sizeof(command)) {
        return false;
    }
    if (!ReadExact(pipe, &command, static_cast<DWORD>(sizeof(command)))) return false;
    return isaac_lens::IsValidHeader(command.header) &&
        command.header.packet_type == isaac_lens::PacketType::command &&
        command.header.packet_size == sizeof(command);
}

} // namespace isaac_lens::agent_transport
