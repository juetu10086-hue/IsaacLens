#include "ui_floating_strip.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iterator>

#include "ui_floating_motion.h"

#pragma comment(lib, "msimg32.lib")

namespace isaac_lens::controller::ui_floating_strip {
namespace {

constexpr wchar_t kStripClass[] = L"IsaacLensFloatingHandle";
constexpr UINT kPollMilliseconds = 50;
// This timer supervises hover/reversal and the handoff only. DirectComposition
// advances the actual animation independently of the UI message queue.
constexpr UINT kMotionMilliseconds = 16;
constexpr ULONGLONG kCollapseDelayMilliseconds = 480;
constexpr ULONGLONG kHoverDelayMilliseconds = 70;
constexpr ULONGLONG kOpenDurationMilliseconds = 195;
constexpr ULONGLONG kCloseDurationMilliseconds = 145;
constexpr ULONGLONG kOpenGraceMilliseconds = 350;
constexpr ULONGLONG kReverseLeaveMilliseconds = 110;
constexpr ULONGLONG kKeyboardGraceMilliseconds = 1500;
// Some sessions defer paints for fully occluded HWNDs. Never keep the cached
// overlay intercepting input while waiting indefinitely for those paints.
constexpr ULONGLONG kRestoreTimeoutMilliseconds = 96;
constexpr COLORREF kPanel = RGB(39, 30, 27);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kBorder = RGB(111, 82, 62);
constexpr COLORREF kAccent = RGB(190, 69, 50);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);

int Scale(UINT dpi, int value) {
    return MulDiv(value, static_cast<int>(dpi == 0 ? 96 : dpi), 96);
}

bool InWindow(HWND window, POINT point) {
    HWND hit = WindowFromPoint(point);
    return hit == window || (hit != nullptr && IsChild(window, hit));
}

bool HasPendingPaint(HWND window) {
    if (GetUpdateRect(window, nullptr, FALSE)) return true;
    bool pending = false;
    EnumChildWindows(window, [](HWND child, LPARAM reference) -> BOOL {
        if (IsWindowVisible(child) && GetUpdateRect(child, nullptr, FALSE)) {
            *reinterpret_cast<bool*>(reference) = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&pending));
    return pending;
}

bool IsEditing(HWND window) {
    if (GetForegroundWindow() != window) return false;
    const HWND focus = GetFocus();
    if (focus == nullptr || !IsChild(window, focus)) return false;
    wchar_t name[32]{};
    if (GetClassNameW(focus, name, static_cast<int>(std::size(name))) == 0)
        return false;
    return _wcsicmp(name, L"Edit") == 0 ||
           _wcsnicmp(name, L"RichEdit", 8) == 0 ||
           (_wcsicmp(name, L"ComboBox") == 0 &&
            SendMessageW(focus, CB_GETDROPPEDSTATE, 0, 0) != 0);
}

bool IsUsingPopup(HWND window) {
    if (!IsWindowEnabled(window) || GetCapture() != nullptr) return true;
    GUITHREADINFO info{sizeof(info)};
    if (GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) &&
        (info.flags & (GUI_INMENUMODE | GUI_POPUPMENUMODE | GUI_SYSTEMMENUMODE)) != 0)
        return true;
    for (HWND foreground = GetForegroundWindow(); foreground != nullptr;
         foreground = GetWindow(foreground, GW_OWNER)) {
        if (foreground == window) return false;
        if (GetWindow(foreground, GW_OWNER) == window) return true;
    }
    return false;
}

void FillRounded(HDC dc, RECT rect, int radius, COLORREF fill, COLORREF stroke) {
    const HGDIOBJ old_brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    const HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, fill);
    SetDCPenColor(dc, stroke);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
}

struct StripFontCache {
    UINT dpi = 0;
    HFONT heading = nullptr;
    HFONT caption = nullptr;

    ~StripFontCache() { Reset(); }

    void Reset() noexcept {
        if (heading != nullptr) { DeleteObject(heading); heading = nullptr; }
        if (caption != nullptr) { DeleteObject(caption); caption = nullptr; }
        dpi = 0;
    }

