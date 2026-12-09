#include "modifier_ui.h"
#include "controller_command_registry.h"

#include <CommCtrl.h>

#include <array>
#include <string_view>

#include "protocol.h"
#include "ui_helpers.h"
#include "ui_quick_panel.h"

namespace isaac_lens::controller::modifier_ui {
namespace {

constexpr std::array<RowDefinition, kModifierRowCount> kRowDefinitions{{
    {L"红心上限", L"heart_capacity", 0}, {L"普通红心", L"heart_red", 0},
    {L"魂心", L"heart_soul", 0}, {L"黑心", L"heart_black", 0},
    {L"骨心", L"heart_bone", 0}, {L"腐心", L"heart_rotten", 0},
    {L"破碎心", L"heart_broken", 0}, {L"永恒之心", L"heart_eternal", 0},
    {L"金心", L"heart_golden", 0},
    {L"硬币", L"coin", 1}, {L"炸弹", L"bomb", 1},
    {L"钥匙", L"key", 1}, {L"金炸弹", L"bomb_golden", 1},
    {L"金钥匙", L"key_golden", 1},
    {L"伤害", L"heart", 2}, {L"射速", L"battery", 2},
    {L"射程", L"battery", 2}, {L"弹速", L"battery", 2},
    {L"移速", L"battery", 2}, {L"幸运", L"coin", 2},
    {L"主动充能", L"battery", 2}, {L"额外生命", L"heart", 2},
    {L"临时无敌", L"heart", 2},
    {L"主动道具槽 1", L"battery", 3}, {L"主动道具槽 2", L"battery", 3},
    {L"主动道具槽 3", L"battery", 3}, {L"饰品槽 1", L"card", 3},
    {L"饰品槽 2", L"card", 3}, {L"卡牌槽 1", L"card", 3},
    {L"卡牌槽 2", L"card", 3}, {L"胶囊槽 1", L"pill", 3},
    {L"胶囊槽 2", L"pill", 3},
}};

void SetCueBannerIfChanged(HWND edit, const wchar_t* text) {
    if (edit == nullptr || text == nullptr) return;
    std::array<wchar_t, 64> current{};
    const LRESULT available = SendMessageW(
        edit, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(current.data()),
        static_cast<LPARAM>(current.size()));
    if (available != 0 && std::wstring_view(current.data()) == text) return;
    SendMessageW(edit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(text));
}

bool ControlRectInWindow(HWND window, HWND control, RECT& result) {
    if (window == nullptr || control == nullptr || !GetWindowRect(control, &result))
        return false;
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&result), 2);
    return true;
}

RECT ModifierRefreshRect(const AppState& app) {
    RECT result{};
    bool initialized = false;
    for (HWND control : {app.modifier_items_group, app.modifier_values_group,
                         app.room_group}) {
        RECT current{};
        if (!ControlRectInWindow(app.window, control, current)) continue;
        if (!initialized) {
            result = current;
            initialized = true;
        } else {
            UnionRect(&result, &result, &current);
        }
    }
    if (!initialized) GetClientRect(app.window, &result);
    return result;
}

} // namespace

std::size_t RowIndex(ModifierRow row) noexcept {
    return static_cast<std::size_t>(row);
}

const RowDefinition& RowInfo(ModifierRow row) {
    return kRowDefinitions[RowIndex(row)];
}

int RowCategory(ModifierRow row) {
    return RowInfo(row).category;
}

bool PinRowForControl(UINT control_id, ModifierRow& row) noexcept {
    if (control_id < id_modifier_row_pin_base ||
        control_id >= id_modifier_row_pin_base + static_cast<UINT>(kModifierRowCount)) {
        return false;
    }
    row = static_cast<ModifierRow>(control_id - id_modifier_row_pin_base);
    return true;
}

