#include "ui_visibility.h"

#include <vector>

#include "ui_helpers.h"
#include "ui_quick_panel.h"
#include "mutation_rules.h"
#include "modifier_ui.h"

namespace isaac_lens::controller::ui_visibility {

void Apply(AppState& app, HWND window, bool portrait_mode,
           int modifier_category, const Hooks& hooks) {
    ui::VisibilityPlan visibility;
    const auto ShowControl = [&visibility](HWND control, bool visible) {
        visibility.Set(control, visible);
    };
    const std::vector<HWND> page_controls{
        app.teleport_panel, app.trinket_panel, app.portrait_nav,
        app.item_id_edit, app.quantity_edit, GetDlgItem(window, id_add_item),
        GetDlgItem(window, id_remove_item), GetDlgItem(window, id_spawn_item),
        app.modify_label, app.quantity_label,
        app.batch_label, app.batch_edit, GetDlgItem(window, id_batch_add), GetDlgItem(window, id_batch_remove),
        app.modifier_items_group, app.modifier_values_group,
        app.room_group, app.room_status, app.room_capability,
        GetDlgItem(window, id_room_clear), GetDlgItem(window, id_room_previous),
        GetDlgItem(window, id_room_open_doors),
        GetDlgItem(window, id_room_reroll),
        GetDlgItem(window, id_room_reset),
        GetDlgItem(window, id_room_entities),
        app.room_preset_combo, app.room_reference, app.room_target_edit, GetDlgItem(window, id_room_teleport),
        app.room_enemy_edit, GetDlgItem(window, id_room_spawn_enemy),
        app.room_pickup_edit, GetDlgItem(window, id_room_spawn_pickup),
        app.pickup_category, app.pickup_search, app.pickup_item, app.pickup_method,
        app.pickup_count, app.pickup_preview, app.pickup_status,
         app.speed_label, app.speed_edit, GetDlgItem(window, id_speed_apply),
         GetDlgItem(window, id_speed_restore),
         app.god_label, app.god_toggle,
        app.resource_label, app.resource_edit, GetDlgItem(window, id_resource_apply),
        app.health_label, app.health_edit, GetDlgItem(window, id_health_apply),
        app.life_label, app.life_edit, GetDlgItem(window, id_life_apply),
        app.charge_label, app.charge_edit, GetDlgItem(window, id_charge_apply),
        app.trinket_label, app.trinket_edit, GetDlgItem(window, id_trinket_apply),
        app.card_label, app.card_edit, GetDlgItem(window, id_card_apply),
        app.pill_label, app.pill_edit, GetDlgItem(window, id_pill_apply),
        GetDlgItem(window, id_search_group), app.search_edit, app.search_results,
        app.library_filter_toggle, app.library_splitter,
        app.search_filters[0], app.search_filters[1], app.search_filters[2],
        app.search_filters[3], app.search_filters[4], app.search_filters[5],
        app.search_filters[6],
        app.search_filter_reset, app.search_filter_status, app.search_sort,
        GetDlgItem(window, id_quick_fav_filter), GetDlgItem(window, id_quick_basket_filter),
        GetDlgItem(window, id_owned_group), app.owned_items,
        GetDlgItem(window, id_info_group), app.item_header, app.item_details,
        app.detail_tabs[0], app.detail_tabs[1], app.detail_tabs[2], app.detail_tabs[3],
        app.detail_search, app.detail_clear, app.source_copy, app.detail_filter_status,
        app.detail_compact_toggle, app.detail_back, app.detail_more,
        GetDlgItem(window, id_rec_group), app.recommendations,
        app.enemy_group, app.enemy_search, app.enemy_list, app.enemy_detail, app.enemy_detail_body,
        app.enemy_detail_tabs[0], app.enemy_detail_tabs[1],
        app.enemy_detail_tabs[2], app.enemy_detail_tabs[3],
        app.enemy_variant, app.enemy_combat, app.enemy_family, app.enemy_area, app.enemy_quantity, app.enemy_generate, app.enemy_status, app.enemy_open_wiki,
        GetDlgItem(window, id_enemy_spawn_friendly), GetDlgItem(window, id_enemy_spawn_random),
        app.pocket_group, app.pocket_search, app.pocket_list, app.pocket_detail,
        app.pocket_type, app.pocket_slot, app.pocket_assign, app.pocket_spawn,
        app.pocket_status, app.pocket_tabs[0], app.pocket_tabs[1],
        app.pocket_tabs[2], app.pocket_tabs[3],
        app.modifier_tabs[0], app.modifier_tabs[1], app.modifier_tabs[2],
        app.modifier_tabs[3], app.modifier_tabs[4],
        app.quick_resource_edits[0], app.quick_resource_edits[1], app.quick_resource_edits[2],
        app.quick_resource_labels[0], app.quick_resource_labels[1], app.quick_resource_labels[2],
        app.quick_resource_buttons[0], app.quick_resource_buttons[1],
        app.quick_resource_buttons[2], app.quick_resource_buttons[3],
        app.quick_resource_buttons[4], app.quick_resource_buttons[5],
        GetDlgItem(window, id_log_group), app.game_event_filter, app.game_event_clear,
        app.game_event_status, app.game_event_list, app.game_event_label,
        app.mutation_history_label, app.runtime_log_label,
        app.history_list, app.log_list, app.history_undo, app.log_export, app.page_message,
        app.loadout_save, app.loadout_refresh, app.loadout_list, app.loadout_status,
        app.loadout_name, app.loadout_note, app.loadout_role, app.loadout_tags,
        app.loadout_field_labels[0], app.loadout_field_labels[1],
        app.loadout_field_labels[2], app.loadout_field_labels[3],
        GetDlgItem(window, id_loadout_delete),
        app.loadout_diff,
        app.loadout_apply,
        app.loadout_apply_resources,
        app.loadout_apply_health,
        app.loadout_apply_charge,
        app.loadout_apply_trinkets,
        app.loadout_apply_cards,
        app.loadout_apply_pills,
        app.loadout_apply_values,
        app.checkpoint_create, app.checkpoint_restore, app.checkpoint_auto,
        app.checkpoint_status,
        app.portrait_toggle, app.pin_toggle, app.hotkey_toggle, app.hotkey_settings,
        app.settings_status, app.diag_export, app.connection_diagnostics,
        app.library_tools, app.draft_apply, app.draft_discard, app.draft_status,
    };
    for (HWND control : page_controls) ShowControl(control, false);
    for (const auto& row : app.modifier_rows) {
        ShowControl(row.label, false);
        ShowControl(row.edit, false);
        ShowControl(row.minus, false);
        ShowControl(row.plus, false);
        ShowControl(row.pin, false);
        ShowControl(row.status, false);
    }
    for (HWND tab : app.quick_tabs) ShowControl(tab, false);
    ShowControl(app.quick_hint, false);

    // P0 修复：页面切换不应改变修改状态
    // 移除了 g_commands_stopped = false 和 CancelBatchCommand("")
    // 这些操作应该只由用户明确的"停止"或"取消"按钮触发
    if (hooks.update_mutation_controls) hooks.update_mutation_controls();

    if (portrait_mode && app.portrait_quick_mode) {
        for (HWND control : {app.build_text, app.data_text, app.state_text,
                             app.role_text, app.unload_button})
            ShowControl(control, false);
        ShowControl(GetDlgItem(window, id_nav_group), false);
        for (HWND navigation : app.nav_buttons) ShowControl(navigation, false);
        for (HWND control : {app.process_text, app.agent_text, app.page_title,
                             app.inject_button, app.emergency_stop,
                             GetDlgItem(window, id_refresh), app.portrait_toggle,
                             app.pin_toggle, app.portrait_nav})
            ShowControl(control, true);
        ShowControl(app.quick_hint, true);
        ShowControl(app.global_search_button, false);
        for (HWND tab : app.quick_tabs) ShowControl(tab, true);
        for (ModifierRow value : ui_quick_panel::Rows(app)) {
            const auto& row = app.modifier_rows[static_cast<std::size_t>(value)];
            for (HWND control : {row.label, row.edit, row.minus, row.plus})
                ShowControl(control, true);
            ShowControl(row.status, true);
            ShowControl(row.pin, mutation_rules::ModifierRowSupportsPin(value) ||
                mutation_rules::ModifierRowSupportsActions(value));
        }
        if (app.quick_tab == 0 || app.quick_tab == 3)
            ShowControl(GetDlgItem(window, id_room_previous), true);
        if (app.quick_tab == 3) {
            ShowControl(app.room_status, true);
            for (int id : {id_room_clear, id_room_open_doors, id_room_reset,
                           id_room_reroll, id_room_entities})
                ShowControl(GetDlgItem(window, id), true);
        }
        visibility.Apply();
        return;
    }

    bool apply_modifier_category = false;
    bool update_history_undo = false;

    if (app.active_page == PageId::teleport) {
        ShowControl(app.teleport_panel, true);
    } else if (app.active_page == PageId::trinkets) {
        ShowControl(app.trinket_panel, true);
    } else if (app.active_page == PageId::overview) {
        for (HWND control : {GetDlgItem(window, id_owned_group), app.owned_items,
                             GetDlgItem(window, id_info_group), app.item_header, app.item_details,
                             app.detail_tabs[0], app.detail_tabs[1], app.detail_tabs[2], app.detail_tabs[3],
                             app.detail_search, app.detail_filter_status, app.detail_more}) ShowControl(control, true);
    } else if (app.active_page == PageId::library) {
        for (HWND control : {GetDlgItem(window, id_search_group), app.search_edit, app.search_results,
                             app.library_filter_toggle, app.library_splitter, app.library_tools,
                             GetDlgItem(window, id_batch_add), GetDlgItem(window, id_batch_remove),
                             GetDlgItem(window, id_quick_fav_filter), GetDlgItem(window, id_quick_basket_filter),
                             app.search_filters[0], app.search_filters[1], app.search_filters[2],
                             app.search_filters[3], app.search_filters[4], app.search_filters[5],
                             app.search_filters[6],
                             app.search_filter_reset, app.search_filter_status, app.search_sort,
                             GetDlgItem(window, id_info_group), app.item_header, app.item_details,
                             app.detail_tabs[0], app.detail_tabs[1], app.detail_tabs[2], app.detail_tabs[3],
                             app.detail_search, app.detail_filter_status, app.detail_more})
            ShowControl(control, true);
        if (!app.library_filters_expanded) {
            // 默认精简视图保留「品质」与「排序」以及结果计数，仅将二级多维条件收进抽屉
            for (HWND control : {app.search_filters[1], app.search_filters[2],
                                 app.search_filters[3], app.search_filters[4], app.search_filters[5],
                                 app.search_filters[6], app.search_filter_reset}) {
                ShowControl(control, false);
            }
        }
    } else if (app.active_page == PageId::recommendations) {
        for (HWND control : {GetDlgItem(window, id_rec_group), app.recommendations,
                             GetDlgItem(window, id_info_group), app.item_header, app.item_details,
                             app.detail_tabs[0], app.detail_tabs[1], app.detail_tabs[2], app.detail_tabs[3],
                             app.detail_search, app.detail_filter_status, app.detail_more})
            ShowControl(control, true);
    } else if (app.active_page == PageId::enemies) {
        for (HWND control : {app.enemy_group, app.enemy_search, app.enemy_list, app.enemy_detail,
                             app.enemy_detail_body, app.enemy_detail_tabs[0], app.enemy_detail_tabs[1],
                             app.enemy_detail_tabs[2], app.enemy_detail_tabs[3],
                             app.enemy_variant, app.enemy_combat, app.enemy_family, app.enemy_area, app.enemy_quantity, app.enemy_generate, app.enemy_status,
                             app.enemy_open_wiki, GetDlgItem(window, id_enemy_spawn_friendly), GetDlgItem(window, id_enemy_spawn_random)})
            ShowControl(control, true);
    } else if (app.active_page == PageId::pocket) {
        for (HWND control : {app.pocket_group, app.pocket_search, app.pocket_list, app.pocket_detail,
                             app.pocket_type, app.pocket_slot, app.pocket_assign, app.pocket_spawn,
                             app.pocket_status, app.pocket_tabs[0], app.pocket_tabs[1],
                             app.pocket_tabs[2], app.pocket_tabs[3]}) ShowControl(control, true);
    } else if (app.active_page == PageId::loadouts) {
        ShowControl(app.page_message, true);
        ShowControl(app.loadout_save, true);
        ShowControl(app.loadout_refresh, true);
        ShowControl(GetDlgItem(window, id_loadout_delete), true);
        ShowControl(app.loadout_diff, true);
        ShowControl(app.loadout_apply, true);
        ShowControl(app.loadout_apply_resources, true);
        ShowControl(app.loadout_apply_health, true);
        ShowControl(app.loadout_apply_charge, true);
        ShowControl(app.loadout_apply_trinkets, true);
        ShowControl(app.loadout_apply_cards, true);
        ShowControl(app.loadout_apply_pills, true);
        ShowControl(app.loadout_apply_values, true);
        ShowControl(app.checkpoint_create, true);
        ShowControl(app.checkpoint_restore, true);
        ShowControl(app.checkpoint_auto, true);
        ShowControl(app.checkpoint_status, true);
        ShowControl(app.loadout_name, true);
        ShowControl(app.loadout_note, true);
        ShowControl(app.loadout_role, true);
        ShowControl(app.loadout_tags, true);
        for (HWND label : app.loadout_field_labels) ShowControl(label, true);
        ShowControl(app.loadout_list, true);
        ShowControl(app.loadout_status, true);
    } else if (app.active_page == PageId::modifier) {
        for (HWND control : {app.room_group, app.modifier_values_group,
                             app.pickup_category, app.pickup_search, app.pickup_item,
                             app.pickup_method, app.pickup_count, app.pickup_preview, app.pickup_status,
                             app.room_pickup_edit, GetDlgItem(window, id_room_spawn_pickup)})
            ShowControl(control, true);
        for (HWND tab : app.modifier_tabs) ShowControl(tab, true);
        for (std::size_t index = 0; index < app.modifier_rows.size(); ++index) {
            if (modifier_ui::RowCategory(static_cast<ModifierRow>(index)) != modifier_category)
                continue;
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
        if (modifier_category == 4) {
            for (HWND control : {app.room_status,
                                  app.room_capability, GetDlgItem(window, id_room_clear),
                                  GetDlgItem(window, id_room_previous),
                                  GetDlgItem(window, id_room_open_doors),
                                  GetDlgItem(window, id_room_reroll),
                                  GetDlgItem(window, id_room_reset),
                                  GetDlgItem(window, id_room_entities),
                                  app.room_preset_combo, app.room_reference,
                                  app.room_target_edit, GetDlgItem(window, id_room_teleport),
                                  app.room_enemy_edit, GetDlgItem(window, id_room_spawn_enemy)})
                ShowControl(control, true);
        }
        apply_modifier_category = true;
    } else if (app.active_page == PageId::history) {
        ShowControl(GetDlgItem(window, id_log_group), true);
        ShowControl(app.game_event_filter, true);
        ShowControl(app.game_event_clear, true);
        ShowControl(app.game_event_status, true);
        ShowControl(app.game_event_list, true);
        ShowControl(app.game_event_label, true);
        ShowControl(app.mutation_history_label, true);
        ShowControl(app.runtime_log_label, true);
        ShowControl(app.history_list, true);
        ShowControl(app.log_list, true);
        ShowControl(app.history_undo, true);
        ShowControl(app.log_export, true);
        update_history_undo = true;
    } else if (app.active_page == PageId::settings) {
        ShowControl(app.page_message, true);
        ShowControl(app.portrait_toggle, true);
        ShowControl(app.pin_toggle, true);
        ShowControl(app.hotkey_toggle, true);
        ShowControl(app.hotkey_settings, true);
        ShowControl(app.settings_status, true);
        ShowControl(app.diag_export, true);
        ShowControl(app.connection_diagnostics, true);
    } else {
        ShowControl(app.page_message, true);
    }
    if (portrait_mode) {
        ShowControl(GetDlgItem(window, id_nav_group), false);
        for (HWND navigation : app.nav_buttons) ShowControl(navigation, false);
        for (HWND control : {app.process_text, app.agent_text,
                             app.inject_button,
                             app.unload_button, app.emergency_stop,
                             GetDlgItem(window, id_refresh), app.portrait_nav,
                             app.portrait_toggle, app.global_search_button})
            ShowControl(control, true);
        ShowControl(app.page_title, false);
        for (HWND control : {app.build_text, app.data_text,
                             app.state_text, app.role_text})
            ShowControl(control, false);
    } else {
        ShowControl(app.page_title, true);
    }
    ShowControl(app.quick_hint, true);
    if (!app.detail_has_selection &&
        (app.active_page == PageId::overview || app.active_page == PageId::library ||
         app.active_page == PageId::recommendations)) {
        ShowControl(app.item_header, false);
        for (HWND tab : app.detail_tabs) ShowControl(tab, false);
        ShowControl(app.detail_search, false);
        ShowControl(app.detail_filter_status, false);
    }
    visibility.Apply();
    // Category visibility is a second, narrower layer. Apply it only after
    // the page transition so its final choices are not overwritten.
    if (apply_modifier_category && hooks.apply_modifier_category)
        hooks.apply_modifier_category();
    if (update_history_undo && hooks.update_history_undo_control)
        hooks.update_history_undo_control();
}

void ApplyQuickTab(AppState& app, HWND window, int previous_tab) {
    if (previous_tab == app.quick_tab) return;
    ui::VisibilityPlan visibility;
    const auto set_row = [&visibility, &app](ModifierRow value, bool visible) {
        const auto& row = app.modifier_rows[static_cast<std::size_t>(value)];
        for (HWND control : {row.label, row.edit, row.minus, row.plus})
            visibility.Set(control, visible);
        visibility.Set(row.status, visible);
        visibility.Set(row.pin, visible &&
            (mutation_rules::ModifierRowSupportsPin(value) ||
             mutation_rules::ModifierRowSupportsActions(value)));
    };
    for (ModifierRow value : ui_quick_panel::Rows(previous_tab)) set_row(value, false);
    for (ModifierRow value : ui_quick_panel::Rows(app.quick_tab)) set_row(value, true);

    visibility.Set(GetDlgItem(window, id_room_previous),
                   app.quick_tab == 0 || app.quick_tab == 3);
    visibility.Set(app.room_status, app.quick_tab == 3);
    for (int id : {id_room_clear, id_room_open_doors, id_room_reset,
                   id_room_reroll, id_room_entities})
        visibility.Set(GetDlgItem(window, id), app.quick_tab == 3);
    visibility.Apply();
}

} // namespace isaac_lens::controller::ui_visibility
