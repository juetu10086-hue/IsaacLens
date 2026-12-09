#pragma once

#include <Windows.h>

#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct LayoutHooks {
    int (*modifier_row_category)(ModifierRow) = nullptr;
    bool (*modifier_row_supports_pin)(ModifierRow) = nullptr;
    bool (*modifier_row_has_aux_action)(ModifierRow) = nullptr;
};

void LayoutControls(AppState& app, HWND window, UINT dpi, bool portrait_mode,
                    int modifier_category, const LayoutHooks& hooks);

} // namespace isaac_lens::controller::ui
