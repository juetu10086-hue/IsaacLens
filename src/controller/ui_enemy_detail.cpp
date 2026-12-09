#include "ui_enemy_detail.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace isaac_lens::controller::ui {
namespace {

constexpr COLORREF kColorPaper = RGB(229, 210, 169);
constexpr COLORREF kColorPaperEdge = RGB(164, 117, 74);
constexpr COLORREF kColorPaperText = RGB(57, 39, 29);

} // namespace

void DrawEnemyDetail(const DRAWITEMSTRUCT& item,
                     const EnemyDetailDrawingState& state) {
    const auto scale = [dpi = state.dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), 96);
    };
    HGDIOBJ old_brush = SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, kColorPaper);
    HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(DC_PEN));
    SetDCPenColor(item.hDC, kColorPaperEdge);
    RoundRect(item.hDC, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom,
              scale(10), scale(10));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);

    wchar_t buffer[4096]{};
    const int text_len = GetWindowTextW(item.hwndItem, buffer, static_cast<int>(std::size(buffer)));
    const std::wstring_view text_view(buffer, text_len > 0 ? static_cast<std::size_t>(text_len) : 0);
    const std::size_t first_eol = text_view.find(L"\r\n");
    const std::wstring_view title_view = text_view.empty() ? std::wstring_view(L"怪物档案")
        : (first_eol == std::wstring_view::npos ? text_view : text_view.substr(0, first_eol));
    const std::wstring_view body_view = first_eol == std::wstring_view::npos
        ? std::wstring_view{} : text_view.substr(first_eol + 2);
    const bool has_enemy = state.selected_enemy_index < state.enemy_database->size();
    const int header_height = static_cast<int>(item.rcItem.bottom - item.rcItem.top);
    const bool compact = header_height < scale(108);
    const int icon_margin = scale(compact ? 10 : 18);
    const int icon_size = compact
        ? std::min(scale(80), std::max(1, header_height - icon_margin * 2)) : scale(80);
    const RECT icon_box{item.rcItem.left + icon_margin, item.rcItem.top + icon_margin,
                        item.rcItem.left + icon_margin + icon_size,
                        item.rcItem.top + icon_margin + icon_size};
    old_brush = SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, RGB(80, 55, 42));
    old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    RoundRect(item.hDC, icon_box.left, icon_box.top, icon_box.right, icon_box.bottom,
              scale(12), scale(12));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    if (has_enemy) {
        const EnemyEntry& entry = (*state.enemy_database)[state.selected_enemy_index];
        if (Gdiplus::Image* icon = state.enemy_icon(entry); icon != nullptr) {
            const RECT icon_target{icon_box.left + scale(6), icon_box.top + scale(6),
                                   icon_box.right - scale(6), icon_box.bottom - scale(6)};
            DrawImageAlphaFit(item.hDC, icon, icon_target, true);
        } else {
            state.enemy_placeholder(item.hDC,
                RECT{icon_box.left + scale(14), icon_box.top + scale(14),
                     icon_box.right - scale(14), icon_box.bottom - scale(10)}, entry.boss);
        }
    }

    const int text_left = icon_box.right + scale(compact ? 14 : 20);
    RECT title{ text_left, item.rcItem.top + scale(compact ? 6 : 18),
        item.rcItem.right - scale(18), item.rcItem.top + scale(compact ? 32 : 48) };
    HGDIOBJ old_font = SelectObject(item.hDC, state.title_font != nullptr ? state.title_font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorPaperText);
    DrawTextW(item.hDC, title_view.data(), static_cast<int>(title_view.size()), &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, state.body_font != nullptr ? state.body_font : GetStockObject(DEFAULT_GUI_FONT));
    RECT body{text_left, item.rcItem.top + scale(compact ? 36 : 54),
        item.rcItem.right - scale(18), item.rcItem.bottom - scale(compact ? 6 : 16)};
    DrawTextW(item.hDC, body_view.empty() ? L"" : body_view.data(), static_cast<int>(body_view.size()), &body,
              DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
}

} // namespace isaac_lens::controller::ui
