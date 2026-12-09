#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "agent_connection.h"
#include "agent_pipe_worker.h"
#include "command_types.h"
#include "mutation_service.h"

namespace isaac_lens::controller {

// Owns the controller side of the agent session.  The UI supplies presentation
// callbacks, while this service owns pipe lifetime, request sequencing,
// serialized writes, and pending-mutation registration.
class AgentService final {
public:
    struct Callbacks {
        std::function<void(const std::wstring&)> post_log;
        std::function<void(std::uint32_t, std::uint64_t, ULONGLONG)> post_status;
        std::function<void(std::uint64_t)> post_inactive_inventory;
        std::function<void(const isaac_lens::CommandResultPacket&,
                           const agent_result::Route&)> dispatch_command_result;
        std::function<void(const isaac_lens::GameStatePacket&)>
            game_state_packet_received;
        std::function<void(agent_protocol::SnapshotValidationError)> state_validation_failed;
        std::function<void(const isaac_lens::GameStatePacket&,
                           const agent_state::Decision&, std::uint64_t)> game_state;
        std::function<void(const isaac_lens::ResolverReportPacket&)> resolver_report;
        std::function<void(const isaac_lens::DispatcherReportPacket&)> dispatcher_report;
        std::function<void(const isaac_lens::RuntimeReadReportPacket&)> runtime_read_report;
        std::function<void()> mutation_sent;
    };

    explicit AgentService(MutationService& mutation_state) noexcept;
    ~AgentService() noexcept;

    AgentConnectionState connection;
    std::mutex send_mutex;
    std::atomic<ULONGLONG> last_send_milliseconds{0};
    std::atomic<bool> state_refresh_pending{false};
    std::atomic<std::uint64_t> pending_refresh_request{0};
    std::atomic<ULONGLONG> pending_refresh_started_milliseconds{0};

    [[nodiscard]] bool HasPipe() const noexcept;
    [[nodiscard]] bool IsConnectedTo(DWORD process_id) const noexcept;
    [[nodiscard]] HANDLE PipeHandle() const noexcept;
    [[nodiscard]] bool PipeConnected() const noexcept;
    [[nodiscard]] DWORD PipeProcessId() const noexcept;
    [[nodiscard]] std::uint64_t ActiveSessionId() const noexcept;
    [[nodiscard]] std::uint64_t LastClosedSessionId() const noexcept;
    [[nodiscard]] AgentConnectionPhase ConnectionPhase() const noexcept;
    [[nodiscard]] std::uint64_t NextRequestId() noexcept;
    [[nodiscard]] std::atomic<bool>& StateRefreshPendingFlag() noexcept;
    [[nodiscard]] bool IsStateRefreshPending() const noexcept;
    [[nodiscard]] bool ExpireStateRefresh(
        ULONGLONG now_milliseconds, ULONGLONG timeout_milliseconds,
        std::uint64_t& expired_request_id) noexcept;

    void SetCallbacks(Callbacks callbacks);
    [[nodiscard]] bool PreparePipe(DWORD process_id, std::wstring& error);
    void CloseWorkerPipe(HANDLE pipe, bool post_status);
    // Cancels any pending synchronous ConnectNamedPipe/ReadFile and waits for
    // the worker to finish. Safe to call repeatedly during process/window exit.
    void Stop() noexcept;

    [[nodiscard]] bool SendStateRefreshRequest(DWORD process_id,
                                                bool supported_build,
                                                std::wstring& error);
    [[nodiscard]] bool SendMutationCommand(
        isaac_lens::CommandType type, std::uint32_t player_index,
        int item_id, int value, int slot, int aux, std::uint32_t flags,
        MutationPurpose purpose, std::uint64_t undo_target_request_id,
        DWORD process_id, bool supported_build, std::uint32_t player_count,
        std::wstring& error, std::uint64_t* request_id_out,
        std::uint64_t reserved_request_id = 0);
    [[nodiscard]] bool SendShutdown(std::wstring& error);
    [[nodiscard]] bool SendPlayerSelection(std::uint32_t player_index,
                                           std::uint32_t player_count,
                                           std::wstring& error,
                                           std::uint64_t* request_id_out = nullptr);

private:
    MutationService& mutation_state_;
    Callbacks callbacks_;
    mutable std::mutex lifecycle_mutex_;
    std::thread worker_thread_;
    HANDLE cancel_event_ = nullptr;

    void RunWorker(HANDLE pipe);
    void RequestWorkerCancellation() noexcept;
    bool JoinWorker() noexcept;
    void FinalizeWorkerPipe(HANDLE pipe, std::uint64_t session_id) noexcept;
    void CompleteStateRefresh(std::uint64_t request_id) noexcept;
    void CompleteStateRefreshFromSnapshot(
        ULONGLONG snapshot_milliseconds) noexcept;
    [[nodiscard]] bool WriteCommandPacketLocked(
        HANDLE pipe, const isaac_lens::CommandPacket& command,
        std::wstring& error);
};

} // namespace isaac_lens::controller
