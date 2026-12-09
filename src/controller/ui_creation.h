#pragma once

#include <Windows.h>
#include <CommCtrl.h>

#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct UiCreationHooks {
    void (*initialize_search_filters)(HWND) = nullptr;
    bool (*modifier_row_is_generated_resource)(ModifierRow) = nullptr;
    SUBCLASSPROC room_edit_proc = nullptr;
    SUBCLASSPROC modifier_row_edit_proc = nullptr;
    SUBCLASSPROC library_splitter_proc = nullptr;
};

void CreateControllerControls(AppState& app, HWND window, UINT dpi,
                              HMODULE* rich_edit_module,
                              const UiCreationHooks& hooks);

} // namespace isaac_lens::controller::ui
