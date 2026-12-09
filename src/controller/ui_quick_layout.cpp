#include "ui_quick_layout.h"

#include <algorithm>
#include <array>

#include "mutation_rules.h"
#include "ui_helpers.h"
#include "ui_quick_panel.h"

namespace isaac_lens::controller::ui {
namespace {

void Place(HWND control, int x, int y, int width, int height) {
    MoveWindowIfChanged(control, x, y, std::max(1, width),
                        std::max(1, height), TRUE);
}

void ClipControl(HWND control, HWND window, const RECT* viewport) {
    if (control == nullptr) return;
    constexpr wchar_t kClipped[] = L"IsaacLensQuickPanelClip";
    const bool clipped = GetPropW(control, kClipped) != nullptr;
    if (viewport == nullptr) {
        if (clipped) {
            SetWindowRgn(control, nullptr, FALSE);
            RemovePropW(control, kClipped);
        }
        return;
    }
    RECT bounds{};
    GetWindowRect(control, &bounds);
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&bounds), 2);
    RECT visible{};
    IntersectRect(&visible, &bounds, viewport);
    if (EqualRect(&bounds, &visible)) {
        if (clipped) {
            SetWindowRgn(control, nullptr, FALSE);
            RemovePropW(control, kClipped);
        }
        return;
    }
    HRGN old_region = CreateRectRgn(0, 0, 0, 0);
    if (old_region == nullptr) return;
    const int old_kind = clipped ? GetWindowRgn(control, old_region) : ERROR;
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (!IsRectEmpty(&visible) && region != nullptr) {
        SetRectRgn(region, visible.left - bounds.left, visible.top - bounds.top,
                   visible.right - bounds.left, visible.bottom - bounds.top);
    }
    if (region != nullptr) {
        if (old_kind != ERROR && EqualRgn(old_region, region)) DeleteObject(region);
        else if (!SetPropW(control, kClipped, reinterpret_cast<HANDLE>(1)) ||
                 SetWindowRgn(control, region, FALSE) == 0) {
            DeleteObject(region);
            if (!clipped) RemovePropW(control, kClipped);
        }
    }
    DeleteObject(old_region);
}

int BodyTop(const AppState& app, UINT dpi) {
    const auto S = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    return S(IsControlShown(app.player_selector) ? 132 : 98) + S(43) + S(42) + S(45);
}

void ClipRow(const AppState& app, ModifierRow row, HWND window, const RECT* viewport) {
    const auto& controls = app.modifier_rows[static_cast<std::size_t>(row)];
    for (HWND control : {controls.label, controls.edit, controls.minus, controls.plus,
                         controls.pin, controls.status}) ClipControl(control, window, viewport);
}

void PlaceRow(const AppState& app, ModifierRow value, int x, int y,
              int width, UINT dpi) {
    const auto S = [dpi](int n) { return MulDiv(n, static_cast<int>(dpi), 96); };
    const auto& row = app.modifier_rows[static_cast<std::size_t>(value)];
    const int gap = S(6);
    const int action = S(32);
    const int pin = S(66);
    const bool auxiliary = mutation_rules::ModifierRowSupportsPin(value) ||
        mutation_rules::ModifierRowSupportsActions(value);
    const int label = std::clamp(width * 27 / 100, S(80), S(104));
    // The number is the primary editing target. Use the available remainder,
    // rather than leaving unused space after an 84px-wide input.
    const int edit = std::max(1, width - label - action * 2 -
        gap * 3 - (auxiliary ? pin + gap : 0));
    const int input_y = y + S(2);
    const int edit_x = x + label + gap;
    const int minus_x = edit_x + edit + gap;
    const int plus_x = minus_x + action + gap;
    Place(row.label, x, input_y, label, S(32));
    Place(row.edit, edit_x, input_y, edit, S(32));
    Place(row.minus, minus_x, input_y, action, S(32));
    Place(row.plus, plus_x, input_y, action, S(32));
    if (auxiliary)
        Place(row.pin, x + width - pin, input_y, pin, S(32));
    Place(row.status, x + S(2), input_y + S(35), width - S(4), S(18));
}

} // namespace

