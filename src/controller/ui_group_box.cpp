#include "ui_group_box.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "ui_types.h"

namespace isaac_lens::controller::ui {
namespace {

constexpr COLORREF kColorPanel = RGB(39, 30, 27);
constexpr COLORREF kColorHairline = RGB(75, 55, 46);
constexpr COLORREF kColorText = RGB(246, 235, 214);

} // namespace

void DrawGroupBox(const DRAWITEMSTRUCT& item, const GroupBoxState& state) {
    const auto scale = [dpi = state.dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), 96);
    };
    wchar_t label[128]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    RECT box = item.rcItem;
    const HGDIOBJ old_font = SelectObject(
        item.hDC, state.heading_font != nullptr ? state.heading_font : GetStockObject(DEFAULT_GUI_FONT));
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const COLORREF prev_brush = SetDCBrushColor(item.hDC, kColorPanel);
    FillRect(item.hDC, &box, stock_brush);
    // 面板头部微亮暗金横带 + 外边框 + 1px 顶部暖高光，塑造精致分层暗色卡片质感
    const RECT header_band{box.left + 1, box.top + 1, box.right - 1,
                           std::min(box.bottom - 1, box.top + scale(34))};
    if (!IsRectEmpty(&header_band)) {
        SetDCBrushColor(item.hDC, RGB(45, 34, 30));
        FillRect(item.hDC, &header_band, stock_brush);
    }
    SetDCBrushColor(item.hDC, RGB(64, 48, 40));
    FrameRect(item.hDC, &box, stock_brush);
    if (box.right - box.left > 4) {
        const RECT top_sheen{box.left + 1, box.top + 1, box.right - 1, box.top + 2};
        SetDCBrushColor(item.hDC, RGB(96, 72, 56));
        FillRect(item.hDC, &top_sheen, stock_brush);
    }
    const RECT title_accent{box.left + scale(10), box.top + scale(10),
                            box.left + scale(13), std::min(box.bottom - 2, box.top + scale(25))};
    if (!IsRectEmpty(&title_accent)) {
        SetDCBrushColor(item.hDC, RGB(202, 148, 78));
        FillRect(item.hDC, &title_accent, stock_brush);
    }
    SetDCBrushColor(item.hDC, prev_brush);

    Gdiplus::Image* illustration = nullptr;
    switch (item.CtlID) {
    case id_nav_group:
        if (state.player_portrait != nullptr) illustration = state.player_portrait(0);
        break;
    case id_search_group:
        if (state.item_icon != nullptr) illustration = state.item_icon(1);
        break;
    case id_owned_group:
    case id_info_group:
        if (state.item_icon != nullptr) {
            illustration = state.item_icon(state.selected_item_id > 0 ? state.selected_item_id : 1);
        }
        break;
    case id_rec_group:
        if (state.item_icon != nullptr) illustration = state.item_icon(182);
        break;
    case id_modifier_items_group:
        if (state.item_icon != nullptr) {
            illustration = state.item_icon(state.selected_item_id > 0 ? state.selected_item_id : 105);
        }
        break;
    case id_modifier_values_group:
        if (state.ui_icon != nullptr) illustration = state.ui_icon(L"heart");
        break;
    case id_room_group:
        if (state.ui_icon != nullptr) illustration = state.ui_icon(L"bomb");
        break;
    case id_enemy_group:
        if (state.enemy_icon != nullptr && state.enemy_database != nullptr &&
            state.selected_enemy_index < state.enemy_database->size()) {
            illustration = state.enemy_icon((*state.enemy_database)[state.selected_enemy_index]);
        }
        break;
    case id_log_group:
        if (state.item_icon != nullptr) illustration = state.item_icon(287);
        break;
    default:
        break;
    }
    // Header and body share the same surface; do not paint an identical
    // rounded layer over the panel on every update.
    const HGDIOBJ old_rule_pen = SelectObject(item.hDC, GetStockObject(DC_PEN));
    const COLORREF prev_pen = SetDCPenColor(item.hDC, kColorHairline);
    MoveToEx(item.hDC, box.left + scale(10), box.top + scale(34), nullptr);
    LineTo(item.hDC, box.right - scale(10), box.top + scale(34));
    if (item.CtlID == id_nav_group && box.bottom - box.top >= scale(330)) {
        // 左侧导航三分组分割线：【局内操控】(0..3) / 【全量图鉴】(4..8) / 【工具设置】(9..11)
        const int nav_height = box.bottom - box.top;
        const int nav_group_gap = scale(8);
        const int nav_step = std::min(scale(39), (nav_height - scale(42) - nav_group_gap * 2) / 12);
        SetDCPenColor(item.hDC, RGB(64, 48, 40));
        const int divider_one = box.top + scale(38) + 4 * nav_step + nav_group_gap / 2 - scale(1);
        const int divider_two = box.top + scale(38) + 9 * nav_step + nav_group_gap + nav_group_gap / 2 - scale(1);
        for (int dy : {divider_one, divider_two}) {
            if (dy > box.top + scale(40) && dy < box.bottom - scale(16)) {
                MoveToEx(item.hDC, box.left + scale(14), dy, nullptr);
                LineTo(item.hDC, box.right - scale(14), dy);
            }
        }
    }
    SetDCPenColor(item.hDC, prev_pen);
    SelectObject(item.hDC, old_rule_pen);

    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    RECT text_rect{box.left + scale(19), box.top + scale(6), box.right - scale(48), box.top + scale(31)};
    DrawTextW(item.hDC, label, -1, &text_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
    if (illustration != nullptr && illustration->GetLastStatus() == Gdiplus::Ok &&
        illustration->GetWidth() > 0 && illustration->GetHeight() > 0) {
        RECT target{box.right - scale(39), box.top + scale(4), box.right - scale(11), box.top + scale(32)};
        DrawImageAlphaFit(item.hDC, illustration, target, true);
    }
}

} // namespace isaac_lens::controller::ui
