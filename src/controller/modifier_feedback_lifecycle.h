#pragma once

#include <cstddef>
#include <cstdint>

namespace isaac_lens::controller::modifier_feedback {

// A display lifetime is not a command timeout. Ownership is released by the
// verified result, actual mutation timeout, or session retirement instead.
inline constexpr bool CanExpire(std::size_t row, std::uint64_t now,
    std::uint64_t until, int owner, std::uint64_t request, bool transaction) noexcept {
    const bool pending_owner = owner >= 0 && static_cast<std::size_t>(owner) == row &&
        (request != 0 || transaction);
    return until != 0 && now > until && !pending_owner;
}

} // namespace isaac_lens::controller::modifier_feedback
