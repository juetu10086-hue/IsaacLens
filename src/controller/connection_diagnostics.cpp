#include "connection_diagnostics.h"

#include "item_library_controls.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"

#include <CommCtrl.h>
#include <Uxtheme.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <utility>

#pragma comment(lib, "Dwmapi.lib")

namespace isaac_lens::controller::connection_diagnostics {
namespace {
constexpr wchar_t kClass[] = L"IsaacLens.ConnectionDiagnostics";
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);

enum ControlId : int {
    title = 1, help, target_label, target_list, use_target, target_note,
    path_label, target_path, report_label, report, refresh_button, export_button,
    elevate_button, close_button, status, control_count
};

struct Config {
    ReadState read;
    SelectTarget select;
    std::function<void()> export_report;
};
Config config;
HWND open_window = nullptr;

std::wstring Detail(const std::wstring& supplied, const wchar_t* fallback) {
    return supplied.empty() ? fallback : supplied;
}

std::wstring Stage(const wchar_t* name, bool prior, bool passed,
                   const std::wstring& detail, const wchar_t* next) {
    std::wstring result = name;
    result += prior ? (passed ? L" · 通过\r\n" : L" · 尚未通过\r\n")
                    : L" · 等待前置阶段\r\n";
    result += detail + L"\r\n";
    if (!prior || !passed) result += L"下一步：" + std::wstring(next) + L"\r\n";
    return result + L"\r\n";
}

std::wstring BuildReport(const State& state) {
    const bool selected = state.selected_pid != 0 && std::any_of(
        state.targets.begin(), state.targets.end(), [&](const auto& target) {
            return target.process_id == state.selected_pid;
        });
    const bool target_ready = !state.targets.empty() && selected && state.selection_confirmed;
    const bool agent_ready = target_ready && state.agent_matches;
    const bool communication_ready = agent_ready && state.communicating;
    const bool interface_ready = communication_ready && state.interface_known;
    const bool snapshot_ready = interface_ready && state.active_snapshot;
    std::wstring result = L"本次自检只读取现有连接状态，不会启动游戏、加载代理、自动重连或登录。\r\n\r\n";
    const bool any_access_denied = std::any_of(
        state.targets.begin(), state.targets.end(), [](const auto& target) {
            return target.access_denied;
        });
    std::wstring target_detail = state.targets.empty()
        ? L"未枚举到目标游戏进程。"
        : L"找到 " + std::to_wstring(state.targets.size()) + L" 个游戏进程；" +
            (selected ? std::wstring(state.selection_confirmed ? L"当前目标 PID " : L"待确认目标 PID ") + std::to_wstring(state.selected_pid) + L"。"
                      : L"当前尚未选定有效目标。");
    if (any_access_denied && !process::IsCurrentProcessElevated()) {
        target_detail += L"\r\n检测到目标游戏可能以管理员权限运行（学习版启动器常见），当前修改器权限较低，点击下方“管理员重启”即可完成权限对齐。";
    }
    result += Stage(L"找到游戏", true, target_ready, target_detail,
        state.targets.empty() ? L"请自行打开游戏后点击“重新自检”。"
                              : L"核对上方 PID 和本机路径，再点击“使用所选目标”。");
    result += Stage(L"匹配代理", target_ready, state.agent_matches,
        Detail(state.agent_detail, state.agent_matches ? L"目标进程与当前代理匹配。"
                                                       : L"尚未确认目标进程中的代理与本工具匹配。"),
        L"先确认目标正确；如需建立连接，请返回主窗口手动操作“连接游戏”，再重新自检。");
    result += Stage(L"通信", agent_ready, state.communicating,
        Detail(state.communication_detail, state.communicating ? L"已收到目标代理通信。"
                                                               : L"尚未收到目标代理的有效通信。"),
        L"确认游戏仍在运行；查看主窗口连接日志。自检不会自动重连，可在主窗口手动处理后刷新。");
    result += Stage(L"接口", communication_ready, state.interface_known,
        Detail(state.interface_detail, state.interface_known ? L"已收到代理接口能力报告。"
                                                             : L"尚未收到有效的接口能力报告。"),
        L"等待当前连接的接口报告后刷新；若日志提示版本或能力不匹配，请使用配套工具与代理。");
    result += Stage(L"局内回读", interface_ready, state.active_snapshot,
        Detail(state.snapshot_detail, state.active_snapshot ? L"已收到当前局内有效状态。"
                                                             : L"尚未收到当前局内有效状态。"),
        L"请自行进入一局游戏并恢复游戏运行，再重新自检；停在菜单或暂停时不能确认局内功能。");
    result += Stage(L"功能可用", snapshot_ready, state.features_available,
        Detail(state.feature_detail, state.features_available ? L"当前功能条件已满足，具体能力以主窗口为准。"
                                                              : L"当前条件尚不足以确认功能可用。"),
        L"查看主窗口各功能的实时状态；等待局内数据回读完成后即可直接执行修改，不要重复发送未确认的操作。");
    result += L"安装路径只显示在上方本机控件中。导出按钮使用现有诊断报告，不包含这里的路径。";
    return result;
}

struct Panel {
    HWND window = nullptr;
    std::array<HWND, control_count> controls{};
    HFONT font = nullptr, heading = nullptr;
    HBRUSH background = CreateSolidBrush(kBackground);
    HBRUSH field = CreateSolidBrush(kField);
    State state;
    bool refreshing = false;
    std::wstring message;

