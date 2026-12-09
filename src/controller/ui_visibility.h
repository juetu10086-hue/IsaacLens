#pragma once

#include <Windows.h>

#include "ui_context.h"

namespace isaac_lens::controller::ui_visibility {

struct Hooks {
    void (*update_mutation_controls)() = nullptr;
    void (*apply_modifier_category)() = nullptr;
    void (*update_history_undo_control)() = nullptr;
};

void Apply(AppState& app, HWND window, bool portrait_mode,
           int modifier_category, const Hooks& hooks);
void ApplyQuickTab(AppState& app, HWND window, int previous_tab);

} // namespace isaac_lens::controller::ui_visibility
