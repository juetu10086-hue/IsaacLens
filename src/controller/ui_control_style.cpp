#include "ui_control_style.h"
#include "ui_dark_theme.h"
#include "ui_paint_buffer.h"

#include <CommCtrl.h>
#include <Richedit.h>
#include <algorithm>

namespace isaac_lens::controller::ui::controls {
namespace {
constexpr UINT_PTR kFeedbackSubclass = 0x494C4346;
constexpr wchar_t kHotProperty[] = L"IsaacLens.Control.Hot";

COLORREF Shift(COLORREF value, int delta) noexcept {
    const auto adjust = [delta](BYTE channel) {
        return static_cast<BYTE>(std::clamp(static_cast<int>(channel) + delta, 0, 255));
    };
    return RGB(adjust(GetRValue(value)), adjust(GetGValue(value)), adjust(GetBValue(value)));
}

void ClearHot(HWND control) noexcept {
    if (RemovePropW(control, kHotProperty)) {
        TRACKMOUSEEVENT cancel{sizeof(cancel), TME_CANCEL | TME_LEAVE, control, 0};
        TrackMouseEvent(&cancel);
        InvalidateRect(control, nullptr, FALSE);
    }
}

bool PointerOver(HWND control) noexcept {
    if (!control || !IsWindowEnabled(control) || !IsWindowVisible(control)) return false;
    const HWND capture = GetCapture();
    if (capture && capture != control) return false;
    POINT cursor{};
    // WindowFromPoint respects clipping/occlusion: a child can still contain
    // the cursor geometrically while another window or a menu covers it.
    return GetCursorPos(&cursor) && WindowFromPoint(cursor) == control;
}

void UpdateHot(HWND control) noexcept {
    if (!PointerOver(control)) { ClearHot(control); return; }
    if (GetPropW(control, kHotProperty)) return;
    TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, control, 0};
    if (TrackMouseEvent(&tracking) &&
        SetPropW(control, kHotProperty, reinterpret_cast<HANDLE>(1)))
        InvalidateRect(control, nullptr, FALSE);
}

void PaintFieldFrame(HWND control) noexcept {
    if (!IsWindow(control)) return;
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_STYLE));
    const DWORD extended = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_EXSTYLE));
    if ((style & WS_BORDER) == 0 && (extended & WS_EX_CLIENTEDGE) == 0) return;
    RECT bounds{}, client{};
    if (!GetWindowRect(control, &bounds) || !GetClientRect(control, &client)) return;
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    if (width <= 0 || height <= 0) return;
    POINT origin{};
    if (!ClientToScreen(control, &origin)) return;
    OffsetRect(&client, origin.x - bounds.left, origin.y - bounds.top);
    const HDC dc = GetWindowDC(control);
    if (!dc) return;
    const int saved = SaveDC(dc);
    if (saved == 0) { ReleaseDC(control, dc); return; }
    // Recolor the existing edge only; do not cover text, native scrollbars or
    // change the client rectangle. Focus never requests a parent repaint.
    ExcludeClipRect(dc, client.left, client.top, client.right, client.bottom);
    const UINT dpi = GetDpiForWindow(control);
    const int thickness = std::max(1, GetSystemMetricsForDpi(
        (extended & WS_EX_CLIENTEDGE) != 0 ? SM_CXEDGE : SM_CXBORDER, dpi ? dpi : 96));
    RECT edge{0, 0, width, height};
    const bool is_hot = GetPropW(control, kHotProperty) != nullptr && PointerOver(control);
    const COLORREF outline = !IsWindowEnabled(control) ? RGB(58, 45, 39)
        : GetFocus() == control ? RGB(208, 152, 82)
        : is_hot ? RGB(126, 92, 68) : hairline;
    for (int inset = 0; inset < thickness && !IsRectEmpty(&edge); ++inset) {
        SetDCBrushColor(dc, inset == 0 ? outline : field);
        FrameRect(dc, &edge, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        InflateRect(&edge, -1, -1);
    }
    // 当纵向与横向滚动条同时存在时，右下角交界块默认由系统画亮灰底，显式用暗底覆盖
    if ((style & (WS_VSCROLL | WS_HSCROLL)) == (WS_VSCROLL | WS_HSCROLL)) {
        RECT corner{client.right, client.bottom, width - thickness, height - thickness};
        if (!IsRectEmpty(&corner)) {
            SetDCBrushColor(dc, field);
            FillRect(dc, &corner, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        }
    }
    RestoreDC(dc, saved);
    ReleaseDC(control, dc);
}

LRESULT CALLBACK FeedbackProc(HWND control, UINT message, WPARAM wp, LPARAM lp,
                              UINT_PTR id, DWORD_PTR button) {
    if (message == WM_NCDESTROY) {
        RemovePropW(control, kHotProperty);
        RemoveWindowSubclass(control, FeedbackProc, id);
        return DefSubclassProc(control, message, wp, lp);
    }
    if (button) {
        if (message == WM_ERASEBKGND &&
            (GetWindowLongPtrW(control, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW) {
            // Shared painters fill the entire requested area before commit.
            // Do not expose the native erase pass between button states.
            return 1;
        }
        if (message == WM_MOUSEMOVE &&
            (!GetPropW(control, kHotProperty) || GetCapture() == control)) {
            // Native BUTTON captures on press and keeps receiving moves even
            // outside its rectangle. Those moves must not restore hover.
            UpdateHot(control);
        } else if (message == WM_MOUSELEAVE || message == WM_CANCELMODE ||
                   (message == WM_ENABLE && !wp) || (message == WM_SHOWWINDOW && !wp)) {
            ClearHot(control);
        }
    } else {
        if (message == WM_MOUSEMOVE && !GetPropW(control, kHotProperty)) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, control, 0};
            if (TrackMouseEvent(&tracking) &&
                SetPropW(control, kHotProperty, reinterpret_cast<HANDLE>(1))) {
                PaintFieldFrame(control);
            }
        } else if (message == WM_MOUSELEAVE || message == WM_CANCELMODE ||
                   (message == WM_ENABLE && !wp) || (message == WM_SHOWWINDOW && !wp)) {
            if (RemovePropW(control, kHotProperty)) {
                TRACKMOUSEEVENT cancel{sizeof(cancel), TME_CANCEL | TME_LEAVE, control, 0};
                TrackMouseEvent(&cancel);
                PaintFieldFrame(control);
            }
        } else if (message == WM_NCPAINT) {
            const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_STYLE));
            const DWORD extended = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_EXSTYLE));
            // 无滚动条的输入框/列表不走系统默认 3D 亮白边框绘制，直接一次绘成暗色细边，杜绝白边闪烁
            if ((style & (WS_VSCROLL | WS_HSCROLL)) == 0 &&
                ((style & WS_BORDER) != 0 || (extended & WS_EX_CLIENTEDGE) != 0)) {
                PaintFieldFrame(control);
                return 0;
            }
        }
    }
    // Never consume click, keyboard, capture or IME messages. The native
    // button remains responsible for pressed state and exactly one BN_CLICKED.
    const auto result = DefSubclassProc(control, message, wp, lp);
    if (button && (message == WM_CAPTURECHANGED || message == WM_WINDOWPOSCHANGED ||
                   (message == WM_ENABLE && wp) || (message == WM_SHOWWINDOW && wp)))
        UpdateHot(control);
    if (!button && (message == WM_NCPAINT || message == WM_SETFOCUS ||
                    message == WM_KILLFOCUS || message == WM_ENABLE || message == WM_THEMECHANGED))
        PaintFieldFrame(control);
    return result;
}

