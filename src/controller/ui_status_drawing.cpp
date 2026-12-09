#include "ui_status_drawing.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include "ui_control_style.h"

namespace isaac_lens::controller::ui {
constexpr COLORREF kColorPanel = RGB(39, 30, 27);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);
constexpr COLORREF kColorSuccess = RGB(88, 145, 102);

COLORREF ConnectionStatusColor(std::uint32_t status) noexcept {
    switch (status) {
    case 5: return kColorSuccess;
    case 4:
    case 7: return RGB(177, 52, 46);
    case 1:
    case 2:
    case 3:
    case 6: return RGB(190, 132, 62);
    default: return kColorMuted;
    }
}

void DrawStatusCard(const DRAWITEMSTRUCT& item, const StatusDrawingState& state) {
    if (item.CtlID == id_state) {
        state.draw_dashboard(item);
        return;
    }
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    wchar_t label[512]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    const std::wstring_view text(label);
    const auto has_any = [&](std::initializer_list<const wchar_t*> needles) {
        for (const wchar_t* needle : needles) {
            if (text.find(needle) != std::wstring_view::npos) return true;
        }
        return false;
    };

    if (item.CtlID == id_quick_hint) {
        // 底部语义化状态栏：根据反馈语义切换状态灯与强调色，平时静默沉稳不抢视线
        COLORREF dot_color = RGB(138, 114, 92);
        COLORREF bar_fill = RGB(26, 21, 20);
        COLORREF bar_border = RGB(62, 46, 39);
        COLORREF text_color = kColorMuted;
        if (has_any({L"失败", L"错误", L"拒绝", L"超时", L"拦截", L"异常"})) {
            dot_color = RGB(214, 72, 64);
            bar_fill = RGB(38, 22, 21);
            bar_border = RGB(126, 52, 46);
            text_color = RGB(250, 208, 200);
        } else if (has_any({L"正在", L"等待游戏", L"已接收", L"已发送", L"未确认", L"请先"})) {
            dot_color = RGB(214, 152, 68);
            bar_fill = RGB(36, 27, 20);
            bar_border = RGB(118, 84, 46);
            text_color = RGB(248, 226, 184);
        } else if (text.find(L"等待操作") == std::wstring_view::npos &&
                   has_any({L"已", L"成功", L"完成", L"开启", L"恢复"})) {
            dot_color = kColorSuccess;
            bar_fill = RGB(24, 31, 26);
            bar_border = RGB(58, 96, 68);
            text_color = kColorText;
        }
        const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(item.hDC, bar_fill);
        FillRect(item.hDC, &item.rcItem, stock_brush);
        SetDCBrushColor(item.hDC, bar_border);
        FrameRect(item.hDC, &item.rcItem, stock_brush);
        const int dot_sz = scale(7);
        RECT dot_rc{item.rcItem.left + scale(10),
                    (item.rcItem.top + item.rcItem.bottom - dot_sz) / 2,
                    item.rcItem.left + scale(10) + dot_sz,
                    (item.rcItem.top + item.rcItem.bottom + dot_sz) / 2};
        SetDCBrushColor(item.hDC, dot_color);
        SetDCPenColor(item.hDC, state.adjust_color(dot_color, 28));
        const HGDIOBJ old_b = SelectObject(item.hDC, stock_brush);
        const HGDIOBJ old_p = SelectObject(item.hDC, GetStockObject(DC_PEN));
        Ellipse(item.hDC, dot_rc.left, dot_rc.top, dot_rc.right, dot_rc.bottom);
        SelectObject(item.hDC, old_b);
        SelectObject(item.hDC, old_p);

        const HGDIOBJ old_f = SelectObject(
            item.hDC, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, text_color);
        RECT text_rc = item.rcItem;
        text_rc.left = dot_rc.right + scale(8);
        text_rc.right -= scale(10);
        DrawTextW(item.hDC, label, -1, &text_rc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_f);
        return;
    }

    controls::DrawButtonSurface(item.hDC, item.rcItem,
        {kColorPanel, controls::hairline, kColorText}, state.dpi);
    COLORREF icon_color = kColorMuted;
    if (item.CtlID == id_agent) {
        icon_color = ConnectionStatusColor(state.connection_status);
    } else if (item.CtlID == id_process) {
        icon_color = (text.find(L"未找到") == std::wstring_view::npos &&
                      text.find(L"正在") == std::wstring_view::npos)
            ? kColorSuccess : RGB(132, 112, 94);
    } else if (item.CtlID == id_build) {
        if (has_any({L"不可用", L"不受支持", L"仅离线图鉴"})) icon_color = RGB(132, 112, 94);
        else if (has_any({L"回退", L"兼容"})) icon_color = RGB(198, 144, 68);
        else icon_color = kColorSuccess;
    } else if (item.CtlID == id_data_status) {
        icon_color = has_any({L"条", L"已载入", L"就绪"}) ? RGB(212, 168, 82) : kColorMuted;
    }
    RECT icon_rect{item.rcItem.left + scale(10),
                   (item.rcItem.top + item.rcItem.bottom - scale(9)) / 2,
                   item.rcItem.left + scale(19),
                   (item.rcItem.top + item.rcItem.bottom + scale(9)) / 2};
    SetDCBrushColor(item.hDC, icon_color);
    SetDCPenColor(item.hDC, state.adjust_color(icon_color, 35));
    HGDIOBJ old_icon_brush = SelectObject(item.hDC, GetStockObject(DC_BRUSH));
    HGDIOBJ old_icon_pen = SelectObject(item.hDC, GetStockObject(DC_PEN));
    Ellipse(item.hDC, icon_rect.left, icon_rect.top, icon_rect.right, icon_rect.bottom);
    SelectObject(item.hDC, old_icon_brush);
    SelectObject(item.hDC, old_icon_pen);
    const HGDIOBJ old_font = SelectObject(item.hDC, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    RECT text_rect = item.rcItem;
    text_rect.left += scale(27);
    text_rect.right -= scale(7);
    DrawTextW(item.hDC, label, -1, &text_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
}

void DrawModifierRowLabel(const DRAWITEMSTRUCT& item, const StatusDrawingState& state) {
    const int index = item.CtlID - id_modifier_row_label_base;
    if (index < 0 || index >= static_cast<int>(state.modifier_row_count)) return;
    RECT box = item.rcItem;
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    const auto px = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    const int icon_size = std::min<int>(box.bottom - box.top - px(6), px(24));
    RECT icon_box{box.left + px(2), box.top + (box.bottom - box.top - icon_size) / 2,
                  box.left + px(2) + icon_size,
                  box.top + (box.bottom - box.top + icon_size) / 2};
    const ModifierRow row = static_cast<ModifierRow>(index);
    const bool sprite_drawn = state.draw_modifier_row_sprite &&
        state.draw_modifier_row_sprite(item.hDC, row, icon_box);
    Gdiplus::Image* icon = sprite_drawn || !state.modifier_row_icon
        ? nullptr : state.modifier_row_icon(row);
    if (!sprite_drawn && icon == nullptr && state.ui_icon)
        icon = state.ui_icon(state.modifier_row_info(static_cast<ModifierRow>(index)).icon);
    if (!sprite_drawn && icon != nullptr && icon->GetLastStatus() == Gdiplus::Ok) {
        DrawImageAlpha(item.hDC, icon, icon_box, nullptr, true);
    }
    RECT text_box{icon_box.right + px(8), box.top, box.right, box.bottom};
    DrawTextW(item.hDC, state.modifier_row_info(static_cast<ModifierRow>(index)).label, -1,
              &text_box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}
}
