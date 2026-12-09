#include "ui_page_drawing.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <cmath>

namespace isaac_lens::controller::ui {

constexpr COLORREF kColorPanel = RGB(39, 30, 27);
constexpr COLORREF kColorBorder = RGB(111, 82, 62);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);
constexpr COLORREF kColorHairline = RGB(75, 55, 46);
constexpr COLORREF kColorAccent = RGB(145, 48, 39);
constexpr COLORREF kColorAccentStrong = RGB(190, 69, 50);
constexpr COLORREF kColorPaper = RGB(229, 210, 169);
constexpr COLORREF kColorPaperEdge = RGB(164, 117, 74);
constexpr COLORREF kColorBody = RGB(27, 23, 22);

const wchar_t* PageSubtitle(PageId page, const PageDrawingState& state) {
    return state.page_subtitle(page);
}
Gdiplus::Image* PageIllustration(PageId page, const PageDrawingState& state) {
    switch (page) {
    case PageId::overview: {
        const std::uint32_t index = state.selected_player_index < isaac_lens::kMaxPlayers
            ? state.selected_player_index : 0;
        const auto& player = (*state.players)[index];
        const int player_type = state.inventory_active && (player.flags & isaac_lens::player_state_type) != 0
            ? player.player_type : 0;
        return state.player_portrait(player_type);
    }
    case PageId::library: return state.item_icon(1);
    case PageId::recommendations: return state.item_icon(182);
    case PageId::modifier: return state.item_icon(105);
    case PageId::loadouts: return state.item_icon(534);
    case PageId::history: return state.item_icon(287);
    case PageId::data: return state.item_icon(21);
    case PageId::settings: return state.item_icon(63);
    case PageId::teleport: return state.item_icon(44);
    case PageId::trinkets: return state.ui_icon ? state.ui_icon(L"card") : nullptr;
    case PageId::enemies:
        if (state.selected_enemy_index < (*state.enemy_database).size())
            return state.enemy_icon((*state.enemy_database)[state.selected_enemy_index]);
        if (!(*state.enemy_database).empty()) return state.enemy_icon((*state.enemy_database).front());
        return nullptr;
    case PageId::pocket:
        return state.ui_icon(state.pocket_kind == PocketKind::pill ? L"pill" : L"card");
    default: return nullptr;
    }
}