BOOL CALLBACK InstallChild(HWND control, LPARAM) {
    InstallControlFeedback(control);
    return TRUE;
}
} // namespace

ButtonPalette ResolveButtonPalette(ButtonRole role, ButtonState state) noexcept {
    if (state.disabled) return {RGB(31, 26, 24), RGB(58, 45, 39), RGB(161, 143, 126)};
    ButtonPalette palette{surface, hairline, ink};
    switch (role) {
    case ButtonRole::utility: palette.fill = field; break;
    case ButtonRole::primary: palette = {accent, accent_edge, RGB(255, 245, 229)}; break;
    case ButtonRole::danger: palette = {field, RGB(177, 52, 46), RGB(239, 163, 145)}; break;
    case ButtonRole::warning: palette = {RGB(69, 46, 30), RGB(119, 85, 47), RGB(249, 224, 178)}; break;
    default: break;
    }
    if (state.selected) palette.fill = raised;
    if (state.pressed) palette.fill = Shift(palette.fill, -10);
    else if (state.hot) {
        palette.fill = Shift(palette.fill, 8);
        palette.outline = Shift(palette.outline, 18);
    }
    if (state.focused) palette.outline = focus;
    return palette;
}

bool IsButtonHot(HWND control) noexcept {
    return control && GetPropW(control, kHotProperty) && PointerOver(control);
}

