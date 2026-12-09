#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <cstddef>
#include <functional>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::ui {

struct GroupBoxState {
    UINT dpi = 96;
    HFONT heading_font = nullptr;
    int selected_item_id = 0;
    std::size_t selected_enemy_index = 0;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<Gdiplus::Image*(int)> player_portrait;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
};

void DrawGroupBox(const DRAWITEMSTRUCT& item, const GroupBoxState& state);

} // namespace isaac_lens::controller::ui