void DrawPageTitle(const DRAWITEMSTRUCT& item, const PageDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    wchar_t label[128]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    const int icon_size = std::min(scale(42),
        static_cast<int>(item.rcItem.bottom - item.rcItem.top) - scale(4));
    RECT icon_box{item.rcItem.left, item.rcItem.top + scale(1),
                  item.rcItem.left + icon_size, item.rcItem.top + scale(1) + icon_size};
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto stock_pen = static_cast<HPEN>(GetStockObject(DC_PEN));
    SetDCBrushColor(item.hDC, kColorPaper);
    SetDCPenColor(item.hDC, kColorPaperEdge);
    HGDIOBJ old_brush = SelectObject(item.hDC, stock_brush);
    HGDIOBJ old_pen = SelectObject(item.hDC, stock_pen);
    RoundRect(item.hDC, icon_box.left, icon_box.top, icon_box.right, icon_box.bottom,
              scale(9), scale(9));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    if (Gdiplus::Image* image = PageIllustration(
            state.app->portrait_quick_mode ? PageId::modifier : state.active_page, state);
        image != nullptr && image->GetLastStatus() == Gdiplus::Ok && image->GetWidth() > 0 && image->GetHeight() > 0) {
        RECT target = icon_box;
        InflateRect(&target, -scale(5), -scale(5));
        DrawImageAlphaFit(item.hDC, image, target, true);
    }

    const int text_left = icon_box.right + scale(12);
    HGDIOBJ old_font = SelectObject(item.hDC, state.title_font != nullptr
        ? state.title_font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    const bool quick = state.app->portrait_quick_mode;
    RECT title{text_left, item.rcItem.top, item.rcItem.right - scale(8),
               quick ? item.rcItem.bottom : item.rcItem.top + scale(28)};
    DrawTextW(item.hDC, label, -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (!quick) {
        SelectObject(item.hDC, state.small_font != nullptr
            ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item.hDC, kColorMuted);
        RECT subtitle{text_left, item.rcItem.top + scale(27),
                      item.rcItem.right - scale(8), item.rcItem.bottom};
        DrawTextW(item.hDC, state.page_subtitle(state.active_page), -1,
                  &subtitle, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SelectObject(item.hDC, old_font);

    SetDCPenColor(item.hDC, kColorHairline);
    old_pen = SelectObject(item.hDC, stock_pen);
    MoveToEx(item.hDC, text_left, item.rcItem.bottom - scale(1), nullptr);
    LineTo(item.hDC, item.rcItem.right, item.rcItem.bottom - scale(1));
    SelectObject(item.hDC, old_pen);
}

void DrawPageMessage(const DRAWITEMSTRUCT& item, const PageDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    wchar_t content[2048]{};
    GetWindowTextW(item.hwndItem, content, static_cast<int>(std::size(content)));
    std::wstring text(content);
    const std::size_t line_break = text.find(L"\r\n");
    const std::wstring title = line_break == std::wstring::npos ? text : text.substr(0, line_break);
    const std::wstring body = line_break == std::wstring::npos ? L"" : text.substr(line_break + 2);

    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto stock_pen = static_cast<HPEN>(GetStockObject(DC_PEN));
    SetDCBrushColor(item.hDC, kColorPanel);
    SetDCPenColor(item.hDC, kColorBorder);
    HGDIOBJ old_brush = SelectObject(item.hDC, stock_brush);
    HGDIOBJ old_pen = SelectObject(item.hDC, stock_pen);
    RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom,
              scale(14), scale(14));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);

    if (state.active_page == PageId::loadouts) {
        const int card_height = item.rcItem.bottom - item.rcItem.top;
        const int emblem_size = std::min(scale(42), card_height - scale(16));
        RECT emblem{item.rcItem.left + scale(16),
                    item.rcItem.top + (card_height - emblem_size) / 2,
                    item.rcItem.left + scale(16) + emblem_size,
                    item.rcItem.top + (card_height + emblem_size) / 2};
        SetDCBrushColor(item.hDC, state.adjust_color(kColorAccent, -46));
        SetDCPenColor(item.hDC, kColorAccentStrong);
        old_brush = SelectObject(item.hDC, stock_brush);
        old_pen = SelectObject(item.hDC, stock_pen);
        RoundRect(item.hDC, emblem.left, emblem.top, emblem.right, emblem.bottom,
                  scale(10), scale(10));
        SelectObject(item.hDC, old_brush);
        SelectObject(item.hDC, old_pen);

        HGDIOBJ old_font = SelectObject(item.hDC, state.heading_font);
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, kColorText);
        if (Gdiplus::Image* image = PageIllustration(PageId::loadouts, state);
            image != nullptr && image->GetLastStatus() == Gdiplus::Ok &&
            image->GetWidth() > 0 && image->GetHeight() > 0) {
            RECT target = emblem;
            InflateRect(&target, -scale(6), -scale(6));
            DrawImageAlphaFit(item.hDC, image, target, true);
        }

        const int text_left = emblem.right + scale(14);
        RECT title_rect{text_left, item.rcItem.top + scale(8),
                        item.rcItem.right - scale(16), item.rcItem.top + scale(32)};
        DrawTextW(item.hDC, title.c_str(), -1, &title_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, state.small_font);
        SetTextColor(item.hDC, kColorMuted);
        RECT body_rect{text_left, item.rcItem.top + scale(33),
                       item.rcItem.right - scale(16), item.rcItem.bottom - scale(7)};
        DrawTextW(item.hDC, body.c_str(), -1, &body_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
        return;
    }

    const bool data_warning = state.active_page == PageId::data &&
        (title.find(L"警告") != std::wstring::npos ||
         title.find(L"降级") != std::wstring::npos);
    const COLORREF accent = data_warning ? RGB(178, 126, 65) :
        state.active_page == PageId::data ? RGB(84, 133, 180) :
        state.active_page == PageId::settings ? RGB(137, 104, 166) : RGB(170, 96, 80);
    RECT emblem{item.rcItem.left + scale(24), item.rcItem.top + scale(24),
                item.rcItem.left + scale(78), item.rcItem.top + scale(78)};
    SetDCBrushColor(item.hDC, state.adjust_color(accent, -48));
    SetDCPenColor(item.hDC, accent);
    old_brush = SelectObject(item.hDC, stock_brush);
    old_pen = SelectObject(item.hDC, stock_pen);
    RoundRect(item.hDC, emblem.left, emblem.top, emblem.right, emblem.bottom, scale(16), scale(16));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    HGDIOBJ old_font = SelectObject(item.hDC, state.title_font);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, RGB(250, 244, 234));
    if (Gdiplus::Image* image = PageIllustration(state.active_page, state);
        image != nullptr && image->GetLastStatus() == Gdiplus::Ok &&
        image->GetWidth() > 0 && image->GetHeight() > 0) {
        RECT target = emblem;
        InflateRect(&target, -scale(8), -scale(8));
        DrawImageAlphaFit(item.hDC, image, target, true);
    }

    RECT title_rect{emblem.right + scale(18), item.rcItem.top + scale(23),
                    item.rcItem.right - scale(24), item.rcItem.top + scale(54)};
    DrawTextW(item.hDC, title.c_str(), -1, &title_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, state.body_font);
    SetTextColor(item.hDC, kColorMuted);
    RECT body_rect{title_rect.left, item.rcItem.top + scale(61), item.rcItem.right - scale(30),
                   item.rcItem.bottom - scale(72)};
    DrawTextW(item.hDC, body.c_str(), -1, &body_rect, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL);

    int badge_x = item.rcItem.left + scale(24);
    const int badge_y = item.rcItem.bottom - scale(48);
    const auto badge = [&](const wchar_t* label, COLORREF color, int width) {
        RECT rect{badge_x, badge_y, badge_x + scale(width), badge_y + scale(25)};
        SetDCBrushColor(item.hDC, color);
        HGDIOBJ previous = SelectObject(item.hDC, stock_brush);
        HGDIOBJ previous_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
        RoundRect(item.hDC, rect.left, rect.top, rect.right, rect.bottom, scale(9), scale(9));
        SelectObject(item.hDC, previous);
        SelectObject(item.hDC, previous_pen);
        SelectObject(item.hDC, state.small_font);
        SetTextColor(item.hDC, RGB(242, 236, 227));
        DrawTextW(item.hDC, label, -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        badge_x = rect.right + scale(8);
    };
    badge(L"纯本地运行", RGB(46, 91, 72), 94);
    badge(L"明确点击才写入", RGB(105, 69, 42), 126);
    badge(L"支持安全卸载", RGB(65, 74, 105), 112);
    SelectObject(item.hDC, old_font);
}
}
