#include "ui_portrait_layout.h"

#include <algorithm>
#include <array>
#include <CommCtrl.h>

#include "ui_helpers.h"
#include "ui_window_router.h"

namespace isaac_lens::controller::ui {
namespace {

// Full portrait pages scroll as one document. Every direct tab-stop needs the
// same focus scrolling guarantee as the quick panel, not only new actions.
LRESULT CALLBACK AddedControlFocus(HWND control, UINT message, WPARAM wp, LPARAM lp,
                                  UINT_PTR subclass, DWORD_PTR reference) {
    auto* app = reinterpret_cast<AppState*>(reference);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(control, AddedControlFocus, subclass);
    } else if (message == WM_SETFOCUS && app && app->window &&
               !app->portrait_quick_mode && IsControlShown(app->portrait_nav) &&
               app->portrait_scroll_max > 0) {
        RECT bounds{}, client{};
        GetWindowRect(control, &bounds);
        MapWindowPoints(HWND_DESKTOP, app->window, reinterpret_cast<POINT*>(&bounds), 2);
        GetClientRect(app->window, &client);
        const int margin = MulDiv(14, static_cast<int>(GetDpiForWindow(app->window)), 96);
        int next = app->portrait_scroll;
        if (bounds.top < margin) next += bounds.top - margin;
        else if (bounds.bottom > client.bottom - margin)
            next += bounds.bottom - (client.bottom - margin);
        next = std::clamp(next, 0, app->portrait_scroll_max);
        if (next != app->portrait_scroll) {
            // Focus scrolling changes the document offset, not the client size.
            // Route the requested offset through the real scrolling handler;
            // WM_SIZE intentionally ignores unchanged geometry.
            PostMessageW(app->window, ui_window::kMessageScrollPortrait,
                         static_cast<WPARAM>(next), 0);
        }
    }
    return DefSubclassProc(control, message, wp, lp);
}

BOOL CALLBACK InstallPortraitFocus(HWND control, LPARAM reference) {
    auto* app = reinterpret_cast<AppState*>(reference);
    if (app && (GetParent(control) == app->window ||
        (app->trinket_panel && IsChild(app->trinket_panel, control)) ||
        (app->teleport_panel && IsChild(app->teleport_panel, control))) &&
        (GetWindowLongPtrW(control, GWL_STYLE) & WS_TABSTOP) != 0)
        SetWindowSubclass(control, AddedControlFocus, 0x494C4452,
                          reinterpret_cast<DWORD_PTR>(app));
    return TRUE;
}

struct PortraitCanvas {
    HWND window;
    UINT dpi;
    int scroll;
    int left;
    int width;

