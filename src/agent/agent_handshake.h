#pragma once

#include <Windows.h>
#include "protocol.h"
#include "../shared/runtime_resolver_requirements.h"

namespace isaac_lens::agent_handshake {

inline HelloPacket BuildHello(std::uint32_t process_id) noexcept {
    return {MakeHeader<HelloPacket>(PacketType::hello), process_id,
            kAgentVersion, IMAGE_FILE_MACHINE_I386};
}

inline ResolverReportPacket BuildResolverReport(std::uint32_t flags,
                                                 std::uint32_t image_base,
                                                 std::uint64_t capabilities) noexcept {
    return {MakeHeader<ResolverReportPacket>(PacketType::resolver_report),
            flags, image_base, capabilities};
}

inline DispatcherReportPacket FailedDispatcherReport(DWORD status) noexcept {
    DispatcherReportPacket report{};
    report.header = MakeHeader<DispatcherReportPacket>(PacketType::dispatcher_report);
    report.status = status;
    return report;
}

inline bool HasRequiredDispatcherResolvers(std::uint32_t flags) noexcept {
    // Installing the game-thread dispatcher does not invoke a collectible
    // mutation. Keep a usable player entry point available when optional
    // inventory methods or their marker signatures differ between builds.
    return runtime_resolver::HasSnapshotEntryPoint(flags);
}
} // namespace isaac_lens::agent_handshake