    void Ensure(UINT target_dpi) noexcept {
        if (target_dpi == dpi && heading != nullptr && caption != nullptr) return;
        Reset();
        dpi = target_dpi;
        heading = CreateFontW(-Scale(dpi, 15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE,
                              FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, L"Segoe UI");
        caption = CreateFontW(-Scale(dpi, 11), 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                              FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH, L"Microsoft YaHei UI");
    }
};

void DrawContents(HDC dc, HWND host, RECT bounds, UINT dpi) {
    const auto S = [dpi](int value) { return Scale(dpi, value); };
    SetDCBrushColor(dc, kPanel);
    FillRect(dc, &bounds, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    FillRounded(dc, RECT{1, 1, bounds.right - 1, bounds.bottom - 1},
                S(13), kPanel, kBorder);

    // A small warm accent relates the handle to the existing quick panel.
    RECT accent{S(2), S(11), S(5), bounds.bottom - S(11)};
    SetDCBrushColor(dc, kAccent);
    FillRect(dc, &accent, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    const int icon_x = S(15);
    const int icon_y = (bounds.bottom - S(28)) / 2;
    FillRounded(dc, RECT{icon_x - S(3), icon_y - S(3),
                         icon_x + S(31), icon_y + S(31)},
                S(8), kField, kBorder);
    HICON icon = reinterpret_cast<HICON>(
        SendMessageW(host, WM_GETICON, ICON_SMALL2, 0));
    if (icon == nullptr)
        icon = reinterpret_cast<HICON>(GetClassLongPtrW(host, GCLP_HICONSM));
    if (icon != nullptr)
        DrawIconEx(dc, icon_x, icon_y, icon, S(28), S(28), 0, nullptr, DI_NORMAL);

    thread_local StripFontCache fonts;
    fonts.Ensure(dpi);
    SetBkMode(dc, TRANSPARENT);
    const int text_x = S(58);
    RECT title{text_x, S(10), bounds.right - S(54), S(31)};
    if (fonts.heading != nullptr) {
        const HGDIOBJ old_font = SelectObject(dc, fonts.heading);
        SetTextColor(dc, kText);
        DrawTextW(dc, L"Isaac Lens", -1, &title,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old_font);
    }
    RECT subtitle{text_x, S(32), bounds.right - S(54), S(51)};
    if (fonts.caption != nullptr) {
        const HGDIOBJ old_font = SelectObject(dc, fonts.caption);
        SetTextColor(dc, kMuted);
        DrawTextW(dc, L"悬停展开 · 拖动定位", -1, &subtitle,
                  DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        SelectObject(dc, old_font);
    }

    const int arrow_x = bounds.right - S(29);
    const int arrow_y = bounds.bottom / 2;
    FillRounded(dc, RECT{arrow_x - S(14), arrow_y - S(15),
                         arrow_x + S(14), arrow_y + S(15)},
                S(7), kField, kBorder);
    const int arrow_width = std::max(1, S(2));
    HPEN arrow_custom = arrow_width > 1 ? CreatePen(PS_SOLID, arrow_width, kText) : nullptr;
    const HGDIOBJ old_pen = SelectObject(dc, arrow_custom != nullptr ? arrow_custom : GetStockObject(DC_PEN));
    if (arrow_custom == nullptr) SetDCPenColor(dc, kText);
    MoveToEx(dc, arrow_x - S(5), arrow_y - S(2), nullptr);
    LineTo(dc, arrow_x, arrow_y + S(3));
    LineTo(dc, arrow_x + S(5), arrow_y - S(2));
    SelectObject(dc, old_pen);
    if (arrow_custom != nullptr) DeleteObject(arrow_custom);
}

} // namespace

LRESULT CALLBACK FloatingStrip::StripProc(HWND window, UINT message,
                                           WPARAM w_param, LPARAM l_param) {
    auto* strip = reinterpret_cast<FloatingStrip*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(l_param);
        strip = static_cast<FloatingStrip*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(strip));
    }
    if (strip != nullptr)
        return strip->HandleStripMessage(window, message, w_param, l_param);
    return DefWindowProcW(window, message, w_param, l_param);
}

LRESULT FloatingStrip::HandleStripMessage(HWND window, UINT message,
                                           WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    case WM_NCHITTEST: {
        // Reject input outside the current visual. HTTRANSPARENT forwards to
        // same-thread windows; it is not a cross-process click-through promise.
        RECT bounds{};
        GetWindowRect(window, &bounds);
        const int screen_y = static_cast<short>(HIWORD(l_param));
        if (motion_ != Motion::none && screen_y >= bounds.top + CurrentHeight())
            return HTTRANSPARENT;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
        TrackMouseEvent(&tracking);
        if (dragging_) {
            POINT cursor{};
            if (!GetCursorPos(&cursor)) return 0;
            const int delta_x = cursor.x - drag_cursor_.x;
            const int delta_y = cursor.y - drag_cursor_.y;
            if (!dragged_ &&
                (std::abs(delta_x) >= GetSystemMetrics(SM_CXDRAG) ||
                 std::abs(delta_y) >= GetSystemMetrics(SM_CYDRAG)))
                dragged_ = true;
            if (dragged_ && host_ != nullptr) {
                int x = drag_window_.x + delta_x;
                int y = drag_window_.y + delta_y;
                MONITORINFO monitor{sizeof(monitor)};
                if (GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST),
                                    &monitor)) {
                    RECT full{};
                    GetWindowRect(host_, &full);
                    const int width = std::max(1, static_cast<int>(
                        full.right - full.left - frame_inset_left_ - frame_inset_right_));
                    const int height = std::max(1, static_cast<int>(
                        full.bottom - full.top - frame_inset_top_ - frame_inset_bottom_));
                    const int left = static_cast<int>(monitor.rcWork.left);
                    const int top = static_cast<int>(monitor.rcWork.top);
                    const int right = static_cast<int>(monitor.rcWork.right);
                    const int bottom = static_cast<int>(monitor.rcWork.bottom);
                    x = std::clamp(x, left, std::max(left, right - width));
                    y = std::clamp(y, top, std::max(top, bottom - height));
                }
                SetWindowPos(window, HWND_TOPMOST, x, y, 0, 0,
                             SWP_NOSIZE | SWP_NOACTIVATE);
            }
        } else if (motion_ == Motion::closing && host_ != nullptr) {
            POINT cursor{};
            RECT visible{};
            GetCursorPos(&cursor);
            GetWindowRect(window, &visible);
            visible.bottom = visible.top + CurrentHeight();
            if (PtInRect(&visible, cursor)) Expand(host_);
        } else if (!suppress_hover_until_leave_ && hover_since_ == 0) {
            hover_since_ = GetTickCount64();
            if (host_ != nullptr && timer_id_ != 0 && collapsed_)
                SetTimer(host_, timer_id_, kMotionMilliseconds, nullptr);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        hover_since_ = 0;
        if (!dragging_) suppress_hover_until_leave_ = false;
        return 0;
    case WM_LBUTTONDOWN: {
        if (!collapsed_ || motion_ != Motion::none) return 0;
        dragging_ = true;
        dragged_ = false;
        hover_since_ = 0;
        GetCursorPos(&drag_cursor_);
        RECT rect{};
        GetWindowRect(window, &rect);
        drag_window_ = {rect.left, rect.top};
        SetCapture(window);
        return 0;
    }
    case WM_LBUTTONUP:
        if (dragging_) {
            const bool was_dragged = dragged_;
            dragging_ = false;
            dragged_ = false;
            ReleaseCapture();
            if (was_dragged) {
                RECT bar{};
                GetWindowRect(window, &bar);
                SetWindowPos(host_, nullptr,
                             bar.left - frame_inset_left_,
                             bar.top - frame_inset_top_, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                suppress_hover_until_leave_ = true;
            }
            else if (host_ != nullptr) Expand(host_);
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragging_ = false;
        hover_since_ = 0;
        return 0;
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONUP:
        if (host_ != nullptr) Expand(host_);
        return 0;
    case WM_NCDESTROY:
        if (strip_ == window) strip_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    default:
        break;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void FloatingStrip::ReleaseFrame() {
    if (bar_dc_ != nullptr && bar_old_bitmap_ != nullptr)
        SelectObject(bar_dc_, bar_old_bitmap_);
    if (bar_bitmap_ != nullptr) DeleteObject(bar_bitmap_);
    if (bar_dc_ != nullptr) DeleteDC(bar_dc_);
    if (render_dc_ != nullptr && render_old_bitmap_ != nullptr)
        SelectObject(render_dc_, render_old_bitmap_);
    if (render_bitmap_ != nullptr) DeleteObject(render_bitmap_);
    if (render_dc_ != nullptr) DeleteDC(render_dc_);
    if (frame_dc_ != nullptr && frame_old_bitmap_ != nullptr)
        SelectObject(frame_dc_, frame_old_bitmap_);
    if (frame_bitmap_ != nullptr) DeleteObject(frame_bitmap_);
    if (frame_dc_ != nullptr) DeleteDC(frame_dc_);
    bar_dc_ = nullptr;
    bar_bitmap_ = nullptr;
    bar_old_bitmap_ = nullptr;
    render_dc_ = nullptr;
    render_bitmap_ = nullptr;
    render_old_bitmap_ = nullptr;
    frame_dc_ = nullptr;
    frame_bitmap_ = nullptr;
    frame_old_bitmap_ = nullptr;
    frame_width_ = 0;
    frame_height_ = 0;
    bar_height_ = 0;
    capture_dpi_ = 0;
}

bool FloatingStrip::CaptureFrame(HWND window) {
    RECT bounds{};
    if (!GetWindowRect(window, &bounds)) return false;
    const RECT visible{
        bounds.left + frame_inset_left_, bounds.top + frame_inset_top_,
        bounds.right - frame_inset_right_, bounds.bottom - frame_inset_bottom_};
    const int width = static_cast<int>(visible.right - visible.left);
    const int height = static_cast<int>(visible.bottom - visible.top);
    if (width < 100 || height < 100) return false;
    // Screen capture is exact when the panel is unobscured. Never animate an
    // image that may contain another application laid over the panel.
    const POINT checks[]{
        {visible.left + width / 2, visible.top + height / 2},
        {visible.left + width / 4, visible.top + height / 4},
        {visible.left + width * 3 / 4, visible.top + height / 4},
        {visible.left + width / 2, visible.bottom - std::min(24, height / 4)},
    };
    for (POINT point : checks) {
        if (!InWindow(window, point)) return false;
    }
    HDC screen = GetDC(nullptr);
    if (screen == nullptr) return false;
    const UINT dpi = GetDpiForWindow(window);
    const int bar_height = Scale(dpi, 58);
    const bool reused = frame_dc_ != nullptr && render_dc_ != nullptr &&
        bar_dc_ != nullptr && frame_width_ == width && frame_height_ == height &&
        bar_height_ == bar_height && capture_dpi_ == dpi;
    if (!reused) {
        ReleaseFrame();
        frame_dc_ = CreateCompatibleDC(screen);
        frame_bitmap_ = CreateCompatibleBitmap(screen, width, height);
        render_dc_ = CreateCompatibleDC(screen);
        render_bitmap_ = CreateCompatibleBitmap(screen, width, height);
        bar_dc_ = CreateCompatibleDC(screen);
        bar_bitmap_ = CreateCompatibleBitmap(screen, width, bar_height);
    }
    bool success = false;
    if (frame_dc_ != nullptr && frame_bitmap_ != nullptr &&
        render_dc_ != nullptr && render_bitmap_ != nullptr &&
        bar_dc_ != nullptr && bar_bitmap_ != nullptr) {
        if (!reused) {
            frame_old_bitmap_ = SelectObject(frame_dc_, frame_bitmap_);
            render_old_bitmap_ = SelectObject(render_dc_, render_bitmap_);
            bar_old_bitmap_ = SelectObject(bar_dc_, bar_bitmap_);
        }
        if (frame_old_bitmap_ != nullptr && frame_old_bitmap_ != HGDI_ERROR &&
            render_old_bitmap_ != nullptr && render_old_bitmap_ != HGDI_ERROR &&
            bar_old_bitmap_ != nullptr && bar_old_bitmap_ != HGDI_ERROR) {
            success = BitBlt(frame_dc_, 0, 0, width, height, screen,
                             visible.left, visible.top, SRCCOPY | CAPTUREBLT) != FALSE;
            if (success && !reused)
                DrawContents(bar_dc_, window,
                             RECT{0, 0, width, bar_height}, dpi);
        }
    }
    ReleaseDC(nullptr, screen);
    if (!success) {
        if (frame_old_bitmap_ == HGDI_ERROR) frame_old_bitmap_ = nullptr;
        if (render_old_bitmap_ == HGDI_ERROR) render_old_bitmap_ = nullptr;
        if (bar_old_bitmap_ == HGDI_ERROR) bar_old_bitmap_ = nullptr;
        ReleaseFrame();
        return false;
    }
    frame_width_ = width;
    frame_height_ = height;
    bar_height_ = bar_height;
    capture_dpi_ = dpi;
    if (composition_active_ &&
        !compositor_.Upload(frame_dc_, bar_dc_, width, height, bar_height)) {
        // A remote session or a lost graphics device must not leave the main
        // panel clipped. Switch this hidden popup to the existing GDI path.
        compositor_.Reset();
        composition_active_ = false;
        const LONG_PTR style = GetWindowLongPtrW(strip_, GWL_EXSTYLE);
        SetWindowLongPtrW(strip_, GWL_EXSTYLE,
            (style & ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP)) | WS_EX_LAYERED);
        SetWindowPos(strip_, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    return true;
}

bool FloatingStrip::EnsureStrip(HWND window, UINT dpi) {
    if (strip_ != nullptr && IsWindow(strip_)) return true;
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.style = CS_DBLCLKS;
    cls.lpfnWndProc = StripProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, IDC_HAND);
    cls.lpszClassName = kStripClass;
    if (RegisterClassExW(&cls) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    host_ = window;
    strip_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
                             WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
                             kStripClass, L"Isaac Lens 快捷入口", WS_POPUP,
                             0, 0, Scale(dpi, 460), Scale(dpi, 58),
                             window, nullptr, cls.hInstance, this);
    if (strip_ == nullptr) return false;
    composition_active_ = compositor_.Initialize(strip_);
    if (!composition_active_) {
        const LONG_PTR style = GetWindowLongPtrW(strip_, GWL_EXSTYLE);
        SetWindowLongPtrW(strip_, GWL_EXSTYLE,
            (style & ~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP)) | WS_EX_LAYERED);
        SetWindowPos(strip_, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    OutputDebugStringW(composition_active_
        ? L"Isaac Lens: floating animation uses DirectComposition.\n"
        : L"Isaac Lens: floating animation uses the GDI fallback.\n");
    return true;
}

bool FloatingStrip::PlaceStrip(HWND window, UINT dpi, int requested_height) {
    if (strip_ == nullptr || frame_dc_ == nullptr || render_dc_ == nullptr ||
        bar_dc_ == nullptr || dpi != capture_dpi_) return false;
    RECT rect{};
    if (!GetWindowRect(window, &rect)) return false;
    const int width = frame_width_;
    const int height = std::clamp(requested_height, bar_height_, frame_height_);
    if (width <= 0 || height <= 0) return false;
    if (composition_active_) {
        if (!compositor_.SetHeight(static_cast<float>(height))) return false;
        if (!SetWindowPos(strip_, HWND_TOPMOST,
                          rect.left + frame_inset_left_,
                          rect.top + frame_inset_top_, width, height,
                          SWP_NOACTIVATE | SWP_NOOWNERZORDER)) return false;
        strip_width_ = width;
        strip_height_ = height;
        return true;
    }
    if (BitBlt(render_dc_, 0, 0, width, height,
               frame_dc_, 0, 0, SRCCOPY) == FALSE) return false;
    const double visible_fraction = static_cast<double>(height - bar_height_) /
        static_cast<double>(std::max(1, frame_height_ - bar_height_));
    const BYTE bar_opacity = static_cast<BYTE>(std::clamp(
        static_cast<int>(std::lround(255.0 * (1.0 - visible_fraction))), 0, 255));
    if (bar_opacity != 0) {
        BLENDFUNCTION blend{AC_SRC_OVER, 0, bar_opacity, 0};
        if (AlphaBlend(render_dc_, 0, 0, width, bar_height_,
                       bar_dc_, 0, 0, width, bar_height_, blend) == FALSE)
            return false;
    }
    POINT destination{rect.left + frame_inset_left_,
                      rect.top + frame_inset_top_};
    SIZE size{width, height};
    POINT source{0, 0};
    if (UpdateLayeredWindow(strip_, nullptr, &destination, &size,
                            render_dc_, &source, 0, nullptr,
                            ULW_OPAQUE) == FALSE) return false;
    strip_width_ = width;
    strip_height_ = height;
    return true;
}

void FloatingStrip::Enable(HWND window, UINT_PTR timer_id) {
    if (enabled_ || window == nullptr) return;
    if (!EnsureStrip(window, GetDpiForWindow(window))) return;
    if (SetTimer(window, timer_id, kPollMilliseconds, nullptr) == 0) {
        DestroyWindow(strip_);
        compositor_.Reset();
        composition_active_ = false;
        return;
    }
    enabled_ = true;
    timer_id_ = timer_id;
    outside_since_ = 0;
    hover_since_ = 0;
    keyboard_since_ = 0;
}

bool FloatingStrip::PrepareKeyboardInput(HWND window, const MSG& message) {
    if (!enabled_ || window == nullptr || !IsWindow(window) || IsIconic(window) ||
        message.message < WM_KEYFIRST || message.message > WM_KEYLAST ||
        (message.hwnd != window && !IsChild(window, message.hwnd)))
        return false;
    keyboard_since_ = GetTickCount64();
    outside_since_ = 0;
    hover_since_ = 0;
    if (!collapsed_ && !restoring_ && motion_ == Motion::none) return false;
    // Restore the live HWND before Tab/Enter/arrow keys reach its controls.
    // A cached animation frame must never conceal the target of an action.
    Restore(window, true);
    return true;
}

void FloatingStrip::Restore(HWND window, bool immediate) {
    if ((!collapsed_ && !restoring_) || window == nullptr || !IsWindow(window)) return;
    motion_ = Motion::none;
    // Hold the full cached frame above the host until its queued paints and
    // deferred visual state have settled. No synchronous all-child repaint.
    if (!immediate && strip_ != nullptr && !PlaceStrip(window, capture_dpi_, frame_height_))
        immediate = true;
    collapsed_ = false;
    restoring_ = !immediate;
    restore_started_ = GetTickCount64();
    SetWindowRgn(window, nullptr, FALSE);
    if (!IsWindowVisible(window)) ShowWindow(window, SW_SHOWNOACTIVATE);
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
    if (immediate) FinishRestore(window);
    else if (timer_id_ != 0) SetTimer(window, timer_id_, kMotionMilliseconds, nullptr);
    outside_since_ = 0;
    hover_since_ = 0;
}

void FloatingStrip::FinishRestore(HWND window) {
    if (strip_ != nullptr) ShowWindow(strip_, SW_HIDE);
    restoring_ = false;
    opened_at_ = GetTickCount64();
    if (timer_id_ != 0) SetTimer(window, timer_id_, kPollMilliseconds, nullptr);
}

double FloatingStrip::ElapsedMilliseconds() const {
    LARGE_INTEGER now{};
    double elapsed = static_cast<double>(GetTickCount64() - motion_started_);
    if (counter_frequency_.QuadPart > 0 && QueryPerformanceCounter(&now))
        elapsed = static_cast<double>(now.QuadPart - motion_counter_.QuadPart) *
            1000.0 / static_cast<double>(counter_frequency_.QuadPart);
    return elapsed;
}

int FloatingStrip::CurrentHeight() const {
    if (motion_ == Motion::none) return motion_height_;
    if (motion_duration_ == 0) return motion_to_height_;
    return motion::Height(motion_from_height_, motion_to_height_,
                         ElapsedMilliseconds() / static_cast<double>(motion_duration_),
                         motion_ == Motion::opening);
}

void FloatingStrip::BeginMotion(Motion direction, int from_height, int to_height) {
    motion_ = direction;
    motion_from_height_ = from_height;
    motion_to_height_ = to_height;
    motion_height_ = from_height;
    motion_started_ = GetTickCount64();
    QueryPerformanceFrequency(&counter_frequency_);
    QueryPerformanceCounter(&motion_counter_);
    motion_duration_ = motion::DurationMs(direction == Motion::opening
        ? kOpenDurationMilliseconds : kCloseDurationMilliseconds,
        frame_height_ - bar_height_, std::abs(to_height - from_height));
    BOOL animate = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0) && !animate)
        motion_duration_ = 0;
    if (composition_active_) {
        RECT bounds{};
        GetWindowRect(host_, &bounds);
        // Resize the overlay once, not once per animation frame.
        if (!SetWindowPos(strip_, HWND_TOPMOST,
                          bounds.left + frame_inset_left_,
                          bounds.top + frame_inset_top_, frame_width_, frame_height_,
                          SWP_NOACTIVATE | SWP_NOOWNERZORDER) ||
            !compositor_.Animate(static_cast<float>(from_height),
                                 static_cast<float>(to_height),
                                 static_cast<float>(motion_duration_) / 1000.0f,
                                 direction == Motion::opening)) {
            Restore(host_, true);
            return;
        }
        // DirectComposition uses this same absolute QPC timestamp. Reversing
        // now starts from the displayed height, not an estimate one frame ahead.
        const auto composition_start = compositor_.AnimationStartCounter();
        if (composition_start != 0) motion_counter_.QuadPart = composition_start;
    }
    if (host_ != nullptr && timer_id_ != 0)
        SetTimer(host_, timer_id_, kMotionMilliseconds, nullptr);
}

void FloatingStrip::FinishOpen(HWND window) {
    Restore(window);
    opened_at_ = GetTickCount64();
    suppress_hover_until_leave_ = false;
}

void FloatingStrip::AdvanceMotion(HWND window, UINT dpi) {
    if (motion_ == Motion::none || strip_ == nullptr) return;
    const int next = CurrentHeight();
    if (next != motion_height_) {
        motion_height_ = next;
        if (!composition_active_ && !PlaceStrip(window, dpi, next)) {
            Restore(window, true);
            return;
        }
    }
    // Both paths use the same clock and easing, including after a reversal.
    if (ElapsedMilliseconds() < static_cast<double>(motion_duration_)) return;
    const Motion completed = motion_;
    motion_ = Motion::none;
    if (completed == Motion::opening) {
        FinishOpen(window);
    } else {
        if (!PlaceStrip(window, dpi, bar_height_)) {
            Restore(window, true);
            return;
        }
        if (timer_id_ != 0) SetTimer(window, timer_id_, kPollMilliseconds, nullptr);
    }
}

void FloatingStrip::Disable(HWND window, UINT_PTR timer_id) {
    Restore(window, true);
    if (window != nullptr) KillTimer(window, timer_id);
    ReleaseFrame();
    if (strip_ != nullptr && IsWindow(strip_)) DestroyWindow(strip_);
    strip_ = nullptr;
    compositor_.Reset();
    composition_active_ = false;
    restoring_ = false;
    host_ = nullptr;
    enabled_ = false;
    dragging_ = false;
    dragged_ = false;
    suppress_hover_until_leave_ = false;
    strip_width_ = 0;
    strip_height_ = 0;
    frame_inset_left_ = 0;
    frame_inset_top_ = 0;
    frame_inset_right_ = 0;
    frame_inset_bottom_ = 0;
    hover_since_ = 0;
    keyboard_since_ = 0;
    motion_ = Motion::none;
    timer_id_ = 0;
    opened_at_ = 0;
}

void FloatingStrip::Shutdown(HWND window, UINT_PTR timer_id) {
    if (window != nullptr) KillTimer(window, timer_id);
    if (strip_ != nullptr && IsWindow(strip_)) DestroyWindow(strip_);
    ReleaseFrame();
    strip_ = nullptr;
    compositor_.Reset();
    composition_active_ = false;
    restoring_ = false;
    host_ = nullptr;
    enabled_ = false;
    collapsed_ = false;
    motion_ = Motion::none;
    timer_id_ = 0;
    opened_at_ = 0;
    keyboard_since_ = 0;
}

void FloatingStrip::Collapse(HWND window, UINT dpi) {
    if (collapsed_ || restoring_ || !EnsureStrip(window, dpi)) return;
    RECT bounds{};
    RECT visible{};
    if (!GetWindowRect(window, &bounds)) return;
    frame_inset_left_ = frame_inset_top_ = frame_inset_right_ =
        frame_inset_bottom_ = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS,
                                        &visible, sizeof(visible))) &&
        visible.left >= bounds.left && visible.top >= bounds.top &&
        visible.right <= bounds.right && visible.bottom <= bounds.bottom &&
        visible.left - bounds.left <= Scale(dpi, 32) &&
        visible.top - bounds.top <= Scale(dpi, 32) &&
        bounds.right - visible.right <= Scale(dpi, 32) &&
        bounds.bottom - visible.bottom <= Scale(dpi, 32)) {
        frame_inset_left_ = visible.left - bounds.left;
        frame_inset_top_ = visible.top - bounds.top;
        frame_inset_right_ = bounds.right - visible.right;
        frame_inset_bottom_ = bounds.bottom - visible.bottom;
    }
    if (!CaptureFrame(window)) return;
    suppress_hover_until_leave_ = false;
    hover_since_ = 0;
    // Present the composed frame before clipping the live window. This keeps
    // the desktop from appearing for a frame between the two surfaces.
    if (!PlaceStrip(window, dpi, frame_height_)) {
        ReleaseFrame();
        return;
    }
    ShowWindow(strip_, SW_SHOWNOACTIVATE);
    HRGN empty = CreateRectRgn(0, 0, 0, 0);
    if (empty == nullptr || SetWindowRgn(window, empty, FALSE) == 0) {
        if (empty != nullptr) DeleteObject(empty);
        ShowWindow(strip_, SW_HIDE);
        ReleaseFrame();
        return;
    }
    // Keep the main window present in the taskbar while the popup is the only
    // visible hit target. No native children are resized during motion.
    collapsed_ = true;
    BeginMotion(Motion::closing, frame_height_, bar_height_);
    outside_since_ = 0;
    opened_at_ = 0;
}

