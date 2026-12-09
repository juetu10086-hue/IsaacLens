#include "ui_encyclopedia_lists.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <cmath>

#include "enemy_operations.h"

namespace isaac_lens::controller::ui {

namespace {

constexpr COLORREF kColorField = RGB(27, 23, 22);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);

} // namespace

void DrawEnemyListItem(const DRAWITEMSTRUCT& item,
                       const EncyclopediaListDrawingState& state) {
    const auto scale = [dpi = state.dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    if (item.itemID == static_cast<UINT>(-1)) return;
    const LRESULT data = SendMessageW(item.hwndItem, LB_GETITEMDATA, item.itemID, 0);
    if (data == LB_ERR || static_cast<std::size_t>(data) >= state.enemy_database->size()) return;
    const EnemyEntry& entry = (*state.enemy_database)[static_cast<std::size_t>(data)];
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool hovered = (item.itemState & ODS_HOTLIGHT) != 0;
    const COLORREF fill = selected ? RGB(84, 54, 44) : hovered ? RGB(70, 50, 41) : kColorField;
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, fill);
    FillRect(item.hDC, &item.rcItem, stock_brush);
    const RECT icon_box{item.rcItem.left + scale(8), item.rcItem.top + scale(7),
                        item.rcItem.left + scale(52), item.rcItem.bottom - scale(7)};
    SetDCBrushColor(item.hDC, selected ? RGB(91, 52, 43) : RGB(56, 42, 36));
    HGDIOBJ old_brush = SelectObject(item.hDC, stock_brush);
    HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    RoundRect(item.hDC, icon_box.left, icon_box.top, icon_box.right, icon_box.bottom,
              scale(8), scale(8));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    if (Gdiplus::Image* icon = state.enemy_icon(entry); icon != nullptr) {
        const RECT icon_target{icon_box.left + scale(5), icon_box.top + scale(4),
                               icon_box.right - scale(5), icon_box.bottom - scale(4)};
        DrawImageAlphaFit(item.hDC, icon, icon_target, true);
    } else {
        state.enemy_placeholder(item.hDC, RECT{icon_box.left + scale(8), icon_box.top + scale(8),
                                      icon_box.right - scale(8), icon_box.bottom - scale(8)}, entry.boss);
    }

    RECT text_rect{icon_box.right + scale(10), item.rcItem.top + scale(7),
                   item.rcItem.right - scale(8), item.rcItem.bottom - scale(7)};
    HGDIOBJ old_font = SelectObject(item.hDC, state.heading_font != nullptr ? state.heading_font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, selected ? RGB(255, 241, 215) : kColorText);
    RECT title_rect{text_rect.left, text_rect.top, text_rect.right, text_rect.top + scale(22)};
    DrawTextW(item.hDC, entry.name.c_str(), -1, &title_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(item.hDC, selected ? RGB(220, 194, 157) : kColorMuted);
    const std::wstring hp_label = entry.hp > 0 ? L"HP " + state.format_enemy_hp(entry.hp) : L"HP 未缓存";
    const std::wstring category_label = entry.category.empty() || entry.category == L"未分类"
        ? L"怪物实体" : entry.category;
    const std::wstring meta = category_label + L"  ·  " +
        isaac_lens::controller::enemies::AreaLabel(entry) + L"  ·  " +
        isaac_lens::controller::enemies::FamilyLabel(entry) + L"  ·  " +
        isaac_lens::controller::enemies::CombatStyleLabel(entry) + L"  ·  " + hp_label;
    RECT meta_rect{text_rect.left, text_rect.top + scale(23), text_rect.right, text_rect.bottom};
    DrawTextW(item.hDC, meta.c_str(), -1, &meta_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
}

void DrawPocketListItem(const DRAWITEMSTRUCT& item,
                        const EncyclopediaListDrawingState& state) {
    const auto scale = [dpi = state.dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    if (item.itemID == static_cast<UINT>(-1)) return;
    const LRESULT data = SendMessageW(item.hwndItem, LB_GETITEMDATA, item.itemID, 0);
    if (data == LB_ERR || static_cast<std::size_t>(data) >= state.pocket_database->size()) return;
    const PocketEntry& entry = (*state.pocket_database)[static_cast<std::size_t>(data)];
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool hovered = (item.itemState & ODS_HOTLIGHT) != 0;
    const COLORREF fill = selected ? RGB(84, 54, 44) : hovered ? RGB(70, 50, 41) : kColorField;
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, fill);
    FillRect(item.hDC, &item.rcItem, stock_brush);
    const RECT icon_box{item.rcItem.left + scale(8), item.rcItem.top + scale(7),
                        item.rcItem.left + scale(52), item.rcItem.bottom - scale(7)};
    SetDCBrushColor(item.hDC, selected ? RGB(91, 52, 43) : RGB(56, 42, 36));
    HGDIOBJ old_brush = SelectObject(item.hDC, stock_brush);
    HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    RoundRect(item.hDC, icon_box.left, icon_box.top, icon_box.right, icon_box.bottom,
              scale(8), scale(8));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    const RECT sprite_box{icon_box.left + scale(5), icon_box.top + scale(4),
                          icon_box.right - scale(5), icon_box.bottom - scale(4)};
    const bool drew_card_sprite = state.pocket_sprite(item.hDC, entry.kind, entry.id, sprite_box);
    const wchar_t* icon_name = entry.kind == PocketKind::pill ? L"pill" : L"card";
    if (!drew_card_sprite) {
      if (Gdiplus::Image* icon = state.ui_icon(icon_name); icon != nullptr) {
        const RECT icon_target{icon_box.left + scale(5), icon_box.top + scale(5),
                               icon_box.right - scale(5), icon_box.bottom - scale(5)};
        DrawImageAlphaFit(item.hDC, icon, icon_target, true);
      }
    }
    RECT text_rect{icon_box.right + scale(10), item.rcItem.top + scale(7),
                   item.rcItem.right - scale(8), item.rcItem.bottom - scale(7)};
    HGDIOBJ old_font = SelectObject(item.hDC, state.heading_font != nullptr ? state.heading_font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, selected ? RGB(255, 241, 215) : kColorText);
    RECT title_rect{text_rect.left, text_rect.top, text_rect.right, text_rect.top + scale(22)};
    DrawTextW(item.hDC, entry.name.c_str(), -1, &title_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(item.hDC, selected ? RGB(220, 194, 157) : kColorMuted);
    const std::wstring meta = std::wstring(state.pocket_kind_label(entry.kind)) + L"  ·  ID " + std::to_wstring(entry.id) +
        (entry.effect.find(L"待缓存") != std::wstring::npos ? L"  ·  待缓存补全" : L"  ·  中文详情");
    RECT meta_rect{text_rect.left, text_rect.top + scale(23), text_rect.right, text_rect.bottom};
    DrawTextW(item.hDC, meta.c_str(), -1, &meta_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
}


} // namespace isaac_lens::controller::ui
