#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <functional>
#include <string>
#include <vector>

#include "controller_types.h"
#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct ButtonDrawingState {
    AppState* app = nullptr;
    UINT dpi = 96;
    HFONT body_font = nullptr;
    HFONT heading_font = nullptr;
    HFONT small_font = nullptr;
    DetailTab detail_tab = DetailTab::effects;
    EnemyDetailTab enemy_detail_tab = EnemyDetailTab::summary;
    int modifier_category = 0;
    PocketKind pocket_kind = PocketKind::card;
    int selected_item_id = 0;
    std::size_t selected_enemy_index = 0;
    std::uint32_t selected_player_index = 0;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    std::function<bool(UINT, ModifierRow&)> modifier_row_pin_for_control;
    std::function<bool(ModifierRow)> modifier_row_pinned;
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
    std::function<void(const DRAWITEMSTRUCT&)> draw_group_box;
    std::function<COLORREF(COLORREF, int)> adjust_color;
};

void DrawThemedButton(const DRAWITEMSTRUCT& item, const ButtonDrawingState& state);

} // namespace isaac_lens::controller::ui
