#include "restore_scope_dialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

#include <CommCtrl.h>
#include <Uxtheme.h>
#include <dwmapi.h>

#include "ui_control_style.h"
#include "ui_dark_theme.h"
#include "ui_paint_buffer.h"

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Dwmapi.lib")
#pragma comment(lib, "Uxtheme.lib")

namespace isaac_lens::controller::loadout {
namespace {

// THESIS: 在任何恢复前明确选择边界，确认范围本身不执行游戏修改。
// OWN-WORLD: 沿用原生暗褐底、米色正文与中文系统字体，不建立新视觉体系。
// STORY: 先选记录范围，再检查事务预览；未勾选范围不得产生写入。
// FIRST VIEWPORT: 目标与说明在上，五个复选范围居中，边界说明与取消/确定在下。
// FORM: direct；这是现有配装流程中的保护焦点步骤，不替换主界面。
constexpr wchar_t kWindowClass[] = L"IsaacLens.RestoreScope";
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);
constexpr int kAll = 100;
constexpr int kPropertiesOnly = 101;
constexpr int kResourcesOnly = 102;
constexpr int kNone = 103;
constexpr int kFirstScope = 200;

HBRUSH BackgroundBrush() {
    static HBRUSH brush = CreateSolidBrush(kBackground);
    return brush;
}

constexpr wchar_t kCheckHotProperty[] = L"IsaacLens.Check.Hot";

LRESULT CALLBACK DarkCheckboxSubclassProc(HWND check, UINT message, WPARAM w_param,
                                          LPARAM l_param, UINT_PTR subclass_id, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemovePropW(check, kCheckHotProperty);
        RemoveWindowSubclass(check, DarkCheckboxSubclassProc, subclass_id);
        return DefSubclassProc(check, message, w_param, l_param);
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_MOUSEMOVE) {
        if (!GetPropW(check, kCheckHotProperty) && IsWindowEnabled(check)) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, check, 0};
            if (TrackMouseEvent(&tracking)) {
                SetPropW(check, kCheckHotProperty, reinterpret_cast<HANDLE>(1));
                InvalidateRect(check, nullptr, FALSE);
            }
        }
    } else if (message == WM_MOUSELEAVE || message == WM_CANCELMODE) {
        if (RemovePropW(check, kCheckHotProperty)) {
            InvalidateRect(check, nullptr, FALSE);
        }
    } else if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const HDC target_dc = BeginPaint(check, &paint);
        if (!target_dc) return 0;
        RECT client{};
        GetClientRect(check, &client);
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;
        if (width > 0 && height > 0) {
            ui::paint::Buffer buffer(target_dc, width, height);
            const HDC dc = buffer.Get() ? buffer.Get() : target_dc;
            FillRect(dc, &client, BackgroundBrush());
            const UINT dpi = GetDpiForWindow(check);
            const auto scale = [dpi](int v) {
                return MulDiv(v, static_cast<int>(dpi == 0 ? 96 : dpi), 96);
            };
            const bool enabled = IsWindowEnabled(check) != FALSE;
            const bool checked = SendMessageW(check, BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool focused = GetFocus() == check;
            const bool hot = enabled && GetPropW(check, kCheckHotProperty) != nullptr;
            const int box_size = scale(18);
            const int box_x = scale(4);
            const int box_y = (height - box_size) / 2;
            RECT box{box_x, box_y, box_x + box_size, box_y + box_size};
            const COLORREF fill = !enabled ? RGB(31, 26, 24)
                : checked ? ui::controls::accent
                : hot ? RGB(36, 29, 27) : ui::controls::field;
            const COLORREF outline = !enabled ? RGB(58, 45, 39)
                : focused ? ui::controls::focus
                : checked ? ui::controls::accent_edge
                : hot ? RGB(96, 74, 63) : ui::controls::hairline;
            ui::controls::DrawButtonSurface(dc, box, {fill, outline, kText}, dpi == 0 ? 96 : dpi);
            if (checked) {
                HPEN check_pen = CreatePen(PS_SOLID, std::max(1, scale(2)),
                    enabled ? RGB(255, 245, 229) : kMuted);
                const HGDIOBJ old_pen = SelectObject(dc, check_pen);
                MoveToEx(dc, box.left + scale(4), box_y + box_size / 2, nullptr);
                LineTo(dc, box.left + scale(8), box.bottom - scale(5));
                LineTo(dc, box.right - scale(4), box.top + scale(5));
                SelectObject(dc, old_pen);
                DeleteObject(check_pen);
            }
            const auto font = reinterpret_cast<HFONT>(SendMessageW(check, WM_GETFONT, 0, 0));
            const HGDIOBJ old_font = SelectObject(
                dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            wchar_t label[256]{};
            GetWindowTextW(check, label, static_cast<int>(std::size(label)));
            RECT text_rc{box.right + scale(10), 0, width, height};
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, enabled ? kText : kMuted);
            DrawTextW(dc, label, -1, &text_rc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            SelectObject(dc, old_font);
            if (dc != target_dc) {
                BitBlt(target_dc, 0, 0, width, height, dc, 0, 0, SRCCOPY);
            }
        }
        EndPaint(check, &paint);
        return 0;
    }
    const LRESULT result = DefSubclassProc(check, message, w_param, l_param);
    if (message == BM_SETCHECK || message == WM_LBUTTONDOWN || message == WM_LBUTTONUP ||
        message == WM_KEYUP || message == WM_SETFOCUS || message == WM_KILLFOCUS ||
        message == WM_ENABLE) {
        if (message == WM_ENABLE && !w_param) RemovePropW(check, kCheckHotProperty);
        InvalidateRect(check, nullptr, FALSE);
    }
    return result;
}