void UpdateRows(AppState& app, const RowUpdateContext& context) {
    if (app.window == nullptr) return;
    for (std::size_t index = 0; index < kModifierRowCount; ++index) {
        const auto row = static_cast<ModifierRow>(index);
        const auto& controls = app.modifier_rows[index];
        if (controls.edit == nullptr) continue;
        const std::wstring display =
            mutation_rules::DisplayValue(row, context.player, context.display);
        if (GetFocus() != controls.edit && (!context.has_draft || !context.has_draft(row)))
            ui::SetText(controls.edit, display);
        const bool enabled = mutation_rules::SupportsWrite(row, context.write);
        const bool binary = row == ModifierRow::god_mode;
        ui::SetControlEnabled(controls.edit, enabled && !binary);
        ui::SetControlEnabled(controls.minus,
            enabled && !mutation_rules::ModifierRowIsGeneratedResource(row));
        ui::SetControlEnabled(controls.plus, enabled);
        const bool pin_supported = mutation_rules::ModifierRowSupportsPin(row);
        const bool action_supported = mutation_rules::ModifierRowSupportsActions(row);
        const bool pinned = pin_supported && context.is_pinned && context.is_pinned(row);
        const bool action_allowed = action_supported && context.direct_action_allowed &&
            context.direct_action_allowed(row);
        ui::SetControlEnabled(controls.pin,
            action_supported ? action_allowed : (enabled && pin_supported));
        ui::SetText(controls.pin, action_supported ? L"操作" : (pinned ? L"已固定" : L"固定"));
        ui::SetText(controls.minus, binary ? L"关" : L"−");
        ui::SetText(controls.plus, binary ? L"开" : L"+");
        std::wstring status = context.feedback ? context.feedback(row) : L"";
        const bool operation_feedback = !status.empty();
        if (status.empty()) {
            status = pinned && enabled
                ? L"已固定 · 保持当前值"
                : binary && enabled
                ? L"可修改 · 关 / 开"
                : action_supported && action_allowed
                ? L"可操作 · 查看菜单"
                : pin_supported && enabled
                ? L"可修改 · 可固定"
                : mutation_rules::LockReason(row, context.write);
        }
        // The full reason remains in the tooltip; narrow rows need a short label.
        std::wstring row_status = status;
        if (!operation_feedback && enabled && !pinned)
            row_status.clear(); // Available controls already express the idle state.
        else if (status.rfind(L"处理中", 0) == 0 || status.rfind(L"执行中", 0) == 0)
            row_status = L"执行中";
        else if (status.rfind(L"已排队", 0) == 0)
            row_status = L"已排队";
        else if (status.rfind(L"成功", 0) == 0 || status.rfind(L"已完成", 0) == 0)
            row_status = L"已完成";
        if (!row_status.empty() && (pin_supported || action_supported)) {
            if (status.find(L"连接代理") != std::wstring::npos ||
                status.find(L"当前局") != std::wstring::npos)
                row_status = L"等待游戏";
            else if (status.find(L"已固定") != std::wstring::npos)
                row_status = L"已固定";
            else if (status.find(L"可修改") != std::wstring::npos)
                row_status = L"可修改";
            else if (status.find(L"可操作") != std::wstring::npos)
                row_status = L"可操作";
        }
        // Quick rows already reserve this line in their geometry. Keep the
        // HWND present and change only its text: pending/success/expiry must
        // not repeatedly remove a child and repaint the surface underneath.
        ui::SetText(controls.status, app.portrait_quick_mode &&
            !ui_quick_panel::ShouldDisplayStatus(row_status) ? L"" : row_status);
        if (app.portrait_quick_mode && ui::IsControlShown(controls.label))
            ui::ShowControl(controls.status, true);
        if (app.modifier_tooltip != nullptr) {
            const std::wstring tooltip = std::wstring(RowInfo(row).label) +
                L"\r\n当前：" + display + L"\r\n" + status;
            if (app.modifier_tooltip_text[index] != tooltip) {
                app.modifier_tooltip_text[index] = tooltip;
                for (HWND target : {controls.edit, controls.status}) {
                    if (target == nullptr) continue;
                    TOOLINFOW info{sizeof(info)};
                    info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                    info.hwnd = app.window;
                    info.uId = reinterpret_cast<UINT_PTR>(target);
                    info.lpszText = app.modifier_tooltip_text[index].data();
                    SendMessageW(app.modifier_tooltip, TTM_UPDATETIPTEXTW, 0,
                                 reinterpret_cast<LPARAM>(&info));
                }
            }
        }
    }
}

