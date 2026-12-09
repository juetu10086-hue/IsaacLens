#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>

#include "hotkey_manager.h"
#include "ui_context.h"
#include "ui_messages.h"

namespace isaac_lens::controller::ui_window {

// Explicit scroll intent, rather than a synthetic same-size WM_SIZE.
inline constexpr UINT kMessageScrollPortrait = window_messages::kMessageScrollPortrait;
inline constexpr UINT kMessageWheelPortrait = window_messages::kMessageWheelPortrait;

struct TimerIds {
    UINT_PTR focus_search = 0;
    UINT_PTR icon_warmup = 0;
    UINT_PTR process_watch = 0;
    UINT_PTR mutation_watch = 0;
    UINT_PTR floating_strip = 0;
};

struct Colors {
    COLORREF background = RGB(0, 0, 0);
    COLORREF panel = RGB(39, 30, 27);
    COLORREF field = RGB(0, 0, 0);
    COLORREF text = RGB(255, 255, 255);
    COLORREF muted = RGB(128, 128, 128);
    COLORREF success = RGB(88, 145, 102);
    COLORREF warning = RGB(190, 132, 62);
    COLORREF danger = RGB(177, 52, 46);
    HBRUSH background_brush = nullptr;
    HBRUSH panel_brush = nullptr;
    HBRUSH field_brush = nullptr;
};

struct Context {
    AppState* app = nullptr;
    bool* in_size_move = nullptr;
    bool* portrait_mode = nullptr;
    bool* full_window_rect_valid = nullptr;
    RECT* full_window_rect = nullptr;
    UINT* full_window_rect_dpi = nullptr;
    UINT* dpi = nullptr;
    HBITMAP* background_cache = nullptr;
    SIZE* background_cache_size = nullptr;
    HotkeyManager* hotkey_manager = nullptr;
    TimerIds timers{};
    UINT focus_search_message = 0;
    Colors colors{};

    std::size_t enemy_count = 0;
    std::size_t pocket_count = 0;
    std::size_t search_result_count = 0;
    std::size_t* selected_enemy_index = nullptr;
    std::size_t* selected_pocket_index = nullptr;
    int* context_item_id = nullptr;

    std::function<void(HWND)> rebuild_background;
    std::function<void(HWND, HDC)> blit_background;
    std::function<void()> create_fonts;
    std::function<void(HWND)> apply_fonts;
    std::function<void(HWND)> layout;
    std::function<void()> request_layout;
    // Injectable for isolated native tests; production reads Windows settings.
    std::function<UINT()> wheel_scroll_lines;
    bool* layout_in_progress = nullptr;
    std::function<void(HWND)> apply_deferred_inventory;
    std::function<void()> warm_icons;
    std::function<void()> check_target_process;
    std::function<void()> check_mutation_timeout;
    std::function<void()> tick_floating_strip;
    std::function<void()> toggle_portrait;
    std::function<void()> toggle_god_mode;
    std::function<void()> previous_room;
    // All non-visual shortcuts are routed through one controller callback so
    // the window procedure does not need to know about room/modifier/loadout
    // implementation details.
    std::function<void(HotkeyAction)> execute_hotkey_action;
    std::function<bool(HotkeyAction, std::wstring&)> can_execute_hotkey;
    std::function<void(const std::wstring&)> post_log;
    std::function<void(HWND, PageId)> activate_page;

    std::function<int(std::size_t)> search_result_id;
    std::function<void(int)> show_item_details;
    std::function<void(HWND, int, POINT)> show_item_context_menu;
    std::function<void(HWND, ModifierRow, POINT)> show_modifier_row_menu;
    std::function<void(std::size_t)> show_enemy_details;
    std::function<void()> spawn_selected_enemy;
    std::function<void(HWND, std::size_t, POINT)> show_enemy_context_menu;
    std::function<void(std::size_t)> show_pocket_details;
    std::function<void()> assign_pocket;
    std::function<void(HWND, std::size_t, POINT)> show_pocket_context_menu;

    std::function<bool()> has_pipe;
    std::function<void()> request_unload;
    std::function<void()> stop_agent;
    std::function<void()> shutdown_hotkeys;
    std::function<void()> detach_logger;
    std::function<void()> detach_agent_messages;
    std::function<void()> detach_ui_refresh;
};

struct Result {
    bool handled = false;
    LRESULT value = 0;
};

Result Handle(HWND window, UINT message, WPARAM w_param, LPARAM l_param,
              Context& context);

} // namespace isaac_lens::controller::ui_window
