#pragma once

#include "ui_layout.h"

namespace isaac_lens::controller::ui {

void LayoutPortraitControls(AppState& app, HWND window, UINT dpi,
                            int modifier_category, const LayoutHooks& hooks);

} // namespace isaac_lens::controller::ui
