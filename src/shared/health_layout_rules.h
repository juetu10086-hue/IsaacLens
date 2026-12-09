#pragma once
#include "protocol.h"

namespace isaac_lens::health_layout {
inline constexpr bool Handles(CommandType command, int kind) {
    return command == CommandType::set_health &&
        (kind == mutation_health_layout || kind == mutation_red_rotten_layout);
}
inline constexpr int Bits(std::uint32_t mask) {
    int n = 0;
    while (mask) { mask &= mask - 1; ++n; }
    return n;
}
inline constexpr std::uint32_t Mask(int slots) {
    return slots == 32 ? 0xffffffffu : slots == 0 ? 0u : (1u << slots) - 1u;
}
inline constexpr bool NonRedValid(int soul, std::uint32_t black, std::uint32_t bone) {
    if (soul < 0 || soul > 64) return false;
    const int slots = (soul + 1) / 2;
    const int combined = slots + Bits(bone);
    return combined <= 32 && (black & ~Mask(slots)) == 0 && (bone & ~Mask(combined)) == 0;
}
inline constexpr bool RedValid(int red, int rotten) {
    return red >= 0 && red <= 4096 && rotten >= 0 && rotten <= 64 && rotten * 2 <= red;
}
inline constexpr bool Validate(CommandType command, int kind, int value, int slot, int aux, std::uint32_t flags) {
    if (!Handles(command, kind)) return true;
    if (flags != 0) return false;
    return kind == mutation_red_rotten_layout ? aux == 0 && RedValid(value, slot) :
        NonRedValid(value, static_cast<std::uint32_t>(slot), static_cast<std::uint32_t>(aux));
}
struct Snapshot {
    int red = 0, rotten = 0, soul = 0;
    std::uint32_t black = 0, bone = 0;
    bool operator==(const Snapshot&) const = default;
};
enum class Outcome { success, unreadable, restored, recovery_failed };
// Read and rebuild are supplied by the Agent, and replaced by deterministic
// fakes in tests. Recovery verifies the entire captured snapshot, not just the
// three fields carried by one layout command.
template<class Read, class Write>
Outcome Apply(const Snapshot& before, const Snapshot& target, Snapshot& after,
              Read read, Write write) {
    if (before == target) { after = before; return Outcome::success; }
    const bool written = write(target);
    if (read(after) && written && after == target) return Outcome::success;
    const bool restored = write(before);
    if (read(after) && restored && after == before) return Outcome::restored;
    return Outcome::recovery_failed;
}
} // namespace isaac_lens::health_layout
