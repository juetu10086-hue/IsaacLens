#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "controller_types.h"
#include "protocol.h"
#include "ui_context.h"

namespace isaac_lens::controller::ui {

struct ModifierLabelInfo {
    const wchar_t* label = L"";
    const wchar_t* icon = L"";
};

struct StatusDrawingState {
    AppState* app = nullptr;
    UINT dpi = 96;
    HFONT small_font = nullptr;
    HFONT heading_font = nullptr;
    bool inventory_active = false;
    // Agent UI message codes: only 5 means a live run has actually synchronized.
    std::uint32_t connection_status = 0;
    std::uint32_t selected_player_index = 0;
    std::uint32_t context_flags = 0;
    std::int32_t stage = 0;
    std::int32_t room_index = 0;
    std::int32_t previous_room_index = -1;
    std::int32_t alive_enemies = -1;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    std::uint32_t god_mode_player = isaac_lens::kMaxPlayers;
    bool god_mode_active = false;
    std::size_t modifier_row_count = 0;
    const std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers>* players = nullptr;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    std::function<bool(UINT)> is_status_control;
    std::function<void(const DRAWITEMSTRUCT&)> draw_dashboard;
    std::function<Gdiplus::Image*(ModifierRow)> modifier_row_icon;
    std::function<bool(HDC, ModifierRow, const RECT&)> draw_modifier_row_sprite;
    std::function<ModifierLabelInfo(ModifierRow)> modifier_row_info;
    std::function<Gdiplus::Image*(const std::wstring&)> ui_icon;
    std::function<COLORREF(COLORREF, int)> adjust_color;
};

void DrawStatusCard(const DRAWITEMSTRUCT& item, const StatusDrawingState& state);
void DrawModifierRowLabel(const DRAWITEMSTRUCT& item, const StatusDrawingState& state);
[[nodiscard]] COLORREF ConnectionStatusColor(std::uint32_t status) noexcept;

} // namespace isaac_lens::controller::ui
