#include "ui_layout.h"

#include <algorithm>
#include <array>

#include "ui_helpers.h"
#include "ui_portrait_layout.h"
#include "ui_quick_layout.h"

namespace isaac_lens::controller::ui {

void LayoutControls(AppState& app, HWND window, UINT dpi, bool portrait_mode,
                   int modifier_category, const LayoutHooks& hooks) {
    if (portrait_mode) {
        if (app.portrait_quick_mode)
            LayoutQuickPanel(app, window, dpi);
        else
            LayoutPortraitControls(app, window, dpi, modifier_category, hooks);
        return;
    }
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    const auto scale = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    const int margin = scale(14);
    const int button_width = scale(142);
    const int button_height = scale(30);
    const int gap = scale(9);
    const int available = width - margin * 2 - gap * 3;
    const int process_width = available * 34 / 100;
    const int build_width = available * 27 / 100;
    const int agent_width = available * 16 / 100;
    const int data_width = available - process_width - build_width - agent_width;
    const int player_selector_width = scale(184);
    int status_x = margin;
    MoveWindowIfChanged(app.process_text, status_x, scale(8), process_width, scale(26), TRUE);
    status_x += process_width + gap;
    MoveWindowIfChanged(app.build_text, status_x, scale(8), build_width, scale(26), TRUE);
    status_x += build_width + gap;
    MoveWindowIfChanged(app.agent_text, status_x, scale(8), agent_width, scale(26), TRUE);
    status_x += agent_width + gap;
    MoveWindowIfChanged(app.data_text, status_x, scale(8), data_width, scale(26), TRUE);
    MoveWindowIfChanged(app.role_text, -scale(400), -scale(400), scale(1), scale(1), FALSE);
    const int state_top = scale(40);
    // 离线浏览自动收窄为轻量引导横条，进入局内实时同步时自动展开完整五栏仪表盘
    const int state_height = scale(app.live_run_active ? 60 : 36);
    const bool player_selector_visible = IsControlShown(app.player_selector);
    MoveWindowIfChanged(app.state_text, margin, state_top, width - margin * 2, state_height, TRUE);
    const int command_top = state_top + state_height + scale(6);
    MoveWindowIfChanged(GetDlgItem(window, id_refresh), margin, command_top, button_width, button_height, TRUE);
    MoveWindowIfChanged(app.inject_button, margin + button_width + scale(8), command_top, button_width, button_height, TRUE);
    MoveWindowIfChanged(app.unload_button, margin + (button_width + scale(8)) * 2, command_top, button_width, button_height, TRUE);
    MoveWindowIfChanged(app.emergency_stop, margin + (button_width + scale(8)) * 3, command_top, button_width, button_height, TRUE);
    MoveWindowIfChanged(app.global_search_button, margin + (button_width + scale(8)) * 4,
                        command_top, button_width, button_height, TRUE);
    if (player_selector_visible) {
        MoveWindowIfChanged(app.player_selector, width - margin - player_selector_width, command_top,
                   player_selector_width, button_height, TRUE);
    }

    const int status_bar_height = scale(22);
    const int nav_top = command_top + button_height + scale(8);
    const int status_bar_top = std::max(nav_top + scale(340), height - scale(8) - status_bar_height);
    MoveWindowIfChanged(app.quick_hint, margin, status_bar_top, width - margin * 2, status_bar_height, TRUE);

    const int bottom_limit = status_bar_top - scale(6);
    const int nav_width = scale(206);
    const int nav_height = std::max(scale(334), bottom_limit - nav_top);
    MoveWindowIfChanged(GetDlgItem(window, id_nav_group), margin, nav_top, nav_width, nav_height, TRUE);
    const int nav_group_gap = scale(8);
    const int nav_step = std::min(scale(39), (nav_height - scale(42) - nav_group_gap * 2) /
        static_cast<int>(app.nav_buttons.size()));
    for (std::size_t index = 0; index < app.nav_buttons.size(); ++index) {
        const int group_offset = (index >= 4 ? nav_group_gap : 0) + (index >= 9 ? nav_group_gap : 0);
        MoveWindowIfChanged(app.nav_buttons[index], margin + scale(10),
                   nav_top + scale(38) + static_cast<int>(index) * nav_step + group_offset,
                   nav_width - scale(20), std::max(scale(22), nav_step - scale(3)), TRUE);
    }
    ShowControl(GetDlgItem(window, id_refresh), true);
    ShowControl(app.inject_button, true);
    ShowControl(app.unload_button, true);
    ShowControl(app.emergency_stop, true);
    ShowControl(app.global_search_button, true);
    ShowControl(app.process_text, true);
    ShowControl(app.build_text, true);
    ShowControl(app.agent_text, true);
    ShowControl(app.role_text, false);
    ShowControl(app.data_text, true);
    ShowControl(app.state_text, true);
    ShowControl(GetDlgItem(window, id_nav_group), true);
    for (HWND navigation : app.nav_buttons) ShowControl(navigation, true);
    ShowControl(app.portrait_nav, false);
    ShowControl(app.page_title, true);

    const int content_left = margin + nav_width + gap;
    const int content_top = nav_top;
    const int content_width = std::max(scale(500), width - content_left - margin);
    const int content_height = std::max(scale(334), bottom_limit - content_top);
    MoveWindowIfChanged(app.page_title, content_left + scale(2), content_top, content_width - scale(4), scale(42), TRUE);

    const int body_top = content_top + scale(48);
    const int body_height = content_height - scale(48);
    if (app.active_page == PageId::trinkets) {
        MoveWindowIfChanged(app.trinket_panel,content_left,body_top,content_width,body_height,TRUE);
        return;
    }
    if (app.active_page == PageId::teleport) {
        MoveWindowIfChanged(app.teleport_panel,content_left,body_top,content_width,body_height,TRUE);
        return;
    }
    const auto layout_info_content = [&](int x, int y, int panel_width, int panel_height) {
        const int inner_x = x + scale(10);
        const int inner_width = panel_width - scale(20);
        if (!app.detail_has_selection) {
            MoveWindowIfChanged(app.detail_more, inner_x + inner_width - scale(56),
                                y + scale(38), scale(56), scale(30), TRUE);
            MoveWindowIfChanged(app.item_details, inner_x, y + scale(76), inner_width,
                                std::max(scale(60), panel_height - scale(86)), TRUE);
            return;
        }
        const int header_top = y + scale(38);
        const int header_height = scale(app.detail_header_compact ? 78 : 96);
        MoveWindowIfChanged(app.item_header, inner_x, header_top, inner_width, header_height, TRUE);
        const int tabs_top = header_top + header_height + scale(7);
        const int tab_gap = scale(5);
        const int tab_width = (inner_width - tab_gap * 3) / 4;
        for (std::size_t index = 0; index < app.detail_tabs.size(); ++index) {
            MoveWindowIfChanged(app.detail_tabs[index], inner_x + static_cast<int>(index) * (tab_width + tab_gap),
                       tabs_top, tab_width, scale(31), TRUE);
        }
        const int filter_top = tabs_top + scale(38);
        const int more_width = scale(56);
        const int status_width = scale(74);
        const int filter_gap = scale(6);
        // Secondary actions stay in one discoverable menu; narrow panels no
        // longer spend another row on four competing utility buttons.
        const int search_width = inner_width - more_width - status_width - filter_gap * 2;
        MoveWindowIfChanged(app.detail_search, inner_x, filter_top, search_width, scale(30), TRUE);
        MoveWindowIfChanged(app.detail_filter_status, inner_x + search_width + filter_gap,
                            filter_top, status_width, scale(30), TRUE);
        MoveWindowIfChanged(app.detail_more, inner_x + inner_width - more_width,
                            filter_top, more_width, scale(30), TRUE);
        const int details_top = filter_top + scale(37);
        MoveWindowIfChanged(app.item_details, inner_x, details_top, inner_width,
                   std::max(scale(60), y + panel_height - scale(10) - details_top), TRUE);
    };
    if (app.active_page == PageId::overview) {
        // Overview answers "what am I holding?". Recommendations already have
        // a dedicated page; duplicating them here squeezed the readable detail
        // column to 39% of the content area.
        const int owned_width = content_width * 36 / 100;
        const int info_width = content_width - owned_width - gap;
        const int info_x = content_left + owned_width + gap;
        MoveWindowIfChanged(GetDlgItem(window, id_owned_group), content_left, body_top, owned_width, body_height, TRUE);
        MoveWindowIfChanged(app.owned_items, content_left + scale(10), body_top + scale(38), owned_width - scale(20), body_height - scale(48), TRUE);
        MoveWindowIfChanged(GetDlgItem(window, id_info_group), info_x, body_top, info_width, body_height, TRUE);
        layout_info_content(info_x, body_top, info_width, body_height);
    } else if (app.active_page == PageId::library) {
        const int split_percent = std::clamp(app.library_split_percent, 30, 58);
        const int search_width = content_width * split_percent / 100;
        const int info_x = content_left + search_width + gap;
        const int info_width = content_width - search_width - gap;
        MoveWindowIfChanged(GetDlgItem(window, id_search_group), content_left, body_top, search_width, body_height, TRUE);
        MoveWindowIfChanged(app.library_splitter, content_left + search_width, body_top,
                   gap, body_height, TRUE);
        const int inner_left = content_left + scale(10);
        const int inner_width = search_width - scale(20);
        const int toggle_width = scale(84);
        const int search_gap = scale(5);
        MoveWindowIfChanged(app.search_edit, inner_left, body_top + scale(38),
                   std::max(scale(100), inner_width - toggle_width - search_gap), scale(30), TRUE);
        MoveWindowIfChanged(app.library_filter_toggle,
                   inner_left + inner_width - toggle_width, body_top + scale(38),
                   toggle_width, scale(30), TRUE);
        const int filter_gap = scale(4);
        const int filter_top = body_top + scale(74);
        const int filter_height = scale(26);
        int results_top = filter_top + filter_height + scale(6);
        if (app.library_filters_expanded) {
            const int row_width = (inner_width - filter_gap * 2) / 3;
            MoveWindowIfChanged(app.search_filters[0], inner_left, filter_top, row_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_filters[1], inner_left + row_width + filter_gap, filter_top,
                       row_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_filters[2], inner_left + (row_width + filter_gap) * 2, filter_top,
                       inner_width - (row_width + filter_gap) * 2, filter_height, TRUE);
            const int second_top = filter_top + filter_height + filter_gap;
            const int second_width = (inner_width - filter_gap * 2) / 3;
            for (int index = 3; index < 6; ++index) {
                const int x = inner_left + (index - 3) * (second_width + filter_gap);
                MoveWindowIfChanged(app.search_filters[static_cast<std::size_t>(index)], x, second_top,
                           second_width, filter_height, TRUE);
            }
            const int third_top = second_top + filter_height + filter_gap;
            MoveWindowIfChanged(app.search_filters[6], inner_left, third_top, inner_width, filter_height, TRUE);
            const int fourth_top = third_top + filter_height + filter_gap;
            const int third_width = (inner_width - filter_gap * 2) / 3;
            MoveWindowIfChanged(app.search_filter_reset, inner_left, fourth_top, third_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_sort, inner_left + third_width + filter_gap, fourth_top,
                       third_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_filter_status, inner_left + (third_width + filter_gap) * 2, fourth_top,
                       inner_width - (third_width + filter_gap) * 2, filter_height, TRUE);
            results_top = fourth_top + filter_height + scale(6);
        } else {
            // 默认精简视图：常驻「品质」+「排序」+「结果计数」，释放近百像素高度给道具列表
            const int quality_width = inner_width * 34 / 100;
            const int sort_width = inner_width * 38 / 100;
            const int status_left = inner_left + quality_width + sort_width + filter_gap * 2;
            MoveWindowIfChanged(app.search_filters[0], inner_left, filter_top, quality_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_sort, inner_left + quality_width + filter_gap, filter_top,
                       sort_width, filter_height, TRUE);
            MoveWindowIfChanged(app.search_filter_status, status_left, filter_top,
                       std::max(scale(48), inner_left + inner_width - status_left), filter_height, TRUE);
        }
        const HWND batch_add_btn = GetDlgItem(window, id_batch_add);
        const HWND batch_rem_btn = GetDlgItem(window, id_batch_remove);
        if (batch_add_btn != nullptr && batch_rem_btn != nullptr) {
            const int btn_gap = scale(6);
            const int batch_w = std::max(scale(68), inner_width * 24 / 100);
            const int tools_w = std::max(scale(110), inner_width - batch_w * 2 - btn_gap * 2);
            MoveWindowIfChanged(app.library_tools, inner_left, results_top, tools_w, scale(28), TRUE);
            MoveWindowIfChanged(batch_add_btn, inner_left + tools_w + btn_gap, results_top, batch_w, scale(28), TRUE);
            MoveWindowIfChanged(batch_rem_btn, inner_left + tools_w + batch_w + btn_gap * 2, results_top,
                       std::max(scale(64), inner_left + inner_width - (inner_left + tools_w + batch_w + btn_gap * 2)),
                       scale(28), TRUE);
        } else {
            MoveWindowIfChanged(app.library_tools, inner_left, results_top,
                       inner_width, scale(28), TRUE);
        }
        results_top += scale(34);
        const HWND quick_fav_btn = GetDlgItem(window, id_quick_fav_filter);
        const HWND quick_basket_btn = GetDlgItem(window, id_quick_basket_filter);
        if (quick_fav_btn != nullptr && quick_basket_btn != nullptr) {
            const int qgap = scale(6);
            const int half_w = std::max(scale(60), (inner_width - qgap) / 2);
            MoveWindowIfChanged(quick_fav_btn, inner_left, results_top, half_w, scale(26), TRUE);
            MoveWindowIfChanged(quick_basket_btn, inner_left + half_w + qgap, results_top,
                       std::max(scale(60), inner_width - half_w - qgap), scale(26), TRUE);
            results_top += scale(31);
        }
        MoveWindowIfChanged(app.search_results, inner_left, results_top, inner_width,
                   std::max(scale(60), body_height - (results_top - body_top) - scale(10)), TRUE);
        MoveWindowIfChanged(GetDlgItem(window, id_info_group), info_x, body_top, info_width, body_height, TRUE);
        layout_info_content(info_x, body_top, info_width, body_height);
    } else if (app.active_page == PageId::recommendations) {
        const int rec_width = content_width * 52 / 100;
        const int info_x = content_left + rec_width + gap;
        const int info_width = content_width - rec_width - gap;
        MoveWindowIfChanged(GetDlgItem(window, id_rec_group), content_left, body_top, rec_width, body_height, TRUE);
        MoveWindowIfChanged(app.recommendations, content_left + scale(10), body_top + scale(38), rec_width - scale(20), body_height - scale(48), TRUE);
        MoveWindowIfChanged(GetDlgItem(window, id_info_group), info_x, body_top, info_width, body_height, TRUE);
        layout_info_content(info_x, body_top, info_width, body_height);
    } else if (app.active_page == PageId::enemies) {
        MoveWindowIfChanged(app.enemy_group, content_left, body_top, content_width, body_height, TRUE);
        const int inner_left = content_left + scale(12);
        const int inner_top = body_top + scale(38);
        const int inner_width = content_width - scale(24);
        const int inner_height = body_height - scale(50);
        const int search_height = scale(30);
        MoveWindowIfChanged(app.enemy_search, inner_left, inner_top, inner_width, search_height, TRUE);
        const int toolbar_top = inner_top + search_height + scale(8);
        const int control_height = scale(30);
        const int variant_width = scale(124);
        const int combat_width = scale(120);
        const int family_width = scale(120);
        const int area_width = scale(120);
        const int quantity_width = scale(62);
        const int generate_width = scale(116);
        const int friendly_width = scale(104);
        const int random_width = scale(104);
        const int wiki_width = scale(104);
        const HWND enemy_friendly_btn = GetDlgItem(window, id_enemy_spawn_friendly);
        const HWND enemy_random_btn = GetDlgItem(window, id_enemy_spawn_random);
        const bool compact_toolbar = inner_width < scale(1240);
        const int toolbar_height = compact_toolbar ? scale(68) : control_height;
        if (!compact_toolbar) {
            int cursor = inner_left;
            MoveWindowIfChanged(app.enemy_variant, cursor, toolbar_top, variant_width, control_height, TRUE);
            cursor += variant_width + scale(6);
            MoveWindowIfChanged(app.enemy_combat, cursor, toolbar_top, combat_width, control_height, TRUE);
            cursor += combat_width + scale(6);
            MoveWindowIfChanged(app.enemy_family, cursor, toolbar_top, family_width, control_height, TRUE);
            cursor += family_width + scale(6);
            MoveWindowIfChanged(app.enemy_area, cursor, toolbar_top, area_width, control_height, TRUE);
            cursor += area_width + scale(8);
            MoveWindowIfChanged(app.enemy_quantity, cursor, toolbar_top, quantity_width, control_height, TRUE);
            cursor += quantity_width + scale(6);
            MoveWindowIfChanged(app.enemy_generate, cursor, toolbar_top, generate_width, control_height, TRUE);
            cursor += generate_width + scale(6);
            if (enemy_friendly_btn != nullptr) {
                MoveWindowIfChanged(enemy_friendly_btn, cursor, toolbar_top, friendly_width, control_height, TRUE);
                cursor += friendly_width + scale(6);
            }
            if (enemy_random_btn != nullptr) {
                MoveWindowIfChanged(enemy_random_btn, cursor, toolbar_top, random_width, control_height, TRUE);
                cursor += random_width + scale(6);
            }
            MoveWindowIfChanged(app.enemy_open_wiki, cursor, toolbar_top, wiki_width, control_height, TRUE);
            cursor += wiki_width + scale(8);
            MoveWindowIfChanged(app.enemy_status, cursor, toolbar_top,
                       std::max(scale(80), inner_left + inner_width - cursor), control_height, TRUE);
        } else {
            int cursor = inner_left;
            MoveWindowIfChanged(app.enemy_variant, cursor, toolbar_top, variant_width, control_height, TRUE);
            cursor += variant_width + scale(6);
            MoveWindowIfChanged(app.enemy_combat, cursor, toolbar_top, combat_width, control_height, TRUE);
            cursor += combat_width + scale(6);
            MoveWindowIfChanged(app.enemy_family, cursor, toolbar_top, family_width, control_height, TRUE);
            cursor += family_width + scale(6);
            MoveWindowIfChanged(app.enemy_area, cursor, toolbar_top, area_width, control_height, TRUE);
            const int action_top = toolbar_top + scale(38);
            cursor = inner_left;
            MoveWindowIfChanged(app.enemy_quantity, cursor, action_top, quantity_width, control_height, TRUE);
            cursor += quantity_width + scale(6);
            MoveWindowIfChanged(app.enemy_generate, cursor, action_top, generate_width, control_height, TRUE);
            cursor += generate_width + scale(6);
            if (enemy_friendly_btn != nullptr) {
                MoveWindowIfChanged(enemy_friendly_btn, cursor, action_top, friendly_width, control_height, TRUE);
                cursor += friendly_width + scale(6);
            }
            if (enemy_random_btn != nullptr) {
                MoveWindowIfChanged(enemy_random_btn, cursor, action_top, random_width, control_height, TRUE);
                cursor += random_width + scale(6);
            }
            MoveWindowIfChanged(app.enemy_open_wiki, cursor, action_top, wiki_width, control_height, TRUE);
            cursor += wiki_width + scale(8);
            MoveWindowIfChanged(app.enemy_status, cursor, action_top,
                       std::max(scale(80), inner_left + inner_width - cursor), control_height, TRUE);
        }
        const int list_top = toolbar_top + toolbar_height + scale(8);
        const int list_height = std::max(scale(120), inner_height - (list_top - inner_top));
        const int list_width = inner_width * 42 / 100;
        MoveWindowIfChanged(app.enemy_list, inner_left, list_top, list_width, list_height, TRUE);
        const int detail_x = inner_left + list_width + scale(10);
        const int detail_width = inner_width - list_width - scale(10);
        // Reserve a usable document viewport before sizing the summary.
        // A fixed 112px header plus the 70px minimum body overflowed the
        // supported 1000x650 window after the two-row filter toolbar.
        const int detail_header_height = std::min(scale(112),
            std::max(scale(82), list_height - scale(45) - scale(50)));
        MoveWindowIfChanged(app.enemy_detail, detail_x, list_top, detail_width, detail_header_height, TRUE);
        const int detail_tabs_top = list_top + detail_header_height + scale(7);
        const int detail_tab_gap = scale(5);
        const int detail_tab_width = std::max(scale(54), (detail_width - detail_tab_gap * 3) / 4);
        for (std::size_t index = 0; index < app.enemy_detail_tabs.size(); ++index) {
            MoveWindowIfChanged(app.enemy_detail_tabs[index],
                       detail_x + static_cast<int>(index) * (detail_tab_width + detail_tab_gap),
                       detail_tabs_top, detail_tab_width, scale(31), TRUE);
        }
        const int detail_body_top = detail_tabs_top + scale(38);
        MoveWindowIfChanged(app.enemy_detail_body, detail_x, detail_body_top, detail_width,
                   std::max(scale(50), list_top + list_height - detail_body_top), TRUE);
    } else if (app.active_page == PageId::pocket) {
        MoveWindowIfChanged(app.pocket_group, content_left, body_top, content_width, body_height, TRUE);
        const int inner_left = content_left + scale(12);
        const int inner_top = body_top + scale(38);
        const int inner_width = content_width - scale(24);
        const int search_height = scale(30);
        MoveWindowIfChanged(app.pocket_search, inner_left, inner_top, inner_width, search_height, TRUE);
        const int toolbar_top = inner_top + search_height + scale(8);
        const int toolbar_height = scale(30);
        const int type_width = scale(132);
        const int slot_width = scale(112);
        const int action_width = scale(154);
        MoveWindowIfChanged(app.pocket_type, inner_left, toolbar_top, type_width, toolbar_height, TRUE);
        MoveWindowIfChanged(app.pocket_slot, inner_left + type_width + scale(8), toolbar_top,
                   slot_width, toolbar_height, TRUE);
        MoveWindowIfChanged(app.pocket_assign, inner_left + type_width + slot_width + scale(16), toolbar_top,
                   action_width, toolbar_height, TRUE);
        MoveWindowIfChanged(app.pocket_spawn, inner_left + type_width + slot_width + action_width + scale(24),
                   toolbar_top, action_width, toolbar_height, TRUE);
        const int pocket_status_x = inner_left + type_width + slot_width + action_width * 2 + scale(32);
        MoveWindowIfChanged(app.pocket_status, pocket_status_x, toolbar_top,
                   std::max(scale(120), inner_left + inner_width - pocket_status_x), toolbar_height, TRUE);
        const int list_top = toolbar_top + toolbar_height + scale(8);
        const int list_height = std::max(scale(120), body_height - (list_top - body_top) - scale(10));
        const int list_width = inner_width * 42 / 100;
        MoveWindowIfChanged(app.pocket_list, inner_left, list_top, list_width, list_height, TRUE);
        const int detail_x = inner_left + list_width + scale(10);
        const int detail_width = inner_width - list_width - scale(10);
        MoveWindowIfChanged(app.pocket_detail, detail_x, list_top, detail_width,
                   std::max(scale(100), list_height - scale(40)), TRUE);
        const int tab_top = list_top + list_height - scale(32);
        const int tab_gap = scale(5);
        const int tab_width = std::max(scale(54), (detail_width - tab_gap * 3) / 4);
        for (std::size_t index = 0; index < app.pocket_tabs.size(); ++index) {
            MoveWindowIfChanged(app.pocket_tabs[index],
                       detail_x + static_cast<int>(index) * (tab_width + tab_gap),
                       tab_top, tab_width, scale(28), TRUE);
        }
    } else if (app.active_page == PageId::modifier) {
        const int section_gap = scale(12);
        const int left_width = (content_width - section_gap) * 40 / 100;
        const int values_left = content_left + left_width + section_gap;
        const int values_width = content_width - left_width - section_gap;
        // One full-height catalog; old collectible operations live in the warehouse.
        MoveWindowIfChanged(app.room_group, content_left, body_top, left_width, body_height, TRUE);
        MoveWindowIfChanged(app.modifier_values_group, values_left, body_top, values_width, body_height, TRUE);
        const int tab_left = values_left + scale(12);
        const int tab_width = std::max(scale(56), (values_width - scale(40)) / 5);
        const int tab_gap = scale(4);
        for (std::size_t index = 0; index < app.modifier_tabs.size(); ++index)
            MoveWindowIfChanged(app.modifier_tabs[index], tab_left + static_cast<int>(index) * (tab_width + tab_gap),
                body_top + scale(38), tab_width, scale(30), TRUE);
        const int control_gap = scale(6);
        const int room_left = content_left + scale(12), room_width = left_width - scale(24);
        const int category_width = std::max(scale(104), room_width * 36 / 100);
        MoveWindowIfChanged(app.pickup_category, room_left, body_top + scale(42), category_width, scale(260), TRUE);
        MoveWindowIfChanged(app.pickup_search, room_left + category_width + scale(7), body_top + scale(42),
            room_width - category_width - scale(7), scale(30), TRUE);
        MoveWindowIfChanged(app.pickup_item, room_left, body_top + scale(79), room_width, scale(320), TRUE);
        MoveWindowIfChanged(app.pickup_method, room_left, body_top + scale(116),
            room_width - scale(71), scale(220), TRUE);
        MoveWindowIfChanged(app.pickup_count, room_left + room_width - scale(64), body_top + scale(116),
            scale(64), scale(30), TRUE);
        const int action_y = body_top + body_height - scale(48);
        const int manual_y = action_y - scale(36);
        MoveWindowIfChanged(app.pickup_preview, room_left, body_top + scale(156), scale(72), scale(72), TRUE);
        MoveWindowIfChanged(app.pickup_status, room_left + scale(82), body_top + scale(156),
            room_width - scale(82), manual_y - body_top - scale(164), TRUE);
        MoveWindowIfChanged(app.room_pickup_edit, room_left, manual_y, room_width, scale(28), TRUE);
        MoveWindowIfChanged(GetDlgItem(window, id_room_spawn_pickup), room_left, action_y,
            room_width, scale(36), TRUE);

        const int values_inner_left = values_left + scale(12);
        const int values_inner_width = values_width - scale(24);
        const int row_top = body_top + scale(82);
        std::array<int, 4> category_counts{};
        for (std::size_t index = 0; index < kModifierRowCount; ++index)
            ++category_counts[static_cast<std::size_t>(std::clamp(
                hooks.modifier_row_category(static_cast<ModifierRow>(index)), 0, 3))];
        const int active_rows = modifier_category == 4 ? 1
            : std::max(1, category_counts[static_cast<std::size_t>(std::clamp(modifier_category, 0, 3))]);
        const int row_stride = std::clamp((body_height - scale(82) - scale(10)) / active_rows,
            scale(28), scale(39));
        const int row_height = std::clamp(row_stride - scale(5), scale(24), scale(34));
        const int row_gap = row_stride - row_height;
        const int label_width = scale(128);
        const int status_width = std::max(scale(136), values_inner_width * 38 / 100);
        const int row_button_width = scale(30);
        const int edit_width = std::max(scale(50), values_inner_width - label_width -
            status_width - row_button_width * 2 - control_gap * 4);
        std::array<int, 4> category_ordinals{};
        for (std::size_t index = 0; index < kModifierRowCount; ++index) {
            auto& row = app.modifier_rows[index];
            const int category = std::clamp(hooks.modifier_row_category(static_cast<ModifierRow>(index)), 0, 3);
            const int ordinal = category_ordinals[static_cast<std::size_t>(category)]++;
            const int y = row_top + ordinal * (row_height + row_gap);
            MoveWindowIfChanged(row.label, values_inner_left, y, label_width, row_height, TRUE);
            MoveWindowIfChanged(row.edit, values_inner_left + label_width + control_gap, y,
                       edit_width, row_height, TRUE);
            const int minus_x = values_inner_left + label_width + control_gap + edit_width + control_gap;
            MoveWindowIfChanged(row.minus, minus_x, y, row_button_width, row_height, TRUE);
            MoveWindowIfChanged(row.plus, minus_x + row_button_width + control_gap, y, row_button_width, row_height, TRUE);
            const int status_start = minus_x + row_button_width * 2 + control_gap * 2;
            const int row_right = values_inner_left + values_inner_width;
            const ModifierRow current_row = static_cast<ModifierRow>(index);
            const bool has_aux = (hooks.modifier_row_supports_pin &&
                hooks.modifier_row_supports_pin(current_row)) ||
                (hooks.modifier_row_has_aux_action &&
                 hooks.modifier_row_has_aux_action(current_row));
            if (has_aux) {
                const int pin_width = scale(62);
                MoveWindowIfChanged(row.pin, status_start, y, pin_width, row_height, TRUE);
                const int row_status_x = status_start + pin_width + control_gap;
                MoveWindowIfChanged(row.status, row_status_x, y,
                           std::max(scale(64), row_right - row_status_x), row_height, TRUE);
            } else {
                MoveWindowIfChanged(row.pin, -scale(500), -scale(500), scale(1), scale(1), FALSE);
                MoveWindowIfChanged(row.status, status_start, y,
                           std::max(scale(64), row_right - status_start), row_height, TRUE);
            }
        }
        for (HWND control : {app.resource_label, app.resource_edit, GetDlgItem(window, id_resource_apply),
                             app.health_label, app.health_edit, GetDlgItem(window, id_health_apply),
                             app.life_label, app.life_edit, GetDlgItem(window, id_life_apply),
                             app.charge_label, app.charge_edit, GetDlgItem(window, id_charge_apply),
                             app.trinket_label, app.trinket_edit, GetDlgItem(window, id_trinket_apply),
                             app.card_label, app.card_edit, GetDlgItem(window, id_card_apply),
                             app.pill_label, app.pill_edit, GetDlgItem(window, id_pill_apply),
                             app.speed_label, app.speed_edit, GetDlgItem(window, id_speed_apply),
                             GetDlgItem(window, id_speed_restore), app.god_label, app.god_toggle})
            MoveWindowIfChanged(control, -scale(500), -scale(500), scale(1), scale(1), FALSE);
        if (modifier_category == 4) {
            const bool tight_room = body_height < scale(460);
            const int room_workspace_top = tight_room ? body_top + scale(74) : row_top;
            const bool compact_room = body_height < scale(580);
            const bool room_reference_visible = values_inner_width >= scale(720);
            const int room_panel_gap = room_reference_visible ? scale(14) : 0;
            const int room_reference_width = room_reference_visible
                ? std::max(scale(268), values_inner_width * 31 / 100) : 0;
            const int room_main_width = std::max(scale(320), values_inner_width -
                room_reference_width - room_panel_gap);
            const int room_reference_left = values_inner_left + room_main_width + room_panel_gap;
            MoveWindowIfChanged(app.room_reference,
                       room_reference_visible ? room_reference_left : -scale(500),
                       room_reference_visible ? room_workspace_top : -scale(500),
                       room_reference_visible ? room_reference_width : scale(1),
                       room_reference_visible ? std::max(scale(250), body_height -
                           (room_workspace_top - body_top) - scale(10)) : scale(1),
                       room_reference_visible);
            MoveWindowIfChanged(app.room_status, values_inner_left, room_workspace_top,
                       room_main_width, scale(tight_room ? 22 : 30), TRUE);
            MoveWindowIfChanged(app.room_capability, values_inner_left,
                       room_workspace_top + scale(tight_room ? 24 : 34),
                       room_main_width, scale(tight_room ? 24 : 42), TRUE);
            const int action_top = room_workspace_top + scale(tight_room ? 52 : compact_room ? 76 : 86);
            const int action_gap = scale(tight_room ? 4 : compact_room ? 6 : 7);
            const int action_height = scale(tight_room ? 28 : compact_room ? 44 : 54);
            const int action_width = (room_main_width - action_gap * 2) / 3;
            const std::array<int, 6> workspace_actions{
                id_room_clear, id_room_open_doors, id_room_previous,
                id_room_reroll, id_room_reset, id_room_entities,
            };
            for (std::size_t index = 0; index < workspace_actions.size(); ++index) {
                const int row_index = static_cast<int>(index / 3);
                const int column = static_cast<int>(index % 3);
                MoveWindowIfChanged(GetDlgItem(window, workspace_actions[index]),
                           values_inner_left + column * (action_width + action_gap),
                           action_top + row_index * (action_height + action_gap),
                           action_width, action_height, TRUE);
            }
            const int parameter_top = action_top + action_height * 2 + action_gap +
                scale(tight_room ? 6 : compact_room ? 9 : 12);
            const int parameter_height = scale(tight_room ? 26 : compact_room ? 30 : 34);
            const int parameter_gap = scale(tight_room ? 4 : compact_room ? 5 : 8);
            const int parameter_button_width = scale(128);
            const int parameter_edit_width = std::max(scale(100),
                room_main_width - parameter_button_width - parameter_gap);
            const std::array<HWND, 2> parameter_edits{
                app.room_target_edit, app.room_enemy_edit,
            };
            const std::array<int, 2> parameter_buttons{
                id_room_teleport, id_room_spawn_enemy,
            };
            for (std::size_t index = 0; index < parameter_edits.size(); ++index) {
                const int y = parameter_top + (static_cast<int>(index) + 1) *
                    (parameter_height + parameter_gap);
                if (index == 0) {
                    MoveWindowIfChanged(app.room_preset_combo, values_inner_left, parameter_top,
                               room_main_width, scale(280), TRUE);
                    MoveWindowIfChanged(parameter_edits[index],
                               values_inner_left, y,
                               parameter_edit_width, parameter_height, TRUE);
                    MoveWindowIfChanged(GetDlgItem(window, parameter_buttons[index]),
                               values_inner_left + parameter_edit_width + parameter_gap, y,
                               parameter_button_width, parameter_height, TRUE);
                    continue;
                }
                MoveWindowIfChanged(parameter_edits[index], values_inner_left, y,
                           parameter_edit_width, parameter_height, TRUE);
                MoveWindowIfChanged(GetDlgItem(window, parameter_buttons[index]),
                           values_inner_left + parameter_edit_width + parameter_gap, y,
                           parameter_button_width, parameter_height, TRUE);
            }
            if (!room_reference_visible) {
                const int reference_top = parameter_top + 3 *
                    (parameter_height + parameter_gap) + scale(tight_room ? 6 : 8);
                MoveWindowIfChanged(app.room_reference, values_inner_left, reference_top,
                    room_main_width, std::max(scale(tight_room ? 32 : 60), body_top + body_height -
                        reference_top - scale(12)), TRUE);
            }
        }
    } else if (app.active_page == PageId::loadouts) {
        const int inner_left = content_left + scale(18);
        const int inner_width = content_width - scale(36);
        // Keep the saved-snapshot list reachable at the supported minimum
        // height; fixed tall action rows previously placed it below the client.
        const bool compact_loadouts = body_height < scale(460);
        MoveWindowIfChanged(app.page_message, inner_left, body_top + scale(6), inner_width,
                   scale(compact_loadouts ? 48 : 52), TRUE);
        const int label_y = body_top + scale(compact_loadouts ? 58 : 61);
        const int field_y = body_top + scale(compact_loadouts ? 74 : 81);
        const int field_height = scale(compact_loadouts ? 28 : 32);
        const int field_gap = scale(8);
        const int name_width = std::max(scale(150), inner_width * 25 / 100);
        const int loadout_role_width = std::max(scale(124), inner_width * 18 / 100);
        const int tags_width = std::max(scale(140), inner_width * 18 / 100);
        const int note_width = std::max(scale(150), inner_width - name_width - loadout_role_width - tags_width - field_gap * 3);
        const std::array<int, 4> field_x{
            inner_left, inner_left + name_width + field_gap,
            inner_left + name_width + note_width + field_gap * 2,
            inner_left + name_width + note_width + loadout_role_width + field_gap * 3};
        const std::array<int, 4> field_width{name_width, note_width, loadout_role_width, tags_width};
        for (std::size_t index = 0; index < app.loadout_field_labels.size(); ++index)
            MoveWindowIfChanged(app.loadout_field_labels[index], field_x[index], label_y,
                field_width[index], scale(compact_loadouts ? 14 : 18), TRUE);
        MoveWindowIfChanged(app.loadout_name, inner_left, field_y, name_width, field_height, TRUE);
        MoveWindowIfChanged(app.loadout_note, inner_left + name_width + field_gap, field_y, note_width, field_height, TRUE);
        MoveWindowIfChanged(app.loadout_role, inner_left + name_width + note_width + field_gap * 2,
                   field_y, loadout_role_width, field_height, TRUE);
        MoveWindowIfChanged(app.loadout_tags, inner_left + name_width + note_width + loadout_role_width + field_gap * 3,
                   field_y, tags_width, field_height, TRUE);
        const int action_y = field_y + scale(compact_loadouts ? 34 : 35);
        const int action_gap = scale(8);
        const int management_width = (inner_width - action_gap * 3) / 4;
        const int management_height = scale(compact_loadouts ? 32 : 44);
        MoveWindowIfChanged(app.loadout_save, inner_left, action_y, management_width, management_height, TRUE);
        MoveWindowIfChanged(app.loadout_refresh, inner_left + management_width + action_gap, action_y,
                   management_width, management_height, TRUE);
        MoveWindowIfChanged(GetDlgItem(window, id_loadout_delete),
                   inner_left + (management_width + action_gap) * 2, action_y,
                   management_width, management_height, TRUE);
        MoveWindowIfChanged(app.loadout_diff,
                   inner_left + (management_width + action_gap) * 3, action_y,
                   management_width, management_height, TRUE);

        const int checkpoint_y = action_y + scale(compact_loadouts ? 38 : 48);
        const int checkpoint_height = scale(compact_loadouts ? 30 : 40);
        const int checkpoint_button_width =
            (inner_width - action_gap * 3) * 18 / 100;
        MoveWindowIfChanged(app.checkpoint_create, inner_left, checkpoint_y,
                   checkpoint_button_width, checkpoint_height, TRUE);
        MoveWindowIfChanged(app.checkpoint_restore,
                   inner_left + checkpoint_button_width + action_gap, checkpoint_y,
                   checkpoint_button_width, checkpoint_height, TRUE);
        MoveWindowIfChanged(app.checkpoint_auto,
                   inner_left + (checkpoint_button_width + action_gap) * 2, checkpoint_y,
                   checkpoint_button_width, checkpoint_height, TRUE);
        const int checkpoint_status_left =
            inner_left + (checkpoint_button_width + action_gap) * 3;
        MoveWindowIfChanged(app.checkpoint_status, checkpoint_status_left, checkpoint_y,
                   inner_left + inner_width - checkpoint_status_left, checkpoint_height, TRUE);

        const int primary_apply_y = checkpoint_y + scale(compact_loadouts ? 36 : 44);
        const int primary_apply_width = (inner_width - action_gap) / 2;
        const int primary_apply_height = scale(compact_loadouts ? 32 : 46);
        MoveWindowIfChanged(app.loadout_apply, inner_left, primary_apply_y,
                   primary_apply_width, primary_apply_height, TRUE);
        MoveWindowIfChanged(app.loadout_apply_values,
                   inner_left + primary_apply_width + action_gap, primary_apply_y,
                   primary_apply_width, primary_apply_height, TRUE);

        const int scoped_apply_y = primary_apply_y + scale(compact_loadouts ? 38 : 48);
        const int scoped_apply_width = (inner_width - action_gap * 2) / 3;
        const int scoped_apply_height = scale(compact_loadouts ? 28 : 34);
        const int scoped_apply_stride = scale(compact_loadouts ? 32 : 38);
        const std::array<HWND, 6> scoped_apply_buttons{
            app.loadout_apply_resources, app.loadout_apply_health,
            app.loadout_apply_charge, app.loadout_apply_trinkets,
            app.loadout_apply_cards, app.loadout_apply_pills,
        };
        for (std::size_t index = 0; index < scoped_apply_buttons.size(); ++index) {
            const int row = static_cast<int>(index / 3);
            const int column = static_cast<int>(index % 3);
            MoveWindowIfChanged(scoped_apply_buttons[index],
                       inner_left + column * (scoped_apply_width + action_gap),
                       scoped_apply_y + row * scoped_apply_stride,
                       scoped_apply_width, scoped_apply_height, TRUE);
        }
        MoveWindowIfChanged(app.loadout_status, inner_left,
                   scoped_apply_y + scale(compact_loadouts ? 66 : 82), inner_width,
                   scale(compact_loadouts ? 20 : 24), TRUE);
        const int list_top = scoped_apply_y + scale(compact_loadouts ? 90 : 110);
        MoveWindowIfChanged(app.loadout_list, inner_left, list_top, inner_width,
                   std::max(compact_loadouts ? 1 : scale(72),
                       body_height - (list_top - body_top) - scale(10)), TRUE);
    } else if (app.active_page == PageId::history) {
        MoveWindowIfChanged(GetDlgItem(window, id_log_group), content_left, body_top, content_width, body_height, TRUE);
        const int filter_width = scale(152);
        const int clear_width = scale(126);
        MoveWindowIfChanged(app.game_event_filter, content_left + scale(10),
                   body_top + scale(4), filter_width, scale(30), TRUE);
        MoveWindowIfChanged(app.game_event_clear,
                   content_left + scale(16) + filter_width,
                   body_top + scale(4), clear_width, scale(30), TRUE);
        const int history_button_width = scale(154);
        MoveWindowIfChanged(app.history_undo, content_left + content_width - history_button_width - scale(10),
                   body_top + scale(4), history_button_width, scale(30), TRUE);
        MoveWindowIfChanged(app.log_export, content_left + content_width - history_button_width * 2 - scale(20),
                   body_top + scale(4), history_button_width, scale(30), TRUE);
        const int status_left = content_left + scale(22) + filter_width + clear_width;
        const int status_right = content_left + content_width -
            history_button_width * 2 - scale(26);
        MoveWindowIfChanged(app.game_event_status, status_left, body_top + scale(4),
                   std::max(scale(90), status_right - status_left), scale(30), TRUE);
        const int history_left = content_left + scale(10);
        const int label_top = body_top + scale(41);
        const int history_top = label_top + scale(22);
        const int history_height = body_height - (history_top - body_top) - scale(10);
        const int total_list_width = content_width - scale(40);
        const int event_width = total_list_width * 36 / 100;
        const int mutation_width = total_list_width * 25 / 100;
        const int runtime_width = total_list_width - event_width - mutation_width;
        const int column_gap = scale(10);
        const int mutation_left = history_left + event_width + column_gap;
        const int runtime_left = mutation_left + mutation_width + column_gap;
        MoveWindowIfChanged(app.game_event_label, history_left, label_top,
                   event_width, scale(20), TRUE);
        MoveWindowIfChanged(app.mutation_history_label, mutation_left, label_top,
                   mutation_width, scale(20), TRUE);
        MoveWindowIfChanged(app.runtime_log_label, runtime_left, label_top,
                   runtime_width, scale(20), TRUE);
        MoveWindowIfChanged(app.game_event_list, history_left, history_top,
                   event_width, history_height, TRUE);
        MoveWindowIfChanged(app.history_list, mutation_left, history_top,
                   mutation_width, history_height, TRUE);
        MoveWindowIfChanged(app.log_list, runtime_left, history_top,
                   runtime_width, history_height, TRUE);
    } else if (app.active_page == PageId::settings) {
        const int introduction_height = std::clamp(body_height - scale(252), scale(78), scale(160));
        MoveWindowIfChanged(app.page_message, content_left + scale(18), body_top + scale(18),
                   content_width - scale(36), introduction_height, TRUE);
        const int settings_x = content_left + scale(18);
        const int settings_y = body_top + introduction_height + scale(30);
        const int settings_gap = scale(10);
        const int settings_button_width = std::max(scale(150), (content_width - scale(36) - settings_gap * 2) / 3);
        MoveWindowIfChanged(app.portrait_toggle, settings_x, settings_y, settings_button_width, scale(52), TRUE);
        MoveWindowIfChanged(app.pin_toggle, settings_x + settings_button_width + settings_gap, settings_y,
                   settings_button_width, scale(52), TRUE);
        MoveWindowIfChanged(app.hotkey_toggle, settings_x + (settings_button_width + settings_gap) * 2, settings_y,
                   content_width - scale(36) - (settings_button_width + settings_gap) * 2, scale(52), TRUE);
        MoveWindowIfChanged(app.settings_status, settings_x, settings_y + scale(62),
                   content_width - scale(36), scale(28), TRUE);
        const int row2_width = (content_width - scale(36) - settings_gap * 2) / 3;
        MoveWindowIfChanged(app.hotkey_settings, settings_x, settings_y + scale(100),
                   row2_width, scale(50), TRUE);
        MoveWindowIfChanged(app.diag_export, settings_x + row2_width + settings_gap, settings_y + scale(100),
                   row2_width, scale(50), TRUE);
        MoveWindowIfChanged(app.connection_diagnostics, settings_x + (row2_width + settings_gap) * 2,
                   settings_y + scale(100), content_width - scale(36) - (row2_width + settings_gap) * 2, scale(50), TRUE);
    } else {
        MoveWindowIfChanged(app.page_message, content_left + scale(18), body_top + scale(18), content_width - scale(36), body_height - scale(36), TRUE);
    }
}


} // namespace isaac_lens::controller::ui
