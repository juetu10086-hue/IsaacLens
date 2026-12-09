#pragma once

#include <Windows.h>

#include "ui_creation.h"

namespace isaac_lens::controller::ui_window_init {

struct TimerIds {
    UINT_PTR icon_warmup = 0;
    UINT_PTR process_watch = 0;
    UINT_PTR mutation_watch = 0;
    UINT refresh_command = 0;
};

struct Hooks {
    void (*attach_message_channels)(HWND) = nullptr;
    bool (*create_ui_fonts)() = nullptr;
    ui::UiCreationHooks creation{};
    void (*apply_ui_fonts)(HWND) = nullptr;
    HFONT body_font = nullptr;
    HFONT heading_font = nullptr;
    HFONT title_font = nullptr;
    HFONT mono_font = nullptr;
    void (*initialize_offline_data)() = nullptr;
    void (*initialize_view_state)(HWND) = nullptr;
};

void Initialize(AppState& app, HWND window, UINT& dpi, HMODULE* rich_edit_module,
                const Hooks& hooks, const TimerIds& timers);

} // namespace isaac_lens::controller::ui_window_init