    ~Panel() {
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        DeleteObject(background);
        DeleteObject(field);
    }
    int Scale(int value) const {
        const UINT dpi = window ? GetDpiForWindow(window) : 96;
        return MulDiv(value, static_cast<int>(dpi ? dpi : 96), 96);
    }
    HWND H(int id) const { return controls[static_cast<std::size_t>(id)]; }
    HWND Make(int id, const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex = 0) {
        HWND control = CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style,
            0, 0, 1, 1, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        controls[static_cast<std::size_t>(id)] = control;
        if (control) SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
        return control;
    }
    void Fonts() {
        HFONT new_font = CreateFontW(-Scale(15), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
            L"Microsoft YaHei UI");
        HFONT new_heading = CreateFontW(-Scale(22), 0, 0, 0, FW_SEMIBOLD,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
            L"Microsoft YaHei UI");
        for (HWND control : controls) if (control)
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(new_font), TRUE);
        SendMessageW(H(title), WM_SETFONT, reinterpret_cast<WPARAM>(new_heading), TRUE);
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        font = new_font; heading = new_heading;
    }
    void CreateControls() {
        Make(title, L"STATIC", L"连接自检", SS_LEFT | SS_NOPREFIX);
        Make(help, L"STATIC", L"先确认目标，再逐阶段核对现有连接。这个窗口只读取状态；切换目标不会自动连接或加载代理。", SS_LEFT | SS_NOPREFIX);
        Make(target_label, L"STATIC", L"目标游戏进程 · 多开时请核对 PID", SS_LEFT | SS_NOPREFIX);
        Make(target_list, L"COMBOBOX", L"", CBS_DROPDOWNLIST | CBS_HASSTRINGS |
            WS_VSCROLL | WS_TABSTOP);
        item_library_controls::InstallDarkPopupCombo(H(target_list), 71);
        Make(use_target, L"BUTTON", L"使用所选目标", BS_OWNERDRAW | WS_TABSTOP);
        Make(target_note, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        Make(path_label, L"STATIC", L"所选进程路径 · 仅在本机显示，不写入诊断报告", SS_LEFT | SS_NOPREFIX);
        Make(target_path, L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        Make(report_label, L"STATIC", L"阶段报告 · 按“重新自检”读取最新状态", SS_LEFT | SS_NOPREFIX);
        Make(report, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
            WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(report), EM_SETLIMITTEXT, 256 * 1024, 0);
        Make(refresh_button, L"BUTTON", L"重新自检", BS_OWNERDRAW | WS_TABSTOP);
        Make(export_button, L"BUTTON", L"导出现有诊断报告", BS_OWNERDRAW | WS_TABSTOP);
        Make(elevate_button, L"BUTTON", L"管理员重启", BS_OWNERDRAW | WS_TABSTOP);
        Make(close_button, L"BUTTON", L"关闭", BS_OWNERDRAW | WS_TABSTOP);
        Make(status, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        ui::controls::InstallControlFeedbackTree(window);
        Fonts();
        RefreshState();
    }
    void Layout() {
        RECT rect{}; GetClientRect(window, &rect);
        const int w = rect.right, h = rect.bottom;
        const int p = Scale(18), gap = Scale(10), full = std::max(1, w - p * 2);
        auto move = [&](int id, int x, int y, int width, int height) {
            ui::MoveWindowIfChanged(H(id), x, y, std::max(1, width),
                std::max(1, height), TRUE);
        };
        move(title, p, p, full, Scale(34));
        move(help, p, Scale(58), full, Scale(46));
        move(target_label, p, Scale(109), full, Scale(23));
        move(target_list, p, Scale(136), full - Scale(150) - gap, Scale(250));
        move(use_target, w - p - Scale(150), Scale(136), Scale(150), Scale(31));
        move(target_note, p, Scale(172), full, Scale(25));
        move(path_label, p, Scale(203), full, Scale(23));
        move(target_path, p, Scale(230), full, Scale(31));
        move(report_label, p, Scale(278), full, Scale(24));
        move(report, p, Scale(308), full, h - Scale(406));
        const int button_y = h - Scale(84);
        move(refresh_button, p, button_y, Scale(120), Scale(34));
        move(export_button, p + Scale(120) + gap, button_y, Scale(186), Scale(34));
        move(elevate_button, p + Scale(306) + gap * 2, button_y, Scale(132), Scale(34));
        move(close_button, w - p - Scale(100), button_y, Scale(100), Scale(34));
        move(status, p, h - Scale(40), full, Scale(30));
    }
    DWORD SelectedPid() const {
        const LRESULT selected = SendMessageW(H(target_list), CB_GETCURSEL, 0, 0);
        if (selected == CB_ERR) return 0;
        const LRESULT data = SendMessageW(H(target_list), CB_GETITEMDATA, selected, 0);
        return data == CB_ERR || data < 0 || static_cast<std::size_t>(data) >= state.targets.size()
            ? 0 : state.targets[static_cast<std::size_t>(data)].process_id;
    }
    void UpdateTarget() {
        const DWORD selected = SelectedPid();
        const auto target = std::find_if(state.targets.begin(), state.targets.end(),
            [selected](const auto& value) { return value.process_id == selected; });
        std::wstring path = target == state.targets.end() ? L"未选择有效进程。"
            : !target->path.empty() ? target->path
            : target->access_denied && !process::IsCurrentProcessElevated()
                ? L"进程拒绝低权限读取（疑似管理员启动器拉起）；可点击下方“管理员重启”。"
                : L"路径无法读取；请核对 PID 和权限。";
        ui::SetText(H(target_path), path);
        const bool selected_denied = target != state.targets.end() && target->access_denied &&
                                     !process::IsCurrentProcessElevated();
        ui::SetText(H(target_note), state.targets.empty() ? L"没有找到游戏，请自行打开后重新自检。"
            : state.busy ? L"已有连接或操作在进行中，暂不能切换目标。"
            : selected_denied ? L"当前进程权限高于修改器；点击下方“管理员重启”后再连接游戏。"
            : state.targets.size() > 1 ? L"发现多个游戏进程；选中后需点击“使用所选目标”才会生效。"
                                      : L"核对路径后使用此目标；自检本身不会连接游戏。");
        ui::SetControlEnabled(H(use_target), config.select && selected != 0 && !state.busy &&
            (!state.selection_confirmed || selected != state.selected_pid));
        ui::SetControlEnabled(H(elevate_button), !process::IsCurrentProcessElevated() && !state.busy);
    }
    void RefreshState() {
        if (refreshing || !config.read) return;
        refreshing = true;
        const DWORD previous = SelectedPid();
        state = config.read();
        SendMessageW(H(target_list), WM_SETREDRAW, FALSE, 0);
        SendMessageW(H(target_list), CB_RESETCONTENT, 0, 0);
        int selected = -1;
        for (std::size_t index = 0; index < state.targets.size(); ++index) {
            const auto& target = state.targets[index];
            const std::wstring label = L"PID " + std::to_wstring(target.process_id) + L" · " +
                (target.executable_name.empty() ? L"游戏进程" : target.executable_name) +
                (target.process_id == state.selected_pid ? L" · 当前目标" : L"");
            const LRESULT inserted = SendMessageW(H(target_list), CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(label.c_str()));
            if (inserted == CB_ERR || inserted == CB_ERRSPACE) continue;
            SendMessageW(H(target_list), CB_SETITEMDATA, inserted, static_cast<LPARAM>(index));
            if (target.process_id == previous || (previous == 0 && target.process_id == state.selected_pid))
                selected = static_cast<int>(inserted);
        }
        if (selected < 0 && !state.targets.empty()) selected = 0;
        SendMessageW(H(target_list), CB_SETCURSEL, selected, 0);
        SendMessageW(H(target_list), WM_SETREDRAW, TRUE, 0);
        InvalidateRect(H(target_list), nullptr, TRUE);
        UpdateTarget();
        ui::SetText(H(report), BuildReport(state));
        ui::SetControlEnabled(H(export_button), static_cast<bool>(config.export_report));
        ui::SetText(H(status), message.empty() ? L"已读取当前观察结果；状态改变后可重新自检。" : message);
        refreshing = false;
    }
    void ApplyTarget() {
        const DWORD target = SelectedPid();
        if (!config.select || target == 0 || state.busy ||
            (state.selection_confirmed && target == state.selected_pid)) return;
        std::wstring error;
        const bool selected = config.select(target, error);
        message = selected ? L"目标已更新；尚未自动建立连接。请查看报告并按建议手动操作。"
            : L"目标未切换：" + (error.empty() ? L"当前状态不允许切换，请重新自检。" : error);
        RefreshState();
    }
    void DrawButton(const DRAWITEMSTRUCT& item) {
        ui::controls::DrawControlButton(item, font, item.CtlID == refresh_button
            ? ui::controls::ButtonRole::primary : ui::controls::ButtonRole::neutral);
    }
};

LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        panel = static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        panel->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(panel));
    }
    if (!panel) return DefWindowProcW(window, message, wp, lp);
    switch (message) {
    case WM_CREATE: panel->CreateControls(); return 0;
    case WM_SIZE: panel->Layout(); return 0;
    case WM_DPICHANGED: {
        const auto* rect = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
            rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        panel->Fonts(); panel->Layout(); return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = {panel->Scale(660), panel->Scale(610)};
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, panel->background);
        EndPaint(window, &paint); return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wp);
        const HWND control = reinterpret_cast<HWND>(lp);
        const bool is_field = control == panel->H(target_path) || control == panel->H(report) ||
            control == panel->H(target_list) || message == WM_CTLCOLORLISTBOX;
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, is_field ? kField : kBackground);
        SetTextColor(dc, control == panel->H(help) || control == panel->H(target_note) ||
            control == panel->H(status) ? kMuted : kText);
        return reinterpret_cast<LRESULT>(is_field ? panel->field : panel->background);
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (item != nullptr && item->CtlType == ODT_MENU) {
            item_library_controls::MeasureDarkPopupMenuItem(*item);
            return TRUE;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (item != nullptr && item->CtlType == ODT_MENU) {
            item_library_controls::DrawDarkPopupMenuItem(*item);
            return TRUE;
        }
        if (item != nullptr) panel->DrawButton(*item);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wp), event = HIWORD(wp);
        if (id == target_list && event == CBN_SELCHANGE) panel->UpdateTarget();
        else if (event == BN_CLICKED) {
            if (id == use_target) panel->ApplyTarget();
            else if (id == refresh_button) { panel->message.clear(); panel->RefreshState(); }
            else if (id == export_button && config.export_report) {
                config.export_report();
                // The controller's exporter reports its actual save outcome.
                panel->message = L"已调用现有诊断导出；保存结果请查看主窗口提示或日志。";
                ui::SetText(panel->H(status), panel->message);
            } else if (id == elevate_button) {
                if (process::RelaunchCurrentProcessElevated(window)) {
                    HWND owner = GetWindow(window, GW_OWNER);
                    DestroyWindow(window);
                    if (owner && IsWindow(owner)) PostMessageW(owner, WM_CLOSE, 0, 0);
                } else {
                    panel->message = L"未能以管理员身份重启（用户取消 UAC 或启动失败）。";
                    ui::SetText(panel->H(status), panel->message);
                }
            } else if (id == close_button) DestroyWindow(window);
        }
        return 0;
    }
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_NCDESTROY:
        open_window = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        delete panel;
        return DefWindowProcW(window, message, wp, lp);
    default: return DefWindowProcW(window, message, wp, lp);
    }
}
} // namespace

