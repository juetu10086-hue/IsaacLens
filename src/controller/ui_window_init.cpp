#include "ui_window_init.h"

#include <CommCtrl.h>
#include <Uxtheme.h>

#include <vector>
#include "ui_control_style.h"
#include "ui_control_routing.h"
#include "ui_dark_theme.h"

namespace isaac_lens::controller::ui_window_init {

void Initialize(AppState& app, HWND window, UINT& dpi, HMODULE* rich_edit_module,
                const Hooks& hooks, const TimerIds& timers) {
    if (hooks.attach_message_channels) hooks.attach_message_channels(window);
        const UINT window_dpi = GetDpiForWindow(window);
    if (window_dpi != 0 && window_dpi != dpi) {
        dpi = window_dpi;
        if (hooks.create_ui_fonts) static_cast<void>(hooks.create_ui_fonts());
    }
        isaac_lens::controller::ui::CreateControllerControls(
        app, window, dpi, rich_edit_module, hooks.creation);
        const auto scale_h = [dpi](int px) { return MulDiv(px, static_cast<int>(dpi), 96); };
        SendMessageW(app.search_results, LB_SETITEMHEIGHT, 0, scale_h(38));
        SendMessageW(app.owned_items, LB_SETITEMHEIGHT, 0, scale_h(38));
        SendMessageW(app.recommendations, LB_SETITEMHEIGHT, 0, scale_h(62));
        SendMessageW(app.history_list, LB_SETITEMHEIGHT, 0, scale_h(42));
        SendMessageW(app.game_event_list, LB_SETITEMHEIGHT, 0, scale_h(42));
        SendMessageW(app.log_list, LB_SETITEMHEIGHT, 0, scale_h(34));
        SendMessageW(app.loadout_list, LB_SETITEMHEIGHT, 0, scale_h(30));
        SendMessageW(app.enemy_list, LB_SETITEMHEIGHT, 0, scale_h(58));
        std::vector<HWND> controls{
            app.process_text, app.build_text, app.agent_text, app.role_text, app.data_text,
            app.state_text, app.player_selector, GetDlgItem(window, id_refresh),
            app.inject_button, app.unload_button, app.emergency_stop,
            app.item_id_edit, app.quantity_label, app.quantity_edit,
            GetDlgItem(window, id_add_item), GetDlgItem(window, id_remove_item),
            GetDlgItem(window, id_spawn_item),
            app.batch_label, app.batch_edit, GetDlgItem(window, id_batch_add),
            GetDlgItem(window, id_batch_remove), GetDlgItem(window, id_search_group), app.search_edit,
            app.resource_label, app.resource_edit, GetDlgItem(window, id_resource_apply),
            app.health_label, app.health_edit, GetDlgItem(window, id_health_apply),
            app.life_label, app.life_edit, GetDlgItem(window, id_life_apply),
            app.charge_label, app.charge_edit, GetDlgItem(window, id_charge_apply),
            app.trinket_label, app.trinket_edit, GetDlgItem(window, id_trinket_apply),
            app.card_label, app.card_edit, GetDlgItem(window, id_card_apply),
            app.pill_label, app.pill_edit, GetDlgItem(window, id_pill_apply),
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
            app.search_results, app.search_filters[0], app.search_filters[1], app.search_filters[2],
            app.search_filters[3], app.search_filters[4], app.search_filters[5],
            app.search_filters[6],
            app.search_filter_reset, app.search_filter_status, app.search_sort,
            app.library_filter_toggle, app.library_splitter,
            GetDlgItem(window, id_owned_group), app.owned_items,
            GetDlgItem(window, id_info_group), app.item_header, app.item_details,
            app.detail_search, app.detail_clear, app.source_copy, app.detail_filter_status,
            app.detail_compact_toggle, app.detail_back,
            GetDlgItem(window, id_rec_group),
            app.recommendations, app.enemy_group, app.enemy_search, app.enemy_list, app.enemy_detail,
            app.enemy_detail_body,
            app.enemy_variant, app.enemy_combat, app.enemy_family, app.enemy_area, app.enemy_quantity, app.enemy_generate, app.enemy_status, app.enemy_open_wiki,
            app.pocket_group, app.pocket_search, app.pocket_list, app.pocket_detail,
            app.pocket_type, app.pocket_slot, app.pocket_assign, app.pocket_spawn,
            app.pocket_status,
            GetDlgItem(window, id_log_group), app.game_event_filter, app.game_event_clear,
            app.game_event_status, app.game_event_list, app.game_event_label,
            app.mutation_history_label, app.runtime_log_label,
            app.history_undo, app.log_export, app.history_list, app.log_list,
            GetDlgItem(window, id_nav_group), app.portrait_nav, app.page_title, app.page_message,
            app.quick_hint,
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
            app.modify_label,
            app.quantity_label,
            app.modifier_tabs[0], app.modifier_tabs[1], app.modifier_tabs[2],
            app.modifier_tabs[3], app.modifier_tabs[4],
            app.quick_resource_edits[0], app.quick_resource_edits[1], app.quick_resource_edits[2],
            app.quick_resource_labels[0], app.quick_resource_labels[1], app.quick_resource_labels[2],
            app.quick_resource_buttons[0], app.quick_resource_buttons[1],
            app.quick_resource_buttons[2], app.quick_resource_buttons[3],
            app.quick_resource_buttons[4], app.quick_resource_buttons[5],
            app.portrait_toggle, app.pin_toggle, app.hotkey_toggle, app.hotkey_settings,
            app.global_search_button,
            app.settings_status, app.diag_export, app.connection_diagnostics,
            app.library_tools, app.draft_apply, app.draft_discard, app.draft_status,
        };
        controls.insert(controls.end(), app.detail_tabs.begin(), app.detail_tabs.end());
        controls.insert(controls.end(), app.enemy_detail_tabs.begin(), app.enemy_detail_tabs.end());
        controls.insert(controls.end(), app.pocket_tabs.begin(), app.pocket_tabs.end());
        controls.insert(controls.end(), app.modifier_tabs.begin(), app.modifier_tabs.end());
        controls.insert(controls.end(), app.quick_tabs.begin(), app.quick_tabs.end());
        for (HWND control : controls) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(hooks.body_font), TRUE);
        }
        for (HWND navigation : app.nav_buttons)
            SendMessageW(navigation, WM_SETFONT, reinterpret_cast<WPARAM>(hooks.heading_font), TRUE);
        SendMessageW(app.page_title, WM_SETFONT, reinterpret_cast<WPARAM>(hooks.title_font), TRUE);
        SendMessageW(app.item_id_edit, WM_SETFONT, reinterpret_cast<WPARAM>(hooks.mono_font), TRUE);
        SendMessageW(app.quantity_edit, WM_SETFONT, reinterpret_cast<WPARAM>(hooks.mono_font), TRUE);
        for (int group_id : {id_nav_group, id_search_group, id_owned_group, id_info_group, id_rec_group, id_log_group,
                             id_modifier_items_group, id_modifier_values_group, id_room_group, id_enemy_group, id_pocket_group}) {
            if (const HWND group = GetDlgItem(window, group_id))
                SetWindowPos(group, HWND_BOTTOM, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        for (HWND dark_control : {app.item_id_edit, app.quantity_edit, app.batch_edit, app.search_edit,
                                  app.detail_search, app.search_results,
                                  app.owned_items, app.item_details,
                                  app.library_filter_toggle, app.detail_compact_toggle,
                                  app.recommendations, app.game_event_filter, app.game_event_clear,
                                  app.game_event_list, app.history_undo, app.log_export,
                                  app.history_list, app.log_list,
                                  app.enemy_search, app.enemy_list, app.enemy_detail, app.enemy_detail_body,
            app.enemy_variant, app.enemy_combat, app.enemy_family, app.enemy_area,
                                  app.pickup_category, app.pickup_search, app.pickup_item,
                                  app.pickup_method, app.pickup_count,
                                  app.room_preset_combo, app.room_reference,
                                  app.enemy_quantity, app.enemy_generate,
                                  app.pocket_search, app.pocket_list, app.pocket_detail,
                                  app.pocket_type, app.pocket_slot, app.pocket_assign, app.pocket_spawn,
                                  app.quick_resource_edits[0], app.quick_resource_edits[1], app.quick_resource_edits[2],
                                  app.loadout_list, app.loadout_name, app.loadout_note,
                                  app.loadout_role, app.loadout_tags, app.loadout_diff,
                                  app.loadout_apply, app.loadout_apply_resources,
                                  app.loadout_apply_health, app.loadout_apply_charge,
                                  app.loadout_apply_trinkets, app.loadout_apply_cards,
                                  app.loadout_apply_pills, app.loadout_apply_values, app.diag_export}) {
            SetWindowTheme(dark_control, L"DarkMode_Explorer", nullptr);
        }
        isaac_lens::controller::ui::dark::AllowDarkWindow(window);
        SetWindowTheme(app.player_selector, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(app.source_copy, L"DarkMode_Explorer", nullptr);
        EnumChildWindows(window, [](HWND child, LPARAM parent) -> BOOL {
            if (GetParent(child) != reinterpret_cast<HWND>(parent)) return TRUE;
            // 确保所有同级子控件均携带 WS_CLIPSIBLINGS，防止底部分组框重绘时盖住上层按钮
            const LONG_PTR style = GetWindowLongPtrW(child, GWL_STYLE);
            if ((style & WS_CLIPSIBLINGS) == 0) {
                SetWindowLongPtrW(child, GWL_STYLE, style | WS_CLIPSIBLINGS);
            }
            if (isaac_lens::controller::ui::IsGroupControl(GetDlgCtrlID(child))) {
                struct PassiveGroup {
                    static LRESULT CALLBACK Proc(HWND control, UINT message, WPARAM wp, LPARAM lp,
                                                 UINT_PTR sid, DWORD_PTR) {
                        if (message == WM_NCDESTROY) {
                            RemoveWindowSubclass(control, Proc, sid);
                        }
                        if (message == WM_NCHITTEST) return HTTRANSPARENT;
                        if (message == WM_ERASEBKGND) return 1;
                        return DefSubclassProc(control, message, wp, lp);
                    }
                };
                SetWindowSubclass(child, PassiveGroup::Proc, 910, 0);
            } else {
                isaac_lens::controller::ui::controls::InstallControlFeedback(child, true);
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(window));
        if (hooks.apply_ui_fonts) hooks.apply_ui_fonts(window);
        if (hooks.initialize_offline_data) hooks.initialize_offline_data();
        if (hooks.initialize_view_state) hooks.initialize_view_state(window);
        SetTimer(window, timers.icon_warmup, 50, nullptr);
        PostMessageW(window, WM_COMMAND, MAKEWPARAM(timers.refresh_command, BN_CLICKED), 0);
}

} // namespace isaac_lens::controller::ui_window_init
