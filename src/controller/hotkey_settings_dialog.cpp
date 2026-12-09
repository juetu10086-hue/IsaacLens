#include "hotkey_settings_dialog.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cwchar>
#include <cwctype>
#include <limits>
#include <string>
#include <utility>

#include <Uxtheme.h>
#include <dwmapi.h>

#pragma comment(lib, "Dwmapi.lib")

#include "hotkey_manager.h"
#include "item_library_controls.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"
#include "ui_paint_buffer.h"

namespace isaac_lens::controller {
namespace {

constexpr wchar_t kWindowClass[] = L"IsaacLens.HotkeySettings";
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kSurface = RGB(55, 41, 35);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);

HBRUSH BackgroundBrush() {
    static HBRUSH brush = CreateSolidBrush(kBackground);
    return brush;
}

HBRUSH FieldBrush() {
    static HBRUSH brush = CreateSolidBrush(kField);
    return brush;
}

HBRUSH SurfaceBrush() {
    static HBRUSH brush = CreateSolidBrush(kSurface);
    return brush;
}

LRESULT CALLBACK DarkGroupBoxSubclassProc(HWND group, UINT message, WPARAM w_param,
                                          LPARAM l_param, UINT_PTR subclass_id, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(group, DarkGroupBoxSubclassProc, subclass_id);
        return DefSubclassProc(group, message, w_param, l_param);
    }
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        const HDC target_dc = BeginPaint(group, &paint);
        if (!target_dc) return 0;
        RECT client{};
        GetClientRect(group, &client);
        const int width = client.right - client.left;
        const int height = client.bottom - client.top;
        if (width > 0 && height > 0) {
            if (const HWND parent = GetParent(group); parent != nullptr) {
                for (HWND sibling = GetWindow(parent, GW_CHILD);
                     sibling != nullptr;
                     sibling = GetWindow(sibling, GW_HWNDNEXT)) {
                    if (sibling == group ||
                        (GetWindowLongPtrW(sibling, GWL_STYLE) & WS_VISIBLE) == 0) continue;
                    RECT sibling_rc{};
                    if (GetWindowRect(sibling, &sibling_rc)) {
                        MapWindowPoints(HWND_DESKTOP, group,
                                        reinterpret_cast<POINT*>(&sibling_rc), 2);
                        ExcludeClipRect(target_dc, sibling_rc.left, sibling_rc.top,
                                        sibling_rc.right, sibling_rc.bottom);
                    }
                }
            }
            ui::paint::Buffer buffer(target_dc, width, height);
            const HDC dc = buffer.Get() ? buffer.Get() : target_dc;
            FillRect(dc, &client, BackgroundBrush());
            const UINT dpi = GetDpiForWindow(group);
            const auto scale = [dpi](int v) {
                return MulDiv(v, static_cast<int>(dpi == 0 ? 96 : dpi), 96);
            };
            const auto font = reinterpret_cast<HFONT>(SendMessageW(group, WM_GETFONT, 0, 0));
            const HGDIOBJ old_font = SelectObject(
                dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
            wchar_t title[128]{};
            GetWindowTextW(group, title, static_cast<int>(std::size(title)));
            SIZE title_size{};
            GetTextExtentPoint32W(dc, title, static_cast<int>(std::wcslen(title)), &title_size);
            const int top_y = std::max(scale(8), static_cast<int>(title_size.cy) / 2);
            RECT frame{0, top_y, width, height};
            SetDCBrushColor(dc, ui::controls::hairline);
            FrameRect(dc, &frame, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            if (title[0] != L'\0') {
                RECT title_bg{scale(10), 0,
                              std::min(width - scale(8), scale(18) + static_cast<int>(title_size.cx)),
                              std::max(scale(18), static_cast<int>(title_size.cy) + scale(2))};
                FillRect(dc, &title_bg, BackgroundBrush());
                RECT title_rc{scale(14), 0, title_bg.right, title_bg.bottom};
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, kText);
                DrawTextW(dc, title, -1, &title_rc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            SelectObject(dc, old_font);
            if (dc != target_dc) {
                BitBlt(target_dc, 0, 0, width, height, dc, 0, 0, SRCCOPY);
            }
        }
        EndPaint(group, &paint);
        return 0;
    }
    return DefSubclassProc(group, message, w_param, l_param);
}

bool IsModifierKey(UINT key) noexcept {
    return key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT ||
        key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ||
        key == VK_MENU || key == VK_LMENU || key == VK_RMENU ||
        key == VK_LWIN || key == VK_RWIN;
}

UINT CurrentModifiers() noexcept {
    UINT modifiers = 0;
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) modifiers |= 0x0001;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) modifiers |= 0x0002;
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) modifiers |= 0x0004;
    if ((GetKeyState(VK_LWIN) & 0x8000) != 0 ||
        (GetKeyState(VK_RWIN) & 0x8000) != 0) modifiers |= 0x0008;
    return modifiers;
}

void ApplyDarkTheme(HWND control) {
    if (control != nullptr) SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
}

std::wstring ControlText(HWND control) {
    if (control == nullptr) return {};
    const int length = GetWindowTextLengthW(control);
    if (length <= 0 || length > 260) return {};
    std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, result.data(), length + 1);
    result.resize(static_cast<std::size_t>(length));
    return result;
}

bool ParseInteger(HWND control, int& value) {
    const std::wstring text = ControlText(control);
    if (text.empty()) return false;
    wchar_t* end = nullptr;
    errno = 0;
    const long parsed = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || errno == ERANGE) return false;
    while (std::iswspace(*end)) ++end;
    if (*end != L'\0' || parsed < (std::numeric_limits<int>::min)() ||
        parsed > (std::numeric_limits<int>::max)()) return false;
    value = static_cast<int>(parsed);
    return true;
}

void SetVisible(HWND control, bool visible) {
    ui::ShowControl(control, visible);
}

} // namespace

