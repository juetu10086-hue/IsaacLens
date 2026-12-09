#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "protocol.h"

namespace isaac_lens::controller::ui {

struct DashboardDrawingState {
    UINT dpi = 96;
    HFONT heading_font = nullptr;
    HFONT small_font = nullptr;
    HFONT title_font = nullptr;
    bool inventory_active = false;
    bool pipe_connected = false;
    std::uint32_t selected_player_index = 0;
    std::uint32_t context_flags = 0;
    std::int32_t stage = 0;
    std::int32_t room_index = 0;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    std::uint32_t frame_count = 0;
    const std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers>* players = nullptr;
    std::function<std::wstring(int)> player_type_label;
    std::function<std::wstring(int)> room_type_label;
    std::function<std::wstring(int)> difficulty_label;
    std::function<std::wstring(std::uint32_t)> runtime_label;
    std::function<std::wstring(int)> item_display_name;
    std::function<Gdiplus::Image*(int)> player_portrait;
    std::function<Gdiplus::Image*(int)> item_icon;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
    std::function<COLORREF(COLORREF, int)> adjust_color;
};

void DrawGameStateDashboard(const DRAWITEMSTRUCT& item,
                            const DashboardDrawingState& state);

} // namespace isaac_lens::controller::ui