std::array<bool, 5> ScopeValues(const RestoreScope& scope) noexcept {
    return {scope.properties, scope.resources, scope.collectibles,
            scope.health, scope.equipment};
}

RestoreScope ScopeFromValues(const std::array<bool, 5>& values) noexcept {
    return {values[0], values[1], values[2], values[3], values[4]};
}

struct DialogState {
    HWND window = nullptr;
    HWND target = nullptr;
    HWND help = nullptr;
    HWND boundary = nullptr;
    HWND status = nullptr;
    HWND accept = nullptr;
    HWND cancel = nullptr;
    std::array<HWND, 4> presets{};
    std::array<HWND, 5> checks{};
    HFONT font = nullptr;
    UINT dpi = 96;
    RestoreScope available;
    RestoreScope selected;
    std::wstring target_text;
    bool fire_rate_recorded = false;
    bool done = false;
    bool accepted = false;

    int Scale(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }

    HWND Control(const wchar_t* type, const wchar_t* text, DWORD style, int id) {
        HWND control = CreateWindowExW(0, type, text,
            WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        if (control != nullptr) SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
        return control;
    }

    void SetFont() {
        HFONT replacement = CreateFontW(-Scale(14), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
            L"Microsoft YaHei UI");
        if (replacement == nullptr) return;
        const auto set = [&](HWND control) {
            if (control != nullptr) SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(replacement), TRUE);
        };
        for (HWND control : {target, help, boundary, status, accept, cancel}) set(control);
        for (HWND control : presets) set(control);
        for (HWND control : checks) set(control);
        if (font != nullptr) DeleteObject(font);
        font = replacement;
    }

    RestoreScope ReadSelection() const {
        std::array<bool, 5> values{};
        const auto allowed = ScopeValues(available);
        for (std::size_t index = 0; index < checks.size(); ++index) {
            values[index] = allowed[index] && checks[index] != nullptr &&
                SendMessageW(checks[index], BM_GETCHECK, 0, 0) == BST_CHECKED;
        }
        return ScopeFromValues(values);
    }

    void UpdateSelection() {
        selected = ReadSelection();
        if (accept != nullptr) EnableWindow(accept, selected.Any());
        const std::wstring text = selected.Any()
            ? L"本次范围：" + RestoreScopeText(selected)
            : L"请至少勾选一个已记录的范围。";
        if (status != nullptr) SetWindowTextW(status, text.c_str());
    }