void LayoutQuickPanel(AppState& app, HWND window, UINT dpi) {
    RECT client{};
    GetClientRect(window, &client);
    const int height = std::max(1, static_cast<int>(client.bottom - client.top));
    const auto S = [dpi](int n) { return MulDiv(n, static_cast<int>(dpi), 96); };
    const int margin = S(12);
    const int gap = S(7);
    // The body height does not depend on client width. Stabilize the native
    // scrollbar first, then place every control once at the final width.
    const bool player_visible = IsControlShown(app.player_selector);
    const int commands_y = S(player_visible ? 132 : 98);
    const int nav_y = commands_y + S(43);
    const int tabs_y = nav_y + S(42);
    const int viewport_y = tabs_y + S(45);
    const int feedback_height = S(26);
    const int viewport_height = std::max(0, height - margin - feedback_height - viewport_y);
    const auto rows = ui_quick_panel::Rows(app);
    const int extra = app.quick_tab == 0 ? S(45) : 0;
    const int available = std::max(1, height - viewport_y - margin - feedback_height - extra);
    const int step = std::clamp(available / std::max(1, static_cast<int>(rows.size())),
                              S(56), S(60));
    const int document_height = app.quick_tab == 3 ? S(224)
        : static_cast<int>(rows.size()) * step + extra;
    app.portrait_scroll_max = std::max(0, document_height - viewport_height);
    app.portrait_scroll = std::clamp(app.portrait_scroll, 0, app.portrait_scroll_max);
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    info.nMax = std::max(0, document_height - 1);
    info.nPage = static_cast<UINT>(std::max(1, viewport_height));
    info.nPos = app.portrait_scroll;
    SetScrollInfoIfChanged(window, SB_VERT, info);
    const bool scroll_visible = (GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL) != 0;
    if (scroll_visible != (app.portrait_scroll_max > 0))
        ShowScrollBar(window, SB_VERT, app.portrait_scroll_max > 0 ? TRUE : FALSE);
    GetClientRect(window, &client);
    const int width = std::max(1, static_cast<int>(client.right - client.left));
    const int content_width = width - margin * 2;
    const int open_width = S(112);
    const int pin_width = S(96);

    Place(app.page_title, margin, S(9),
          content_width - open_width - pin_width - gap * 2, S(43));
    Place(app.pin_toggle, width - margin - open_width - gap - pin_width,
          S(12), pin_width, S(36));
    Place(app.portrait_toggle, width - margin - open_width, S(12), open_width, S(36));

    const int chip_width = (content_width - gap) / 2;
    Place(app.process_text, margin, S(59), chip_width, S(28));
    Place(app.agent_text, margin + chip_width + gap, S(59),
          content_width - chip_width - gap, S(28));

    if (player_visible)
        Place(app.player_selector, margin, S(94), content_width, S(30));

    const int command_width = (content_width - gap * 2) / 3;
    constexpr std::array<int, 3> commands{id_refresh, id_inject, id_emergency_stop};
    for (std::size_t index = 0; index < commands.size(); ++index)
        Place(GetDlgItem(window, commands[index]),
              margin + static_cast<int>(index) * (command_width + gap),
              commands_y, command_width, S(34));

    Place(app.portrait_nav, margin, nav_y, content_width, S(300));
    const int tab_width = (content_width - gap * 3) / 4;
    for (std::size_t index = 0; index < app.quick_tabs.size(); ++index)
        Place(app.quick_tabs[index], margin + static_cast<int>(index) * (tab_width + gap),
              tabs_y, tab_width, S(34));

    const int body_x = margin + S(4);
    const int body_width = content_width - S(8);
    Place(app.quick_hint, margin, height - margin - S(22), content_width, S(22));
    const RECT viewport{body_x, viewport_y,
                        body_x + body_width, std::max(viewport_y, height - margin - feedback_height)};
    const int body_y = viewport_y - app.portrait_scroll;

    if (app.quick_tab == 3) {
        Place(app.room_status, body_x, body_y, body_width, S(28));
        ClipControl(app.room_status, window, &viewport);
        const int first_y = body_y + S(35);
        Place(GetDlgItem(window, id_room_previous), body_x, first_y, body_width, S(40));
        ClipControl(GetDlgItem(window, id_room_previous), window, &viewport);
        const int half = (body_width - gap) / 2;
        constexpr std::array<int, 4> room_actions{
            id_room_clear, id_room_open_doors, id_room_reset, id_room_reroll,
        };
        for (std::size_t index = 0; index < room_actions.size(); ++index) {
            Place(GetDlgItem(window, room_actions[index]),
                  body_x + static_cast<int>(index % 2) * (half + gap),
                  first_y + S(49) + static_cast<int>(index / 2) * S(48),
                  half, S(40));
            ClipControl(GetDlgItem(window, room_actions[index]), window, &viewport);
        }
        Place(GetDlgItem(window, id_room_entities), body_x,
              first_y + S(149), body_width, S(40));
        ClipControl(GetDlgItem(window, id_room_entities), window, &viewport);
        return;
    }

    const int rows_y = body_y;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        PlaceRow(app, rows[index], body_x, rows_y + static_cast<int>(index) * step,
                 body_width, dpi);
        ClipRow(app, rows[index], window, &viewport);
    }
    if (app.quick_tab == 0) {
        Place(GetDlgItem(window, id_room_previous), body_x,
              rows_y + static_cast<int>(rows.size()) * step + S(3),
              body_width, S(39));
        ClipControl(GetDlgItem(window, id_room_previous), window, &viewport);
    }
}

