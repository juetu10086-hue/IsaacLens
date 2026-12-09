#include "ui_basic_drawing.h"

#include <algorithm>
#include <string>

#include "ui_control_routing.h"
#include "logging.h"
#include "ui_control_style.h"

namespace isaac_lens::controller::ui {
namespace {

constexpr COLORREF kColorField = RGB(27, 23, 22);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorSuccess = RGB(88, 145, 102);
constexpr COLORREF kColorDanger = RGB(177, 52, 46);

} // namespace

void DrawLogItem(const DRAWITEMSTRUCT& item, const BasicDrawingState& state) {
    const auto scale = [dpi = state.dpi](int value) {
        return MulDiv(value, static_cast<int>(dpi), 96);
    };
    if (item.itemID == static_cast<UINT>(-1)) return;
    const LRESULT length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
    if (length == LB_ERR) return;
    wchar_t stack_buf[512]{};
    std::wstring overflow;
    const wchar_t* text_ptr = stack_buf;
    int text_len = 0;
    if (length >= 0 && length < static_cast<LRESULT>(std::size(stack_buf))) {
        const LRESULT copied = SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID,
                                            reinterpret_cast<LPARAM>(stack_buf));
        text_len = copied != LB_ERR ? static_cast<int>(copied) : 0;
    } else {
        overflow.resize(length > 0 ? static_cast<std::size_t>(length) + 1 : 1, L'\0');
        const LRESULT copied = SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID,
                                            reinterpret_cast<LPARAM>(overflow.data()));
        text_len = copied != LB_ERR ? static_cast<int>(copied) : 0;
        text_ptr = overflow.c_str();
    }
    // Result colors come from structured outcomes, never substrings such as
    // "通过" inside "未通过" or words embedded in an item name.
    const auto severity = item.CtlID == id_log
        ? static_cast<LogSeverity>(SendMessageW(item.hwndItem, LB_GETITEMDATA, item.itemID, 0))
        : LogSeverity::information;
    const COLORREF accent = severity == LogSeverity::error ? kColorDanger :
        severity == LogSeverity::warning ? RGB(190, 132, 62) :
        severity == LogSeverity::success ? kColorSuccess : controls::muted;
    const COLORREF row_color = (item.itemState & ODS_SELECTED) != 0 ? controls::raised :
        (item.itemID % 2) == 0 ? kColorField : RGB(31, 26, 24);
    SetDCBrushColor(item.hDC, row_color);
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    HGDIOBJ previous_brush = SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, accent);
    HGDIOBJ previous_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    Ellipse(item.hDC, item.rcItem.left + scale(9), item.rcItem.top + scale(13),
            item.rcItem.left + scale(15), item.rcItem.top + scale(19));
    SelectObject(item.hDC, previous_brush);
    SelectObject(item.hDC, previous_pen);
    RECT text_rect = item.rcItem;
    text_rect.left += scale(23);
    text_rect.right -= scale(8);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    HGDIOBJ old_font = SelectObject(item.hDC, state.small_font);
    DrawTextW(item.hDC, text_ptr, text_len, &text_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        RECT focus = item.rcItem;
        InflateRect(&focus, -scale(2), -scale(2));
        DrawFocusRect(item.hDC, &focus);
    }
}

void DrawEnemyPlaceholder(HDC context, const RECT& area, bool boss,
                          const BasicDrawingState& state) {
    const int width = area.right - area.left;
    const int height = area.bottom - area.top;
    const int center_y = (area.top + area.bottom) / 2;
    const COLORREF paper = boss ? RGB(116, 69, 53) : RGB(91, 75, 61);
    const int pen_width = std::max(1, width / 18);
    const COLORREF outline_color = AdjustColor(paper, -36);
    HPEN custom_pen = pen_width > 1 ? CreatePen(PS_SOLID, pen_width, outline_color) : nullptr;
    HGDIOBJ old_brush = SelectObject(context, GetStockObject(DC_BRUSH));
    SetDCBrushColor(context, paper);
    HGDIOBJ old_pen = SelectObject(context, custom_pen != nullptr ? custom_pen : GetStockObject(DC_PEN));
    if (custom_pen == nullptr) SetDCPenColor(context, outline_color);
    RoundRect(context, area.left + width / 8, area.top + height / 10,
              area.right - width / 8, area.bottom - height / 10,
              std::max(4, width / 6), std::max(4, height / 6));
    SelectObject(context, old_brush);
    SelectObject(context, old_pen);
    if (custom_pen != nullptr) DeleteObject(custom_pen);

    SetBkMode(context, TRANSPARENT);
    SetTextColor(context, RGB(247, 226, 187));
    HGDIOBJ old_font = SelectObject(
        context, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
    RECT label{area.left, center_y - height / 5, area.right, center_y + height / 5};
    DrawTextW(context, L"维基", -1, &label, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(context, old_font);
}

} // namespace isaac_lens::controller::ui
