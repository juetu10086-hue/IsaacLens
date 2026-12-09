#include "ui_window_router.h"

#include <Windowsx.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <limits>

#include "ui_dark_theme.h"
#include "ui_quick_layout.h"

namespace isaac_lens::controller::ui_window {
namespace {

Result Handled(LRESULT value = 0) {
    return {true, value};
}

Result ScrollPortrait(HWND window, int requested, Context& context) {
    if (!context.portrait_mode || !*context.portrait_mode || !context.app) return {};
    AppState& app = *context.app;
    if (app.portrait_quick_mode) {
        ui::ScrollQuickPanel(app, window, context.dpi ? *context.dpi : 96, requested);
        return Handled();
    }
    const int position = std::clamp(requested, 0, app.portrait_scroll_max);
    if (position == app.portrait_scroll) return Handled();
    app.portrait_scroll = position;
    if (context.layout) context.layout(window);
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
    return Handled();
}

std::uint64_t WheelScope(const Context& context) {
    const auto& app = *context.app;
    const auto page = app.portrait_quick_mode
        ? 0x10000u + static_cast<unsigned>(app.quick_tab)
        : static_cast<unsigned>(app.active_page) + 1u;
    return (static_cast<std::uint64_t>(context.dpi ? *context.dpi : 96) << 32) | page;
}

Result FlushWheel(HWND window, Context& context) {
    auto& app = *context.app;
    app.portrait_wheel_message_posted = false;
    if (!context.portrait_mode || !*context.portrait_mode) {
        app.portrait_wheel.Cancel();
        return Handled();
    }
    const auto target = app.portrait_wheel.Take(
        app.portrait_scroll, app.portrait_scroll_max, WheelScope(context));
    return target ? ScrollPortrait(window, *target, context) : Handled();
}

Result QueueWheel(HWND window, int delta, Context& context) {
    auto& app = *context.app;
    UINT lines = 3;
    if (context.wheel_scroll_lines) lines = context.wheel_scroll_lines();
    else SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    const UINT dpi = context.dpi ? *context.dpi : 96;
    const int line = std::max(1, MulDiv(app.portrait_quick_mode ? 20 : 32,
        static_cast<int>(dpi), 96));
    std::int64_t distance = static_cast<std::int64_t>(line) * lines;
    if (lines == WHEEL_PAGESCROLL) {
        RECT client{};
        GetClientRect(window, &client);
        SCROLLINFO scroll{sizeof(scroll), SIF_PAGE};
        const auto page = GetScrollInfo(window, SB_VERT, &scroll)
            ? static_cast<std::int64_t>(scroll.nPage) : client.bottom - client.top;
        distance = std::max<std::int64_t>(line, page - line);
    }
    const int pixels = static_cast<int>(std::min<std::int64_t>(distance,
        (std::numeric_limits<int>::max)()));
    if (app.portrait_wheel.Queue(delta, pixels, app.portrait_scroll,
        app.portrait_scroll_max, WheelScope(context)) && !app.portrait_wheel_message_posted) {
        app.portrait_wheel_message_posted = true;
        if (!PostMessageW(window, kMessageWheelPortrait, 0, 0))
            return FlushWheel(window, context);
    }
    return Handled();
}

void DeleteBackgroundCache(Context& context) {
    if (context.background_cache == nullptr || *context.background_cache == nullptr) return;
    DeleteObject(*context.background_cache);
    *context.background_cache = nullptr;
    if (context.background_cache_size) *context.background_cache_size = {};
}

bool ResolveListHit(HWND source, LPARAM l_param, POINT& screen_point,
                    LRESULT& row, LRESULT& item_data, bool has_item_data) {
    screen_point = {GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param)};
    POINT client_point = screen_point;
    if (screen_point.x == -1 && screen_point.y == -1) {
        // Shift+F10/Menu applies to the selected row, not whichever row happens
        // to be in the middle of the list (which can mutate a different item).
        row = SendMessageW(source, LB_GETCURSEL, 0, 0);
        if (row == LB_ERR) return false;
        item_data = has_item_data
            ? SendMessageW(source, LB_GETITEMDATA, row, 0) : LB_ERR;
        if (has_item_data && item_data == LB_ERR) return false;
        RECT client{};
        GetClientRect(source, &client);
        const int anchor_margin = MulDiv(8, static_cast<int>(GetDpiForWindow(source)), 96);
        RECT selected{};
        if (SendMessageW(source, LB_GETITEMRECT, row,
                         reinterpret_cast<LPARAM>(&selected)) != LB_ERR) {
            screen_point = {client.left + anchor_margin,
                std::clamp(selected.bottom, client.top, client.bottom)};
        } else {
            screen_point = {client.left + anchor_margin, client.top};
        }
        ClientToScreen(source, &screen_point);
        return true;
    } else {
        ScreenToClient(source, &client_point);
    }
    const LRESULT hit = SendMessageW(
        source, LB_ITEMFROMPOINT, 0, MAKELPARAM(client_point.x, client_point.y));
    if (HIWORD(hit) != 0) return false;
    row = LOWORD(hit);
    // LB_ITEMFROMPOINT returns the nearest row even below the last item.
    // A blank-area click must not select or execute that item's operation.
    RECT item_rect{};
    if (SendMessageW(source, LB_GETITEMRECT, row,
                     reinterpret_cast<LPARAM>(&item_rect)) == LB_ERR ||
        !PtInRect(&item_rect, client_point)) return false;
    item_data = has_item_data
        ? SendMessageW(source, LB_GETITEMDATA, row, 0) : LB_ERR;
    return !has_item_data || item_data != LB_ERR;
}

Result HandleContextMenu(HWND window, WPARAM w_param, LPARAM l_param,
                         Context& context) {
    if (context.app == nullptr) return {};
    AppState& app = *context.app;
    HWND source = reinterpret_cast<HWND>(w_param);
    if (source == app.enemy_list || source == app.pocket_list) {
        POINT screen_point{};
        LRESULT row = LB_ERR;
        LRESULT data = LB_ERR;
        if (!ResolveListHit(source, l_param, screen_point, row, data, true)) {
            return Handled();
        }
        SendMessageW(source, LB_SETCURSEL, row, 0);
        if (source == app.enemy_list) {
            if (data < 0 || static_cast<std::size_t>(data) >= context.enemy_count) {
                return Handled();
            }
            if (context.selected_enemy_index)
                *context.selected_enemy_index = static_cast<std::size_t>(data);
            if (context.context_item_id) *context.context_item_id = 0;
            if (context.show_enemy_details)
                context.show_enemy_details(static_cast<std::size_t>(data));
            if (context.show_enemy_context_menu)
                context.show_enemy_context_menu(window, static_cast<std::size_t>(data), screen_point);
            else if (context.spawn_selected_enemy)
                context.spawn_selected_enemy();
        } else {
            if (data < 0 || static_cast<std::size_t>(data) >= context.pocket_count) {
                return Handled();
            }
            if (context.selected_pocket_index)
                *context.selected_pocket_index = static_cast<std::size_t>(data);
            if (context.context_item_id) *context.context_item_id = 0;
            if (context.show_pocket_details)
                context.show_pocket_details(static_cast<std::size_t>(data));
            if (context.show_pocket_context_menu)
                context.show_pocket_context_menu(window, static_cast<std::size_t>(data), screen_point);
            else if (context.assign_pocket)
                context.assign_pocket();
        }
        return Handled();
    }

    if (source != app.search_results && source != app.owned_items &&
        source != app.recommendations) {
        if (context.show_modifier_row_menu) {
            POINT pt{GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param)};
            for (std::size_t i = 0; i < kModifierRowCount; ++i) {
                const auto& row_ui = app.modifier_rows[i];
                if (row_ui.label == nullptr || !IsWindowVisible(row_ui.label)) continue;
                RECT rc{};
                if (!GetWindowRect(row_ui.label, &rc)) continue;
                if (pt.x == -1 && pt.y == -1) {
                    const HWND focus = GetFocus();
                    if (focus == row_ui.pin || focus == row_ui.minus ||
                        focus == row_ui.plus) {
                        pt = {rc.left + 8, rc.bottom};
                        context.show_modifier_row_menu(window, static_cast<ModifierRow>(i), pt);
                        return Handled();
                    }
                } else if (source == row_ui.label ||
                           (source == window && PtInRect(&rc, pt))) {
                    context.show_modifier_row_menu(window, static_cast<ModifierRow>(i), pt);
                    return Handled();
                }
            }
        }
        return Handled();
    }
    POINT screen_point{};
    LRESULT row = LB_ERR;
    LRESULT item_data = LB_ERR;
    const bool virtual_search = source == app.search_results;
    if (!ResolveListHit(source, l_param, screen_point, row, item_data,
                        !virtual_search)) {
        return Handled();
    }
    if (virtual_search) {
        if (row < 0 || static_cast<std::size_t>(row) >= context.search_result_count ||
            !context.search_result_id) {
            return Handled();
        }
        item_data = context.search_result_id(static_cast<std::size_t>(row));
    }
    if (item_data == LB_ERR || item_data <= 0) return Handled();
    SendMessageW(source, LB_SETCURSEL, row, 0);
    if (context.show_item_details) context.show_item_details(static_cast<int>(item_data));
    if (context.show_item_context_menu) {
        context.show_item_context_menu(window, static_cast<int>(item_data), screen_point);
    }
    return Handled();
}

} // namespace