    int S(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }
    void Place(HWND control, int x, int y, int w, int h) const {
        MoveWindowIfChanged(control, x, y - scroll, std::max(1, w), std::max(1, h), TRUE);
    }
    void Id(int id, int x, int y, int w, int h) const {
        Place(GetDlgItem(window, id), x, y, w, h);
    }
    void Full(HWND control, int y, int h) const { Place(control, left, y, width, h); }
    void FullId(int id, int y, int h) const { Id(id, left, y, width, h); }
};

void LayoutInformation(const PortraitCanvas& c, const AppState& app, int y, int height) {
    c.FullId(id_info_group, y, height);
    const int x = c.left + c.S(12);
    const int w = c.width - c.S(24);
    if (!app.detail_has_selection) {
        c.Place(app.detail_more, x + w - c.S(56), y + c.S(38), c.S(56), c.S(32));
        c.Place(app.item_details, x, y + c.S(78), w, std::max(c.S(90), height - c.S(90)));
        return;
    }
    const int header_height = c.S(app.detail_header_compact ? 78 : 96);
    c.Place(app.item_header, x, y + c.S(38), w, header_height);
    const int tabs_y = y + c.S(45) + header_height;
    const int tab_gap = c.S(6);
    const int tab_width = (w - tab_gap * 3) / 4;
    for (std::size_t i = 0; i < app.detail_tabs.size(); ++i)
        c.Place(app.detail_tabs[i], x + static_cast<int>(i) * (tab_width + tab_gap),
                tabs_y, tab_width, c.S(32));
    const int search_y = tabs_y + c.S(40);
    const int gap = c.S(6);
    const int more_width = c.S(56), status_width = c.S(74);
    const int search_width = w - more_width - status_width - gap * 2;
    c.Place(app.detail_search, x, search_y, search_width, c.S(32));
    c.Place(app.detail_filter_status, x + search_width + gap, search_y, status_width, c.S(32));
    c.Place(app.detail_more, x + w - more_width, search_y, more_width, c.S(32));
    const int details_y = search_y + c.S(40);
    c.Place(app.item_details, x, details_y, w,
            std::max(c.S(90), y + height - c.S(12) - details_y));
}

void LayoutLibrarySearch(const PortraitCanvas& c, const AppState& app, int y, int height) {
    c.FullId(id_search_group, y, height);
    // The resizable landscape divider has no purpose between stacked panels.
    ShowControl(app.library_splitter, false);
    const int x = c.left + c.S(12), w = c.width - c.S(24), gap = c.S(6);
    c.Place(app.search_edit, x, y + c.S(38), w - c.S(112) - gap, c.S(32));
    c.Place(app.library_filter_toggle, x + w - c.S(112), y + c.S(38), c.S(112), c.S(32));
    const int filter_y = y + c.S(78), filter_h = c.S(27);
    int tools_y = filter_y + filter_h + c.S(8);
    if (app.library_filters_expanded) {
        const bool two_col = w < c.S(440);
        if (two_col) {
            const int half = (w - gap) / 2;
            for (int i = 0; i < 6; ++i) {
                const int col = i % 2;
                const int row = i / 2;
                const int col_x = x + col * (half + gap);
                const int col_w = col == 0 ? half : (w - half - gap);
                c.Place(app.search_filters[static_cast<std::size_t>(i)],
                        col_x, filter_y + row * (filter_h + gap), col_w, filter_h);
            }
            const int tag_y = filter_y + 3 * (filter_h + gap);
            c.Place(app.search_filters[6], x, tag_y, w, filter_h);
            const int last_y = tag_y + filter_h + gap;
            const int reset_w = std::max(c.S(64), w * 26 / 100);
            const int sort_w = std::max(c.S(96), w * 42 / 100);
            const int status_x = x + reset_w + sort_w + gap * 2;
            c.Place(app.search_filter_reset, x, last_y, reset_w, filter_h);
            c.Place(app.search_sort, x + reset_w + gap, last_y, sort_w, filter_h);
            c.Place(app.search_filter_status, status_x, last_y,
                    std::max(c.S(48), x + w - status_x), filter_h);
            tools_y = last_y + filter_h + c.S(8);
        } else {
            const int third = (w - gap * 2) / 3;
            for (int i = 0; i < 6; ++i) {
                const int col = i % 3;
                const int row = i / 3;
                const int col_x = x + col * (third + gap);
                const int col_w = col < 2 ? third : (w - (third + gap) * 2);
                c.Place(app.search_filters[static_cast<std::size_t>(i)],
                        col_x, filter_y + row * (filter_h + gap), col_w, filter_h);
            }
            const int tag_y = filter_y + 2 * (filter_h + gap);
            c.Place(app.search_filters[6], x, tag_y, w, filter_h);
            const int last_y = tag_y + filter_h + gap;
            c.Place(app.search_filter_reset, x, last_y, third, filter_h);
            c.Place(app.search_sort, x + third + gap, last_y, third, filter_h);
            c.Place(app.search_filter_status, x + (third + gap) * 2, last_y,
                    w - (third + gap) * 2, filter_h);
            tools_y = last_y + filter_h + c.S(8);
        }
    } else {
        // 折叠态仅单行展示「品质」+「排序」+「结果计数」，避免排序下拉框遗留在列表上方
        const int quality_w = w * 34 / 100;
        const int sort_w = w * 38 / 100;
        const int status_x = x + quality_w + sort_w + gap * 2;
        c.Place(app.search_filters[0], x, filter_y, quality_w, filter_h);
        c.Place(app.search_sort, x + quality_w + gap, filter_y, sort_w, filter_h);
        c.Place(app.search_filter_status, status_x, filter_y,
                std::max(c.S(48), x + w - status_x), filter_h);
    }
    const HWND batch_add_btn = GetDlgItem(c.window, id_batch_add);
    const HWND batch_rem_btn = GetDlgItem(c.window, id_batch_remove);
    if (batch_add_btn != nullptr && batch_rem_btn != nullptr) {
        const int batch_w = std::max(c.S(68), w * 24 / 100);
        const int tools_w = std::max(c.S(100), w - batch_w * 2 - gap * 2);
        c.Place(app.library_tools, x, tools_y, tools_w, c.S(32));
        c.Place(batch_add_btn, x + tools_w + gap, tools_y, batch_w, c.S(32));
        c.Place(batch_rem_btn, x + tools_w + batch_w + gap * 2, tools_y,
                std::max(c.S(64), w - tools_w - batch_w - gap * 2), c.S(32));
    } else {
        c.Place(app.library_tools, x, tools_y, w, c.S(32));
    }
    int list_y = tools_y + c.S(40);
    const HWND quick_fav_btn = GetDlgItem(c.window, id_quick_fav_filter);
    const HWND quick_basket_btn = GetDlgItem(c.window, id_quick_basket_filter);
    if (quick_fav_btn != nullptr && quick_basket_btn != nullptr) {
        const int half_w = (w - gap) / 2;
        c.Place(quick_fav_btn, x, list_y, half_w, c.S(28));
        c.Place(quick_basket_btn, x + half_w + gap, list_y, w - half_w - gap, c.S(28));
        list_y += c.S(34);
    }
    c.Place(app.search_results, x, list_y, w, y + height - c.S(12) - list_y);
}

void LayoutPickupCatalog(const PortraitCanvas& c, const AppState& app, int y) {
    c.Full(app.room_group, y, c.S(346));
    const int x = c.left + c.S(12), w = c.width - c.S(24), gap = c.S(8);
    const int first_y = y + c.S(42), category = w * 34 / 100;
    c.Place(app.pickup_category, x, first_y, category, c.S(260));
    c.Place(app.pickup_search, x + category + gap, first_y, w - category - gap, c.S(32));
    c.Place(app.pickup_item, x, first_y + c.S(40), w, c.S(320));
    c.Place(app.pickup_method, x, first_y + c.S(80), w - c.S(80) - gap, c.S(220));
    c.Place(app.pickup_count, x + w - c.S(80), first_y + c.S(80), c.S(80), c.S(32));
    c.Place(app.pickup_preview, x, first_y + c.S(122), c.S(86), c.S(86));
    c.Place(app.pickup_status, x + c.S(96), first_y + c.S(122),
            w - c.S(96), c.S(86));
    c.Place(app.room_pickup_edit, x, y + c.S(258), w, c.S(32));
    c.Id(id_room_spawn_pickup, x, y + c.S(298), w, c.S(36));
}

void LayoutModifierValues(const PortraitCanvas& c, AppState& app, int y,
                          int modifier_category, const LayoutHooks& hooks) {
    const bool room = modifier_category == 4;
    const int height = c.S(room ? 770 : 750);
    c.Full(app.modifier_values_group, y, height);
    const int x = c.left + c.S(12), w = c.width - c.S(24), gap = c.S(6);
    const int tab_width = (w - gap * 4) / 5;
    for (std::size_t i = 0; i < app.modifier_tabs.size(); ++i)
        c.Place(app.modifier_tabs[i], x + static_cast<int>(i) * (tab_width + gap),
                y + c.S(38), tab_width, c.S(34));
    const int body_y = y + c.S(86);
    if (room) {
        c.Place(app.room_status, x, body_y, w, c.S(32));
        c.Place(app.room_capability, x, body_y + c.S(38), w, c.S(46));
        const std::array<int, 6> actions{id_room_clear, id_room_open_doors,
            id_room_previous, id_room_reroll, id_room_reset, id_room_entities};
        const int action_width = (w - gap * 2) / 3;
        const int actions_y = body_y + c.S(94);
        for (std::size_t i = 0; i < actions.size(); ++i)
            c.Id(actions[i], x + static_cast<int>(i % 3) * (action_width + gap),
                 actions_y + static_cast<int>(i / 3) * c.S(60),
                 action_width, c.S(54));
        const int preset_y = actions_y + c.S(130);
        c.Place(app.room_preset_combo, x, preset_y, w, c.S(280));
        const int button = c.S(142), field = w - button - gap;
        const std::array<HWND, 2> fields{app.room_target_edit, app.room_enemy_edit};
        const std::array<int, 2> commands{id_room_teleport, id_room_spawn_enemy};
        for (std::size_t i = 0; i < fields.size(); ++i) {
            const int row_y = preset_y + c.S(42) + static_cast<int>(i) * c.S(42);
            c.Place(fields[i], x, row_y, field, c.S(34));
            c.Id(commands[i], x + field + gap, row_y, button, c.S(34));
        }
        c.Place(app.room_reference, x, preset_y + c.S(138), w,
                y + height - c.S(12) - preset_y - c.S(138));
        return;
    }
    const int rows_y = body_y;
    const int step = c.S(32), pin = c.S(76);
    std::array<int, 4> ordinals{};
    for (std::size_t i = 0; i < kModifierRowCount; ++i) {
        const int category = std::clamp(hooks.modifier_row_category(static_cast<ModifierRow>(i)), 0, 3);
        const int ordinal = ordinals[static_cast<std::size_t>(category)]++;
        auto& row = app.modifier_rows[i];
        const int row_y = rows_y + ordinal * c.S(70);
        const ModifierRow value = static_cast<ModifierRow>(i);
        const bool auxiliary = (hooks.modifier_row_supports_pin && hooks.modifier_row_supports_pin(value)) ||
            (hooks.modifier_row_has_aux_action && hooks.modifier_row_has_aux_action(value));
        // Reserve the auxiliary button before sizing inputs at narrow widths.
        const int label = std::min(c.S(118), std::max(c.S(80), w * 30 / 100));
        const int auxiliary_width = auxiliary ? pin + gap : 0;
        const int edit = std::max(1, std::min(c.S(100),
            w - label - step * 2 - gap * 3 - auxiliary_width));
        c.Place(row.label, x, row_y, label, c.S(32));
        c.Place(row.edit, x + label + gap, row_y, edit, c.S(32));
        const int minus_x = x + label + edit + gap * 2;
        c.Place(row.minus, minus_x, row_y, step, c.S(32));
        c.Place(row.plus, minus_x + step + gap, row_y, step, c.S(32));
        if (auxiliary) {
            c.Place(row.pin, x + w - pin, row_y, pin, c.S(32));
        } else {
            MoveWindowIfChanged(row.pin, -c.S(500), -c.S(500), 1, 1, FALSE);
        }
        c.Place(row.status, x + c.S(2), row_y + c.S(35), w - c.S(4), c.S(27));
    }
}

} // namespace

