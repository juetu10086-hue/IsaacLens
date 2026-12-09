#pragma once

#include <Windows.h>

#include "ui_context.h"

namespace isaac_lens::controller::ui_page {

struct Hooks {
    const wchar_t* (*page_title)(PageId) = nullptr;
    void (*loadouts_page)() = nullptr;
    void (*data_page)() = nullptr;
    void (*enemies_page)() = nullptr;
    void (*pocket_page)() = nullptr;
    void (*settings_page)() = nullptr;
    void (*apply_visibility)(HWND) = nullptr;
    void (*layout)(HWND) = nullptr;
};

void Activate(AppState& app, HWND window, PageId page, bool& page_initialized,
              bool& layout_batch_active, UINT_PTR focus_search_timer,
              const Hooks& hooks);

} // namespace isaac_lens::controller::ui_page
