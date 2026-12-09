#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::ui {

struct EnemyDetailDrawingState {
    UINT dpi = 96;
    HFONT title_font = nullptr;
    HFONT body_font = nullptr;
    std::size_t selected_enemy_index = 0;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<void(HDC, const RECT&, bool)> enemy_placeholder;
};

void DrawEnemyDetail(const DRAWITEMSTRUCT& item,
                     const EnemyDetailDrawingState& state);

} // namespace isaac_lens::controller::ui
