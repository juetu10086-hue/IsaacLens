#include "agent_connection.h"

namespace isaac_lens::controller {

const wchar_t* AgentConnectionPhaseLabel(AgentConnectionPhase phase) noexcept {
    switch (phase) {
    case AgentConnectionPhase::idle: return L"空闲";
    case AgentConnectionPhase::pipe_created: return L"管道已创建";
    case AgentConnectionPhase::waiting_for_agent: return L"等待游戏代理";
    case AgentConnectionPhase::transport_connected: return L"正在校验代理握手";
    case AgentConnectionPhase::hello_verified: return L"代理握手已确认";
    case AgentConnectionPhase::closing: return L"正在断开";
    case AgentConnectionPhase::closed: return L"已断开";
    case AgentConnectionPhase::failed: return L"连接失败";
    }
    return L"未知";
}

bool AgentConnectionState::HasPipe() const noexcept {
    return pipe.load() != INVALID_HANDLE_VALUE;
}

bool AgentConnectionState::IsConnectedTo(DWORD process_id) const noexcept {
    return pipe_connected.load() && pipe.load() != INVALID_HANDLE_VALUE &&
        pipe_process_id.load() == process_id;
}

bool AgentConnectionState::IsCurrentWorker(HANDLE worker_pipe,
                                           std::uint64_t session_id) const noexcept {
    return pipe.load() == worker_pipe && active_session_id.load() == session_id;
}

std::uint64_t AgentConnectionState::BeginSession(HANDLE new_pipe,
                                                 DWORD process_id) noexcept {
    const std::uint64_t session_id = next_session_id.fetch_add(1);
    active_session_id = session_id;
    pipe_process_id = process_id;
    transport_connected = false;
    pipe_connected = false;
    phase = AgentConnectionPhase::pipe_created;
    pipe = new_pipe;
    return session_id;
}

void AgentConnectionState::MarkWorkerStarted(std::uint64_t session_id) noexcept {
    if (active_session_id.load() != session_id) return;
    pipe_thread_running = true;
    phase = AgentConnectionPhase::waiting_for_agent;
}

void AgentConnectionState::MarkTransportConnected(
    std::uint64_t session_id) noexcept {
    if (active_session_id.load() != session_id) return;
    transport_connected = true;
    phase = AgentConnectionPhase::transport_connected;
}

void AgentConnectionState::MarkHelloVerified(
    std::uint64_t session_id) noexcept {
    if (active_session_id.load() != session_id) return;
    pipe_connected = true;
    phase = AgentConnectionPhase::hello_verified;
}

void AgentConnectionState::MarkConnectFailed(std::uint64_t session_id) noexcept {
    if (active_session_id.load() != session_id) return;
    // Publish the failed session as closed before releasing the pipe. This
    // lets queued UI messages identify the terminal session without leaving a
    // non-zero active_session_id that could be mistaken for a live worker.
    pipe = INVALID_HANDLE_VALUE;
    transport_connected = false;
    pipe_connected = false;
    pipe_process_id = 0;
    last_closed_session_id = session_id;
    active_session_id = 0;
    pipe_thread_running = false;
    phase = AgentConnectionPhase::failed;
}

void AgentConnectionState::MarkWorkerClosed(std::uint64_t session_id) noexcept {
    if (active_session_id.load() != session_id) return;
    pipe = INVALID_HANDLE_VALUE;
    transport_connected = false;
    pipe_connected = false;
    pipe_process_id = 0;
    last_closed_session_id = session_id;
    active_session_id = 0;
    pipe_thread_running = false;
    phase = AgentConnectionPhase::closed;
}

std::uint64_t AgentConnectionState::DetachPipe(HANDLE closing_pipe) noexcept {
    if (pipe.load() == closing_pipe) {
        phase = AgentConnectionPhase::closing;
        pipe = INVALID_HANDLE_VALUE;
        transport_connected = false;
        pipe_connected = false;
        pipe_process_id = 0;
        last_closed_session_id = active_session_id.load();
        active_session_id = 0;
    }
    return last_closed_session_id.load();
}

void AgentConnectionState::MarkWorkerStopped(std::uint64_t session_id) noexcept {
    // A cancelled worker may finish after a new session has already started.
    // Never clear the running bit of that newer session.
    if (active_session_id.load() == session_id || active_session_id.load() == 0) {
        pipe_thread_running = false;
        if (active_session_id.load() == 0 &&
            last_closed_session_id.load() == session_id &&
            phase.load() == AgentConnectionPhase::closing) {
            phase = AgentConnectionPhase::closed;
        }
    }
}

void AgentConnectionState::ResetPipe() noexcept {
    pipe = INVALID_HANDLE_VALUE;
    transport_connected = false;
    pipe_connected = false;
    pipe_process_id = 0;
    active_session_id = 0;
    phase = AgentConnectionPhase::idle;
}

} // namespace isaac_lens::controller