bool HotkeySettingsDialog::Show(HWND owner, HotkeyManager* manager,
                                std::function<void()> on_closed,
                                std::function<std::vector<std::wstring>()> loadout_files,
                                std::function<std::vector<HotkeyCatalogEntry>(int)> catalog_entries) {
    if (window_ != nullptr) {
        ShowWindow(window_, SW_SHOWNORMAL);
        SetForegroundWindow(window_);
        return true;
    }
    if (owner == nullptr || manager == nullptr) return false;

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    if (!GetClassInfoExW(GetModuleHandleW(nullptr), kWindowClass, &window_class)) {
        window_class.lpfnWndProc = WindowProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = BackgroundBrush();
        window_class.lpszClassName = kWindowClass;
        if (RegisterClassExW(&window_class) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }
    }

    manager_ = manager;
    owner_ = owner;
    on_closed_ = std::move(on_closed);
    loadout_files_ = std::move(loadout_files);
    catalog_entries_loader_ = std::move(catalog_entries);
    dpi_ = GetDpiForWindow(owner_);
    if (dpi_ == 0) dpi_ = 96;
    RECT owner_rect{};
    GetWindowRect(owner_, &owner_rect);
    int width = MulDiv(860, static_cast<int>(dpi_), 96);
    int height = MulDiv(700, static_cast<int>(dpi_), 96);
    MONITORINFO monitor{sizeof(monitor)};
    const bool have_work_area = GetMonitorInfoW(
        MonitorFromWindow(owner_, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
    if (have_work_area) {
        width = (std::min)(width, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
        height = (std::min)(height, static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
    }
    int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;
    if (have_work_area) {
        x = std::clamp(x, static_cast<int>(monitor.rcWork.left),
            static_cast<int>(monitor.rcWork.right) - width);
        y = std::clamp(y, static_cast<int>(monitor.rcWork.top),
            static_cast<int>(monitor.rcWork.bottom) - height);
    }
    window_ = CreateWindowExW(
        WS_EX_CONTROLPARENT, kWindowClass, L"快捷键设置",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
        x, y, width, height, owner_, nullptr, GetModuleHandleW(nullptr), this);
    if (window_ == nullptr) {
        manager_ = nullptr;
        owner_ = nullptr;
        on_closed_ = {};
        loadout_files_ = {};
        catalog_entries_loader_ = {};
        return false;
    }
    EnableWindow(owner_, FALSE);
    ui::dark::ShowWindowZeroFlash(window_, SW_SHOW);
    SetFocus(list_);
    return true;
}

void HotkeySettingsDialog::Close() noexcept {
    if (window_ != nullptr) CloseFromWindow();
}

bool HotkeySettingsDialog::HandleDialogMessage(MSG& message) noexcept {
    if (window_ == nullptr ||
        (message.hwnd != window_ && !IsChild(window_, message.hwnd))) return false;
    if (recording_ && (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN))
        return HandleKeyMessage(message.message, message.wParam);
    if (message.message == WM_KEYDOWN &&
        (message.wParam == VK_RETURN || message.wParam == VK_ESCAPE) &&
        ui::IsImeComposing(GetFocus())) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        const HWND focus = GetFocus();
        for (HWND combo : {preset_type_, preset_option_, preset_catalog_, preset_loadout_}) {
            if (combo != nullptr && (focus == combo || IsChild(combo, focus)) &&
                SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
                return true;
            }
        }
        CloseFromWindow();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const HWND focus = GetFocus();
        wchar_t class_name[32]{};
        GetClassNameW(focus, class_name, static_cast<int>(std::size(class_name)));
        if (_wcsicmp(class_name, L"Button") == 0) SendMessageW(focus, BM_CLICK, 0, 0);
        else if (focus == list_) BeginRecording();
        else {
            for (HWND combo : {preset_type_, preset_option_, preset_catalog_, preset_loadout_}) {
                if (combo != nullptr && (focus == combo || IsChild(combo, focus)) &&
                    SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != 0) {
                    // The first Enter accepts the highlighted combo entry;
                    // only a later Enter should save the edited preset.
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                    return true;
                }
            }
            SavePreset();
        }
        return true;
    }
    if (IsDialogMessageW(window_, &message) != FALSE) return true;
    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN ||
        message.message == WM_KEYUP || message.message == WM_SYSKEYUP ||
        message.message == WM_CHAR || message.message == WM_SYSCHAR) {
        // Do not fall through to the disabled owner's Ctrl+F/page shortcuts.
        TranslateMessage(&message);
        DispatchMessageW(&message);
        return true;
    }
    return false;
}

LRESULT CALLBACK HotkeySettingsDialog::WindowProc(HWND window, UINT message,
                                                   WPARAM w_param, LPARAM l_param) {
    auto* self = reinterpret_cast<HotkeySettingsDialog*>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        self = create == nullptr ? nullptr :
            reinterpret_cast<HotkeySettingsDialog*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    return self == nullptr ? DefWindowProcW(window, message, w_param, l_param)
                           : self->HandleMessage(window, message, w_param, l_param);
}

LRESULT HotkeySettingsDialog::HandleMessage(HWND window, UINT message,
                                            WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_CREATE:
        dpi_ = GetDpiForWindow(window);
        if (dpi_ == 0) dpi_ = 96;
        CreateControls(window);
        RefreshList();
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(w_param);
        if (dpi_ == 0) dpi_ = 96;
        ApplyFont();
        const auto* suggested = reinterpret_cast<const RECT*>(l_param);
        if (suggested != nullptr) SetWindowPos(window, nullptr,
            suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        RECT client{};
        GetClientRect(window, &client);
        SendMessageW(window, WM_SIZE, SIZE_RESTORED, MAKELPARAM(client.right, client.bottom));
        return 0;
    }
    case WM_GETDLGCODE:
        return recording_ ? (DLGC_WANTALLKEYS | DLGC_WANTARROWS) : 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (HandleKeyMessage(message, w_param)) return 0;
        if (static_cast<UINT>(w_param) == VK_ESCAPE) {
            CloseFromWindow();
            return 0;
        }
        break;
    case WM_COMMAND: {
        const int control_id = LOWORD(w_param);
        const int notification = HIWORD(w_param);
        if (!list_valid_ && (control_id == list || control_id == record ||
            control_id == toggle_enabled || control_id == preset_save)) return 0;
        if (control_id == list && notification == LBN_SELCHANGE) {
            const LRESULT selection = SendMessageW(list_, LB_GETCURSEL, 0, 0);
            if (selection != LB_ERR) selected_index_ = static_cast<int>(selection);
            UpdateSelectionStatus();
            return 0;
        }
        if (control_id == preset_type && notification == CBN_SELCHANGE) {
            UpdatePresetFields(false);
            return 0;
        }
        if (control_id == preset_catalog && notification == CBN_SELCHANGE) {
            ApplyCatalogSelection();
            return 0;
        }
        if (control_id == preset_catalog && notification == CBN_EDITCHANGE &&
            !catalog_syncing_) {
            if (ui::IsImeComposing(GetFocus())) return 0;
            const std::wstring query = ControlText(preset_catalog_);
            if (!query.empty()) {
                const LRESULT match = SendMessageW(
                    preset_catalog_, CB_FINDSTRING, static_cast<WPARAM>(-1),
                    reinterpret_cast<LPARAM>(query.c_str()));
                if (match != CB_ERR) {
                    catalog_syncing_ = true;
                    SendMessageW(preset_catalog_, CB_SETCURSEL, match, 0);
                    catalog_syncing_ = false;
                    ApplyCatalogSelection();
                    // Keep the suggested suffix selected. The next typed
                    // character replaces it instead of appending to the full
                    // automatically completed Chinese item name.
                    SendMessageW(preset_catalog_, CB_SETEDITSEL, 0,
                        MAKELPARAM(static_cast<WORD>(query.size()), static_cast<WORD>(-1)));
                }
            }
            return 0;
        }
        if (control_id == preset_save && notification == BN_CLICKED) {
            SavePreset();
            return 0;
        }
        if (control_id == record && notification == BN_CLICKED) {
            BeginRecording();
            return 0;
        }
        if (control_id == restore && notification == BN_CLICKED) {
            Finish(true);
            return 0;
        }
        if (control_id == clear_presets && notification == BN_CLICKED) {
            if (manager_ != nullptr && MessageBoxW(window,
                    L"这会清空 8 个自定义快捷操作的名称、动作和参数，并关闭它们的快捷键。\r\n\r\n"
                    L"其他功能的按键设置会保留。确定清空吗？",
                    L"清空自定义操作", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES) {
                recording_ = false;
                manager_->ClearPresets();
                const bool saved = manager_->SaveConfig();
                SetWindowTextW(record_, L"录制按键");
                RefreshList();
                SetWindowTextW(status_, saved
                    ? L"已清空自定义操作；其他功能的按键设置保持不变。"
                    : L"本次运行已清空，但 hotkeys.ini 保存失败；重启后将保留原配置。");
            }
            return 0;
        }
        if (control_id == toggle_enabled && notification == BN_CLICKED) {
            if (manager_ != nullptr) {
                const HotkeyBindingInfo selected = manager_->BindingAt(
                    static_cast<std::size_t>(selected_index_));
                if (!selected.enabled) {
                    if (const auto preset = manager_->PresetForAction(selected.action)) {
                        std::wstring preset_error;
                        if (!ValidateHotkeyPreset(*preset, preset_error)) {
                            SetWindowTextW(status_,
                                (L"请先保存有效预设：" + preset_error).c_str());
                            return 0;
                        }
                    }
                }
                if (!selected.enabled && selected.virtual_key == 0) {
                    SetWindowTextW(status_, L"此动作尚未设置按键，请先点击“录制按键”。");
                    return 0;
                }
                if (manager_->SetEnabled(selected.action, !selected.enabled)) {
                    const bool saved = manager_->SaveConfig();
                    RefreshList();
                    SetWindowTextW(status_, saved
                        ? (selected.enabled
                            ? L"已关闭此快捷键。关闭设置窗口后会恢复其余快捷键。"
                            : L"已启用此快捷键。关闭设置窗口后会尝试注册。")
                        : L"状态已在本次运行中更新，但 hotkeys.ini 保存失败。");
                } else SetWindowTextW(status_, L"此组合已被其他动作启用，请先录制不同按键。");
            }
            return 0;
        }
        if (control_id == close && notification == BN_CLICKED) {
            CloseFromWindow();
            return 0;
        }
        break;
    }
    case WM_SIZE: {
        if (w_param == SIZE_MINIMIZED) return 0;
        // Layout values are authored at 96 DPI; scale geometry together with
        // the font rather than enlarging only the text at 125/150/200%.
        const int width = MulDiv(LOWORD(l_param), 96, static_cast<int>(dpi_));
        const int height = MulDiv(HIWORD(l_param), 96, static_cast<int>(dpi_));
        const auto move = [this](HWND control, int x, int y, int w, int h) {
            if (control == nullptr) return;
            ui::MoveWindowIfChanged(control, MulDiv(x, static_cast<int>(dpi_), 96),
                MulDiv(y, static_cast<int>(dpi_), 96),
                MulDiv(w, static_cast<int>(dpi_), 96),
                MulDiv(h, static_cast<int>(dpi_), 96), TRUE);
        };
        const int margin = 16;
        const bool narrow_actions = width < 740;
        const int button_y = std::max(narrow_actions ? 316 : 360,
            height - (narrow_actions ? 130 : 88));
        const int preset_y = std::max(120, button_y - 240);
        move(help_, margin, 14, std::max(100, width - margin * 2), 38);
        const int list_width = std::max(100, width - margin * 2);
        const int binding_offset = list_width * 44 / 100;
        const int state_offset = list_width * 74 / 100;
        const int binding_x = margin + binding_offset;
        const int state_x = margin + state_offset;
        move(action_header_, margin + 5, 59, binding_offset - 10, 20);
        move(binding_header_, binding_x, 59, state_offset - binding_offset - 10, 20);
        move(state_header_, state_x, 59, std::max(80, width - state_x - margin), 20);
        move(list_, margin, 80, std::max(100, width - margin * 2), std::max(28, preset_y - 92));
        const HDC dc = GetDC(list_);
        if (dc != nullptr) {
            const HGDIOBJ previous = SelectObject(dc,
                font_ != nullptr ? font_ : GetStockObject(DEFAULT_GUI_FONT));
            TEXTMETRICW metrics{};
            GetTextMetricsW(dc, &metrics);
            SelectObject(dc, previous);
            ReleaseDC(list_, dc);
            const int unit = std::max(1L, metrics.tmAveCharWidth);
            const int tabs[]{MulDiv(MulDiv(binding_offset, static_cast<int>(dpi_), 96), 4, unit),
                             MulDiv(MulDiv(state_offset, static_cast<int>(dpi_), 96), 4, unit)};
            SendMessageW(list_, LB_SETTABSTOPS, std::size(tabs), reinterpret_cast<LPARAM>(tabs));
        }
        move(preset_group_, margin, preset_y, std::max(100, width - margin * 2),
            std::max(210, button_y - preset_y - 10));
        const int content_x = margin + 18;
        const int content_width = std::max(400, width - margin * 2 - 36);
        const int row_one = preset_y + 28;
        const int name_width = content_width >= 700 ? 210 :
            std::clamp((content_width - 400) / 2, 120, 210);
        const int type_label_x = content_x + name_width + 74;
        const int type_x = content_x + name_width + 120;
        const int type_width = std::clamp(content_width - name_width - 256, 140, 250);
        move(preset_name_label_, content_x, row_one + 5, 54, 22);
        move(preset_name_, content_x + 58, row_one, name_width, 28);
        move(preset_type_label_, type_label_x, row_one + 5, 42, 22);
        move(preset_type_, type_x, row_one, type_width, 220);
        move(preset_save_, content_x + content_width - 120, row_one, 120, 30);
        const int row_two = preset_y + 67;
        const bool catalog_visible = preset_catalog_ != nullptr &&
            IsWindowVisible(preset_catalog_) != FALSE;
        const bool option_visible = preset_option_ != nullptr &&
            IsWindowVisible(preset_option_) != FALSE;
        const int option_block_width = 278;
        move(preset_catalog_label_, content_x, row_two + 5, 68, 22);
        move(preset_catalog_, content_x + 72, row_two,
            std::max(210, content_width - 72 -
                (catalog_visible && option_visible ? option_block_width + 12 : 0)),
            240);
        const int option_x = catalog_visible
            ? content_x + content_width - option_block_width : content_x;
        move(preset_option_label_, option_x, row_two + 5, 68, 22);
        move(preset_option_, option_x + 72, row_two, 206, 180);
        move(preset_loadout_label_, content_x, row_two + 5, 68, 22);
        move(preset_loadout_, content_x + 72, row_two, 430, 220);
        const int value_y = preset_y + 107;
        const int cell_width = std::max(120, content_width / 4);
        for (std::size_t index = 0; index < preset_values_.size(); ++index) {
            const int x = content_x + static_cast<int>(index) * cell_width;
            move(preset_value_labels_[index], x, value_y, cell_width - 10, 20);
            move(preset_values_[index], x, value_y + 21, cell_width - 14, 28);
        }
        move(preset_help_, content_x, preset_y + 164, content_width, 38);
        const int button_width = narrow_actions ? std::min(132, (list_width - 20) / 3) : 132;
        const int button_stride = narrow_actions ? (list_width - button_width) / 2 : button_width + 10;
        move(record_, margin, button_y, button_width, 34);
        move(restore_, margin + button_stride, button_y, button_width, 34);
        move(toggle_enabled_, margin + button_stride * 2, button_y, button_width, 34);
        move(clear_presets_, margin + (narrow_actions ? 0 : button_stride * 3),
            button_y + (narrow_actions ? 42 : 0), button_width, 34);
        move(close_, width - margin - button_width,
            button_y + (narrow_actions ? 42 : 0), button_width, 34);
        move(status_, margin, height - 44, std::max(100, width - margin * 2), 38);
        return 0;
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(l_param);
        if (item != nullptr && item->CtlType == ODT_MENU) {
            item_library_controls::MeasureDarkPopupMenuItem(*item);
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        if (item != nullptr && item->CtlType == ODT_MENU) {
            item_library_controls::DrawDarkPopupMenuItem(*item);
            return TRUE;
        }
        if (item != nullptr && item->CtlType == ODT_BUTTON) {
            const auto role = item->hwndItem == preset_save_ || item->hwndItem == record_
                ? ui::controls::ButtonRole::primary : item->hwndItem == clear_presets_
                ? ui::controls::ButtonRole::danger : ui::controls::ButtonRole::neutral;
            ui::controls::DrawControlButton(*item, font_, role, false, dpi_);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        const HWND control = reinterpret_cast<HWND>(l_param);
        SetTextColor(dc, (control == status_ || control == preset_help_) ? kMuted : kText);
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, kBackground);
        return reinterpret_cast<LRESULT>(BackgroundBrush());
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, kText);
        SetBkColor(dc, kField);
        return reinterpret_cast<LRESULT>(FieldBrush());
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, kText);
        SetBkColor(dc, kSurface);
        return reinterpret_cast<LRESULT>(SurfaceBrush());
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, BackgroundBrush());
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CLOSE:
        CloseFromWindow();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void HotkeySettingsDialog::CreateControls(HWND window) {
    help_ = CreateWindowExW(
        0, L"STATIC",
        L"旧快捷键保持原用法；列表末尾 8 个快捷操作可保存独立动作和固定参数。\r\n"
        L"选择动作后可录制、启用或关闭；设置窗口关闭后才注册全局快捷键。",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        16, 14, 828, 38, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    action_header_ = CreateWindowExW(
        0, L"STATIC", L"功能", WS_CHILD | WS_VISIBLE | SS_LEFT,
        21, 59, 320, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    binding_header_ = CreateWindowExW(
        0, L"STATIC", L"当前组合键", WS_CHILD | WS_VISIBLE | SS_LEFT,
        376, 59, 220, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    state_header_ = CreateWindowExW(
        0, L"STATIC", L"状态", WS_CHILD | WS_VISIBLE | SS_LEFT,
        626, 59, 200, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    list_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
            LBS_USETABSTOPS | WS_VSCROLL,
        16, 80, 828, 228, window, reinterpret_cast<HMENU>(list),
        GetModuleHandleW(nullptr), nullptr);

    preset_group_ = CreateWindowExW(
        0, L"BUTTON", L"快捷操作预设 · 固定动作与参数",
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        16, 320, 828, 230, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_name_label_ = CreateWindowExW(
        0, L"STATIC", L"名称", WS_CHILD | WS_VISIBLE | SS_LEFT,
        34, 353, 54, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_name_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
            ES_AUTOHSCROLL,
        92, 348, 210, 28, window, reinterpret_cast<HMENU>(preset_name),
        GetModuleHandleW(nullptr), nullptr);
    preset_type_label_ = CreateWindowExW(
        0, L"STATIC", L"动作", WS_CHILD | WS_VISIBLE | SS_LEFT,
        318, 353, 42, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_type_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
            CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
        364, 348, 250, 220, window, reinterpret_cast<HMENU>(preset_type),
        GetModuleHandleW(nullptr), nullptr);
    preset_save_ = CreateWindowExW(
        0, L"BUTTON", L"保存此预设", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        706, 348, 120, 30, window, reinterpret_cast<HMENU>(preset_save),
        GetModuleHandleW(nullptr), nullptr);
    preset_option_label_ = CreateWindowExW(
        0, L"STATIC", L"生成位置", WS_CHILD | WS_VISIBLE | SS_LEFT,
        34, 392, 68, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_option_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
            CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
        106, 387, 210, 180, window, reinterpret_cast<HMENU>(preset_option),
        GetModuleHandleW(nullptr), nullptr);
    preset_catalog_label_ = CreateWindowExW(
        0, L"STATIC", L"资料选择", WS_CHILD | SS_LEFT,
        34, 392, 68, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_catalog_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"COMBOBOX", L"", WS_CHILD | WS_TABSTOP |
            CBS_DROPDOWN | CBS_AUTOHSCROLL | CBS_HASSTRINGS | WS_VSCROLL,
        106, 387, 430, 240, window, reinterpret_cast<HMENU>(preset_catalog),
        GetModuleHandleW(nullptr), nullptr);
    preset_loadout_label_ = CreateWindowExW(
        0, L"STATIC", L"配装快照", WS_CHILD | SS_LEFT,
        34, 392, 68, 22, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    preset_loadout_ = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"COMBOBOX", L"", WS_CHILD | WS_TABSTOP |
            CBS_DROPDOWNLIST | CBS_HASSTRINGS | WS_VSCROLL,
        106, 387, 430, 220, window, reinterpret_cast<HMENU>(preset_loadout),
        GetModuleHandleW(nullptr), nullptr);
    for (std::size_t index = 0; index < preset_values_.size(); ++index) {
        const int x = 34 + static_cast<int>(index) * 198;
        preset_value_labels_[index] = CreateWindowExW(
            0, L"STATIC", L"参数", WS_CHILD | WS_VISIBLE | SS_LEFT,
            x, 427, 184, 20, window, nullptr, GetModuleHandleW(nullptr), nullptr);
        preset_values_[index] = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"0", WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                ES_AUTOHSCROLL,
            x, 448, 184, 28, window,
            reinterpret_cast<HMENU>(preset_value_1 + static_cast<int>(index)),
            GetModuleHandleW(nullptr), nullptr);
    }
    preset_help_ = CreateWindowExW(
        0, L"STATIC", L"选择列表末尾的快捷操作后即可配置。",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        34, 484, 792, 38, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    record_ = CreateWindowExW(
        0, L"BUTTON", L"录制按键", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        16, 573, 132, 34, window, reinterpret_cast<HMENU>(record),
        GetModuleHandleW(nullptr), nullptr);
    restore_ = CreateWindowExW(
        0, L"BUTTON", L"恢复默认按键", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        158, 573, 132, 34, window, reinterpret_cast<HMENU>(restore),
        GetModuleHandleW(nullptr), nullptr);
    clear_presets_ = CreateWindowExW(
        0, L"BUTTON", L"清空自定义操作", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        442, 573, 132, 34, window, reinterpret_cast<HMENU>(clear_presets),
        GetModuleHandleW(nullptr), nullptr);
    toggle_enabled_ = CreateWindowExW(
        0, L"BUTTON", L"关闭此快捷键", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        300, 573, 132, 34, window, reinterpret_cast<HMENU>(toggle_enabled),
        GetModuleHandleW(nullptr), nullptr);
    close_ = CreateWindowExW(
        0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        712, 573, 132, 34, window, reinterpret_cast<HMENU>(close),
        GetModuleHandleW(nullptr), nullptr);
    status_ = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        16, 617, 828, 38, window, reinterpret_cast<HMENU>(status),
        GetModuleHandleW(nullptr), nullptr);
    const int tab_stops[] = {170, 290};
    SendMessageW(list_, LB_SETTABSTOPS, static_cast<WPARAM>(std::size(tab_stops)),
                 reinterpret_cast<LPARAM>(tab_stops));
    for (int value = static_cast<int>(HotkeyPresetType::none);
         value <= static_cast<int>(HotkeyPresetType::drop_trinket_slot); ++value) {
        const auto type = static_cast<HotkeyPresetType>(value);
        SendMessageW(preset_type_, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(HotkeyPresetTypeLabel(type)));
    }
    SendMessageW(preset_type_, CB_SETCURSEL, 0, 0);
    item_library_controls::InstallDarkPopupCombo(preset_type_, 31);
    item_library_controls::InstallDarkPopupCombo(preset_option_, 32);
    item_library_controls::InstallDarkPopupCombo(preset_loadout_, 33);
    item_library_controls::InstallDarkPopupCombo(preset_catalog_, 34);
    if (preset_group_ != nullptr) {
        SetWindowSubclass(preset_group_, DarkGroupBoxSubclassProc, 35, 0);
    }
    // Only action buttons are owner-drawn; native group/selection/input behavior stays intact.
    for (HWND action : {preset_save_, record_, restore_, toggle_enabled_, clear_presets_, close_})
        if (action) SendMessageW(action, BM_SETSTYLE, BS_OWNERDRAW, FALSE);
    ui::controls::InstallControlFeedbackTree(window);
    ApplyFont();
    SendMessageW(preset_name_, EM_SETLIMITTEXT, 32, 0);
    for (HWND edit : preset_values_) SendMessageW(edit, EM_SETLIMITTEXT, 32, 0);
    SetFocus(list_);
}

void HotkeySettingsDialog::ApplyFont() {
    std::vector<HWND> controls{help_, action_header_, binding_header_, state_header_,
        list_, preset_group_, preset_name_label_, preset_name_, preset_type_label_,
        preset_type_, preset_option_label_, preset_option_, preset_loadout_label_,
        preset_loadout_, preset_catalog_label_, preset_catalog_, preset_save_, preset_help_, record_, restore_,
        toggle_enabled_, clear_presets_, close_, status_};
    controls.insert(controls.end(), preset_value_labels_.begin(),
                    preset_value_labels_.end());
    controls.insert(controls.end(), preset_values_.begin(), preset_values_.end());
    const HFONT replacement = CreateFontW(-MulDiv(14, static_cast<int>(dpi_), 96), 0, 0, 0,
                        FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
    if (replacement == nullptr) return;
    for (HWND control : controls) {
        if (control == nullptr) continue;
        ApplyDarkTheme(control);
        SendMessageW(control, WM_SETFONT,
                     reinterpret_cast<WPARAM>(replacement), TRUE);
    }
    if (font_ != nullptr) DeleteObject(font_);
    font_ = replacement;
}

void HotkeySettingsDialog::RefreshList() {
    if (list_ == nullptr || manager_ == nullptr) return;
    const LRESULT previous_selection = SendMessageW(list_, LB_GETCURSEL, 0, 0);
    const LRESULT previous_top = SendMessageW(list_, LB_GETTOPINDEX, 0, 0);
    std::vector<ui::StableListRow> rows;
    rows.reserve(manager_->BindingCount());
    std::size_t enabled_count = 0;
    std::size_t bound_count = 0;
    for (std::size_t index = 0; index < manager_->BindingCount(); ++index) {
        const HotkeyBindingInfo binding = manager_->BindingAt(index);
        if (binding.enabled) ++enabled_count;
        if (binding.virtual_key != 0) ++bound_count;
        std::wstring state = L"已关闭";
        if (binding.enabled) {
            state = binding.registered ? L"已注册" :
                (binding.registration_error == ERROR_SUCCESS
                    ? L"待关闭设置后注册" : binding.registration_status);
        } else if (binding.virtual_key == 0) {
            state = L"未绑定";
        }
        const std::wstring line = binding.display_name + L"\t" +
            HotkeyManager::GetHotkeyString(binding.virtual_key, binding.modifiers) + L"\t" + state;
        rows.push_back({line, static_cast<LPARAM>(index)});
    }
    list_valid_ = ui::ApplyStableListRowsChecked(list_, rows) != ui::StableListUpdate::failed;
    if (!list_valid_) {
        for (HWND button : {record_, toggle_enabled_, preset_save_})
            ui::SetControlEnabled(button, false);
        ui::SetText(status_, L"快捷键列表未更新，请重新打开设置。已保存的快捷键不会被清除。");
        return;
    }
    if (manager_->BindingCount() != 0) {
        if (previous_selection != LB_ERR) selected_index_ = static_cast<int>(previous_selection);
        selected_index_ = (std::max)(0, (std::min)(selected_index_,
                                     static_cast<int>(manager_->BindingCount() - 1)));
        SendMessageW(list_, LB_SETCURSEL, selected_index_, 0);
        if (previous_top != LB_ERR) SendMessageW(list_, LB_SETTOPINDEX, previous_top, 0);
    }
    if (help_ != nullptr) {
        const std::wstring summary = L"共 " + std::to_wstring(manager_->BindingCount()) +
            L" 个动作，已绑定 " + std::to_wstring(bound_count) + L" 个，已启用 " +
            std::to_wstring(enabled_count) + L" 个。选择动作后可录制、启用或关闭。\r\n"
            L"设置窗口关闭后才注册全局快捷键，重复组合会被直接拒绝。";
        ui::SetText(help_, summary);
    }
    UpdateSelectionStatus();
}

void HotkeySettingsDialog::UpdateSelectionStatus() {
    if (!list_valid_ || status_ == nullptr || manager_ == nullptr || manager_->BindingCount() == 0) return;
    ui::SetControlEnabled(record_, !recording_);
    ui::SetControlEnabled(preset_save_, !recording_);
    const HotkeyBindingInfo binding = manager_->BindingAt(static_cast<std::size_t>(selected_index_));
    const std::wstring binding_text =
        HotkeyManager::GetHotkeyString(binding.virtual_key, binding.modifiers);
    std::wstring status_text = L"当前：" + binding.display_name + L"  " +
        binding_text +
        L"，状态：" + binding.registration_status +
        L"。配置保存于程序目录 hotkeys.ini。";
    if (const auto preset = manager_->PresetForAction(binding.action)) {
        status_text = L"当前：" + binding.display_name + L"  " + binding_text +
            L" · " + DescribeHotkeyPreset(*preset) + L"。";
    }
    SetWindowTextW(status_, status_text.c_str());
    if (toggle_enabled_ != nullptr) {
        const bool can_toggle = binding.enabled || binding.virtual_key != 0;
        EnableWindow(toggle_enabled_, can_toggle ? TRUE : FALSE);
        SetWindowTextW(toggle_enabled_, binding.enabled ? L"关闭此快捷键" :
            (binding.virtual_key == 0 ? L"请先录制按键" : L"启用此快捷键"));
    }
    UpdatePresetEditor();
}

void HotkeySettingsDialog::UpdatePresetEditor() {
    if (!list_valid_ || manager_ == nullptr || manager_->BindingCount() == 0) return;
    const HotkeyBindingInfo binding = manager_->BindingAt(
        static_cast<std::size_t>(selected_index_));
    const auto preset_index = PresetIndexForAction(binding.action);
    const bool visible = preset_index.has_value();
    SetVisible(preset_name_label_, visible);
    SetVisible(preset_name_, visible);
    SetVisible(preset_type_label_, visible);
    SetVisible(preset_type_, visible);
    SetVisible(preset_save_, visible);
    if (!visible) {
        SetVisible(preset_catalog_label_, false);
        SetVisible(preset_catalog_, false);
        SetVisible(preset_option_label_, false);
        SetVisible(preset_option_, false);
        SetVisible(preset_loadout_label_, false);
        SetVisible(preset_loadout_, false);
        for (std::size_t index = 0; index < preset_values_.size(); ++index) {
            SetVisible(preset_value_labels_[index], false);
            SetVisible(preset_values_[index], false);
        }
        SetWindowTextW(preset_help_,
            L"选择列表末尾的“快捷操作 1–8”，即可配置固定动作、参数和独立组合键。");
        return;
    }
    const HotkeyPreset preset = manager_->PresetAt(*preset_index);
    SetWindowTextW(preset_name_, preset.name.c_str());
    SendMessageW(preset_type_, CB_SETCURSEL,
                 static_cast<WPARAM>(preset.type), 0);
    UpdatePresetFields(true);
}

void HotkeySettingsDialog::UpdatePresetFields(bool load_values) {
    if (manager_ == nullptr) return;
    const HotkeyBindingInfo binding = manager_->BindingAt(
        static_cast<std::size_t>(selected_index_));
    const auto preset_index = PresetIndexForAction(binding.action);
    if (!preset_index) return;
    const LRESULT selected = SendMessageW(preset_type_, CB_GETCURSEL, 0, 0);
    const auto type = selected == CB_ERR
        ? HotkeyPresetType::none : static_cast<HotkeyPresetType>(selected);
    const HotkeyPreset saved = manager_->PresetAt(*preset_index);

    std::array<const wchar_t*, 4> labels{};
    std::array<int, 4> defaults{};
    bool show_option = false;
    bool show_loadout = false;
    bool show_catalog = false;
    std::wstring loadout_warning;
    const wchar_t* option_label = L"选项";
    const wchar_t* help = L"此槽尚未配置；保存固定动作后再录制组合键。";
    switch (type) {
    case HotkeyPresetType::none:
        break;
    case HotkeyPresetType::add_collectible:
    case HotkeyPresetType::remove_collectible:
        show_catalog = true;
        labels = {L"道具 ID（1–732）", L"数量（1–64）", nullptr, nullptr};
        defaults = {1, 1, 0, 0};
        help = L"按下快捷键时直接使用这里的道具 ID 和数量，不再读取主界面输入框。";
        break;
    case HotkeyPresetType::spawn_collectible:
        show_catalog = true;
        labels = {L"道具 ID（1–732）", L"底座数量（1–16）", nullptr, nullptr};
        defaults = {1, 1, 0, 0};
        help = L"在当前房间中心生成固定道具底座；按下快捷键后直接执行，并等待游戏回读。";
        break;
    case HotkeyPresetType::spawn_basic_pickup:
        show_catalog = true;
        labels = {L"变体", L"子类型", L"数量（1–16）", nullptr};
        defaults = {40, 1, 1, 0};
        show_option = true;
        option_label = L"生成位置";
        help = L"编号格式为 5.变体.子类型；脚边方式仅接受已校验的安全掉落类型。";
        break;
    case HotkeyPresetType::add_resource:
        labels = {L"增加数量（1–999）", nullptr, nullptr, nullptr};
        defaults = {10, 0, 0, 0};
        show_option = true;
        option_label = L"资源类型";
        help = L"以当前回读值为基准增加资源，并遵守硬币 999、炸弹和钥匙 99 的上限。";
        break;
    case HotkeyPresetType::teleport_room:
        labels = {L"房间号（-20–168）", nullptr, nullptr, nullptr};
        defaults = {0, 0, 0, 0};
        help = L"固定保持当前维度；目标房间不存在时游戏可能拒绝，按下快捷键后直接执行。";
        break;
    case HotkeyPresetType::spawn_enemy:
        show_catalog = true;
        labels = {L"类型", L"变体", L"子类型", L"数量（1–16）"};
        defaults = {10, 0, 0, 1};
        help = L"在玩家右侧生成固定实体参数；未知实体仍可能被游戏原生接口拒绝。";
        break;
    case HotkeyPresetType::apply_loadout_items:
    case HotkeyPresetType::apply_loadout_values:
        show_loadout = true;
        help = L"固定到所选本地 JSON 快照；执行时会校验角色、版本、能力和当前差异。";
        break;
    case HotkeyPresetType::use_active_slot:
        defaults = {1, 0, 0, 0};
        show_option = true;
        option_label = L"主动槽位";
        help = L"使用执行瞬间该槽内的主动道具；装备或连接变化时会拒绝过期请求。";
        break;
    case HotkeyPresetType::full_charge_active_slot:
        defaults = {1, 0, 0, 0};
        show_option = true;
        option_label = L"主动槽位";
        help = L"将执行瞬间该槽内的主动道具充满，并等待游戏回读确认。";
        break;
    case HotkeyPresetType::use_pocket_slot:
        defaults = {1, 0, 0, 0};
        show_option = true;
        option_label = L"口袋槽位";
        help = L"自动识别所选口袋槽中的卡牌或胶囊；空槽、未解锁槽和过期状态不会执行。";
        break;
    case HotkeyPresetType::drop_pocket_slot:
        defaults = {1, 0, 0, 0};
        show_option = true;
        option_label = L"口袋槽位";
        help = L"把执行瞬间所选口袋槽中的卡牌或胶囊安全丢到角色脚边。";
        break;
    case HotkeyPresetType::drop_trinket_slot:
        defaults = {1, 0, 0, 0};
        show_option = true;
        option_label = L"饰品槽位";
        help = L"把执行瞬间所选饰品槽中的饰品丢到角色脚边；第一槽移除后第二槽会自动前移。";
        break;
    }

    SetVisible(preset_catalog_label_, show_catalog);
    SetVisible(preset_catalog_, show_catalog);

    SetVisible(preset_option_label_, show_option);
    SetVisible(preset_option_, show_option);
    SetWindowTextW(preset_option_label_, option_label);
    SendMessageW(preset_option_, CB_RESETCONTENT, 0, 0);
    if (show_option) {
        if (type == HotkeyPresetType::spawn_basic_pickup) {
            SendMessageW(preset_option_, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(L"玩家右侧"));
            SendMessageW(preset_option_, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(L"玩家脚边"));
        } else if (type == HotkeyPresetType::add_resource) {
            for (const wchar_t* value : {L"硬币", L"炸弹", L"钥匙"}) {
                SendMessageW(preset_option_, CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(value));
            }
        } else if (type == HotkeyPresetType::use_active_slot ||
                   type == HotkeyPresetType::full_charge_active_slot) {
            for (const wchar_t* value : {L"槽位 1 · 主动道具", L"槽位 2 · 学校袋",
                                         L"槽位 3 · 特殊槽"}) {
                SendMessageW(preset_option_, CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(value));
            }
        } else {
            for (const wchar_t* value : {L"槽位 1", L"槽位 2"}) {
                SendMessageW(preset_option_, CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(value));
            }
        }
        const bool slot_option = type == HotkeyPresetType::use_active_slot ||
            type == HotkeyPresetType::full_charge_active_slot ||
            type == HotkeyPresetType::use_pocket_slot ||
            type == HotkeyPresetType::drop_pocket_slot ||
            type == HotkeyPresetType::drop_trinket_slot;
        const int option = load_values && saved.type == type
            ? (slot_option ? (std::max)(0, saved.values[0] - 1) : saved.option)
            : 0;
        SendMessageW(preset_option_, CB_SETCURSEL,
                     static_cast<WPARAM>(std::max(0, option)), 0);
    }

    SetVisible(preset_loadout_label_, show_loadout);
    SetVisible(preset_loadout_, show_loadout);
    if (show_loadout) {
        SendMessageW(preset_loadout_, CB_RESETCONTENT, 0, 0);
        const std::vector<std::wstring> files = loadout_files_ ? loadout_files_()
                                                               : std::vector<std::wstring>{};
        const bool restore_saved = load_values && saved.type == type;
        // A missing saved target must never silently become the first file.
        // New presets may still start with the first available snapshot.
        int selection = restore_saved ? -1 : 0;
        for (std::size_t index = 0; index < files.size(); ++index) {
            SendMessageW(preset_loadout_, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(files[index].c_str()));
            if (restore_saved &&
                _wcsicmp(files[index].c_str(), saved.text.c_str()) == 0) {
                selection = static_cast<int>(index);
            }
        }
        if (!files.empty() && selection >= 0)
            SendMessageW(preset_loadout_, CB_SETCURSEL, selection, 0);
        if (restore_saved && selection < 0) {
            loadout_warning = L"原配装快照“" + saved.text +
                L"”已不存在；请选择有效快照后再保存。";
        } else if (files.empty()) {
            help = L"当前没有本地配装快照；请先在主界面保存快照。";
        }
    }

    for (std::size_t index = 0; index < preset_values_.size(); ++index) {
        const bool show = labels[index] != nullptr;
        SetVisible(preset_value_labels_[index], show);
        SetVisible(preset_values_[index], show);
        if (!show) continue;
        SetWindowTextW(preset_value_labels_[index], labels[index]);
        const int value = load_values && saved.type == type
            ? saved.values[index] : defaults[index];
        SetWindowTextW(preset_values_[index], std::to_wstring(value).c_str());
    }
    SetWindowTextW(preset_help_, loadout_warning.empty() ? help : loadout_warning.c_str());
    if (show_catalog) {
        const std::array<int, 4> values = load_values && saved.type == type
            ? saved.values : defaults;
        RefreshCatalogSelector(static_cast<int>(type), values, load_values);
    } else {
        catalog_entries_.clear();
        if (preset_catalog_ != nullptr) SendMessageW(preset_catalog_, CB_RESETCONTENT, 0, 0);
    }
    RECT client{};
    if (window_ != nullptr && GetClientRect(window_, &client)) {
        SendMessageW(window_, WM_SIZE, SIZE_RESTORED,
                     MAKELPARAM(client.right - client.left,
                                client.bottom - client.top));
    }
}

void HotkeySettingsDialog::RefreshCatalogSelector(
    int preset_type, const std::array<int, 4>& values, bool load_values) {
    if (preset_catalog_ == nullptr) return;
    catalog_syncing_ = true;
    SendMessageW(preset_catalog_, CB_RESETCONTENT, 0, 0);
    catalog_entries_ = catalog_entries_loader_
        ? catalog_entries_loader_(preset_type)
        : std::vector<HotkeyCatalogEntry>{};
    const auto type = static_cast<HotkeyPresetType>(preset_type);
    int selection = -1;
    for (std::size_t index = 0; index < catalog_entries_.size(); ++index) {
        const auto& entry = catalog_entries_[index];
        const LRESULT inserted = SendMessageW(
            preset_catalog_, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(entry.label.c_str()));
        if (inserted != CB_ERR && inserted != CB_ERRSPACE) {
            SendMessageW(preset_catalog_, CB_SETITEMDATA,
                         static_cast<WPARAM>(inserted),
                         static_cast<LPARAM>(index));
        }
        bool matches = entry.values[0] == values[0];
        if (type == HotkeyPresetType::spawn_basic_pickup)
            matches = matches && entry.values[1] == values[1];
        if (type == HotkeyPresetType::spawn_enemy)
            matches = matches && entry.values[1] == values[1] &&
                entry.values[2] == values[2];
        if (selection < 0 && matches) selection = static_cast<int>(inserted);
    }
    if (selection < 0 && !catalog_entries_.empty() && !load_values) selection = 0;
    if (selection >= 0) SendMessageW(preset_catalog_, CB_SETCURSEL, selection, 0);
    catalog_syncing_ = false;
    if (selection >= 0) {
        if (!load_values) ApplyCatalogSelection();
        else {
            const LRESULT data = SendMessageW(preset_catalog_, CB_GETITEMDATA,
                                              selection, 0);
            if (data != CB_ERR && static_cast<std::size_t>(data) < catalog_entries_.size()) {
                const auto& entry = catalog_entries_[static_cast<std::size_t>(data)];
                SetWindowTextW(preset_help_,
                    (entry.detail + L" · 下方编号仍可手动修改。").c_str());
            }
        }
    } else {
        SetWindowTextW(preset_help_,
            L"当前离线资料没有可选条目；仍可在下方手动填写参数。");
    }
}

void HotkeySettingsDialog::ApplyCatalogSelection() {
    if (preset_catalog_ == nullptr || catalog_syncing_) return;
    const LRESULT selected = SendMessageW(preset_catalog_, CB_GETCURSEL, 0, 0);
    if (selected == CB_ERR) return;
    const LRESULT data = SendMessageW(preset_catalog_, CB_GETITEMDATA,
                                     selected, 0);
    if (data == CB_ERR || static_cast<std::size_t>(data) >= catalog_entries_.size()) return;
    const auto& entry = catalog_entries_[static_cast<std::size_t>(data)];
    const LRESULT type_value = SendMessageW(preset_type_, CB_GETCURSEL, 0, 0);
    const auto type = type_value == CB_ERR ? HotkeyPresetType::none
        : static_cast<HotkeyPresetType>(type_value);
    int value_count = 1;
    if (type == HotkeyPresetType::spawn_basic_pickup) value_count = 2;
    else if (type == HotkeyPresetType::spawn_enemy) value_count = 3;
    for (int index = 0; index < value_count; ++index) {
        if (preset_values_[static_cast<std::size_t>(index)] != nullptr)
            SetWindowTextW(preset_values_[static_cast<std::size_t>(index)],
                           std::to_wstring(entry.values[static_cast<std::size_t>(index)]).c_str());
    }
    SetWindowTextW(preset_help_,
        (entry.detail + L" · 已同步编号；下方参数仍可手动修改。").c_str());
}

void HotkeySettingsDialog::SavePreset() {
    if (!list_valid_ || manager_ == nullptr) return;
    const HotkeyBindingInfo binding = manager_->BindingAt(
        static_cast<std::size_t>(selected_index_));
    const auto preset_index = PresetIndexForAction(binding.action);
    if (!preset_index) return;

    HotkeyPreset preset;
    preset.name = ControlText(preset_name_);
    const LRESULT type = SendMessageW(preset_type_, CB_GETCURSEL, 0, 0);
    preset.type = type == CB_ERR ? HotkeyPresetType::none
                                : static_cast<HotkeyPresetType>(type);
    const LRESULT option = SendMessageW(preset_option_, CB_GETCURSEL, 0, 0);
    preset.option = option == CB_ERR ? 0 : static_cast<int>(option);
    for (std::size_t index = 0; index < preset.values.size(); ++index) {
        if (IsWindowVisible(preset_values_[index]) &&
            !ParseInteger(preset_values_[index], preset.values[index])) {
            SetWindowTextW(status_, (L"参数 " + std::to_wstring(index + 1) +
                L" 不是有效整数，请修改后重试。").c_str());
            return;
        }
    }
    if (preset.type == HotkeyPresetType::use_active_slot ||
        preset.type == HotkeyPresetType::full_charge_active_slot ||
        preset.type == HotkeyPresetType::use_pocket_slot ||
        preset.type == HotkeyPresetType::drop_pocket_slot ||
        preset.type == HotkeyPresetType::drop_trinket_slot) {
        preset.values[0] = preset.option + 1;
        preset.option = 0;
    }
    if (preset.type == HotkeyPresetType::apply_loadout_items ||
        preset.type == HotkeyPresetType::apply_loadout_values) {
        const LRESULT selected = SendMessageW(preset_loadout_, CB_GETCURSEL, 0, 0);
        if (selected == CB_ERR) {
            SetWindowTextW(status_, L"请选择有效的配装快照后再保存；原预设尚未修改。");
            return;
        }
        const LRESULT length = SendMessageW(preset_loadout_, CB_GETLBTEXTLEN,
                                            static_cast<WPARAM>(selected), 0);
        if (length <= 0 || length >= 260) {
            SetWindowTextW(status_, L"所选配装文件名无效，请重新选择后再保存。");
            return;
        }
        preset.text.resize(static_cast<std::size_t>(length) + 1);
        const LRESULT copied = SendMessageW(preset_loadout_, CB_GETLBTEXT,
                                            static_cast<WPARAM>(selected),
                                            reinterpret_cast<LPARAM>(preset.text.data()));
        if (copied != length) {
            SetWindowTextW(status_, L"所选配装已变化，请重新选择后再保存。");
            return;
        }
        preset.text.resize(static_cast<std::size_t>(length));
    }
    std::wstring error;
    if (!manager_->SetPreset(*preset_index, std::move(preset), error)) {
        SetWindowTextW(status_, error.c_str());
        return;
    }
    if (manager_->PresetAt(*preset_index).type == HotkeyPresetType::none)
        (void)manager_->SetEnabled(binding.action, false);
    const bool saved = manager_->SaveConfig();
    RefreshList();
    SetWindowTextW(status_, saved
        ? L"快捷操作预设已保存；关闭设置窗口后会按新参数注册。"
        : L"预设已在本次运行中更新，但 hotkeys.ini 保存失败。");
}

void HotkeySettingsDialog::BeginRecording() {
    if (!list_valid_ || manager_ == nullptr || manager_->BindingCount() == 0) return;
    const HotkeyBindingInfo selected = manager_->BindingAt(
        static_cast<std::size_t>(selected_index_));
    if (const auto preset = manager_->PresetForAction(selected.action)) {
        std::wstring error;
        if (!ValidateHotkeyPreset(*preset, error)) {
            SetWindowTextW(status_, (L"请先保存有效预设：" + error).c_str());
            return;
        }
    }
    recording_ = true;
    SetWindowTextW(record_, L"请按下组合键...");
    SetWindowTextW(status_, L"正在录制。按 Esc 可取消，单独的 Ctrl / Shift / Alt 不会被接受。");
    if (toggle_enabled_ != nullptr) EnableWindow(toggle_enabled_, FALSE);
    SetFocus(window_);
}

bool HotkeySettingsDialog::HandleKeyMessage(UINT message, WPARAM virtual_key) {
    if (!recording_ || manager_ == nullptr ||
        (message != WM_KEYDOWN && message != WM_SYSKEYDOWN)) {
        return false;
    }
    const UINT key = static_cast<UINT>(virtual_key);
    if (key == VK_ESCAPE) {
        recording_ = false;
        SetWindowTextW(record_, L"录制按键");
        UpdateSelectionStatus();
        return true;
    }
    if (IsModifierKey(key)) return true;

    const HotkeyBindingInfo selected =
        manager_->BindingAt(static_cast<std::size_t>(selected_index_));
    std::wstring error;
    if (!manager_->SetBinding(selected.action, key, CurrentModifiers(), error)) {
        SetWindowTextW(status_, error.c_str());
        return true;
    }
    const bool saved = manager_->SaveConfig();
    recording_ = false;
    SetWindowTextW(record_, L"录制按键");
    RefreshList();
    SetWindowTextW(status_, saved
        ? L"已保存新的快捷键绑定。关闭设置窗口后会尝试注册。"
        : L"绑定已在本次运行中更新，但 hotkeys.ini 保存失败。");
    return true;
}

void HotkeySettingsDialog::Finish(bool restore_defaults) {
    if (manager_ == nullptr) return;
    recording_ = false;
    if (restore_defaults) manager_->RestoreDefaults();
    const bool saved = manager_->SaveConfig();
    SetWindowTextW(record_, L"录制按键");
    RefreshList();
    SetWindowTextW(status_, saved
        ? L"已恢复默认按键，自定义操作内容已保留。关闭设置窗口后会重新注册。"
        : L"默认快捷键已恢复到本次运行，但 hotkeys.ini 保存失败。");
}

void HotkeySettingsDialog::CloseFromWindow() {
    if (window_ == nullptr) return;
    recording_ = false;
    HWND current = window_;
    window_ = nullptr;
    if (owner_ != nullptr) {
        EnableWindow(owner_, TRUE);
        SetForegroundWindow(owner_);
    }
    DestroyWindow(current);
    if (font_ != nullptr) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    auto callback = std::move(on_closed_);
    owner_ = nullptr;
    manager_ = nullptr;
    loadout_files_ = {};
    catalog_entries_loader_ = {};
    catalog_entries_.clear();
    if (callback) callback();
}

} // namespace isaac_lens::controller
