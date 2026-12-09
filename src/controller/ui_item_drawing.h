#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "controller_types.h"
#include "../shared/game_build_catalog.h"
#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct ItemDrawingState {
    AppState* app = nullptr;
    UINT dpi = 96;
    HFONT heading_font = nullptr;
    HFONT body_font = nullptr;
    HFONT small_font = nullptr;
    COLORREF surface_color = RGB(55, 41, 35);
    COLORREF border_color = RGB(111, 82, 62);
    COLORREF field_color = RGB(27, 23, 22);
    COLORREF text_color = RGB(246, 235, 214);
    COLORREF muted_color = RGB(190, 161, 126);
    int selected_item_id = 0;
    const std::vector<int>* search_result_ids = nullptr;
    const std::unordered_map<int, std::wstring>* search_display_by_id = nullptr;
    const std::unordered_map<int, WikiItem>* wiki_items = nullptr;
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(int)> trinket_icon;
    std::function<std::wstring(int)> trinket_name;
    std::function<int(int)> item_quality;
    std::function<std::wstring(int)> item_display_name;
    std::function<const ItemMetadata*(int)> find_metadata;
    std::function<std::wstring(const ItemMetadata*)> item_type_label;
    std::function<std::wstring(int)> item_pool_label;
    game_build::Family active_family = game_build::Family::repentance_plus;
    bool can_give_item = false;
    std::function<int(int)> owned_count;
    std::function<bool(int)> in_batch_basket;
    std::function<bool(int)> is_favorite;
    std::function<std::wstring(int)> item_charge_badge;
};

struct DetailHeaderActionRects {
    bool visible = false;
    RECT give{};
    RECT basket{};
    RECT favorite{};
};

inline DetailHeaderActionRects ComputeDetailHeaderActionRects(const RECT& header_rc, UINT dpi) noexcept {
    DetailHeaderActionRects out{};
    const auto scale = [dpi](int v) { return MulDiv(v, static_cast<int>(dpi ? dpi : 96), 96); };
    const int width = header_rc.right - header_rc.left;
    const int height = header_rc.bottom - header_rc.top;
    if (width < scale(320) || height < scale(48)) return out;
    const bool compact = height <= scale(90);
    const int quality_left = header_rc.right - scale(48);
    const int pill_h = scale(compact ? 22 : 24);
    const int pill_w = scale(54);
    const int gap = scale(5);
    const int y = header_rc.top + scale(compact ? 8 : 13);
    out.visible = true;
    out.give = RECT{quality_left - gap - pill_w, y, quality_left - gap, y + pill_h};
    out.basket = RECT{out.give.left - gap - pill_w, y, out.give.left - gap, y + pill_h};
    out.favorite = RECT{out.basket.left - gap - pill_w, y, out.basket.left - gap, y + pill_h};
    return out;
}

void DrawItemDetailHeader(const DRAWITEMSTRUCT& item, const ItemDrawingState& state);
void DrawThemedListItem(const DRAWITEMSTRUCT& item, const ItemDrawingState& state);

} // namespace isaac_lens::controller::ui