Result Handle(HWND window, UINT message, WPARAM w_param, LPARAM l_param,
              Context& context) {
    if (context.app == nullptr) return {};
    AppState& app = *context.app;
    switch (message) {
    case kMessageScrollPortrait:
        app.portrait_wheel.Cancel();
        return ScrollPortrait(window, static_cast<int>(w_param), context);
    case kMessageWheelPortrait:
        return FlushWheel(window, context);
    case WM_ENTERSIZEMOVE:
        app.portrait_wheel.Cancel();
        if (context.in_size_move) *context.in_size_move = true;
        return Handled();
    case WM_EXITSIZEMOVE: {
        if (context.in_size_move) *context.in_size_move = false;
        // A move-only drag must not relayout or repaint every child. This is
        // especially important when the visible floating strip is dragged.
        RECT client{};
        GetClientRect(window, &client);
        if (context.background_cache_size == nullptr ||
            context.background_cache_size->cx != client.right - client.left ||
            context.background_cache_size->cy != client.bottom - client.top) {
            if (context.rebuild_background) context.rebuild_background(window);
            if (context.request_layout) context.request_layout();
            RedrawWindow(window, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
        return Handled();
    }
    case WM_DPICHANGED: {
        if (context.dpi == nullptr) return Handled();
        const UINT previous_dpi = *context.dpi;
        *context.dpi = HIWORD(w_param);
        if (context.portrait_mode && *context.portrait_mode &&
            previous_dpi != 0 && previous_dpi != *context.dpi)
            app.portrait_scroll = MulDiv(app.portrait_scroll,
                static_cast<int>(*context.dpi), static_cast<int>(previous_dpi));
        if (context.portrait_mode && *context.portrait_mode &&
            context.full_window_rect_valid && *context.full_window_rect_valid &&
            context.full_window_rect && context.full_window_rect_dpi &&
            previous_dpi != 0 && previous_dpi != *context.dpi) {
            const UINT saved_dpi = *context.full_window_rect_dpi == 0
                ? previous_dpi : *context.full_window_rect_dpi;
            const int saved_width = context.full_window_rect->right -
                                    context.full_window_rect->left;
            const int saved_height = context.full_window_rect->bottom -
                                     context.full_window_rect->top;
            context.full_window_rect->right = context.full_window_rect->left +
                MulDiv(saved_width, static_cast<int>(*context.dpi),
                       static_cast<int>(saved_dpi));
            context.full_window_rect->bottom = context.full_window_rect->top +
                MulDiv(saved_height, static_cast<int>(*context.dpi),
                       static_cast<int>(saved_dpi));
            *context.full_window_rect_dpi = *context.dpi;
        }
        if (context.create_fonts) context.create_fonts();
        if (context.apply_fonts) context.apply_fonts(window);
        const RECT* suggested = reinterpret_cast<const RECT*>(l_param);
        SetWindowPos(window, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left,
                     suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        DeleteBackgroundCache(context);
        if (context.layout) context.layout(window);
        RedrawWindow(window, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
        return Handled();
    }
    case WM_SIZE:
        if (w_param != SIZE_MINIMIZED) {
            RECT client{};
            GetClientRect(window, &client);
            const bool client_size_changed = context.background_cache_size == nullptr ||
                context.background_cache_size->cx != client.right - client.left ||
                context.background_cache_size->cy != client.bottom - client.top;
            if (client_size_changed) {
                if ((!context.in_size_move || !*context.in_size_move) &&
                    context.rebuild_background)
                    context.rebuild_background(window);
                // Scrollbar changes performed by the current layout also
                // send WM_SIZE. That layout will use the final client width;
                // do not enqueue a second pass while it is still running.
                if ((!context.layout_in_progress || !*context.layout_in_progress) &&
                    context.request_layout) context.request_layout();
            }
            if (context.apply_deferred_inventory)
                context.apply_deferred_inventory(window);
        }
        return Handled();
    case WM_VSCROLL: {
        if (l_param != 0 || !context.portrait_mode || !*context.portrait_mode) return {};
        app.portrait_wheel.Cancel();
        SCROLLINFO info{sizeof(info), SIF_TRACKPOS | SIF_PAGE};
        GetScrollInfo(window, SB_VERT, &info);
        int next = app.portrait_scroll;
        const int step = MulDiv(48, static_cast<int>(context.dpi ? *context.dpi : 96), 96);
        switch (LOWORD(w_param)) {
        case SB_LINEUP: next -= step; break;
        case SB_LINEDOWN: next += step; break;
        case SB_PAGEUP: next -= std::max(step, static_cast<int>(info.nPage) - step); break;
        case SB_PAGEDOWN: next += std::max(step, static_cast<int>(info.nPage) - step); break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: next = info.nTrackPos; break;
        case SB_TOP: next = 0; break;
        case SB_BOTTOM: next = app.portrait_scroll_max; break;
        default: return Handled();
        }
        return ScrollPortrait(window, next, context);
    }
    case WM_MOUSEWHEEL:
        if (context.portrait_mode && *context.portrait_mode && !(GET_KEYSTATE_WPARAM(w_param) & MK_CONTROL)) {
            return QueueWheel(window, GET_WHEEL_DELTA_WPARAM(w_param), context);
        }
        app.portrait_wheel.Cancel();
        return {};
    case WM_ERASEBKGND:
        // Background painting belongs to WM_PAINT. Page changes intentionally
        // invalidate without an erase pass, so drawing only here can leave the
        // parent surface blank until a move or resize forces another erase.
        return Handled(1);
    case WM_PRINTCLIENT: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        if (dc != nullptr && context.blit_background) context.blit_background(window, dc);
        return Handled();
    }
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        if (dc == nullptr) return {};
        if (context.blit_background) context.blit_background(window, dc);
        EndPaint(window, &paint);
        return Handled();
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        HWND control = reinterpret_cast<HWND>(l_param);
        SetTextColor(dc, context.colors.text);
        if (control == app.item_details || control == app.enemy_detail_body) {
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, context.colors.field);
            return Handled(reinterpret_cast<LRESULT>(context.colors.field_brush));
        }
        if (control == app.detail_filter_status ||
            control == app.search_filter_status) {
            SetTextColor(dc, context.colors.muted);
        } else {
            const int control_id = GetDlgCtrlID(control);
            if (control_id >= id_modifier_row_status_base &&
                control_id < id_modifier_row_status_base +
                    static_cast<int>(kModifierRowCount)) {
                wchar_t text[24]{};
                GetWindowTextW(control, text, static_cast<int>(std::size(text)));
                if (wcsncmp(text, L"成功", 2) == 0)
                    SetTextColor(dc, context.colors.success);
                else if (wcsncmp(text, L"处理中", 3) == 0)
                    SetTextColor(dc, context.colors.warning);
                else if (wcsncmp(text, L"失败", 2) == 0 ||
                         wcsncmp(text, L"未执行", 3) == 0)
                    SetTextColor(dc, context.colors.danger);
                else
                    SetTextColor(dc, context.colors.muted);
            }
        }
        const bool on_panel = context.colors.panel_brush != nullptr &&
            ui::dark::IsControlInsideVisibleGroup(window, control);
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, on_panel ? context.colors.panel : context.colors.background);
        return Handled(reinterpret_cast<LRESULT>(
            on_panel ? context.colors.panel_brush : context.colors.background_brush));
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, context.colors.text);
        SetBkColor(dc, context.colors.field);
        return Handled(reinterpret_cast<LRESULT>(context.colors.field_brush));
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        HWND control = reinterpret_cast<HWND>(l_param);
        const bool on_panel = context.colors.panel_brush != nullptr &&
            ui::dark::IsControlInsideVisibleGroup(window, control);
        SetTextColor(dc, context.colors.text);
        SetBkColor(dc, on_panel ? context.colors.panel : context.colors.background);
        return Handled(reinterpret_cast<LRESULT>(
            on_panel ? context.colors.panel_brush : context.colors.background_brush));
    }
    case WM_CONTEXTMENU:
        return HandleContextMenu(window, w_param, l_param, context);
    case WM_HOTKEY: {
        if (context.hotkey_manager == nullptr) return Handled();
        const auto action = context.hotkey_manager->Resolve(w_param, l_param);
        if (!action.has_value()) return Handled();
        if (context.can_execute_hotkey) {
            std::wstring reason;
            if (!context.can_execute_hotkey(*action, reason)) {
                if (context.post_log && !reason.empty()) context.post_log(reason);
                return Handled();
            }
        }
        {
            std::wstring cooldown_message;
            if (!context.hotkey_manager->TryConsumeCooldown(w_param, cooldown_message)) {
                if (context.post_log && !cooldown_message.empty())
                    context.post_log(cooldown_message);
                return Handled();
            }
        }
        if (action == HotkeyAction::toggle_portrait) {
            if (context.toggle_portrait) context.toggle_portrait();
        } else if (action == HotkeyAction::focus_search) {
            if (context.activate_page) context.activate_page(window, PageId::library);
            SetFocus(app.search_edit);
            SendMessageW(app.search_edit, EM_SETSEL, 0, -1);
        } else if (action == HotkeyAction::toggle_god_mode) {
            if (context.toggle_god_mode) context.toggle_god_mode();
        } else if (action == HotkeyAction::previous_room) {
            if (context.previous_room) context.previous_room();
        } else if (context.execute_hotkey_action) {
            context.execute_hotkey_action(*action);
        }
        return Handled();
    }
    case WM_TIMER:
        if (w_param == context.timers.focus_search) {
            KillTimer(window, context.timers.focus_search);
            PostMessageW(window, context.focus_search_message, 0, 0);
            return Handled();
        }
        if (w_param == context.timers.icon_warmup) {
            if (!IsIconic(window) &&
                (!context.in_size_move || !*context.in_size_move) &&
                context.warm_icons) context.warm_icons();
            return Handled();
        }
        if (w_param == context.timers.process_watch) {
            if (context.check_target_process) context.check_target_process();
            return Handled();
        }
        if (w_param == context.timers.mutation_watch) {
            if (context.check_mutation_timeout) context.check_mutation_timeout();
            return Handled();
        }
        if (w_param == context.timers.floating_strip) {
            if (context.tick_floating_strip) context.tick_floating_strip();
            return Handled();
        }
        return {};
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l_param);
        const bool portrait = context.portrait_mode && *context.portrait_mode;
        const int minimum_width = portrait ? 430 : 1000;
        const int minimum_height = portrait ? 600 : 650;
        const UINT dpi = context.dpi ? *context.dpi : 96;
        info->ptMinTrackSize.x = MulDiv(minimum_width, static_cast<int>(dpi), 96);
        info->ptMinTrackSize.y = MulDiv(minimum_height, static_cast<int>(dpi), 96);
        if (portrait) {
            MONITORINFO monitor{sizeof(monitor)};
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
                info->ptMinTrackSize.x = std::min(info->ptMinTrackSize.x,
                    std::max(1L, monitor.rcWork.right - monitor.rcWork.left - 32));
                info->ptMinTrackSize.y = std::min(info->ptMinTrackSize.y,
                    std::max(1L, monitor.rcWork.bottom - monitor.rcWork.top - 32));
            }
        }
        return Handled();
    }
    case WM_CLOSE:
        if (context.has_pipe && context.has_pipe()) {
            const int response = MessageBoxW(
                window,
                L"游戏内代理仍然保持连接。是否先安全卸载代理，再关闭 Isaac Lens？",
                L"Isaac Lens", MB_ICONWARNING | MB_YESNOCANCEL);
            if (response == IDCANCEL) return Handled();
            if (response == IDYES) {
                if (context.app) context.app->close_after_agent_unload = true;
                if (context.request_unload) context.request_unload();
                if (!context.has_pipe()) {
                    DestroyWindow(window);
                }
                return Handled();
            }
        }
        if (context.app) context.app->close_after_agent_unload = false;
        DestroyWindow(window);
        return Handled();
    case WM_DESTROY:
        KillTimer(window, context.timers.focus_search);
        KillTimer(window, context.timers.icon_warmup);
        KillTimer(window, context.timers.process_watch);
        KillTimer(window, context.timers.mutation_watch);
        KillTimer(window, context.timers.floating_strip);
        if (context.shutdown_hotkeys) context.shutdown_hotkeys();
        if (context.detach_logger) context.detach_logger();
        if (context.stop_agent) context.stop_agent();
        if (context.detach_agent_messages) context.detach_agent_messages();
        if (context.detach_ui_refresh) context.detach_ui_refresh();
        DeleteBackgroundCache(context);
        PostQuitMessage(0);
        return Handled();
    default:
        return {};
    }
}

} // namespace isaac_lens::controller::ui_window
