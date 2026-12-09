#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <functional>
#include <string>

#include "controller_context.h"
#include "ui_status_drawing.h"

namespace isaac_lens::controller::ui_drawing {

struct Context {
    ControllerContext* controller = nullptr;
    UINT dpi = 96;
    HFONT body_font = nullptr;
    HFONT heading_font = nullptr;
    HFONT title_font = nullptr;
    HFONT small_font = nullptr;
    int modifier_category = 0;
    COLORREF surface_color = RGB(55, 41, 35);
    COLORREF border_color = RGB(111, 82, 62);
    COLORREF field_color = RGB(27, 23, 22);
    COLORREF text_color = RGB(246, 235, 214);
    COLORREF muted_color = RGB(190, 161, 126);
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(int)> trinket_icon;
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<Gdiplus::Image*(int)> player_portrait;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
    std::function<bool(HDC, PocketKind, int, const RECT&)> draw_pocket_sprite;
    std::function<Gdiplus::Image*(ModifierRow)> modifier_row_icon;
    std::function<bool(HDC, ModifierRow, const RECT&)> draw_modifier_row_sprite;
    std::function<ui::ModifierLabelInfo(ModifierRow)> modifier_row_info;
    std::function<bool(UINT, ModifierRow&)> modifier_row_pin_for_control;
    std::function<bool(ModifierRow, std::uint32_t)> modifier_row_pinned;
    std::function<std::wstring(int)> player_type_label;
    std::function<std::wstring(int)> room_type_label;
    std::function<std::wstring(int)> difficulty_label;
    std::function<std::wstring(std::uint32_t)> run_time_label;
    bool can_give_item = false;
    std::function<bool(int)> is_item_favorite;
};

void DrawGroupBox(const DRAWITEMSTRUCT& item, Context& context);
void DrawGameStateDashboard(const DRAWITEMSTRUCT& item, Context& context);
void DrawStatusCard(const DRAWITEMSTRUCT& item, Context& context);
void DrawModifierRowLabel(const DRAWITEMSTRUCT& item, Context& context);
void DrawPageTitle(const DRAWITEMSTRUCT& item, Context& context);
void DrawPageMessage(const DRAWITEMSTRUCT& item, Context& context);
void DrawLogItem(const DRAWITEMSTRUCT& item, Context& context);
void DrawEnemyPlaceholder(HDC target, const RECT& area, bool boss,
                          Context& context);
void DrawEnemyListItem(const DRAWITEMSTRUCT& item, Context& context);
void DrawPocketListItem(const DRAWITEMSTRUCT& item, Context& context);
void DrawEnemyDetail(const DRAWITEMSTRUCT& item, Context& context);
void DrawThemedButton(const DRAWITEMSTRUCT& item, Context& context);
void DrawItemDetailHeader(const DRAWITEMSTRUCT& item, Context& context);
void DrawThemedListItem(const DRAWITEMSTRUCT& item, Context& context);

} // namespace isaac_lens::controller::ui_drawing
