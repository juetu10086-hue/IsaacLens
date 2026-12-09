#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <Richedit.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ui_types.h"

namespace isaac_lens::controller::item_navigation {
struct Location {
    int item_id = 0;
    DetailTab tab = DetailTab::effects;
    CHARRANGE selection{};
    POINT scroll{};
    std::wstring detail_search;
};

[[nodiscard]] Location Capture(HWND edit, int item_id, DetailTab tab,
                               std::wstring_view detail_search = {});
void Restore(HWND edit, const Location& location) noexcept;
class History final {
public:
    void Push(const Location& location);
    [[nodiscard]] std::optional<Location> Pop() noexcept;
    [[nodiscard]] bool CanGoBack() const noexcept { return !locations_.empty(); }
    void Clear() noexcept { locations_.clear(); }
private:
    std::vector<Location> locations_;
};
} // namespace isaac_lens::controller::item_navigation