ButtonPalette ResolveNavigationPalette(ButtonState state, COLORREF backdrop) noexcept {
    if (state.disabled) return {backdrop, backdrop, RGB(161, 143, 126)};
    COLORREF fill = state.selected ? raised : state.hot ? Shift(backdrop, 8) : backdrop;
    if (state.pressed) fill = Shift(state.selected ? raised : backdrop, -5);
    return {fill, state.focused ? focus : fill,
        state.selected || state.hot || state.focused ? ink : muted};
}
ButtonState ReadButtonState(const DRAWITEMSTRUCT& item, bool selected) noexcept {
    DWORD_PTR button = 0;
    const bool managed = item.hwndItem &&
        GetWindowSubclass(item.hwndItem, FeedbackProc, kFeedbackSubclass, &button) && button;
    return {(item.itemState & ODS_DISABLED) != 0, (item.itemState & ODS_SELECTED) != 0,
        managed ? IsButtonHot(item.hwndItem) : (item.itemState & ODS_HOTLIGHT) != 0,
        (item.itemState & ODS_FOCUS) != 0 && (item.itemState & ODS_NOFOCUSRECT) == 0,
        selected};
}

void InstallControlFeedback(HWND control, bool keyboard_stop) noexcept {
    if (!control) return;
    wchar_t name[32]{};
    if (!GetClassNameW(control, name, 32)) return;
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_STYLE));
    const bool button = lstrcmpiW(name, L"BUTTON") == 0 && (style & BS_TYPEMASK) == BS_OWNERDRAW;
    const bool rich_edit =
        lstrcmpiW(name, L"RICHEDIT50W") == 0 || lstrcmpiW(name, L"RichEdit20W") == 0;
    const bool edit = lstrcmpiW(name, L"EDIT") == 0 || rich_edit;
    const bool list = lstrcmpiW(name, L"LISTBOX") == 0 || lstrcmpiW(name, L"ComboLBox") == 0;
    const bool list_view = lstrcmpiW(name, WC_LISTVIEWW) == 0;
    if (!button && !edit && !list && !list_view) return;
    if (!button) {
        dark::AllowDarkWindow(control);
        if (rich_edit) {
            SendMessageW(control, EM_SETBKGNDCOLOR, 0, field);
        } else if (list_view) {
            ListView_SetBkColor(control, field);
            ListView_SetTextBkColor(control, field);
            ListView_SetTextColor(control, ink);
        }
    }
    if (keyboard_stop && lstrcmpiW(name, L"ComboLBox") != 0 && (style & WS_TABSTOP) == 0)
        SetWindowLongPtrW(control, GWL_STYLE, style | WS_TABSTOP);
    SetWindowSubclass(control, FeedbackProc, kFeedbackSubclass, button ? 1 : 0);
}
void InstallControlFeedbackTree(HWND parent) noexcept {
    if (parent) EnumChildWindows(parent, InstallChild, 0);
}

void DrawButtonSurface(HDC dc, const RECT& area, ButtonPalette palette, UINT dpi) noexcept {
    if (!dc || IsRectEmpty(&area)) return;
    const HGDIOBJ old_brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    const HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
    const COLORREF old_fill = SetDCBrushColor(dc, palette.fill);
    const COLORREF old_border = SetDCPenColor(dc, palette.outline);
    const int radius = std::max(1, MulDiv(6, static_cast<int>(dpi ? dpi : 96), 96));
    RoundRect(dc, area.left, area.top, area.right, area.bottom, radius, radius);
    // 顶部 1px 柔和内高光，提升按钮微立体质感
    if (palette.fill != RGB(31, 26, 24) && area.bottom - area.top >= 18 &&
        area.right - area.left > radius * 2 + 4) {
        SetDCPenColor(dc, Shift(palette.fill, 15));
        MoveToEx(dc, area.left + radius / 2 + 1, area.top + 1, nullptr);
        LineTo(dc, area.right - radius / 2 - 1, area.top + 1);
    }
    SetDCBrushColor(dc, old_fill); SetDCPenColor(dc, old_border);
    SelectObject(dc, old_brush); SelectObject(dc, old_pen);
}