void FloatingStrip::Expand(HWND window) {
    if (!collapsed_ || window == nullptr || !IsWindow(window)) return;
    if (dragging_) return;
    RECT bar{};
    RECT full{};
    GetWindowRect(strip_, &bar);
    GetWindowRect(window, &full);
    MONITORINFO monitor{sizeof(monitor)};
    if (GetMonitorInfoW(MonitorFromWindow(strip_, MONITOR_DEFAULTTONEAREST),
                        &monitor)) {
        const int width = full.right - full.left;
        const int height = full.bottom - full.top;
        const int x = std::clamp(bar.left - frame_inset_left_, monitor.rcWork.left,
                                 std::max(monitor.rcWork.left,
                                          monitor.rcWork.right - width));
        const int y = std::clamp(bar.top - frame_inset_top_, monitor.rcWork.top,
                                 std::max(monitor.rcWork.top,
                                          monitor.rcWork.bottom - height));
        SetWindowPos(window, nullptr, x, y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    outside_since_ = 0;
    hover_since_ = 0;
    suppress_hover_until_leave_ = false;
    if (frame_dc_ == nullptr || frame_height_ <= bar_height_) {
        Restore(window);
        return;
    }
    const int current_height = motion_ != Motion::none ? CurrentHeight() :
        std::max(bar_height_, static_cast<int>(bar.bottom - bar.top));
    BeginMotion(Motion::opening, current_height, frame_height_);
}

void FloatingStrip::Tick(HWND window, UINT dpi, bool in_size_move) {
    if (!enabled_ || window == nullptr || in_size_move) {
        outside_since_ = 0;
        return;
    }
    if (IsIconic(window)) {
        if (collapsed_ && strip_ != nullptr) ShowWindow(strip_, SW_HIDE);
        motion_ = Motion::none;
        if (restoring_) FinishRestore(window);
        if (timer_id_ != 0) SetTimer(window, timer_id_, kPollMilliseconds, nullptr);
        outside_since_ = 0;
        hover_since_ = 0;
        return;
    }
    if (restoring_) {
        const ULONGLONG elapsed = GetTickCount64() - restore_started_;
        if ((elapsed >= kMotionMilliseconds && !HasPendingPaint(window)) ||
            elapsed >= kRestoreTimeoutMilliseconds)
            FinishRestore(window);
        return;
    }
    if (composition_active_ && collapsed_ && !compositor_.Ready()) {
        Restore(window, true);
        return;
    }
    if (collapsed_ && dpi != capture_dpi_) {
        Restore(window, true);
        return;
    }
    if (motion_ != Motion::none) {
        POINT cursor{};
        RECT visible{};
        if (GetCursorPos(&cursor) && GetWindowRect(strip_, &visible)) {
            if (motion_ == Motion::closing) {
                visible.bottom = visible.top + CurrentHeight();
                if (PtInRect(&visible, cursor)) {
                    Expand(window);
                    return;
                }
            } else {
                visible.bottom = visible.top + frame_height_;
                if (PtInRect(&visible, cursor)) outside_since_ = 0;
                else {
                    const ULONGLONG now = GetTickCount64();
                    if (outside_since_ == 0) outside_since_ = now;
                    else if (now - outside_since_ >= kReverseLeaveMilliseconds) {
                        BeginMotion(Motion::closing, CurrentHeight(), bar_height_);
                        outside_since_ = 0;
                        return;
                    }
                }
            }
        }
        AdvanceMotion(window, dpi);
        return;
    }
    if (collapsed_) {
        if (strip_ == nullptr) return;
        if (dpi != capture_dpi_) {
            Restore(window);
            return;
        }
        if (!IsWindowVisible(strip_)) {
            if (!PlaceStrip(window, dpi, bar_height_)) {
                Restore(window);
                return;
            }
            ShowWindow(strip_, SW_SHOWNOACTIVATE);
        }
        if (dragging_) return;
        RECT main_rect{};
        RECT bar_rect{};
        GetWindowRect(window, &main_rect);
        GetWindowRect(strip_, &bar_rect);
        if (main_rect.left + frame_inset_left_ != bar_rect.left ||
            main_rect.top + frame_inset_top_ != bar_rect.top ||
            bar_rect.right - bar_rect.left !=
                main_rect.right - main_rect.left - frame_inset_left_ - frame_inset_right_ ||
            bar_rect.bottom - bar_rect.top != bar_height_) {
            if (!PlaceStrip(window, dpi, bar_height_)) {
                Restore(window);
                return;
            }
            GetWindowRect(strip_, &bar_rect);
        }
        POINT cursor{};
        if (!GetCursorPos(&cursor)) return;
        if (!PtInRect(&bar_rect, cursor) || WindowFromPoint(cursor) != strip_) {
            suppress_hover_until_leave_ = false;
            hover_since_ = 0;
        } else if (!suppress_hover_until_leave_) {
            const ULONGLONG now = GetTickCount64();
            if (hover_since_ == 0) hover_since_ = now;
            else if (now - hover_since_ >= kHoverDelayMilliseconds)
                Expand(window);
        }
        return;
    }
    if (!IsWindowVisible(window)) return;
    POINT cursor{};
    RECT bounds{};
    if (!GetCursorPos(&cursor) || !GetWindowRect(window, &bounds)) return;
    if (PtInRect(&bounds, cursor) && InWindow(window, cursor)) {
        outside_since_ = 0;
        return;
    }
    if (IsUsingPopup(window) || IsEditing(window)) {
        outside_since_ = 0;
        return;
    }
    const ULONGLONG now = GetTickCount64();
    if (GetForegroundWindow() == window && keyboard_since_ != 0 &&
        now - keyboard_since_ < kKeyboardGraceMilliseconds) {
        outside_since_ = 0;
        return;
    }
    if (opened_at_ != 0 && now - opened_at_ < kOpenGraceMilliseconds) {
        outside_since_ = 0;
        return;
    }
    if (outside_since_ == 0) outside_since_ = now;
    else if (now - outside_since_ >= kCollapseDelayMilliseconds)
        Collapse(window, dpi);
}

} // namespace isaac_lens::controller::ui_floating_strip
