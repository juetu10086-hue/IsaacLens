#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "controller_types.h"
#include "mutation_rules.h"
#include "ui_context.h"

namespace isaac_lens::controller::modifier_ui {

struct RowDefinition {
    const wchar_t* label;
    const wchar_t* icon;
    int category;
};

std::size_t RowIndex(ModifierRow row) noexcept;
const RowDefinition& RowInfo(ModifierRow row);
int RowCategory(ModifierRow row);
bool PinRowForControl(UINT control_id, ModifierRow& row) noexcept;

struct RowUpdateContext {
    mutation_rules::ModifierWriteContext write;
    mutation_rules::ModifierDisplayContext display;
    const isaac_lens::PlayerState* player = nullptr;
    std::function<bool(ModifierRow)> is_pinned;
    std::function<bool(ModifierRow)> direct_action_allowed;
    std::function<std::wstring(ModifierRow)> feedback;
    std::function<bool(ModifierRow)> has_draft;
};

void UpdateRows(AppState& app, const RowUpdateContext& context);

struct ControlUpdateContext {
    bool connected = false;
    bool writable = false;
    bool advanced_mode = false;
    bool capabilities_known = false;
    bool dispatcher_ready = false;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    std::uint32_t game_context_flags = 0;
    int alive_enemies = -1;
    int room_index = 0;
    int previous_room_index = -1;
    bool god_mode_selected = false;
    bool enemy_has_selection = false;
    bool pocket_has_selection = false;
    PocketKind pocket_kind = PocketKind::card;
    int pocket_id = 0;
    bool loadout_has_selection = false;
    bool loadout_has_player = false;
};

void UpdateControls(AppState& app, const ControlUpdateContext& context);

using LayoutCallback = std::function<void(HWND)>;

void ApplyCategory(AppState& app, int category, bool& layout_batch_active,
                   const LayoutCallback& layout_controls);

} // namespace isaac_lens::controller::modifier_ui
