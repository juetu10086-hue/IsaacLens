#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace isaac_lens::controller::ui_floating_strip::motion {

// Pure animation math: all progress inputs clamp to their endpoints, so a late
// timer or a reversal never sends a height outside the captured frame.
[[nodiscard]] constexpr double Ease(double progress, bool opening) noexcept {
    if (!(progress > 0.0)) return 0.0;
    const double t = std::min(progress, 1.0);
    if (opening) {
        const double remaining = 1.0 - t;
        return 1.0 - remaining * remaining * remaining;
    }
    return t * t * (3.0 - 2.0 * t);
}

[[nodiscard]] inline int Height(int from, int to, double progress,
                                bool opening) noexcept {
    const double eased = Ease(progress, opening);
    if (eased <= 0.0) return from;
    if (eased >= 1.0) return to;
    // Convert before subtraction to avoid overflowing for extreme endpoints.
    const double height = static_cast<double>(from) +
        (static_cast<double>(to) - static_cast<double>(from)) * eased;
    return static_cast<int>(std::lround(std::clamp(
        height, static_cast<double>(std::min(from, to)),
        static_cast<double>(std::max(from, to)))));
}

[[nodiscard]] constexpr std::uint64_t DurationMs(
    std::uint64_t full, int full_distance, int remaining_distance,
    std::uint64_t minimum = 55) noexcept {
    if (full == 0 || remaining_distance <= 0) return 0;
    if (full_distance <= 0 || remaining_distance >= full_distance) return full;

    const auto distance = static_cast<std::uint64_t>(full_distance);
    const auto remaining = static_cast<std::uint64_t>(remaining_distance);
    // Round the distance-proportional duration without overflowing full *
    // remaining. The remainder product is bounded by signed-int distances.
    const auto scaled = (full / distance) * remaining +
        ((full % distance) * remaining + distance / 2) / distance;
    return std::clamp(scaled, std::min(minimum, full), full);
}

} // namespace isaac_lens::controller::ui_floating_strip::motion