    void ApplySelection(const RestoreScope& scope) {
        const auto values = ScopeValues(IntersectRestoreScope(scope, available));
        for (std::size_t index = 0; index < checks.size(); ++index) {
            if (checks[index] != nullptr) SendMessageW(checks[index], BM_SETCHECK,
                values[index] ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        UpdateSelection();
    }

    void Layout() {
        RECT client{};
        GetClientRect(window, &client);
        const int width = client.right;
        const int height = client.bottom;
        const int margin = Scale(20);
        const int content_width = (std::max)(Scale(300), width - margin * 2);
        const auto move = [&](HWND control, int x, int y, int w, int h) {
            if (control != nullptr) MoveWindow(control, x, y, w, h, TRUE);
        };
        move(target, margin, Scale(16), content_width, Scale(26));
        move(help, margin, Scale(46), content_width, Scale(46));
        const int preset_gap = Scale(8);
        const int preset_width = (content_width - preset_gap * 3) / 4;
        for (std::size_t index = 0; index < presets.size(); ++index) {
            move(presets[index], margin + static_cast<int>(index) *
                (preset_width + preset_gap), Scale(98), preset_width, Scale(30));
        }
        for (std::size_t index = 0; index < checks.size(); ++index) {
            move(checks[index], margin, Scale(141 + static_cast<int>(index) * 35),
                 content_width, Scale(30));
        }
        move(boundary, margin, Scale(329), content_width, Scale(86));
        const int button_y = height - Scale(54);
        move(status, margin, button_y - Scale(36), content_width, Scale(28));
        move(cancel, width - margin - Scale(226), button_y, Scale(106), Scale(34));
        move(accept, width - margin - Scale(110), button_y, Scale(110), Scale(34));
    }

    bool CreateControls() {
        target = Control(L"STATIC", target_text.c_str(), SS_LEFTNOWORDWRAP, 0);
        help = Control(L"STATIC",
            L"选择本次要处理的状态；未记录或此操作不支持的范围已禁用。\r\n"
            L"此窗口只确定范围，不执行游戏修改。", SS_LEFT, 0);
        constexpr std::array<const wchar_t*, 4> preset_labels{
            L"全部已记录", L"只属性", L"只资源", L"清空选择"};
        for (std::size_t index = 0; index < presets.size(); ++index) {
            presets[index] = Control(L"BUTTON", preset_labels[index],
                WS_TABSTOP | BS_OWNERDRAW, kAll + static_cast<int>(index));
        }
        std::array<std::wstring, 5> labels{
            L"属性 · 伤害、移速、射速、射程、弹速、幸运",
            L"资源 · 硬币、炸弹、钥匙",
            L"道具 · 收藏品及数量",
            L"心状态 · 红心上限与红/魂/黑/骨/腐心布局",
            L"装备 · 主动槽/充能、饰品、卡牌、胶囊"};
        const auto recorded = ScopeValues(available);
        for (std::size_t index = 0; index < checks.size(); ++index) {
            if (!recorded[index]) labels[index] += L"（未记录/不可用）";
            else if (index == 0 && !fire_rate_recorded) labels[index] += L"（射速未记录）";
            checks[index] = Control(L"BUTTON", labels[index].c_str(),
                WS_TABSTOP | BS_AUTOCHECKBOX, kFirstScope + static_cast<int>(index));
            if (checks[index] != nullptr) {
                EnableWindow(checks[index], recorded[index]);
                SetWindowSubclass(checks[index], DarkCheckboxSubclassProc,
                                  static_cast<UINT_PTR>(50 + index), 0);
            }
        }
        boundary = Control(L"STATIC", SnapshotBoundaryText().c_str(), SS_LEFT, 0);
        status = Control(L"STATIC", L"", SS_LEFT, 0);
        cancel = Control(L"BUTTON", L"取消", WS_TABSTOP | BS_OWNERDRAW, IDCANCEL);
        accept = Control(L"BUTTON", L"确定范围", WS_TABSTOP | BS_OWNERDRAW, IDOK);
        ui::controls::InstallControlFeedbackTree(window);
        SetFont();
        ApplySelection(selected);
        Layout();
        const auto exists = [](HWND control) { return control != nullptr; };
        return target != nullptr && help != nullptr && boundary != nullptr &&
            status != nullptr && cancel != nullptr && accept != nullptr &&
            std::all_of(presets.begin(), presets.end(), exists) &&
            std::all_of(checks.begin(), checks.end(), exists);
    }

    void Close(bool accept_selection) {
        selected = ReadSelection();
        if (accept_selection && !selected.Any()) return;
        accepted = accept_selection;
        done = true;
        if (window != nullptr) DestroyWindow(window);
    }
};

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        state = static_cast<DialogState*>(create->lpCreateParams);
        state->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }
    if (state == nullptr) return DefWindowProcW(window, message, w_param, l_param);
    switch (message) {
    case WM_CREATE:
        return state->CreateControls() ? 0 : -1;
    case WM_COMMAND: {
        const int id = LOWORD(w_param);
        if (HIWORD(w_param) != BN_CLICKED) break;
        if (id == IDOK) state->Close(true);
        else if (id == IDCANCEL) state->Close(false);
        else if (id == kAll) state->ApplySelection(state->available);
        else if (id == kPropertiesOnly)
            state->ApplySelection({true, false, false, false, false});
        else if (id == kResourcesOnly)
            state->ApplySelection({false, true, false, false, false});
        else if (id == kNone)
            state->ApplySelection({false, false, false, false, false});
        else if (id >= kFirstScope && id < kFirstScope + 5) state->UpdateSelection();
        return 0;
    }
    case WM_SIZE:
        state->Layout();
        return 0;
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize = {state->Scale(640), state->Scale(555)};
        return 0;
    }
    case WM_DPICHANGED: {
        state->dpi = HIWORD(w_param);
        state->SetFont();
        const auto* rect = reinterpret_cast<const RECT*>(l_param);
        SetWindowPos(window, nullptr, rect->left, rect->top,
            rect->right - rect->left, rect->bottom - rect->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        if (item != nullptr && item->CtlType == ODT_BUTTON) {
            ui::controls::DrawControlButton(*item, state->font,
                item->CtlID == IDOK ? ui::controls::ButtonRole::primary
                                    : ui::controls::ButtonRole::neutral,
                false, state->dpi);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        const HDC dc = reinterpret_cast<HDC>(w_param);
        const HWND control = reinterpret_cast<HWND>(l_param);
        SetTextColor(dc, (control == state->boundary || control == state->status ||
            control == state->help || !IsWindowEnabled(control)) ? kMuted : kText);
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, kBackground);
        return reinterpret_cast<LRESULT>(BackgroundBrush());
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, BackgroundBrush());
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CLOSE:
        state->Close(false);
        return 0;
    case WM_DESTROY:
        state->done = true;
        state->window = nullptr;
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        break;
    default:
        break;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

} // namespace

bool SelectRestoreScope(HWND owner, const LoadoutSnapshotData& snapshot,
                        RestoreScope& scope, const std::wstring& title,
                        const RestoreScope& allowed) {
    DialogState state;
    state.available = IntersectRestoreScope(RecordedRestoreScope(snapshot), allowed);
    if (!state.available.Any()) return false;
    state.selected = IntersectRestoreScope(scope, state.available);
    state.target_text = L"目标：" + snapshot.metadata.name;
    state.fire_rate_recorded = std::isfinite(snapshot.fire_rate);
    if (owner != nullptr && IsWindow(owner)) state.dpi = GetDpiForWindow(owner);
    if (state.dpi == 0) state.dpi = 96;

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    if (!GetClassInfoExW(instance, kWindowClass, &window_class)) {
        window_class.lpfnWndProc = WindowProc;
        window_class.hInstance = instance;
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = BackgroundBrush();
        window_class.lpszClassName = kWindowClass;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    }

    constexpr DWORD style = WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN;
    RECT rect{0, 0, state.Scale(640), state.Scale(520)};
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    RECT owner_rect{};
    if (owner == nullptr || !GetWindowRect(owner, &owner_rect)) {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &monitor))
            owner_rect = monitor.rcWork;
        else SystemParametersInfoW(SPI_GETWORKAREA, 0, &owner_rect, 0);
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const int x = owner_rect.left + (owner_rect.right - owner_rect.left - width) / 2;
    const int y = owner_rect.top + (owner_rect.bottom - owner_rect.top - height) / 2;
    const HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass, title.c_str(),
        style, x, y, width, height, owner, nullptr, instance, &state);
    if (window == nullptr) {
        if (state.font != nullptr) DeleteObject(state.font);
        return false;
    }
    const bool owner_was_enabled = owner != nullptr && IsWindowEnabled(owner);
    const HWND previous_focus = GetFocus();
    if (owner_was_enabled) EnableWindow(owner, FALSE);
    ui::dark::ShowWindowZeroFlash(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(state.cancel); // Enter cannot accidentally approve the initial all-selected scope.

    bool quit_received = false;
    int quit_code = 0;
    MSG message{};
    while (!state.done) {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result <= 0) {
            quit_received = result == 0;
            quit_code = static_cast<int>(message.wParam);
            state.accepted = false;
            if (state.window != nullptr) DestroyWindow(state.window);
            break;
        }
        // 全局快捷键不会经过禁用的 owner 的键盘检查，模态期间显式忽略。
        if (message.message == WM_HOTKEY && message.hwnd == owner) continue;
        if (state.window != nullptr &&
            (message.hwnd == state.window || IsChild(state.window, message.hwnd)) &&
            message.message == WM_KEYDOWN) {
            if (message.wParam == VK_ESCAPE) {
                state.Close(false);
                continue;
            }
            if (message.wParam == VK_RETURN) {
                const HWND focus = GetFocus();
                const DWORD focus_style = focus
                    ? static_cast<DWORD>(GetWindowLongPtrW(focus, GWL_STYLE)) : 0;
                if (focus && (focus_style & BS_TYPEMASK) == BS_OWNERDRAW) {
                    if (IsWindowEnabled(focus)) SendMessageW(focus, BM_CLICK, 0, 0);
                } else if (state.accept && IsWindowEnabled(state.accept)) {
                    state.Close(true);
                }
                continue;
            }
        }
        if (state.window != nullptr && IsDialogMessageW(state.window, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (owner_was_enabled && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
        if (previous_focus != nullptr && IsWindow(previous_focus)) SetFocus(previous_focus);
    }
    if (state.font != nullptr) DeleteObject(state.font);
    if (quit_received) PostQuitMessage(quit_code);
    if (!state.accepted) return false;
    scope = state.selected;
    return true;
}

} // namespace isaac_lens::controller::loadout
