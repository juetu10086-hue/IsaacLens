#pragma once

#include <Windows.h>
#include <cstdint>
#include "protocol.h"

namespace isaac_lens::agent_runtime {

// Shared ownership boundary for the resolver/state-capture phase. The actual
// ABI function-pointer definitions remain in dllmain until the implementation
// move is complete; this context deliberately contains only protocol-visible
// lifetime state and never owns a game pointer.
struct SessionContext {
    std::uint32_t process_id = 0;
    std::uint32_t resolver_flags = 0;
    std::uint64_t mutation_capabilities = mutation_capability_none;
    std::uint64_t session_generation = 0;
    bool hello_sent = false;
    bool resolver_report_sent = false;
    bool dispatcher_ready = false;
    bool closing = false;
};

struct StateCaptureContext {
    std::uint64_t session_generation = 0;
    std::uint64_t snapshot_sequence = 0;
    bool active = false;
    bool initialized = false;
    GameStatePacket latest{};
};

inline void BeginSession(SessionContext& context, std::uint32_t process_id,
                         std::uint64_t generation) noexcept {
    context = {};
    context.process_id = process_id;
    context.session_generation = generation;
}

inline void MarkClosing(SessionContext& context) noexcept {
    context.closing = true;
    context.dispatcher_ready = false;
}

} // namespace isaac_lens::agent_runtime
