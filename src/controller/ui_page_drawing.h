#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "controller_types.h"
#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct PageDrawingState {
    AppState* app = nullptr;
    UINT dpi = 96;
    HFONT body_font = nullptr;
    HFONT heading_font = nullptr;
    HFONT small_font = nullptr;
    HFONT title_font = nullptr;
    PageId active_page = PageId::overview;
    std::uint32_t selected_player_index = 0;
    bool inventory_active = false;
    int modifier_category = 0;
    PocketKind pocket_kind = PocketKind::card;
    std::size_t selected_enemy_index = 0;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    const std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers>* players = nullptr;
    std::function<const wchar_t*(PageId)> page_subtitle;
    std::function<Gdiplus::Image*(PageId)> page_illustration;
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<Gdiplus::Image*(int)> player_portrait;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
    std::function<COLORREF(COLORREF, int)> adjust_color;
};

void DrawPageTitle(const DRAWITEMSTRUCT& item, const PageDrawingState& state);
void DrawPageMessage(const DRAWITEMSTRUCT& item, const PageDrawingState& state);

} // namespace isaac_lens::controller::ui

