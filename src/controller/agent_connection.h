#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace isaac_lens::controller {

enum class AgentConnectionPhase : std::uint8_t {
    idle = 0,
    pipe_created,
    waiting_for_agent,
    transport_connected,
    hello_verified,
    closing,
    closed,
    failed,
};

[[nodiscard]] const wchar_t* AgentConnectionPhaseLabel(
    AgentConnectionPhase phase) noexcept;

// Owns the transport/session state shared by the UI thread and the pipe
// worker.  Byte-stream parsing lives in agent_pipe_worker; these methods keep
// lifecycle transitions in one place while compatibility references in
// main.cpp preserve existing state consumers.
struct AgentConnectionState {
    std::atomic<HANDLE> pipe{INVALID_HANDLE_VALUE};
    std::atomic<bool> pipe_thread_running{false};
    std::atomic<bool> transport_connected{false};
    // True only after the Hello packet has validated PID and agent version.
    // Code that can write into the game must never use transport_connected.
    std::atomic<bool> pipe_connected{false};
    std::atomic<AgentConnectionPhase> phase{AgentConnectionPhase::idle};
    std::atomic<DWORD> pipe_process_id{0};
    std::atomic<std::uint64_t> next_request_id{1};
    std::atomic<std::uint64_t> active_session_id{0};
    std::atomic<std::uint64_t> next_session_id{1};
    std::atomic<std::uint64_t> last_closed_session_id{0};
    // Controller clock, not timestamps supplied by the peer. Retained after
    // failure so an exported report identifies the last completed stage.
    std::atomic<ULONGLONG> connection_started_milliseconds{0};
    std::atomic<ULONGLONG> last_packet_milliseconds{0};
    std::atomic<ULONGLONG> last_heartbeat_milliseconds{0};
    std::atomic<ULONGLONG> last_snapshot_milliseconds{0};
    std::atomic<std::uint32_t> ui_status{0};

    [[nodiscard]] bool HasPipe() const noexcept;
    [[nodiscard]] bool IsConnectedTo(DWORD process_id) const noexcept;
    [[nodiscard]] bool IsCurrentWorker(HANDLE worker_pipe,
                                       std::uint64_t session_id) const noexcept;

    [[nodiscard]] std::uint64_t BeginSession(HANDLE new_pipe,
                                             DWORD process_id) noexcept;
    void MarkWorkerStarted(std::uint64_t session_id) noexcept;
    void MarkTransportConnected(std::uint64_t session_id) noexcept;
    void MarkHelloVerified(std::uint64_t session_id) noexcept;
    void MarkConnectFailed(std::uint64_t session_id) noexcept;
    void MarkWorkerClosed(std::uint64_t session_id) noexcept;
    [[nodiscard]] std::uint64_t DetachPipe(HANDLE closing_pipe) noexcept;
    void MarkWorkerStopped(std::uint64_t session_id) noexcept;
    void ResetPipe() noexcept;
};

} // namespace isaac_lens::controller
