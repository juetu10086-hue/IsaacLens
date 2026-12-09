#include "agent_service.h"

#include <memory>
#include <thread>
#include <utility>

#include "agent_protocol.h"
#include "agent_result_router.h"
#include "command_messages.h"
#include "command_transport.h"
#include "protocol.h"
#include "win32_utils.h"

namespace isaac_lens::controller {
namespace {

template <typename Function, typename... Args>
void InvokeIf(const Function& function, Args&&... args) {
    if (function) function(std::forward<Args>(args)...);
}

} // namespace

AgentService::AgentService(MutationService& mutation_state) noexcept
    : mutation_state_(mutation_state),
      cancel_event_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}

AgentService::~AgentService() noexcept {
    Stop();
    if (cancel_event_ != nullptr) {
        CloseHandle(cancel_event_);
        cancel_event_ = nullptr;
    }
}

bool AgentService::HasPipe() const noexcept {
    return connection.HasPipe();
}

bool AgentService::IsConnectedTo(DWORD process_id) const noexcept {
    return connection.IsConnectedTo(process_id);
}

HANDLE AgentService::PipeHandle() const noexcept {
    return connection.pipe.load();
}

bool AgentService::PipeConnected() const noexcept {
    return connection.pipe_connected.load();
}

DWORD AgentService::PipeProcessId() const noexcept {
    return connection.pipe_process_id.load();
}

std::uint64_t AgentService::ActiveSessionId() const noexcept {
    return connection.active_session_id.load();
}

std::uint64_t AgentService::LastClosedSessionId() const noexcept {
    return connection.last_closed_session_id.load();
}

AgentConnectionPhase AgentService::ConnectionPhase() const noexcept {
    return connection.phase.load();
}

std::uint64_t AgentService::NextRequestId() noexcept {
    return connection.next_request_id.fetch_add(1);
}

std::atomic<bool>& AgentService::StateRefreshPendingFlag() noexcept {
    return state_refresh_pending;
}

bool AgentService::IsStateRefreshPending() const noexcept {
    return state_refresh_pending.load();
}

bool AgentService::ExpireStateRefresh(
    ULONGLONG now_milliseconds, ULONGLONG timeout_milliseconds,
    std::uint64_t& expired_request_id) noexcept {
    expired_request_id = 0;
    const std::uint64_t request_id = pending_refresh_request.load();
    const ULONGLONG started = pending_refresh_started_milliseconds.load();
    if (request_id == 0 || !state_refresh_pending.load() || started == 0 ||
        now_milliseconds - started < timeout_milliseconds) {
        return false;
    }
    std::uint64_t expected = request_id;
    if (!pending_refresh_request.compare_exchange_strong(expected, 0)) return false;
    pending_refresh_started_milliseconds = 0;
    state_refresh_pending = false;
    expired_request_id = request_id;
    return true;
}

void AgentService::SetCallbacks(Callbacks callbacks) {
    callbacks_ = std::move(callbacks);
}

void AgentService::RequestWorkerCancellation() noexcept {
    if (cancel_event_ != nullptr) SetEvent(cancel_event_);
    std::lock_guard lock(lifecycle_mutex_);
    if (!worker_thread_.joinable() ||
        worker_thread_.get_id() == std::this_thread::get_id()) return;
    const HANDLE worker = worker_thread_.native_handle();
    if (worker != nullptr) {
        static_cast<void>(CancelSynchronousIo(worker));
    }
}

void AgentService::Stop() noexcept {
    {
        // Sends and handle retirement use the same lock. A sender must not
        // retain a raw handle which the worker can close/reuse underneath it.
        std::lock_guard send_lock(send_mutex);
        const HANDLE pipe = connection.pipe.load();
        if (pipe != INVALID_HANDLE_VALUE && pipe != nullptr) {
            static_cast<void>(connection.DetachPipe(pipe));
            static_cast<void>(DisconnectNamedPipe(pipe));
        }
    }
    RequestWorkerCancellation();
    // Never join with send_mutex held: the retiring worker also needs it to
    // close its handle, and a result callback may send the next transaction.
    JoinWorker();
    pending_refresh_request = 0;
    pending_refresh_started_milliseconds = 0;
    state_refresh_pending = false;
}

