#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <string>

#include "agent_result_router.h"
#include "agent_state_adapter.h"
#include "protocol.h"

namespace isaac_lens::controller::agent_pipe {

// The worker owns byte-stream reads and packet boundaries.  All controller
// state changes are callback-driven so this module cannot accidentally touch
// UI globals or reorder the existing side effects. The caller retains
// ownership of the pipe handle and closes it after Run returns.
struct Callbacks {
    std::function<void()> thread_started;
    std::function<void(const std::wstring&)> post_log;
    std::function<void(std::uint32_t, std::uint64_t, ULONGLONG)> post_status;
    std::function<void(std::uint64_t)> post_inactive_inventory;

    std::function<void(std::uint64_t)> connect_failed;
    std::function<void(std::uint64_t)> transport_connected;
    std::function<void(std::uint64_t)> hello_verified;
    std::function<void(std::uint64_t)> closed;
    std::function<bool()> session_is_current;
    std::function<void()> packet_received;
    std::function<void()> heartbeat_received;
    std::function<void()> valid_snapshot_received;

    std::function<agent_result::Route(const isaac_lens::CommandResultPacket&)> route_command_result;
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
    HANDLE cancel_event = nullptr;
};

void Run(HANDLE pipe, DWORD expected_process_id, std::uint64_t worker_session_id,
         Callbacks callbacks);

} // namespace isaac_lens::controller::agent_pipe
