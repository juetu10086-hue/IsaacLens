#pragma once

#include <algorithm>
#include <optional>
#include <vector>

#include "ui_types.h"

namespace isaac_lens::controller::ui {

enum class SearchTarget { items, enemies, pocket, trinkets, pickups, teleport };

[[nodiscard]] inline SearchTarget SearchTargetForPage(PageId page, int modifier_category) noexcept {
    switch (page) {
    case PageId::enemies: return SearchTarget::enemies;
    case PageId::pocket: return SearchTarget::pocket;
    case PageId::trinkets: return SearchTarget::trinkets;
    case PageId::teleport: return SearchTarget::teleport;
    case PageId::modifier:
        return modifier_category == 4 ? SearchTarget::pickups : SearchTarget::items;
    default: return SearchTarget::items;
    }
}

struct ProjectionPosition {
    int selected = -1;
    int top = 0;
};

[[nodiscard]] inline std::optional<std::size_t> ProjectionSourceAt(
    const std::vector<std::size_t>& projection, std::size_t source_count,
    int row, bool valid) noexcept {
    if (!valid || row < 0 || static_cast<std::size_t>(row) >= projection.size()) return {};
    const auto source = projection[static_cast<std::size_t>(row)];
    return source < source_count ? std::optional<std::size_t>(source) : std::nullopt;
}

// Positions belong to source identities, not indexes in yesterday's filtered
// view. A removed selection falls back to the first visible entry.
[[nodiscard]] inline ProjectionPosition RestoreProjectionPosition(
    const std::vector<std::size_t>& next, std::optional<std::size_t> selected,
    std::optional<std::size_t> top) {
    ProjectionPosition result;
    if (next.empty()) return result;
    result.selected = 0;
    if (selected) {
        const auto found = std::find(next.begin(), next.end(), *selected);
        if (found != next.end()) result.selected = static_cast<int>(found - next.begin());
    }
    if (top) {
        const auto found = std::find(next.begin(), next.end(), *top);
        if (found != next.end()) result.top = static_cast<int>(found - next.begin());
    }
    return result;
}

// Pending results are for browsing, never a command target. Manual room-index
// actions use a separate input and do not depend on the catalogue projection.
[[nodiscard]] inline bool CatalogueActionReady(bool manual, bool pending, bool composing) noexcept {
    return manual || (!pending && !composing);
}

} // namespace isaac_lens::controller::ui