bool AgentService::PreparePipe(DWORD process_id, std::wstring& error) {
    if (connection.HasPipe() || process_id == 0) {
        error = L"已有管道连接，或尚未选择目标游戏进程";
        return false;
    }
    // A failed worker can clear the public pipe handle before its thread has
    // finished closing the named-pipe instance. Reap it before CreateNamedPipe
    // so the next injection is not rejected with ERROR_PIPE_BUSY.
    JoinWorker();
    if (connection.HasPipe()) {
        error = L"上一轮代理连接仍在清理，请稍后重试";
        return false;
    }
    const std::wstring pipe_name = isaac_lens::PipeNameForProcess(process_id);
    DWORD pipe_mode = PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT;
#ifdef PIPE_REJECT_REMOTE_CLIENTS
    pipe_mode |= PIPE_REJECT_REMOTE_CLIENTS;
#endif
    if (cancel_event_ != nullptr) ResetEvent(cancel_event_);
    HANDLE pipe = CreateNamedPipeW(
        pipe_name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        pipe_mode, 1,
        isaac_lens::kMaxPacketSize, isaac_lens::kMaxPacketSize, 0, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) {
        error = win32::FormatWindowsError(GetLastError());
        return false;
    }
    static_cast<void>(connection.BeginSession(pipe, process_id));
    pending_refresh_request = 0;
    pending_refresh_started_milliseconds = 0;
    state_refresh_pending = false;
    connection.connection_started_milliseconds = GetTickCount64();
    connection.last_packet_milliseconds = 0;
    connection.last_heartbeat_milliseconds = 0;
    connection.last_snapshot_milliseconds = 0;
    connection.ui_status = 1;
    // A new pipe session is the explicit boundary that releases a previous
    // emergency stop and discards every request owned by the closed session.
    mutation_state_.ResetForNewSession();
    try {
        std::lock_guard lock(lifecycle_mutex_);
        worker_thread_ = std::thread([this, pipe] { RunWorker(pipe); });
    } catch (...) {
        static_cast<void>(connection.DetachPipe(pipe));
        CloseHandle(pipe);
        error = L"无法启动代理管道线程";
        return false;
    }
    return true;
}

void AgentService::CloseWorkerPipe(HANDLE pipe, bool post_status) {
    if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr) return;
    std::uint64_t closed_session_id = 0;
    {
        std::lock_guard send_lock(send_mutex);
        // A late failure must never cancel the worker of a newer session.
        if (connection.pipe.load() != pipe) return;
        closed_session_id = connection.DetachPipe(pipe);
        static_cast<void>(DisconnectNamedPipe(pipe));
    }
    RequestWorkerCancellation();
    JoinWorker();
    if (post_status) {
        InvokeIf(callbacks_.post_status, 0u, closed_session_id, 0ull);
        InvokeIf(callbacks_.post_inactive_inventory, closed_session_id);
    }
}

bool AgentService::JoinWorker() noexcept {
    std::thread worker;
    {
        std::lock_guard lock(lifecycle_mutex_);
        if (!worker_thread_.joinable()) return false;
        if (worker_thread_.get_id() == std::this_thread::get_id()) return false;
        worker = std::move(worker_thread_);
    }
    if (worker.joinable()) worker.join();
    return true;
}

void AgentService::FinalizeWorkerPipe(HANDLE pipe, std::uint64_t session_id) noexcept {
    if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr) return;
    std::lock_guard send_lock(send_mutex);
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    connection.MarkWorkerStopped(session_id);
}

bool AgentService::WriteCommandPacketLocked(
    HANDLE pipe, const isaac_lens::CommandPacket& command,
    std::wstring& error) {
    // These operations are already serialized and count-verified by the
    // mutation service and game-thread dispatcher. Do not sleep the UI thread
    // before sending a single click (or the next confirmed batch step).
    return command_transport::WriteCommandPacket(
        pipe, command, last_send_milliseconds, 0, error);
}

