#pragma once

#include <Windows.h>

#include "ui_types.h"

namespace isaac_lens::controller::ui {

bool NavPageForControl(UINT control_id, PageId& page);
bool DetailTabForControl(UINT control_id, DetailTab& tab);
bool EnemyDetailTabForControl(UINT control_id, EnemyDetailTab& tab);
bool IsGroupControl(UINT control_id);
bool IsStatusControl(UINT control_id);
COLORREF AdjustColor(COLORREF color, int delta);

} // namespace isaac_lens::controller::ui
