#pragma once

#include <Windows.h>

#include <functional>

namespace isaac_lens::controller::ui_draw {

struct Context {
    // Return the borrowed brush for the item's full rectangular background.
    // The router does not delete it. Without a brush, buffering preserves the
    // original pixels so callers that do not provide a theme keep their look.
    std::function<HBRUSH(const DRAWITEMSTRUCT&)> prepare_background;
    std::function<void(const DRAWITEMSTRUCT&)> draw_button;
    std::function<bool(UINT)> is_status_control;
    std::function<void(const DRAWITEMSTRUCT&)> draw_status_card;
    std::function<void(const DRAWITEMSTRUCT&)> draw_modifier_row_label;
    std::function<void(const DRAWITEMSTRUCT&)> draw_item_detail_header;
    std::function<void(const DRAWITEMSTRUCT&)> draw_page_message;
    std::function<void(const DRAWITEMSTRUCT&)> draw_themed_list_item;
    std::function<void(const DRAWITEMSTRUCT&)> draw_page_title;
    std::function<void(const DRAWITEMSTRUCT&)> draw_enemy_detail;
    std::function<void(const DRAWITEMSTRUCT&)> draw_enemy_list_item;
    std::function<void(const DRAWITEMSTRUCT&)> draw_pocket_list_item;
    std::function<void(const DRAWITEMSTRUCT&)> draw_pickup_preview;
    std::function<void(const DRAWITEMSTRUCT&)> draw_log_item;
};

// Returns true when the DRAWITEMSTRUCT was recognized and consumed.  A null
// or unknown item is intentionally left unhandled so WindowProc can return
// the same FALSE result as before. Recognized items are drawn off-screen and
// copied once, with their original rcItem coordinates and destination clip.
// Allocation failures retain direct drawing; the destination DC is restored.
[[nodiscard]] bool Handle(LPARAM l_param, Context& context);

// Install erase suppression only on the parent's direct owner-draw Button and
// Static children. Call after creation, on the UI thread, with Handle supplied
// a full-background prepare_background brush. Nested panels and native input
// controls retain their default painting behavior. Repeated calls are safe.
void InstallOwnerDrawBuffers(HWND parent);

} // namespace isaac_lens::controller::ui_draw