bool AgentService::SendStateRefreshRequest(DWORD process_id,
                                            bool supported_build,
                                            std::wstring& error) {
    if (mutation_state_.CommandsStopped()) {
        error = L"命令已被停止；请重新连接代理后再刷新状态";
        return false;
    }
    std::lock_guard send_lock(send_mutex);
    const HANDLE pipe = connection.pipe.load();
    if (pipe == INVALID_HANDLE_VALUE || !connection.pipe_connected.load() ||
        connection.pipe_process_id.load() != process_id || !supported_build) {
        error = L"代理尚未连接";
        return false;
    }
    if (state_refresh_pending.load()) return true;
    const std::uint64_t request_id = connection.next_request_id.fetch_add(1);
    const isaac_lens::CommandPacket command{
        isaac_lens::MakeHeader<isaac_lens::CommandPacket>(isaac_lens::PacketType::command),
        request_id, isaac_lens::CommandType::refresh_state, 0, 0, 0, 0, 0,
        isaac_lens::command_flag_none,
    };
    // Register the request before writing it. The agent may answer on the pipe
    // worker immediately after WriteFile completes; registering afterwards can
    // resurrect an already-cleared pending flag and block every later refresh.
    pending_refresh_request = request_id;
    pending_refresh_started_milliseconds = GetTickCount64();
    state_refresh_pending = true;
    if (!WriteCommandPacketLocked(pipe, command, error)) {
        // The send mutex serializes refresh writes, so this rollback can only
        // clear the request registered immediately above.
        pending_refresh_request = 0;
        pending_refresh_started_milliseconds = 0;
        state_refresh_pending = false;
        return false;
    }
    return true;
}

bool AgentService::SendMutationCommand(
    isaac_lens::CommandType type, std::uint32_t player_index,
    int item_id, int value, int slot, int aux, std::uint32_t flags,
    MutationPurpose purpose, std::uint64_t undo_target_request_id,
    DWORD process_id, bool supported_build, std::uint32_t player_count,
    std::wstring& error, std::uint64_t* request_id_out,
    std::uint64_t reserved_request_id) {
    if (mutation_state_.CommandsStopped()) {
        error = L"命令已被紧急停止；请重新连接代理后再操作";
        return false;
    }
    if (!command_transport::ValidateMutationCommand(type, player_index, flags, error)) {
        return false;
    }
    std::unique_lock send_lock(send_mutex);
    const HANDLE pipe = connection.pipe.load();
    if (pipe == INVALID_HANDLE_VALUE || !connection.pipe_connected.load() ||
        connection.pipe_process_id.load() != process_id || !supported_build) {
        error = L"代理尚未连接";
        return false;
    }
    if (player_count == 0 || player_index >= player_count) {
        error = L"尚未检测到可用的目标玩家";
        return false;
    }
    const std::uint64_t request_id = reserved_request_id != 0
        ? reserved_request_id : connection.next_request_id.fetch_add(1);
    const isaac_lens::CommandPacket command{
        isaac_lens::MakeHeader<isaac_lens::CommandPacket>(isaac_lens::PacketType::command),
        request_id, type, static_cast<std::int32_t>(player_index),
        static_cast<std::int32_t>(item_id), static_cast<std::int32_t>(value),
        static_cast<std::int32_t>(slot), static_cast<std::int32_t>(aux), flags,
    };
    const bool value_transaction_step =
        purpose == MutationPurpose::value_apply ||
        purpose == MutationPurpose::value_rollback ||
        purpose == MutationPurpose::value_undo;
    const PendingMutationState pending{
        true, request_id, connection.active_session_id.load(), type, player_index,
        item_id, value, slot, aux, flags, GetTickCount64(), purpose,
        undo_target_request_id,
    };
    // Register before writing so a fast result sees both sides of the
    // pending value-transaction relationship.
    if (!mutation_state_.RegisterPendingMutation(
            pending, value_transaction_step, error)) return false;
    if (!WriteCommandPacketLocked(pipe, command, error)) {
        mutation_state_.ClearPendingMutation(request_id, value_transaction_step);
        return false;
    }
    if (request_id_out != nullptr) *request_id_out = request_id;
    send_lock.unlock();
    InvokeIf(callbacks_.mutation_sent);
    return true;
}

