#include "ui_command_router.h"

#include <climits>
#include <utility>
#include "item_library_controls.h"

namespace isaac_lens::controller::ui_commands {
namespace {

bool IsComboSelectionChange(int notification) noexcept {
    return notification == CBN_SELCHANGE;
}

} // namespace

bool Handle(WPARAM w_param, LPARAM l_param, Context& context) {
    if (context.app == nullptr) return false;
    AppState& app = *context.app;
    const int command_id = LOWORD(w_param);
    const int command_notification = HIWORD(w_param);
    const bool combo_selection_changed = IsComboSelectionChange(command_notification);

    if (command_id == id_portrait_nav && combo_selection_changed &&
        app.portrait_nav != nullptr) {
        const LRESULT selected = SendMessageW(app.portrait_nav, CB_GETCURSEL, 0, 0);
        const LRESULT page = selected == CB_ERR ? CB_ERR :
            SendMessageW(app.portrait_nav, CB_GETITEMDATA, selected, 0);
        if (selected != CB_ERR && page == -1 &&
            context.presentation.show_quick_portrait) {
            context.presentation.show_quick_portrait();
            return true;
        }
        if (page >= static_cast<LRESULT>(PageId::overview) &&
            page <= static_cast<LRESULT>(PageId::trinkets) &&
            context.presentation.activate_page) {
            context.presentation.activate_page(static_cast<PageId>(page));
        }
        return true;
    }

    if (command_id == id_enemy_variant && combo_selection_changed) {
        const HWND combo = reinterpret_cast<HWND>(l_param);
        const LRESULT selection = combo != nullptr
            ? SendMessageW(combo, CB_GETCURSEL, 0, 0)
            : SendMessageW(app.enemy_variant, CB_GETCURSEL, 0, 0);
        if (selection >= 0 && selection <= 3 && context.enemy_filter_selection != nullptr) {
            *context.enemy_filter_selection = static_cast<int>(selection);
        }
        if (context.presentation.refresh_enemy) context.presentation.refresh_enemy();
        return true;
    }
    if ((command_id == id_enemy_combat || command_id == id_enemy_family ||
         command_id == id_enemy_area) &&
        combo_selection_changed) {
        const HWND combo = reinterpret_cast<HWND>(l_param);
        const LRESULT selection = combo != nullptr
            ? SendMessageW(combo, CB_GETCURSEL, 0, 0) : CB_ERR;
        int* target = command_id == id_enemy_combat
            ? context.enemy_combat_filter_selection
            : command_id == id_enemy_family
                ? context.enemy_family_filter_selection
                : context.enemy_area_filter_selection;
        if (target != nullptr && selection >= 0) *target = static_cast<int>(selection);
        if (context.presentation.refresh_enemy) context.presentation.refresh_enemy();
        return true;
    }
    if (command_id == id_pocket_type && combo_selection_changed) {
        const HWND combo = reinterpret_cast<HWND>(l_param);
        const LRESULT selection = combo != nullptr
            ? SendMessageW(combo, CB_GETCURSEL, 0, 0)
            : SendMessageW(app.pocket_type, CB_GETCURSEL, 0, 0);
        if (selection >= 0 && selection <= 3 && context.pocket_filter_selection != nullptr) {
            *context.pocket_filter_selection = static_cast<int>(selection);
        }
        if (context.presentation.refresh_pocket) context.presentation.refresh_pocket();
        return true;
    }
    if (command_id == id_game_event_filter && combo_selection_changed) {
        const HWND combo = reinterpret_cast<HWND>(l_param) != nullptr
            ? reinterpret_cast<HWND>(l_param) : app.game_event_filter;
        const LRESULT selection = combo == nullptr
            ? CB_ERR : SendMessageW(combo, CB_GETCURSEL, 0, 0);
        if (selection >= 0 &&
            selection < static_cast<LRESULT>(game_events::Filter::count) &&
            context.game_event_filter != nullptr) {
            *context.game_event_filter = static_cast<game_events::Filter>(selection);
        }
        if (context.presentation.refresh_game_events)
            context.presentation.refresh_game_events();
        return true;
    }
    if (command_id == id_pickup_category && combo_selection_changed) {
        if (context.presentation.pickup_category_changed)
            context.presentation.pickup_category_changed();
        return true;
    }
    if (command_id == id_pickup_search && command_notification == EN_CHANGE) {
        if (context.presentation.pickup_search_changed)
            context.presentation.pickup_search_changed();
        return true;
    }
    if (command_id == id_pickup_item && combo_selection_changed) {
        if (context.presentation.pickup_entry_changed)
            context.presentation.pickup_entry_changed();
        return true;
    }
    if (command_id == id_pickup_method && combo_selection_changed) {
        if (context.presentation.pickup_method_changed)
            context.presentation.pickup_method_changed();
        return true;
    }
    if (command_id == id_room_preset_combo && combo_selection_changed) {
        const HWND combo = reinterpret_cast<HWND>(l_param);
        const HWND source = combo != nullptr ? combo : app.room_preset_combo;
        const LRESULT selection = source != nullptr
            ? SendMessageW(source, CB_GETCURSEL, 0, 0) : CB_ERR;
        if (selection > 0 && app.room_target_edit != nullptr) {
            const LRESULT data = SendMessageW(source, CB_GETITEMDATA,
                                              static_cast<WPARAM>(selection), 0);
            // -1 is a valid room index, so do not use CB_ERR as a value
            // sentinel here; the selection index already excludes the
            // placeholder row.
            if (data != static_cast<LRESULT>(-1000000)) {
                SetWindowTextW(app.room_target_edit, std::to_wstring(static_cast<int>(data)).c_str());
            }
        }
        return true;
    }

    if (command_notification == BN_CLICKED) {
        const int clicked_control = command_id;
        if (clicked_control >= id_quick_tab_common &&
            clicked_control <= id_quick_tab_room) {
            if (context.presentation.select_quick_tab)
                context.presentation.select_quick_tab(clicked_control - id_quick_tab_common);
            return true;
        }
        if (clicked_control >= id_modifier_row_pin_base &&
            clicked_control < id_modifier_row_pin_base + static_cast<int>(kModifierRowCount)) {
            if (context.mutation.modifier_pin) context.mutation.modifier_pin(static_cast<ModifierRow>(
                clicked_control - id_modifier_row_pin_base));
            return true;
        }
        if (clicked_control >= id_modifier_row_minus_base &&
            clicked_control < id_modifier_row_minus_base + static_cast<int>(kModifierRowCount)) {
            if (context.mutation.modifier_action) context.mutation.modifier_action(static_cast<ModifierRow>(
                clicked_control - id_modifier_row_minus_base), -1);
            return true;
        }
        if (clicked_control >= id_modifier_row_plus_base &&
            clicked_control < id_modifier_row_plus_base + static_cast<int>(kModifierRowCount)) {
            if (context.mutation.modifier_action) context.mutation.modifier_action(static_cast<ModifierRow>(
                clicked_control - id_modifier_row_plus_base), 1);
            return true;
        }

        switch (command_id) {
        case id_refresh: if (context.system.refresh_target) context.system.refresh_target(); break;
        case id_inject: if (context.system.start_injection) context.system.start_injection(); break;
        case id_unload: if (context.system.request_unload) context.system.request_unload(); break;
        case id_emergency_stop: if (context.system.emergency_stop) context.system.emergency_stop(); break;
        case id_add_item:
            if (context.mutation.collectible_command) context.mutation.collectible_command(isaac_lens::CommandType::add_collectible);
            break;
        case id_remove_item:
            if (context.mutation.collectible_command) context.mutation.collectible_command(isaac_lens::CommandType::remove_collectible);
            break;
        case id_spawn_item: if (context.mutation.spawn_collectible) context.mutation.spawn_collectible(); break;
        case id_room_clear: if (context.room.clear_room) context.room.clear_room(); break;
        case id_room_previous: if (context.room.previous_room) context.room.previous_room(); break;
        case id_room_open_doors: if (context.room.open_doors) context.room.open_doors(); break;
        case id_room_reroll: if (context.room.reroll_room) context.room.reroll_room(); break;
        case id_room_reset: if (context.room.reset_room) context.room.reset_room(); break;
        case id_room_teleport: if (context.room.teleport_room) context.room.teleport_room(); break;
        case id_room_spawn_enemy: if (context.room.spawn_enemy) context.room.spawn_enemy(); break;
        case id_enemy_generate: if (context.room.spawn_selected_enemy) context.room.spawn_selected_enemy(); break;
        case id_enemy_spawn_friendly: if (context.room.spawn_selected_enemy_friendly) context.room.spawn_selected_enemy_friendly(); break;
        case id_enemy_spawn_random: if (context.room.spawn_random_enemy) context.room.spawn_random_enemy(); break;
        case id_quick_fav_filter: if (context.presentation.toggle_quick_fav_filter) context.presentation.toggle_quick_fav_filter(); break;
        case id_quick_basket_filter: if (context.presentation.toggle_quick_basket_filter) context.presentation.toggle_quick_basket_filter(); break;
        case id_enemy_open_wiki: if (context.presentation.open_enemy_wiki) context.presentation.open_enemy_wiki(); break;
        case id_enemy_tab_summary:
            if (context.enemy_detail_tab) *context.enemy_detail_tab = EnemyDetailTab::summary;
            if (context.presentation.show_enemy_details && context.selected_enemy_index)
                context.presentation.show_enemy_details(*context.selected_enemy_index);
            break;
        case id_enemy_tab_behavior:
            if (context.enemy_detail_tab) *context.enemy_detail_tab = EnemyDetailTab::behavior;
            if (context.presentation.show_enemy_details && context.selected_enemy_index)
                context.presentation.show_enemy_details(*context.selected_enemy_index);
            break;
        case id_enemy_tab_data:
            if (context.enemy_detail_tab) *context.enemy_detail_tab = EnemyDetailTab::data;
            if (context.presentation.show_enemy_details && context.selected_enemy_index)
                context.presentation.show_enemy_details(*context.selected_enemy_index);
            break;
        case id_enemy_tab_source:
            if (context.enemy_detail_tab) *context.enemy_detail_tab = EnemyDetailTab::source;
            if (context.presentation.show_enemy_details && context.selected_enemy_index)
                context.presentation.show_enemy_details(*context.selected_enemy_index);
            break;
        case id_room_spawn_pickup: if (context.room.spawn_basic_pickup) context.room.spawn_basic_pickup(); break;
        case id_room_entities: if (context.room.inspect_entities) context.room.inspect_entities(); break;
        case id_speed_apply: if (context.mutation.apply_speed) context.mutation.apply_speed(); break;
        case id_speed_restore: if (context.mutation.restore_speed) context.mutation.restore_speed(); break;
        case id_god_toggle: if (context.mutation.toggle_god_mode) context.mutation.toggle_god_mode(); break;
        case id_loadout_save: if (context.loadout.save) context.loadout.save(); break;
        case id_loadout_refresh: if (context.loadout.refresh) context.loadout.refresh(); break;
        case id_loadout_delete: if (context.loadout.remove) context.loadout.remove(); break;
        case id_loadout_diff: if (context.loadout.preview_diff) context.loadout.preview_diff(); break;
        case id_loadout_apply: if (context.loadout.apply_items) context.loadout.apply_items(); break;
        case id_loadout_apply_resources: if (context.loadout.apply_resources) context.loadout.apply_resources(); break;
        case id_loadout_apply_health: if (context.loadout.apply_health) context.loadout.apply_health(); break;
        case id_loadout_apply_charge: if (context.loadout.apply_charge) context.loadout.apply_charge(); break;
        case id_loadout_apply_trinkets: if (context.loadout.apply_trinkets) context.loadout.apply_trinkets(); break;
        case id_loadout_apply_cards: if (context.loadout.apply_cards) context.loadout.apply_cards(); break;
        case id_loadout_apply_pills: if (context.loadout.apply_pills) context.loadout.apply_pills(); break;
        case id_loadout_apply_values: if (context.loadout.apply_values) context.loadout.apply_values(); break;
        case id_checkpoint_create: if (context.loadout.create_checkpoint) context.loadout.create_checkpoint(); break;
        case id_checkpoint_restore: if (context.loadout.restore_checkpoint) context.loadout.restore_checkpoint(); break;
        case id_checkpoint_auto: if (context.loadout.toggle_auto_checkpoint) context.loadout.toggle_auto_checkpoint(); break;
        case id_batch_add: if (context.mutation.batch_add) context.mutation.batch_add(); break;
        case id_batch_remove: if (context.mutation.batch_remove) context.mutation.batch_remove(); break;
        case id_resource_apply: if (context.mutation.apply_resources) context.mutation.apply_resources(); break;
        case id_health_apply: if (context.mutation.apply_health) context.mutation.apply_health(); break;
        case id_life_apply: if (context.mutation.apply_life) context.mutation.apply_life(); break;
        case id_charge_apply: if (context.mutation.apply_charge) context.mutation.apply_charge(); break;
        case id_trinket_apply: if (context.mutation.apply_trinket) context.mutation.apply_trinket(); break;
        case id_card_apply: if (context.mutation.apply_card) context.mutation.apply_card(); break;
        case id_pill_apply: if (context.mutation.apply_pill) context.mutation.apply_pill(); break;
        case id_context_add_item:
        case id_context_remove_item:
            if (context.context_item_id && *context.context_item_id > 0 &&
                context.mutation.context_collectible_command) {
                context.mutation.context_collectible_command(
                    command_id == id_context_add_item
                        ? isaac_lens::CommandType::add_collectible
                        : isaac_lens::CommandType::remove_collectible,
                    *context.context_item_id);
            } else if (context.system.post_log) {
                context.system.post_log(L"单项道具操作未开始：当前没有选中的有效道具。");
            }
            break;
        case id_context_details: if (context.presentation.show_context_details) context.presentation.show_context_details(); break;
        case id_history_undo: if (context.system.undo_last) context.system.undo_last(); break;
        case id_game_event_clear:
            if (context.system.clear_game_events) context.system.clear_game_events();
            break;
        case id_log_export: if (context.system.export_log) context.system.export_log(); break;
        case id_diag_export: if (context.system.export_diagnostics) context.system.export_diagnostics(); break;
        case id_nav_overview: if (context.presentation.activate_page) context.presentation.activate_page(PageId::overview); break;
        case id_nav_library: if (context.presentation.activate_page) context.presentation.activate_page(PageId::library); break;
        case id_nav_trinkets: if (context.presentation.activate_page) context.presentation.activate_page(PageId::trinkets); break;
        case id_nav_recommendations: if (context.presentation.activate_page) context.presentation.activate_page(PageId::recommendations); break;
        case id_nav_modifier: if (context.presentation.activate_page) context.presentation.activate_page(PageId::modifier); break;
        case id_nav_loadouts: if (context.presentation.activate_page) context.presentation.activate_page(PageId::loadouts); break;
        case id_nav_history: if (context.presentation.activate_page) context.presentation.activate_page(PageId::history); break;
        case id_nav_data: if (context.presentation.activate_page) context.presentation.activate_page(PageId::data); break;
        case id_nav_settings: if (context.presentation.activate_page) context.presentation.activate_page(PageId::settings); break;
        case id_nav_teleport: if (context.presentation.activate_page) context.presentation.activate_page(PageId::teleport); break;
        case id_nav_enemies: if (context.presentation.activate_page) context.presentation.activate_page(PageId::enemies); break;
        case id_nav_pocket: if (context.presentation.activate_page) context.presentation.activate_page(PageId::pocket); break;
        case id_pocket_assign: if (context.mutation.pocket_assign) context.mutation.pocket_assign(false); break;
        case id_pocket_spawn: if (context.mutation.pocket_assign) context.mutation.pocket_assign(true); break;
        case id_pocket_tab_card:
        case id_pocket_tab_rune:
        case id_pocket_tab_soul:
        case id_pocket_tab_pill:
            if (app.pocket_type != nullptr) {
                SendMessageW(app.pocket_type, CB_SETCURSEL,
                             static_cast<WPARAM>(command_id - id_pocket_tab_card), 0);
            }
            if (context.presentation.refresh_pocket) context.presentation.refresh_pocket();
            break;
        case id_modifier_tab_life:
        case id_modifier_tab_resource:
        case id_modifier_tab_stats:
        case id_modifier_tab_equipment:
        case id_modifier_tab_room: {
            const int category = command_id - id_modifier_tab_life;
            if (context.modifier_category && *context.modifier_category != category) {
                *context.modifier_category = category;
                if (context.mutation.apply_modifier_category) context.mutation.apply_modifier_category();
            }
            break;
        }
        case id_quick_coin_minus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(0, -1); break;
        case id_quick_coin_plus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(0, 1); break;
        case id_quick_bomb_minus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(1, -1); break;
        case id_quick_bomb_plus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(1, 1); break;
        case id_quick_key_minus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(2, -1); break;
        case id_quick_key_plus: if (context.mutation.quick_resource_change) context.mutation.quick_resource_change(2, 1); break;
        case id_portrait_toggle: if (context.system.toggle_portrait) context.system.toggle_portrait(); break;
        case id_pin_toggle: if (context.system.toggle_always_on_top) context.system.toggle_always_on_top(); break;
        case id_hotkey_toggle: if (context.system.toggle_hotkeys) context.system.toggle_hotkeys(); break;
        case id_hotkey_settings: if (context.system.open_hotkey_settings) context.system.open_hotkey_settings(); break;
        case id_detail_effects: if (context.presentation.show_item_detail_tab) context.presentation.show_item_detail_tab(DetailTab::effects); break;
        case id_detail_notes: if (context.presentation.show_item_detail_tab) context.presentation.show_item_detail_tab(DetailTab::notes); break;
        case id_detail_synergies: if (context.presentation.show_item_detail_tab) context.presentation.show_item_detail_tab(DetailTab::synergies); break;
        case id_detail_source: if (context.presentation.show_item_detail_tab) context.presentation.show_item_detail_tab(DetailTab::source); break;
        case id_detail_more: item_library_controls::ShowDetailActions(app); break;
        case id_detail_clear: if (context.presentation.clear_detail_search) context.presentation.clear_detail_search(); break;
        case id_source_copy: if (context.presentation.copy_source) context.presentation.copy_source(); break;
        case id_library_filter_toggle:
            if (context.presentation.toggle_library_filters)
                context.presentation.toggle_library_filters();
            break;
        case id_detail_compact_toggle:
            if (context.presentation.toggle_detail_compact)
                context.presentation.toggle_detail_compact();
            break;
        case id_detail_header_give:
            if (context.presentation.detail_header_give)
                context.presentation.detail_header_give();
            break;
        case id_detail_header_basket:
            if (context.presentation.detail_header_basket)
                context.presentation.detail_header_basket();
            break;
        case id_detail_header_fav:
            if (context.presentation.detail_header_fav)
                context.presentation.detail_header_fav();
            break;
        case id_filter_reset:
            for (HWND combo : app.search_filters) SendMessageW(combo, CB_SETCURSEL, 0, 0);
            if (context.presentation.refresh_search) context.presentation.refresh_search();
            break;
        default: break;
        }
    }

    if (command_id == id_search && command_notification == EN_CHANGE && context.presentation.refresh_search)
        context.presentation.refresh_search();
    if (command_id == id_enemy_search && command_notification == EN_CHANGE && context.presentation.refresh_enemy)
        context.presentation.refresh_enemy();
    if (command_id == id_pocket_search && command_notification == EN_CHANGE && context.presentation.refresh_pocket)
        context.presentation.refresh_pocket();
    if (command_id == id_pickup_count && command_notification == EN_CHANGE &&
        context.presentation.pickup_count_changed)
        context.presentation.pickup_count_changed();
    if (command_id == id_room_pickup_edit && command_notification == EN_CHANGE &&
        context.presentation.pickup_manual_text_changed)
        context.presentation.pickup_manual_text_changed();
    if (command_notification == EN_KILLFOCUS && command_id >= id_quick_coin &&
        command_id <= id_quick_key && context.mutation.quick_resource_targets) {
        context.mutation.quick_resource_targets();
    }
    if (command_id == id_detail_search && command_notification == EN_CHANGE &&
        context.presentation.detail_search_changed) {
        context.presentation.detail_search_changed();
    }
    if (command_id == id_player_selector && command_notification == CBN_SELCHANGE &&
        app.player_selector != nullptr && context.system.select_player) {
        const LRESULT selection = SendMessageW(app.player_selector, CB_GETCURSEL, 0, 0);
        if (selection != CB_ERR && context.player_count > 0 &&
            static_cast<std::uint32_t>(selection) < context.player_count) {
            std::wstring error;
            if (!context.system.select_player(static_cast<std::uint32_t>(selection), error)) {
                // CBN_SELCHANGE is sent after the combo has changed visually.
                // A rejected request must restore the confirmed target rather
                // than leave a different player selected only on screen.
                const auto confirmed = context.confirmed_player_index < context.player_count
                    ? context.confirmed_player_index : 0u;
                SendMessageW(app.player_selector, CB_SETCURSEL, confirmed, 0);
                if (context.system.post_log) context.system.post_log(L"切换玩家失败：" + error);
            } else if (context.system.post_log) {
                context.system.post_log(L"正在切换到玩家 " + std::to_wstring(selection + 1) +
                    L"，等待游戏确认。");
            }
        }
    }

    const int changed_control = command_id;
    const int changed_notification = command_notification;
    if (((changed_control >= id_filter_quality && changed_control <= id_filter_recommended) ||
         changed_control == id_filter_pool) &&
        IsComboSelectionChange(changed_notification) && context.presentation.refresh_search) {
        context.presentation.refresh_search();
    }
    if (changed_control == id_search_sort && IsComboSelectionChange(changed_notification) &&
        context.presentation.refresh_search) {
        context.presentation.refresh_search();
    }
    if ((command_id == id_search_results || command_id == id_owned_items ||
         command_id == id_recommendations) &&
        (command_notification == LBN_SELCHANGE || command_notification == LBN_DBLCLK)) {
        if (context.presentation.show_selected_item_details) {
            context.presentation.show_selected_item_details(reinterpret_cast<HWND>(l_param));
        }
        if (command_notification == LBN_DBLCLK &&
            context.presentation.detail_header_basket) {
            context.presentation.detail_header_basket();
        }
    }
    if ((command_id == id_enemy_list || command_id == id_pocket_list) &&
        (command_notification == LBN_SELCHANGE || command_notification == LBN_DBLCLK)) {
        const HWND source = reinterpret_cast<HWND>(l_param) != nullptr
            ? reinterpret_cast<HWND>(l_param)
            : (command_id == id_enemy_list ? app.enemy_list : app.pocket_list);
        const LRESULT selection = source == nullptr
            ? LB_ERR : SendMessageW(source, LB_GETCURSEL, 0, 0);
        if (selection != LB_ERR) {
            const LRESULT data = SendMessageW(source, LB_GETITEMDATA, selection, 0);
            if (data != LB_ERR) {
                if (command_id == id_enemy_list) {
                    if (static_cast<std::size_t>(data) < context.enemy_database_size &&
                        context.selected_enemy_index != nullptr) {
                        *context.selected_enemy_index = static_cast<std::size_t>(data);
                        if (context.presentation.show_selected_enemy) {
                            context.presentation.show_selected_enemy(*context.selected_enemy_index,
                                command_notification == LBN_DBLCLK);
                        }
                    }
                } else if (static_cast<std::size_t>(data) < context.pocket_database_size &&
                           context.selected_pocket_index != nullptr) {
                    *context.selected_pocket_index = static_cast<std::size_t>(data);
                    if (context.presentation.show_selected_pocket) {
                        context.presentation.show_selected_pocket(*context.selected_pocket_index,
                            command_notification == LBN_DBLCLK);
                    }
                }
            }
        }
    }
    if (command_id == id_game_event_list &&
        (command_notification == LBN_SELCHANGE || command_notification == LBN_DBLCLK)) {
        const HWND source = reinterpret_cast<HWND>(l_param) != nullptr
            ? reinterpret_cast<HWND>(l_param) : app.game_event_list;
        const LRESULT selection = source == nullptr
            ? LB_ERR : SendMessageW(source, LB_GETCURSEL, 0, 0);
        if (selection != LB_ERR) {
            const LRESULT data = SendMessageW(source, LB_GETITEMDATA, selection, 0);
            // Item data is a stable positive ID, not an index into the
            // bounded history vector. The presenter resolves expired IDs.
            if (data > 0 &&
                context.selected_game_event_id != nullptr) {
                *context.selected_game_event_id = static_cast<std::uint32_t>(data);
                if (context.presentation.show_game_event) {
                    context.presentation.show_game_event(
                        *context.selected_game_event_id,
                        command_notification == LBN_DBLCLK);
                }
            }
        }
    }
    if (command_id == id_loadout_list && command_notification == LBN_SELCHANGE &&
        context.loadout.load_selected) {
        context.loadout.load_selected();
    }
    return true;
}

} // namespace isaac_lens::controller::ui_commands
