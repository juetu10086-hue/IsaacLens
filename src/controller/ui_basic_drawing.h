#pragma once

#include <Windows.h>

namespace isaac_lens::controller::ui {

struct BasicDrawingState {
    UINT dpi = 96;
    HFONT small_font = nullptr;
};

void DrawLogItem(const DRAWITEMSTRUCT& item, const BasicDrawingState& state);
void DrawEnemyPlaceholder(HDC context, const RECT& area, bool boss,
                          const BasicDrawingState& state);

} // namespace isaac_lens::controller::ui