bool AgentService::SendShutdown(std::wstring& error) {
    std::lock_guard send_lock(send_mutex);
    const HANDLE pipe = connection.pipe.load();
    if (pipe == INVALID_HANDLE_VALUE) {
        error = L"代理尚未连接";
        return false;
    }
    const isaac_lens::CommandPacket command{
        isaac_lens::MakeHeader<isaac_lens::CommandPacket>(isaac_lens::PacketType::command),
        connection.next_request_id.fetch_add(1), isaac_lens::CommandType::shutdown,
        0, 0, 0, 0, 0, isaac_lens::command_flag_none,
    };
    if (!win32::WriteExact(pipe, &command, static_cast<DWORD>(sizeof(command)))) {
        error = win32::FormatWindowsError(GetLastError());
        return false;
    }
    last_send_milliseconds = GetTickCount64();
    return true;
}

bool AgentService::SendPlayerSelection(std::uint32_t player_index,
                                       std::uint32_t player_count,
                                       std::wstring& error,
                                       std::uint64_t* request_id_out) {
    if (request_id_out != nullptr) *request_id_out = 0;
    std::lock_guard send_lock(send_mutex);
    const HANDLE pipe = connection.pipe.load();
    if (pipe == INVALID_HANDLE_VALUE || !connection.pipe_connected.load()) {
        error = L"代理尚未完成身份确认";
        return false;
    }
    if (mutation_state_.IsBusy()) {
        error = L"已有修改事务正在等待游戏回读，请完成后再切换玩家";
        return false;
    }
    if (player_count == 0 || player_index >= player_count ||
        player_index >= isaac_lens::kMaxPlayers) {
        error = L"当前没有可用的目标玩家";
        return false;
    }
    const isaac_lens::CommandPacket command{
        isaac_lens::MakeHeader<isaac_lens::CommandPacket>(isaac_lens::PacketType::command),
        connection.next_request_id.fetch_add(1), isaac_lens::CommandType::select_player,
        static_cast<std::int32_t>(player_index), 0, 0, 0, 0,
        isaac_lens::command_flag_none,
    };
    if (!win32::WriteExact(pipe, &command, static_cast<DWORD>(sizeof(command)))) {
        error = win32::FormatWindowsError(GetLastError());
        return false;
    }
    if (request_id_out != nullptr) *request_id_out = command.request_id;
    return true;
}