void LayoutPortraitControls(AppState& app, HWND window, UINT dpi,
                            int modifier_category, const LayoutHooks& hooks) {
    RECT client{};
    GetClientRect(window, &client);
    const int viewport = std::max(1, static_cast<int>(client.bottom - client.top));
    const auto S = [dpi](int n) { return MulDiv(n, static_cast<int>(dpi), 96); };
    const int margin = S(14), gap = S(9);
    const bool selector_visible = IsControlShown(app.player_selector);
    const int nav_top = S(selector_visible ? 154 : 116);
    const int body = nav_top + S(44);
    const int library_search_h = app.library_filters_expanded ? S(570) : S(450);
    int bottom = body + S(420);
    switch (app.active_page) {
    case PageId::overview: bottom = body + S(210 + 10 + 480); break;
    case PageId::library: bottom = body + library_search_h + S(10 + 490); break;
    case PageId::recommendations: bottom = body + S(270 + 10 + 490); break;
    case PageId::enemies: bottom = body + S(850); break;
    case PageId::pocket: bottom = body + S(790); break;
    case PageId::modifier: bottom = body + S(346 + 12 + (modifier_category == 4 ? 770 : 750)); break;
    case PageId::loadouts: bottom = body + S(800); break;
    case PageId::history: bottom = body + S(865); break;
    case PageId::settings: bottom = body + S(500); break;
    case PageId::teleport: bottom = body + S(900); break;
    case PageId::trinkets: bottom = body + S(900); break;
    default: break;
    }
    const int document_height = bottom + margin;
    app.portrait_scroll_max = std::max(0, document_height - viewport);
    app.portrait_scroll = std::clamp(app.portrait_scroll, 0, app.portrait_scroll_max);
    SCROLLINFO scroll_info{sizeof(scroll_info), SIF_RANGE | SIF_PAGE | SIF_POS};
    scroll_info.nMin = 0;
    scroll_info.nMax = document_height - 1;
    scroll_info.nPage = static_cast<UINT>(viewport);
    scroll_info.nPos = app.portrait_scroll;
    SetScrollInfoIfChanged(window, SB_VERT, scroll_info);
    // Standard scrollbars can change the client width on the first pass.
    // Read the final width before any child geometry is committed.
    GetClientRect(window, &client);
    const int width = std::max(1, static_cast<int>(client.right - client.left));
    const PortraitCanvas c{window, dpi, app.portrait_scroll, margin, width - margin * 2};
    if (!app.portrait_focus_installed) {
        EnumChildWindows(window, InstallPortraitFocus, reinterpret_cast<LPARAM>(&app));
        app.portrait_focus_installed = true;
    }
    const int half = (c.width - gap) / 2;
    c.Place(app.process_text, margin, S(8), half, S(28));
    c.Place(app.agent_text, margin + half + gap, S(8), c.width - half - gap, S(28));
    const int command_width = (c.width - gap * 3) / 4;
    for (int i = 0; i < 4; ++i)
        c.Id(std::array<int, 4>{id_refresh, id_inject, id_unload, id_emergency_stop}[i],
             margin + i * (command_width + gap), S(44), command_width, S(36));
    if (selector_visible)
        c.Full(app.player_selector, S(88), S(30));
    c.Full(app.quick_hint, nav_top - S(26), S(22));
    ShowControl(GetDlgItem(window, id_nav_group), false);
    for (HWND navigation : app.nav_buttons) ShowControl(navigation, false);
    const int nav_action = S(100);
    const int search_action = S(88);
    c.Place(app.portrait_nav, margin, nav_top,
            c.width - nav_action - search_action - gap * 2, S(320));
    c.Place(app.global_search_button,
            margin + c.width - nav_action - search_action - gap,
            nav_top, search_action, S(34));
    c.Place(app.portrait_toggle,
            margin + c.width - nav_action, nav_top, nav_action, S(34));
    ShowControl(app.portrait_nav, true);

    if (app.active_page == PageId::teleport) {
        c.Full(app.teleport_panel, body, S(900));
    } else if (app.active_page == PageId::trinkets) {
        c.Full(app.trinket_panel, body, S(900));
    } else if (app.active_page == PageId::overview) {
        c.FullId(id_owned_group, body, S(210));
        c.Place(app.owned_items, margin + S(12), body + S(38), c.width - S(24), S(160));
        LayoutInformation(c, app, body + S(220), S(480));
    } else if (app.active_page == PageId::library) {
        LayoutLibrarySearch(c, app, body, library_search_h);
        LayoutInformation(c, app, body + library_search_h + S(10), S(490));
    } else if (app.active_page == PageId::recommendations) {
        c.FullId(id_rec_group, body, S(270));
        c.Place(app.recommendations, margin + S(12), body + S(38), c.width - S(24), S(220));
        LayoutInformation(c, app, body + S(280), S(490));
    } else if (app.active_page == PageId::enemies) {
        c.Full(app.enemy_group, body, S(850));
        const int x = margin + S(12), w = c.width - S(24), third = (w - gap * 2) / 3;
        c.Place(app.enemy_search, x, body + S(38), w, S(32));
        const std::array<HWND, 4> filters{app.enemy_variant, app.enemy_combat, app.enemy_family, app.enemy_area};
        for (int i = 0; i < 4; ++i)
            c.Place(filters[static_cast<std::size_t>(i)], x + (i % 2) * (w / 2 + gap / 2),
                    body + S(78) + (i / 2) * S(36), w / 2 - gap / 2, S(30));
        c.Place(app.enemy_quantity, x, body + S(154), S(80), S(32));
        c.Place(app.enemy_generate, x + S(88), body + S(154), third, S(32));
        c.Place(app.enemy_open_wiki, x + S(88) + third + gap, body + S(154), third, S(32));
        const int half_enemy_w = (w - gap) / 2;
        c.Id(id_enemy_spawn_friendly, x, body + S(192), half_enemy_w, S(30));
        c.Id(id_enemy_spawn_random, x + half_enemy_w + gap, body + S(192), w - half_enemy_w - gap, S(30));
        c.Place(app.enemy_status, x, body + S(228), w, S(26));
        c.Place(app.enemy_list, x, body + S(260), w, S(208));
        c.Place(app.enemy_detail, x, body + S(476), w, S(108));
        const int tab_width = (w - S(6) * 3) / 4;
        for (std::size_t i = 0; i < app.enemy_detail_tabs.size(); ++i)
            c.Place(app.enemy_detail_tabs[i], x + static_cast<int>(i) * (tab_width + S(6)),
                    body + S(590), tab_width, S(32));
        c.Place(app.enemy_detail_body, x, body + S(630), w, S(205));
    } else if (app.active_page == PageId::pocket) {
        c.Full(app.pocket_group, body, S(790));
        const int x = margin + S(12), w = c.width - S(24);
        const int half_width = (w - gap) / 2;
        c.Place(app.pocket_search, x, body + S(38), w, S(32));
        const std::array<HWND, 4> actions{app.pocket_type, app.pocket_slot, app.pocket_assign, app.pocket_spawn};
        for (std::size_t i = 0; i < actions.size(); ++i)
            c.Place(actions[i], x + static_cast<int>(i % 2) * (half_width + gap),
                    body + S(78) + static_cast<int>(i / 2) * S(39), half_width, S(32));
        c.Place(app.pocket_status, x, body + S(158), w, S(30));
        c.Place(app.pocket_list, x, body + S(196), w, S(218));
        c.Place(app.pocket_detail, x, body + S(422), w, S(292));
        const int tab_width = (w - S(6) * 3) / 4;
        for (std::size_t i = 0; i < app.pocket_tabs.size(); ++i)
            c.Place(app.pocket_tabs[i], x + static_cast<int>(i) * (tab_width + S(6)),
                    body + S(735), tab_width, S(32));
    } else if (app.active_page == PageId::modifier) {
        LayoutPickupCatalog(c, app, body);
        LayoutModifierValues(c, app, body + S(358), modifier_category, hooks);
    } else if (app.active_page == PageId::loadouts) {
        const int x = margin + S(12), w = c.width - S(24), half_width = (w - gap) / 2;
        c.Place(app.page_message, x, body, w, S(56));
        // Keep field identities visible after text is entered and reposition
        // the shared labels when returning from the landscape layout.
        for (std::size_t i = 0; i < app.loadout_field_labels.size(); ++i)
            c.Place(app.loadout_field_labels[i], x + static_cast<int>(i % 2) * (half_width + gap),
                    body + S(60) + static_cast<int>(i / 2) * S(60), half_width, S(18));
        c.Place(app.loadout_name, x, body + S(82), half_width, S(32));
        c.Place(app.loadout_note, x + half_width + gap, body + S(82), half_width, S(32));
        c.Place(app.loadout_role, x, body + S(142), half_width, S(32));
        c.Place(app.loadout_tags, x + half_width + gap, body + S(142), half_width, S(32));
        const std::array<HWND, 4> management{app.loadout_save, app.loadout_refresh,
            GetDlgItem(window, id_loadout_delete), app.loadout_diff};
        for (std::size_t i = 0; i < management.size(); ++i)
            c.Place(management[i], x + static_cast<int>(i % 2) * (half_width + gap),
                    body + S(184) + static_cast<int>(i / 2) * S(50), half_width, S(44));
        const int third = (w - gap * 2) / 3;
        const std::array<HWND, 3> checkpoints{app.checkpoint_create, app.checkpoint_restore, app.checkpoint_auto};
        for (std::size_t i = 0; i < checkpoints.size(); ++i)
            c.Place(checkpoints[i], x + static_cast<int>(i) * (third + gap), body + S(290), third, S(42));
        c.Place(app.checkpoint_status, x, body + S(338), w, S(32));
        c.Place(app.loadout_apply, x, body + S(378), half_width, S(44));
        c.Place(app.loadout_apply_values, x + half_width + gap, body + S(378), half_width, S(44));
        const std::array<HWND, 6> scoped{app.loadout_apply_resources, app.loadout_apply_health,
            app.loadout_apply_charge, app.loadout_apply_trinkets, app.loadout_apply_cards, app.loadout_apply_pills};
        for (std::size_t i = 0; i < scoped.size(); ++i)
            c.Place(scoped[i], x + static_cast<int>(i % 3) * (third + gap),
                    body + S(430) + static_cast<int>(i / 3) * S(42), third, S(36));
        c.Place(app.loadout_status, x, body + S(520), w, S(32));
        c.Place(app.loadout_list, x, body + S(560), w, S(228));
    } else if (app.active_page == PageId::history) {
        c.FullId(id_log_group, body, S(865));
        const int x = margin + S(12), w = c.width - S(24), half_width = (w - gap) / 2;
        c.Place(app.game_event_filter, x, body + S(12), half_width, S(30));
        c.Place(app.game_event_clear, x + half_width + gap, body + S(12), half_width, S(30));
        c.Place(app.game_event_status, x, body + S(48), w, S(30));
        c.Place(app.log_export, x, body + S(84), half_width, S(32));
        c.Place(app.history_undo, x + half_width + gap, body + S(84), half_width, S(32));
        const std::array<HWND, 3> labels{app.game_event_label, app.mutation_history_label, app.runtime_log_label};
        const std::array<HWND, 3> lists{app.game_event_list, app.history_list, app.log_list};
        for (std::size_t i = 0; i < lists.size(); ++i) {
            const int section_y = body + S(128) + static_cast<int>(i) * S(238);
            c.Place(labels[i], x, section_y, w, S(24));
            c.Place(lists[i], x, section_y + S(27), w, S(202));
        }
    } else if (app.active_page == PageId::settings) {
        const int x = margin + S(12), w = c.width - S(24), half_width = (w - gap) / 2;
        c.Place(app.page_message, x, body + S(12), w, S(150));
        c.Place(app.pin_toggle, x, body + S(170), w, S(56));
        c.Place(app.hotkey_toggle, x, body + S(234), half_width, S(56));
        c.Place(app.hotkey_settings, x + half_width + gap, body + S(234), half_width, S(56));
        c.Place(app.settings_status, x, body + S(300), w, S(42));
        c.Place(app.diag_export, x, body + S(350), half_width, S(54));
        c.Place(app.connection_diagnostics, x + half_width + gap, body + S(350), half_width, S(54));
    } else {
        c.Place(app.page_message, margin + S(18), body + S(18), c.width - S(36), S(380));
    }
}

} // namespace isaac_lens::controller::ui
