#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace isaac_lens::controller::ui {
// UI-thread-only accumulator. Retain fractions of a pixel, but not input that
// belonged to a different page, DPI, viewport, or explicit scroll position.
class WheelScroll {
public:
    bool Queue(int delta, int pixels_per_detent, int position, int maximum,
               std::uint64_t scope) noexcept {
        if (pixels_per_detent <= 0 || maximum <= 0) { Cancel(); return false; }
        if (scope_ != scope || pixels_ != pixels_per_detent || maximum_ != maximum ||
            origin_ != position) Cancel();
        scope_ = scope;
        pixels_ = pixels_per_detent;
        maximum_ = maximum;
        origin_ = position;
        if (!pending_) target_ = position;
        if (delta == 0) return pending_;
        const int direction = delta > 0 ? 1 : -1;
        if (direction != direction_) remainder_ = 0;
        direction_ = direction;
        const auto scaled = remainder_ + static_cast<std::int64_t>(delta) * pixels_;
        const auto requested = static_cast<std::int64_t>(target_) - scaled / 120;
        remainder_ = scaled % 120;
        target_ = static_cast<int>(std::clamp<std::int64_t>(requested, 0, maximum_));
        if (requested != target_ || (target_ == 0 && delta > 0) ||
            (target_ == maximum_ && delta < 0)) remainder_ = 0;
        pending_ = target_ != origin_;
        return pending_;
    }

    std::optional<int> Take(int position, int maximum, std::uint64_t scope) noexcept {
        if (scope != scope_ || maximum != maximum_ || position != origin_) {
            Cancel();
            return std::nullopt;
        }
        if (!pending_) return std::nullopt;
        pending_ = false;
        origin_ = target_;
        return target_;
    }
    void Cancel() noexcept { *this = {}; }

private:
    std::int64_t remainder_ = 0;
    std::uint64_t scope_ = 0;
    int direction_ = 0;
    int pixels_ = 0;
    int origin_ = 0;
    int maximum_ = 0;
    int target_ = 0;
    bool pending_ = false;
};
} // namespace isaac_lens::controller::ui