void Configure(ReadState read, SelectTarget select_target,
               std::function<void()> export_report) {
    config.read = std::move(read);
    config.select = std::move(select_target);
    config.export_report = std::move(export_report);
}
void Show(HWND owner) {
    if (open_window && IsWindow(open_window)) {
        Refresh(); ShowWindow(open_window, SW_RESTORE); SetForegroundWindow(open_window);
        return;
    }
    static HBRUSH class_bg = CreateSolidBrush(kBackground);
    WNDCLASSW cls{}; cls.lpfnWndProc = Procedure;
    cls.hInstance = GetModuleHandleW(nullptr); cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = class_bg;
    cls.lpszClassName = kClass;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    auto* panel = new Panel;
    const UINT owner_dpi = owner ? GetDpiForWindow(owner) : 96;
    const int dpi = static_cast<int>(owner_dpi ? owner_dpi : 96);
    MONITORINFO monitor{sizeof(monitor)};
    const bool has_monitor = GetMonitorInfoW(MonitorFromWindow(owner,
        MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
    const int available_width = has_monitor
        ? static_cast<int>(monitor.rcWork.right - monitor.rcWork.left) - MulDiv(24, dpi, 96)
        : MulDiv(820, dpi, 96);
    const int available_height = has_monitor
        ? static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top) - MulDiv(24, dpi, 96)
        : MulDiv(760, dpi, 96);
    const int width = std::min(MulDiv(820, dpi, 96), available_width);
    const int height = std::min(MulDiv(760, dpi, 96), available_height);
    const int x = has_monitor ? monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2
                              : CW_USEDEFAULT;
    const int y = has_monitor ? monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2
                              : CW_USEDEFAULT;
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, kClass, L"Isaac Lens · 连接自检",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, width, height, owner, nullptr, cls.hInstance, panel);
    if (!window) { delete panel; return; }
    open_window = window;
    ui::dark::ShowWindowZeroFlash(window, SW_SHOW);
    SetFocus(panel->H(target_list));
}
void Refresh() {
    if (!open_window || !IsWindow(open_window)) return;
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
    if (panel) panel->RefreshState();
}
void Close() {
    if (open_window && IsWindow(open_window)) DestroyWindow(open_window);
}
bool HandleMessage(MSG& message) {
    if (!open_window || !IsWindow(open_window) ||
        (message.hwnd != open_window && !IsChild(open_window, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
        if (panel && SendMessageW(panel->H(target_list), CB_GETDROPPEDSTATE, 0, 0) != 0) {
            TranslateMessage(&message); DispatchMessageW(&message);
        } else Close();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const HWND focus = GetFocus();
        wchar_t cls[32]{}; GetClassNameW(focus, cls, static_cast<int>(std::size(cls)));
        if (_wcsicmp(cls, L"Button") == 0) SendMessageW(focus, BM_CLICK, 0, 0);
        else { TranslateMessage(&message); DispatchMessageW(&message); }
        return true;
    }
    if (IsDialogMessageW(open_window, &message)) return true;
    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN ||
        message.message == WM_KEYUP || message.message == WM_SYSKEYUP ||
        message.message == WM_CHAR || message.message == WM_SYSCHAR) {
        TranslateMessage(&message); DispatchMessageW(&message);
        return true;
    }
    return false;
}
} // namespace isaac_lens::controller::connection_diagnostics