void ResetQuickPanelClipping(AppState& app) {
    if (app.window == nullptr) return;
    for (std::size_t index = 0; index < app.modifier_rows.size(); ++index)
        ClipRow(app, static_cast<ModifierRow>(index), app.window, nullptr);
    for (int id : {id_room_previous, id_room_clear, id_room_open_doors,
                   id_room_reset, id_room_reroll, id_room_entities})
        ClipControl(GetDlgItem(app.window, id), app.window, nullptr);
    ClipControl(app.room_status, app.window, nullptr);
    for (HWND control : {app.draft_status, app.draft_apply, app.draft_discard})
        ClipControl(control, app.window, nullptr);
}

void ScrollQuickPanel(AppState& app, HWND window, UINT dpi, int requested) {
    const int next = std::clamp(requested, 0, app.portrait_scroll_max);
    if (!app.portrait_quick_mode || next == app.portrait_scroll) return;
    app.portrait_scroll = next;
    LayoutQuickPanel(app, window, dpi);
    RECT changed{};
    GetClientRect(window, &changed);
    changed.top = BodyTop(app, dpi);
    RedrawWindow(window, &changed, nullptr,
                 RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void EnsureQuickPanelFocusVisible(AppState& app, HWND focus, UINT dpi) {
    if (!app.portrait_quick_mode || app.window == nullptr || focus == nullptr) return;
    bool operation = focus == app.room_status || focus == app.draft_status ||
        focus == app.draft_apply || focus == app.draft_discard;
    for (ModifierRow row : ui_quick_panel::Rows(app)) {
        const auto& controls = app.modifier_rows[static_cast<std::size_t>(row)];
        operation = operation || focus == controls.label || focus == controls.edit ||
            focus == controls.minus || focus == controls.plus || focus == controls.pin;
    }
    for (int id : {id_room_previous, id_room_clear, id_room_open_doors,
                   id_room_reset, id_room_reroll, id_room_entities})
        operation = operation || focus == GetDlgItem(app.window, id);
    if (!operation) return;
    RECT bounds{}, client{};
    GetWindowRect(focus, &bounds);
    MapWindowPoints(HWND_DESKTOP, app.window, reinterpret_cast<POINT*>(&bounds), 2);
    GetClientRect(app.window, &client);
    const int top = BodyTop(app, dpi);
    const int bottom = client.bottom - MulDiv(38, static_cast<int>(dpi), 96);
    if (bounds.top < top)
        ScrollQuickPanel(app, app.window, dpi, app.portrait_scroll + bounds.top - top);
    else if (bounds.bottom > bottom)
        ScrollQuickPanel(app, app.window, dpi, app.portrait_scroll + bounds.bottom - bottom);
}

} // namespace isaac_lens::controller::ui