void UpdateControls(AppState& app, const ControlUpdateContext& context) {
    if (app.window == nullptr) return;
    const commands::Context command_context{context.writable, context.advanced_mode,
        context.capabilities, context.game_context_flags, context.alive_enemies,
        context.room_index, context.previous_room_index};
    const auto allowed = [&](isaac_lens::CommandType command) {
        return commands::Evaluate(command, command_context).allowed;
    };
    for (int id : {id_add_item, id_remove_item, id_batch_add, id_batch_remove}) {
        ui::SetControlEnabled(GetDlgItem(app.window, id), context.writable);
    }
    const bool spawn_writable = allowed(isaac_lens::CommandType::room_spawn_pickup);
    for (HWND control : {GetDlgItem(app.window, id_spawn_item), app.room_enemy_edit,
                          app.room_pickup_edit, GetDlgItem(app.window, id_room_spawn_enemy)}) {
        ui::SetControlEnabled(control, spawn_writable);
    }
    // Pickup catalog owns its final method-specific gate. Do not disable then
    // re-enable that button on every heartbeat when only resource/player spawn
    // is available; a single state update must produce a single visual change.
    const bool speed_writable = allowed(isaac_lens::CommandType::run_set_speed);
    for (HWND control : {app.speed_edit, GetDlgItem(app.window, id_speed_apply),
                          GetDlgItem(app.window, id_speed_restore)}) {
        ui::SetControlEnabled(control, speed_writable);
    }
    const bool god_writable = allowed(isaac_lens::CommandType::run_set_god_mode);
    ui::SetControlEnabled(app.god_toggle, god_writable);
    ui::SetText(app.god_toggle, context.god_mode_selected ? L"关闭无敌" : L"开启无敌");

    const bool floor_room =
        (context.game_context_flags & isaac_lens::game_context_floor_room) != 0;
    const bool room_clear_writable = allowed(isaac_lens::CommandType::room_clear);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_clear), room_clear_writable);
    const bool room_previous_writable = allowed(isaac_lens::CommandType::room_previous);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_previous), room_previous_writable);
    const bool room_doors_writable = allowed(isaac_lens::CommandType::room_open_doors);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_open_doors), room_doors_writable);
    const bool room_reroll_writable = allowed(isaac_lens::CommandType::room_reroll);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_reroll), room_reroll_writable);
    const bool room_reset_writable = allowed(isaac_lens::CommandType::room_reset);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_reset), room_reset_writable);
    const bool room_teleport_writable = allowed(isaac_lens::CommandType::room_teleport);
    ui::SetControlEnabled(app.room_preset_combo, room_teleport_writable);
    ui::SetControlEnabled(app.room_target_edit, room_teleport_writable);
    ui::SetControlEnabled(GetDlgItem(app.window, id_room_teleport), room_teleport_writable);

    ui::SetControlEnabled(app.item_id_edit, context.writable);
    ui::SetControlEnabled(app.quantity_edit, context.writable);
    ui::SetControlEnabled(app.batch_edit, context.writable);
    constexpr auto resource_capabilities = commands::resource_capabilities;
    const bool resource_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_resource, context.writable, context.capabilities);
    for (HWND control : {app.resource_edit, GetDlgItem(app.window, id_resource_apply)}) {
        ui::SetControlEnabled(control, resource_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_resources,
        context.loadout_has_selection && resource_writable);
    constexpr auto health_capabilities = commands::health_capabilities;
    const bool health_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_health, context.writable, context.capabilities);
    for (HWND control : {app.health_edit, GetDlgItem(app.window, id_health_apply)}) {
        ui::SetControlEnabled(control, health_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_health,
        context.loadout_has_selection && health_writable);
    const bool charge_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_active_charge, context.writable, context.capabilities);
    for (HWND control : {app.charge_edit, GetDlgItem(app.window, id_charge_apply)}) {
        ui::SetControlEnabled(control, charge_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_charge,
        context.loadout_has_selection && charge_writable);
    const bool trinket_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_trinket, context.writable, context.capabilities);
    for (HWND control : {app.trinket_edit, GetDlgItem(app.window, id_trinket_apply)}) {
        ui::SetControlEnabled(control, trinket_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_trinkets,
        context.loadout_has_selection && trinket_writable);
    const bool card_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_card, context.writable, context.capabilities);
    const bool pill_writable = commands::EditorAllowed(
        isaac_lens::CommandType::set_pill, context.writable, context.capabilities);
    for (HWND control : {app.card_edit, GetDlgItem(app.window, id_card_apply)}) {
        ui::SetControlEnabled(control, card_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_cards,
        context.loadout_has_selection && card_writable);
    for (HWND control : {app.pill_edit, GetDlgItem(app.window, id_pill_apply)}) {
        ui::SetControlEnabled(control, pill_writable);
    }
    ui::SetControlEnabled(app.loadout_apply_pills,
        context.loadout_has_selection && pill_writable);
    constexpr std::uint64_t loadout_value_capabilities =
        resource_capabilities | health_capabilities |
        isaac_lens::mutation_capability_active_charge |
        isaac_lens::mutation_capability_trinket_layout |
        isaac_lens::mutation_capability_card_layout |
        isaac_lens::mutation_capability_pill_layout;
    // Project the complete final state once. Enabling for capability and then
    // disabling for absent selection produces WM_ENABLE/repaints every poll,
    // even though the button never becomes actionable to the user.
    ui::SetControlEnabled(app.loadout_apply_values, context.loadout_has_selection &&
        context.writable && (context.capabilities & loadout_value_capabilities) != 0);
    ui::SetControlEnabled(app.loadout_save, context.loadout_has_player);
    ui::SetControlEnabled(GetDlgItem(app.window, id_loadout_delete), context.loadout_has_selection);
    ui::SetControlEnabled(app.loadout_diff, context.loadout_has_selection && context.loadout_has_player);
    ui::SetControlEnabled(app.loadout_apply, context.loadout_has_selection && context.writable);

    const bool life_native_available =
        (context.capabilities & isaac_lens::mutation_capability_extra_lives) != 0;
    const bool life_spawn_fallback = !life_native_available &&
        (context.capabilities & isaac_lens::mutation_capability_room_spawn) != 0;
    const bool life_writable = context.writable &&
        (life_native_available || life_spawn_fallback) &&
        (!life_spawn_fallback || floor_room);
    for (HWND control : {app.life_edit, GetDlgItem(app.window, id_life_apply)}) {
        ui::SetControlEnabled(control, life_writable);
    }
    ui::SetText(GetDlgItem(app.window, id_life_apply),
                life_spawn_fallback ? L"生成 1UP" : L"应用生命");
    if (app.life_edit != nullptr) {
        SetCueBannerIfChanged(app.life_edit, life_spawn_fallback
            ? L"生成数量 1-16" : L"额外生命目标数量");
    }
    ui::SetControlEnabled(app.emergency_stop, context.connected);
    ui::SetControlEnabled(app.unload_button, context.connected);

    const bool enemy_spawn_base = context.writable &&
        (context.capabilities & isaac_lens::mutation_capability_room_spawn) != 0 &&
        floor_room;
    const bool enemy_generate_writable = enemy_spawn_base && context.enemy_has_selection;
    ui::SetControlEnabled(GetDlgItem(app.window, id_enemy_generate),
                          enemy_generate_writable);
    ui::SetControlEnabled(GetDlgItem(app.window, id_enemy_spawn_friendly),
                          enemy_generate_writable);
    ui::SetControlEnabled(GetDlgItem(app.window, id_enemy_spawn_random),
                          enemy_spawn_base);

    const bool pocket_spawn_supported = context.pocket_has_selection &&
        ((context.pocket_kind == PocketKind::pill &&
          isaac_lens::IsValidPillEffect(context.pocket_id)) ||
         (context.pocket_kind != PocketKind::pill && context.pocket_id > 0 &&
          isaac_lens::IsValidCardValue(context.pocket_id)));
    const bool pocket_write_writable = context.writable && context.pocket_has_selection &&
        ((card_writable && context.pocket_kind != PocketKind::pill) ||
         (pill_writable && context.pocket_kind == PocketKind::pill));
    const bool pocket_spawn_writable = context.writable &&
        pocket_spawn_supported &&
        (context.capabilities & isaac_lens::mutation_capability_player_pickup_spawn) != 0 &&
        floor_room;
    ui::SetControlEnabled(GetDlgItem(app.window, id_pocket_assign),
                          pocket_write_writable);
    ui::SetControlEnabled(GetDlgItem(app.window, id_pocket_spawn),
                          pocket_spawn_writable);
}

