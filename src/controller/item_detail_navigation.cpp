#include "item_detail_navigation.h"

#include <utility>

namespace isaac_lens::controller::item_navigation {
Location Capture(HWND edit, int item_id, DetailTab tab, std::wstring_view detail_search) {
    Location result{item_id, tab};
    result.detail_search = detail_search;
    if (edit != nullptr) {
        SendMessageW(edit, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&result.selection));
        SendMessageW(edit, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&result.scroll));
    }
    return result;
}
void Restore(HWND edit, const Location& location) noexcept {
    if (edit == nullptr) return;
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&location.selection));
    SendMessageW(edit, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&location.scroll));
}
void History::Push(const Location& location) {
    if (location.item_id <= 0) return;
    if (!locations_.empty() && locations_.back().item_id == location.item_id &&
        locations_.back().tab == location.tab) {
        locations_.back() = location;
        return;
    }
    constexpr std::size_t maximum = 100;
    if (locations_.size() == maximum) locations_.erase(locations_.begin());
    locations_.push_back(location);
}
std::optional<Location> History::Pop() noexcept {
    if (locations_.empty()) return {};
    Location result = std::move(locations_.back());
    locations_.pop_back();
    return result;
}
} // namespace isaac_lens::controller::item_navigation