void DrawNavigationSurface(HDC dc, const RECT& area, ButtonState state, UINT dpi,
                           ButtonSurface kind, COLORREF backdrop) noexcept {
    if (!dc || IsRectEmpty(&area)) return;
    const auto scale = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi ? dpi : 96), 96); };
    const COLORREF old = SetDCBrushColor(dc, backdrop);
    const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    FillRect(dc, &area, brush);
    const auto palette = ResolveNavigationPalette(state, backdrop);
    RECT inner = area;
    InflateRect(&inner, -scale(1), -scale(1));
    // Idle navigation recedes into its panel. Selection, hover and keyboard
    // focus are the only surfaces, with no extra timers or parent invalidation.
    if (palette.fill != backdrop || state.focused)
        DrawButtonSurface(dc, inner, palette, dpi);
    if (state.selected) {
        const RECT marker = kind == ButtonSurface::navigation
            ? RECT{inner.left + scale(3), inner.top + scale(6),
                   inner.left + scale(4), inner.bottom - scale(6)}
            : RECT{inner.left + scale(8), inner.bottom - scale(3),
                   inner.right - scale(8), inner.bottom - scale(1)};
        SetDCBrushColor(dc, state.disabled ? muted :
            kind == ButtonSurface::navigation ? ink : accent_edge);
        FillRect(dc, &marker, brush);
    }
    SetDCBrushColor(dc, old);
}

namespace {
bool DrawControlButtonDirect(const DRAWITEMSTRUCT& item, HFONT font, ButtonRole role,
                             bool selected, UINT dpi, ButtonSurface kind) noexcept {
    if (!item.hDC) return false;
    const int saved = SaveDC(item.hDC);
    if (saved == 0) return false;
    if (!dpi) dpi = GetDpiForWindow(item.hwndItem);
    const auto state = ReadButtonState(item, selected);
    const auto palette = kind == ButtonSurface::action ? ResolveButtonPalette(role, state)
                                                       : ResolveNavigationPalette(state);
    SetDCBrushColor(item.hDC, background);
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    if (kind == ButtonSurface::action) DrawButtonSurface(item.hDC, item.rcItem, palette, dpi);
    else DrawNavigationSurface(item.hDC, item.rcItem, state, dpi, kind);
    SelectObject(item.hDC, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(item.hDC, TRANSPARENT); SetTextColor(item.hDC, palette.text);
    wchar_t label[512]{};
    GetWindowTextW(item.hwndItem, label, 512);
    RECT text = item.rcItem;
    InflateRect(&text, -MulDiv(8, static_cast<int>(dpi ? dpi : 96), 96), 0);
    DrawTextW(item.hDC, label, -1, &text,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    RestoreDC(item.hDC, saved);
    return true;
}
} // namespace

void DrawControlButton(const DRAWITEMSTRUCT& item, HFONT font, ButtonRole role,
                       bool selected, UINT dpi, ButtonSurface kind) noexcept {
    const int width = item.rcItem.right - item.rcItem.left;
    const int height = item.rcItem.bottom - item.rcItem.top;
    if (!item.hDC || width <= 0 || height <= 0) return;
    // Main-window routing and trinket tabs already provide a memory DC.
    // Avoid nested buffers there, preserving unusual caller mapping as well.
    if (GetObjectType(item.hDC) == OBJ_MEMDC || GetMapMode(item.hDC) != MM_TEXT ||
        GetGraphicsMode(item.hDC) != GM_COMPATIBLE || GetLayout(item.hDC) != 0) {
        DrawControlButtonDirect(item, font, role, selected, dpi, kind);
        return;
    }
    paint::Buffer buffer(item.hDC, width, height);
    const HDC dc = buffer.Get();
    if (!dc || !SetViewportOrgEx(dc, -item.rcItem.left, -item.rcItem.top, nullptr)) {
        DrawControlButtonDirect(item, font, role, selected, dpi, kind);
        return;
    }
    IntersectClipRect(dc, item.rcItem.left, item.rcItem.top, item.rcItem.right, item.rcItem.bottom);
    auto buffered = item; buffered.hDC = dc;
    if (!DrawControlButtonDirect(buffered, font, role, selected, dpi, kind)) {
        DrawControlButtonDirect(item, font, role, selected, dpi, kind);
        return;
    }
    if (!BitBlt(item.hDC, item.rcItem.left, item.rcItem.top, width, height,
                dc, item.rcItem.left, item.rcItem.top, SRCCOPY))
        DrawControlButtonDirect(item, font, role, selected, dpi, kind);
}
} // namespace isaac_lens::controller::ui::controls