void AgentService::RunWorker(HANDLE pipe) {
    const DWORD expected_process_id = connection.pipe_process_id.load();
    const std::uint64_t worker_session_id = connection.active_session_id.load();
    agent_pipe::Callbacks callbacks;
    callbacks.thread_started = [this, worker_session_id] {
        connection.MarkWorkerStarted(worker_session_id);
    };
    callbacks.post_log = [this](const std::wstring& message) {
        InvokeIf(callbacks_.post_log, message);
    };
    callbacks.post_status = [this](std::uint32_t status, std::uint64_t session_id,
                                   ULONGLONG heartbeat_milliseconds) {
        if (connection.active_session_id.load() == session_id ||
            (status == 0 && connection.active_session_id.load() == 0 &&
             connection.last_closed_session_id.load() == session_id)) {
            connection.ui_status = status;
        }
        InvokeIf(callbacks_.post_status, status, session_id, heartbeat_milliseconds);
    };
    callbacks.post_inactive_inventory = [this](std::uint64_t session_id) {
        InvokeIf(callbacks_.post_inactive_inventory, session_id);
    };
    callbacks.connect_failed = [this](std::uint64_t session_id) {
        std::lock_guard send_lock(send_mutex);
        if (connection.active_session_id.load() == session_id) {
            pending_refresh_request = 0;
            pending_refresh_started_milliseconds = 0;
            state_refresh_pending = false;
        }
        connection.MarkConnectFailed(session_id);
    };
    callbacks.transport_connected = [this](std::uint64_t session_id) {
        connection.MarkTransportConnected(session_id);
    };
    callbacks.hello_verified = [this](std::uint64_t session_id) {
        connection.MarkHelloVerified(session_id);
    };
    callbacks.closed = [this](std::uint64_t session_id) {
        std::lock_guard send_lock(send_mutex);
        if (connection.active_session_id.load() == session_id) {
            pending_refresh_request = 0;
            pending_refresh_started_milliseconds = 0;
            state_refresh_pending = false;
        }
        connection.MarkWorkerClosed(session_id);
    };
    callbacks.session_is_current = [this, pipe, worker_session_id] {
        return connection.IsCurrentWorker(pipe, worker_session_id);
    };
    callbacks.packet_received = [this, worker_session_id] {
        if (connection.active_session_id.load() == worker_session_id)
            connection.last_packet_milliseconds = GetTickCount64();
    };
    callbacks.heartbeat_received = [this, worker_session_id] {
        if (connection.active_session_id.load() == worker_session_id)
            connection.last_heartbeat_milliseconds = GetTickCount64();
    };
    callbacks.valid_snapshot_received = [this, worker_session_id] {
        if (connection.active_session_id.load() == worker_session_id)
            connection.last_snapshot_milliseconds = GetTickCount64();
    };
    callbacks.route_command_result = [this](const isaac_lens::CommandResultPacket& packet) {
        return mutation_state_.PeekCommandResult(
            packet, connection.active_session_id.load());
    };
    callbacks.dispatch_command_result = [this](
        const isaac_lens::CommandResultPacket& packet,
        const agent_result::Route& route) {
        if (route.clears_state_refresh)
            CompleteStateRefresh(packet.request_id);
        InvokeIf(callbacks_.dispatch_command_result, packet, route);
    };
    callbacks.game_state_packet_received = [this](
        const isaac_lens::GameStatePacket& packet) {
        CompleteStateRefreshFromSnapshot(packet.monotonic_milliseconds);
        InvokeIf(callbacks_.game_state_packet_received, packet);
    };
    callbacks.state_validation_failed = [this](agent_protocol::SnapshotValidationError error) {
        InvokeIf(callbacks_.state_validation_failed, error);
    };
    callbacks.game_state = [this](const isaac_lens::GameStatePacket& packet,
                                  const agent_state::Decision& decision,
                                  std::uint64_t session_id) {
        InvokeIf(callbacks_.game_state, packet, decision, session_id);
    };
    callbacks.resolver_report = [this](const isaac_lens::ResolverReportPacket& packet) {
        InvokeIf(callbacks_.resolver_report, packet);
    };
    callbacks.dispatcher_report = [this](const isaac_lens::DispatcherReportPacket& packet) {
        InvokeIf(callbacks_.dispatcher_report, packet);
    };
    callbacks.runtime_read_report = [this](const isaac_lens::RuntimeReadReportPacket& packet) {
        InvokeIf(callbacks_.runtime_read_report, packet);
    };
    callbacks.cancel_event = cancel_event_;
    agent_pipe::Run(pipe, expected_process_id, worker_session_id, std::move(callbacks));
    FinalizeWorkerPipe(pipe, worker_session_id);
}

void AgentService::CompleteStateRefresh(std::uint64_t request_id) noexcept {
    if (request_id == 0) return;
    std::uint64_t expected = request_id;
    if (!pending_refresh_request.compare_exchange_strong(expected, 0)) return;
    pending_refresh_started_milliseconds = 0;
    state_refresh_pending = false;
}

void AgentService::CompleteStateRefreshFromSnapshot(
    ULONGLONG snapshot_milliseconds) noexcept {
    const std::uint64_t request_id = pending_refresh_request.load();
    const ULONGLONG started = pending_refresh_started_milliseconds.load();
    if (request_id == 0 || started == 0 || snapshot_milliseconds < started) return;
    CompleteStateRefresh(request_id);
}

} // namespace isaac_lens::controller