void ApplyCategory(AppState& app, int category, bool& layout_batch_active,
                   const LayoutCallback& layout_controls) {
    if (app.active_page != PageId::modifier) return;
    const bool owns_redraw_batch = !layout_batch_active;
    if (owns_redraw_batch) {
        layout_batch_active = true;
        SendMessageW(app.window, WM_SETREDRAW, FALSE, 0);
    }
    ui::SetText(app.modifier_values_group, category == 4
        ? L"房间控制 · 索引传送与流程工具"
        : L"玩家状态 · 当前值 / 即时修改 / 能力状态");
    ui::VisibilityPlan visibility;
    const auto ShowControl = [&visibility](HWND control, bool visible) {
        visibility.Set(control, visible);
    };
    const std::array<std::array<HWND, 2>, 5> groups{{
        {{app.health_label, app.health_edit}},
        {{app.resource_label, app.resource_edit}},
        {{app.speed_label, app.speed_edit}},
        {{app.charge_label, app.charge_edit}},
        {{app.room_status, app.room_capability}},
    }};
    for (const auto& group : groups) {
        for (HWND control : group) ShowControl(control, false);
    }
    for (HWND control : app.quick_resource_edits) ShowControl(control, false);
    for (HWND control : app.quick_resource_labels) ShowControl(control, false);
    for (HWND control : app.quick_resource_buttons) ShowControl(control, false);
    for (HWND control : {app.life_label, app.life_edit, app.trinket_label, app.trinket_edit,
                          app.card_label, app.card_edit, app.pill_label, app.pill_edit,
                          app.god_label, app.god_toggle, app.room_capability,
                          GetDlgItem(app.window, id_room_clear),
                          GetDlgItem(app.window, id_room_previous),
                          GetDlgItem(app.window, id_room_open_doors),
                          GetDlgItem(app.window, id_room_reroll),
                          GetDlgItem(app.window, id_room_reset),
                          GetDlgItem(app.window, id_room_entities), app.room_preset_combo, app.room_reference,
                          app.room_target_edit,
                          GetDlgItem(app.window, id_room_teleport), app.room_enemy_edit,
                          GetDlgItem(app.window, id_room_spawn_enemy),
                          GetDlgItem(app.window, id_health_apply),
                          GetDlgItem(app.window, id_life_apply),
                          GetDlgItem(app.window, id_resource_apply),
                          GetDlgItem(app.window, id_charge_apply),
                          GetDlgItem(app.window, id_trinket_apply),
                          GetDlgItem(app.window, id_card_apply),
                          GetDlgItem(app.window, id_pill_apply),
                          GetDlgItem(app.window, id_speed_apply),
                          GetDlgItem(app.window, id_speed_restore)}) {
        ShowControl(control, false);
    }
    for (const auto& row : app.modifier_rows) {
        ShowControl(row.label, false);
        ShowControl(row.edit, false);
        ShowControl(row.minus, false);
        ShowControl(row.plus, false);
        ShowControl(row.pin, false);
        ShowControl(row.status, false);
    }
    if (category >= 0 && category <= 3) {
        for (std::size_t index = 0; index < kModifierRowCount; ++index) {
            if (kRowDefinitions[index].category != category) continue;
            const auto& row = app.modifier_rows[index];
            ShowControl(row.label, true);
            ShowControl(row.edit, true);
            ShowControl(row.minus, true);
            ShowControl(row.plus, true);
            ShowControl(row.pin,
                mutation_rules::ModifierRowSupportsPin(static_cast<ModifierRow>(index)) ||
                mutation_rules::ModifierRowSupportsActions(static_cast<ModifierRow>(index)));
            ShowControl(row.status, true);
        }
    } else {
        for (HWND control : {app.room_status, app.room_capability,
                              GetDlgItem(app.window, id_room_clear),
                              GetDlgItem(app.window, id_room_previous),
                              GetDlgItem(app.window, id_room_open_doors),
                              GetDlgItem(app.window, id_room_reroll),
                              GetDlgItem(app.window, id_room_reset),
                              GetDlgItem(app.window, id_room_entities), app.room_preset_combo, app.room_reference,
                              app.room_target_edit,
                              GetDlgItem(app.window, id_room_teleport), app.room_enemy_edit,
                              GetDlgItem(app.window, id_room_spawn_enemy)}) {
            ShowControl(control, true);
        }
    }
    for (HWND control : {app.room_group, app.pickup_category, app.pickup_search, app.pickup_item,
                          app.pickup_method, app.pickup_count, app.pickup_preview, app.pickup_status,
                          app.room_pickup_edit, GetDlgItem(app.window, id_room_spawn_pickup)})
        ShowControl(control, true);
    for (HWND control : {app.modifier_items_group, app.modify_label, app.quantity_label,
                          app.item_id_edit, app.quantity_edit, app.batch_label, app.batch_edit,
                          GetDlgItem(app.window, id_add_item), GetDlgItem(app.window, id_remove_item),
                          GetDlgItem(app.window, id_spawn_item), GetDlgItem(app.window, id_batch_add),
                          GetDlgItem(app.window, id_batch_remove)}) ShowControl(control, false);
    visibility.Apply();
    if (owns_redraw_batch && layout_controls) layout_controls(app.window);
    if (owns_redraw_batch) {
        SendMessageW(app.window, WM_SETREDRAW, TRUE, 0);
        layout_batch_active = false;
        const RECT refresh = ModifierRefreshRect(app);
        RedrawWindow(app.window, &refresh, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
    }
    for (HWND tab : app.modifier_tabs) {
        if (tab != nullptr) InvalidateRect(tab, nullptr, FALSE);
    }
}

} // namespace isaac_lens::controller::modifier_ui
