#include "agent_pipe_worker.h"

#include <algorithm>
#include <vector>

#include "runtime_resolver_requirements.h"
#include "win32_utils.h"

namespace isaac_lens::controller::agent_pipe {
namespace {

void PostLog(const Callbacks& callbacks, const std::wstring& message) {
    if (callbacks.post_log) callbacks.post_log(message);
}

void PostStatus(const Callbacks& callbacks, std::uint32_t status,
                std::uint64_t session_id = 0,
                ULONGLONG heartbeat_milliseconds = 0) {
    if (callbacks.post_status) {
        callbacks.post_status(status, session_id, heartbeat_milliseconds);
    }
}

void PostInactiveInventory(const Callbacks& callbacks, std::uint64_t session_id = 0) {
    if (callbacks.post_inactive_inventory) callbacks.post_inactive_inventory(session_id);
}

bool IsCurrentSession(const Callbacks& callbacks) {
    return !callbacks.session_is_current || callbacks.session_is_current();
}

constexpr ULONGLONG kConnectTimeout = 20000;
constexpr ULONGLONG kHelloTimeout = 10000;
constexpr ULONGLONG kFirstSnapshotTimeout = 30000;
constexpr ULONGLONG kSilenceTimeout = 10000;
constexpr ULONGLONG kPayloadTimeout = 5000;

enum class ReadResult { complete, cancelled, timed_out, failed };

struct ScopedEvent {
    HANDLE value = nullptr;
    ScopedEvent() noexcept : value(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~ScopedEvent() { if (value != nullptr) CloseHandle(value); }
    ScopedEvent(const ScopedEvent&) = delete;
    ScopedEvent& operator=(const ScopedEvent&) = delete;
};

ReadResult ReadUntil(HANDLE pipe, HANDLE io_event, void* buffer, DWORD bytes,
                     ULONGLONG deadline, const Callbacks& callbacks,
                     DWORD& error) {
    auto* destination = static_cast<std::uint8_t*>(buffer);
    while (bytes != 0) {
        if (!IsCurrentSession(callbacks)) return ReadResult::cancelled;
        const ULONGLONG now = GetTickCount64();
        if (now >= deadline) return ReadResult::timed_out;
        ResetEvent(io_event);
        OVERLAPPED ov{};
        ov.hEvent = io_event;
        DWORD read = 0;
        if (!ReadFile(pipe, destination, bytes, &read, &ov)) {
            const DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                error = err;
                return ReadResult::failed;
            }
            HANDLE waits[2] = {io_event, callbacks.cancel_event};
            const DWORD wait_count = callbacks.cancel_event != nullptr ? 2u : 1u;
            const DWORD wait_ms = static_cast<DWORD>(
                (std::min)(deadline - now, static_cast<ULONGLONG>(0x7FFFFFFFull)));
            const DWORD wait = WaitForMultipleObjects(wait_count, waits, FALSE, wait_ms);
            if (wait == WAIT_OBJECT_0) {
                if (!GetOverlappedResult(pipe, &ov, &read, FALSE) || read == 0) {
                    error = GetLastError();
                    return ReadResult::failed;
                }
            } else {
                CancelIoEx(pipe, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(pipe, &ov, &dummy, TRUE);
                if (wait == WAIT_OBJECT_0 + 1 || !IsCurrentSession(callbacks)) {
                    return ReadResult::cancelled;
                }
                if (wait == WAIT_TIMEOUT) {
                    return ReadResult::timed_out;
                }
                error = GetLastError();
                return ReadResult::failed;
            }
        } else if (read == 0) {
            error = ERROR_BROKEN_PIPE;
            return ReadResult::failed;
        }
        destination += read;
        bytes -= read;
    }
    return ReadResult::complete;
}

bool ConnectUntil(HANDLE pipe, HANDLE io_event, DWORD expected_process_id,
                  const Callbacks& callbacks, DWORD& error) {
    if (!IsCurrentSession(callbacks)) {
        error = ERROR_OPERATION_ABORTED;
        return false;
    }
    ResetEvent(io_event);
    OVERLAPPED ov{};
    ov.hEvent = io_event;
    const BOOL connected = ConnectNamedPipe(pipe, &ov);
    if (!connected) {
        const DWORD err = GetLastError();
        if (err == ERROR_IO_PENDING) {
            HANDLE waits[2] = {io_event, callbacks.cancel_event};
            const DWORD wait_count = callbacks.cancel_event != nullptr ? 2u : 1u;
            const DWORD wait = WaitForMultipleObjects(
                wait_count, waits, FALSE, static_cast<DWORD>(kConnectTimeout));
            if (wait != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(pipe, &ov, &dummy, TRUE);
                error = (wait == WAIT_TIMEOUT) ? ERROR_TIMEOUT : ERROR_OPERATION_ABORTED;
                return false;
            }
            DWORD transferred = 0;
            if (!GetOverlappedResult(pipe, &ov, &transferred, FALSE)) {
                error = GetLastError();
                return false;
            }
        } else if (err != ERROR_PIPE_CONNECTED) {
            error = err;
            return false;
        }
    }
    if (!IsCurrentSession(callbacks)) {
        error = ERROR_OPERATION_ABORTED;
        return false;
    }
    ULONG client_process_id = 0;
    if (!GetNamedPipeClientProcessId(pipe, &client_process_id)) {
        error = GetLastError();
        return false;
    }
    if (client_process_id != expected_process_id) {
        error = ERROR_ACCESS_DENIED;
        return false;
    }
    error = ERROR_SUCCESS;
    return true;
}

} // namespace

void Run(HANDLE pipe, DWORD expected_process_id, std::uint64_t worker_session_id,
         Callbacks callbacks) {
    if (callbacks.thread_started) callbacks.thread_started();

    PostStatus(callbacks, 1, worker_session_id);
    ScopedEvent io_event;
    DWORD read_error = ERROR_SUCCESS;
    if (io_event.value == nullptr) {
        read_error = GetLastError();
    }
    if (io_event.value == nullptr ||
        !ConnectUntil(pipe, io_event.value, expected_process_id, callbacks, read_error)) {
        if (IsCurrentSession(callbacks)) {
            PostLog(callbacks, read_error == ERROR_TIMEOUT
                ? L"代理接入超时（20 秒）：已释放本次连接，可重新连接。"
                : L"连接失败：无法建立本地通信管道。" +
                    win32::FormatWindowsError(read_error));
        }
        if (callbacks.connect_failed) callbacks.connect_failed(worker_session_id);
        PostStatus(callbacks, 0, worker_session_id);
        PostInactiveInventory(callbacks, worker_session_id);
        return;
    }

    if (callbacks.transport_connected)
        callbacks.transport_connected(worker_session_id);
    PostLog(callbacks, L"连接成功：游戏代理已接入本地管道。");
    PostStatus(callbacks, 1, worker_session_id);

    bool invalid_state_logged = false;
    bool hello_verified = false;
    bool resolver_received = false;
    bool resolver_core_ready = false;
    bool dispatcher_received = false;
    bool dispatcher_ready = false;
    bool have_first_snapshot = false;
    bool snapshot_active = false;
    bool read_report_received = false;
    isaac_lens::RuntimeReadReportPacket read_report{};
    std::uint32_t current_status = 1;
    const ULONGLONG hello_deadline = GetTickCount64() + kHelloTimeout;
    ULONGLONG first_snapshot_deadline = 0;
    ULONGLONG last_packet = GetTickCount64();
    ReadResult read_result = ReadResult::complete;
    bool partial_packet_timeout = false;
    agent_state::Tracker state_tracker;

    const auto publish = [&](std::uint32_t status) {
        if (status == current_status) return;
        current_status = status;
        PostStatus(callbacks, status, worker_session_id);
    };
    const auto refresh_status = [&] {
        if (!resolver_received) { publish(3); return; }
        if (!resolver_core_ready || (dispatcher_received && !dispatcher_ready)) {
            publish(4);
            return;
        }
        if (read_report_received && read_report.status != ERROR_SUCCESS) {
            publish(read_report.status == ERROR_NOT_SUPPORTED ? 4 : 7);
            return;
        }
        if (invalid_state_logged) { publish(7); return; }
        if (have_first_snapshot) { publish(snapshot_active ? 5 : 6); return; }
        publish(3);
    };

    while (true) {
        if (!IsCurrentSession(callbacks)) break;

        // The initial deadline is fixed when Hello arrives; a healthy heartbeat
        // must not keep a failed resolver waiting forever. A valid menu snapshot
        // satisfies it, so users can connect before starting a run.
        const ULONGLONG read_deadline = !hello_verified ? hello_deadline :
            !have_first_snapshot ? first_snapshot_deadline : last_packet + kSilenceTimeout;
        if (GetTickCount64() >= read_deadline) {
            read_result = ReadResult::timed_out;
            break;
        }

        isaac_lens::PacketHeader header{};
        read_result = ReadUntil(pipe, io_event.value, &header, sizeof(header), read_deadline,
                                callbacks, read_error);
        if (read_result != ReadResult::complete) break;
        if (!isaac_lens::IsValidHeader(header)) {
            PostLog(callbacks, L"连接已拒绝：代理数据包协议或长度不正确。请使用同一发布包的 EXE 和 DLL。");
            break;
        }
        const ULONGLONG payload_deadline = (std::min)(
            read_deadline, GetTickCount64() + kPayloadTimeout);
        const auto read_payload = [&](auto& packet) {
            read_result = ReadUntil(pipe, io_event.value,
                reinterpret_cast<std::uint8_t*>(&packet) + sizeof(packet.header),
                static_cast<DWORD>(sizeof(packet) - sizeof(packet.header)),
                payload_deadline, callbacks, read_error);
            if (read_result != ReadResult::complete) {
                partial_packet_timeout = read_result == ReadResult::timed_out &&
                    payload_deadline < read_deadline;
                return false;
            }
            last_packet = GetTickCount64();
            if (callbacks.packet_received) callbacks.packet_received();
            return true;
        };

        // No resolver/state/result packet is trusted until PID and agent
        // version have been authenticated by the Hello packet. This prevents
        // a newly-created pipe from becoming writable during the small window
        // between ConnectNamedPipe and handshake validation.
        if (!hello_verified && header.packet_type != isaac_lens::PacketType::hello) {
            PostLog(callbacks, L"握手已拒绝：代理在身份确认前发送了业务数据。");
            break;
        }
        if (header.packet_type == isaac_lens::PacketType::hello &&
            header.packet_size != sizeof(isaac_lens::HelloPacket)) {
            PostLog(callbacks, L"握手已拒绝：代理身份包长度不正确。");
            break;
        }

        if (header.packet_type == isaac_lens::PacketType::hello &&
            header.packet_size == sizeof(isaac_lens::HelloPacket)) {
            isaac_lens::HelloPacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (hello_verified) {
                PostLog(callbacks, L"握手已拒绝：同一连接重复发送代理身份包。");
                break;
            }
            if (expected_process_id == 0 || packet.process_id != expected_process_id) {
                PostLog(callbacks, L"握手已拒绝：代理进程与创建管道时锁定的游戏 PID 不一致。");
                break;
            }
            if (packet.agent_version != isaac_lens::kAgentVersion) {
                PostLog(callbacks, L"握手已拒绝：游戏中仍载有旧代理（收到版本 " +
                    std::to_wstring(packet.agent_version) + L"，需要版本 " +
                    std::to_wstring(isaac_lens::kAgentVersion) +
                    L"）；请完全退出游戏后重新启动。");
                break;
            }
            hello_verified = true;
            first_snapshot_deadline = GetTickCount64() + kFirstSnapshotTimeout;
            if (callbacks.hello_verified)
                callbacks.hello_verified(worker_session_id);
            PostLog(callbacks, L"握手完成：已确认游戏进程 PID " +
                std::to_wstring(packet.process_id) + L"，代理版本 " +
                std::to_wstring(packet.agent_version) + L"。");
            publish(2);
            publish(3);
        } else if (header.packet_type == isaac_lens::PacketType::heartbeat &&
                   header.packet_size == sizeof(isaac_lens::HeartbeatPacket)) {
            isaac_lens::HeartbeatPacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (!IsCurrentSession(callbacks)) break;
            if (packet.process_id != expected_process_id) {
                PostLog(callbacks, L"连接已关闭：心跳进程 PID 与当前游戏会话不一致。");
                break;
            }
            if (callbacks.heartbeat_received) callbacks.heartbeat_received();
            PostStatus(callbacks, current_status, worker_session_id,
                       packet.monotonic_milliseconds);
        } else if (header.packet_type == isaac_lens::PacketType::command_result &&
                   header.packet_size == sizeof(isaac_lens::CommandResultPacket)) {
            isaac_lens::CommandResultPacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (!IsCurrentSession(callbacks)) break;
            agent_result::Route route;
            if (callbacks.route_command_result) {
                route = callbacks.route_command_result(packet);
            }
            if (callbacks.dispatch_command_result) {
                callbacks.dispatch_command_result(packet, route);
            }
        } else if (header.packet_type == isaac_lens::PacketType::resolver_report &&
                   header.packet_size == sizeof(isaac_lens::ResolverReportPacket)) {
            isaac_lens::ResolverReportPacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (!IsCurrentSession(callbacks)) break;
            resolver_received = true;
            resolver_core_ready = isaac_lens::runtime_resolver::HasSnapshotEntryPoint(
                packet.resolved_flags);
            if (callbacks.resolver_report) callbacks.resolver_report(packet);
            refresh_status();
        } else if (header.packet_type == isaac_lens::PacketType::game_state &&
                   header.packet_size == sizeof(isaac_lens::GameStatePacket)) {
            isaac_lens::GameStatePacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (!IsCurrentSession(callbacks)) break;
            const bool usable_player_read = read_report_received &&
                (read_report.status == ERROR_SUCCESS ||
                 (read_report.status == ERROR_PARTIAL_COPY &&
                  (read_report.available_groups & isaac_lens::runtime_read_players) != 0 &&
                  (read_report.failed_groups & isaac_lens::runtime_read_players) == 0));
            if (!resolver_core_ready || !dispatcher_ready || !usable_player_read) {
                // Do not let a failed/empty capture become the tracker's new
                // visible baseline and hide the first successful recovery.
                refresh_status();
                continue;
            }
            const auto decision = state_tracker.Evaluate(packet);
            if (decision.stale) continue;
            if (decision.validation_error != agent_protocol::SnapshotValidationError::none) {
                if (!invalid_state_logged) {
                    if (callbacks.state_validation_failed) {
                        callbacks.state_validation_failed(decision.validation_error);
                    }
                    invalid_state_logged = true;
                }
                publish(7);
                continue;
            }
            invalid_state_logged = false;
            // A stale, malformed or failed read must not acknowledge a pending
            // refresh. Only a validated, usable snapshot can release its gate.
            if (callbacks.game_state_packet_received)
                callbacks.game_state_packet_received(packet);
            have_first_snapshot = true;
            snapshot_active = packet.game_active != 0;
            if (callbacks.valid_snapshot_received) callbacks.valid_snapshot_received();
            refresh_status();
            if (callbacks.game_state) {
                callbacks.game_state(packet, decision, worker_session_id);
            }
        } else if (header.packet_type == isaac_lens::PacketType::dispatcher_report &&
                   header.packet_size == sizeof(isaac_lens::DispatcherReportPacket)) {
            isaac_lens::DispatcherReportPacket packet{};
            packet.header = header;
            if (!read_payload(packet)) break;
            if (!IsCurrentSession(callbacks)) break;
            dispatcher_received = true;
            dispatcher_ready = packet.installed != 0 && packet.status == ERROR_SUCCESS &&
                packet.window_thread_id == packet.dispatch_thread_id;
            if (callbacks.dispatcher_report) callbacks.dispatcher_report(packet);
            refresh_status();
        } else if (header.packet_type == isaac_lens::PacketType::runtime_read_report &&
                   header.packet_size == sizeof(isaac_lens::RuntimeReadReportPacket)) {
            read_report = {};
            read_report.header = header;
            if (!read_payload(read_report)) break;
            if (!IsCurrentSession(callbacks)) break;
            read_report_received = true;
            if (callbacks.runtime_read_report) callbacks.runtime_read_report(read_report);
            refresh_status();
        } else {
            const DWORD remaining = header.packet_size - sizeof(header);
            std::vector<std::uint8_t> discard(remaining);
            read_result = ReadUntil(pipe, io_event.value, discard.data(), remaining, payload_deadline,
                                    callbacks, read_error);
            partial_packet_timeout = read_result == ReadResult::timed_out &&
                payload_deadline < read_deadline;
            if (read_result != ReadResult::complete) break;
            last_packet = GetTickCount64();
            if (callbacks.packet_received) callbacks.packet_received();
        }
    }

    if (IsCurrentSession(callbacks) && read_result == ReadResult::timed_out) {
        publish(7);
        PostLog(callbacks, partial_packet_timeout
            ? L"代理数据包读取超时（5 秒）：包头之后未收到完整内容，已释放连接，可重新连接。"
            : !hello_verified
            ? L"代理握手超时（10 秒）：代理未发送完整身份包，已释放连接，可重新连接。"
            : !have_first_snapshot
            ? L"状态读取超时：握手后 30 秒仍无有效快照；心跳不代表玩家接口可用，已释放连接。"
            : L"代理通信超时：10 秒未收到完整数据包，已释放连接，可重新连接。");
    } else if (IsCurrentSession(callbacks) && read_result == ReadResult::failed &&
               read_error != ERROR_BROKEN_PIPE && read_error != ERROR_PIPE_NOT_CONNECTED) {
        PostLog(callbacks, L"代理读取失败：" + win32::FormatWindowsError(read_error));
    }
    if (callbacks.closed) callbacks.closed(worker_session_id);
    PostStatus(callbacks, 0, worker_session_id);
    PostInactiveInventory(callbacks, worker_session_id);
    PostLog(callbacks, L"代理通信已断开；已清理本次连接。若代理仍驻留，请完全退出游戏后重新启动。");
}

} // namespace isaac_lens::controller::agent_pipe
