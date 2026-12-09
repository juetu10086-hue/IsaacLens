// THESIS: A beginner can configure one boss drill without memorizing IDs.
// OWN-WORLD: Extend Isaac Lens's dark paper, warm text, red action, and compact native controls.
// STORY: Choose a boss, character, difficulty and kit; read the risk; export or explicitly install.
// FIRST VIEWPORT: Bosses at left, setup at right, with a clear action and recovery note below.
// FORM: direct native Win32 extension; no new visual identity.
// FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance.

#include "boss_practice_panel.h"

#include "boss_practice_export.h"
#include "item_library_controls.h"
#include "ui_helpers.h"

#include <CommCtrl.h>
#include <dwmapi.h>
#include <ShlObj.h>
#include <Shellapi.h>
#include <Uxtheme.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <string>

#pragma comment(lib, "Shell32.lib")
#pragma comment(lib, "Ole32.lib")

namespace isaac_lens::controller::boss_practice_panel {
namespace {

constexpr COLORREF background = RGB(24, 19, 18);
constexpr COLORREF surface = RGB(31, 25, 24);
constexpr COLORREF selected = RGB(70, 48, 40);
constexpr COLORREF ink = RGB(246, 235, 214);
constexpr COLORREF muted = RGB(190, 161, 126);
constexpr COLORREF red = RGB(145, 48, 39);

enum Id : int { title = 1, intro, boss_label, boss_list, boss_title, boss_detail,
    character_label, character, difficulty_label, difficulty, kit_label, kit,
    items_label, items, safety, export_button, install_button, open_button, status, count };

HWND open_window = nullptr;
std::filesystem::path last_export_path;

std::wstring Text(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, result.data(), length + 1);
    result.resize(static_cast<std::size_t>(length));
    return result;
}

LRESULT CALLBACK ComboPaint(HWND window, UINT message, WPARAM w_param, LPARAM l_param,
                            UINT_PTR subclass, DWORD_PTR) {
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, ComboPaint, subclass);
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT rect{}; GetClientRect(window, &rect);
        HBRUSH dc_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, surface);
        FillRect(dc, &rect, dc_brush);
        SetDCBrushColor(dc, GetFocus() == window ? muted : selected);
        FrameRect(dc, &rect, dc_brush);
        HFONT old = reinterpret_cast<HFONT>(SelectObject(dc,
            reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0))));
        SetBkMode(dc, TRANSPARENT); SetTextColor(dc, ink);
        RECT label = rect; label.left += 9; label.right -= 29;
        const std::wstring value = Text(window);
        DrawTextW(dc, value.c_str(), -1, &label,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, muted);
        const int x = rect.right - 17, y = rect.bottom / 2;
        MoveToEx(dc, x - 5, y - 2, nullptr); LineTo(dc, x, y + 3); LineTo(dc, x + 5, y - 2);
        SelectObject(dc, old_pen);
        SelectObject(dc, old);
        EndPaint(window, &paint);
        return 0;
    }
    const LRESULT result = DefSubclassProc(window, message, w_param, l_param);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == CB_SETCURSEL)
        InvalidateRect(window, nullptr, FALSE);
    return result;
}

LRESULT CALLBACK ListBackground(HWND window, UINT message, WPARAM w_param,
                                LPARAM l_param, UINT_PTR subclass, DWORD_PTR) {
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, ListBackground, subclass);
    if (message == WM_ERASEBKGND) {
        RECT rect{}; GetClientRect(window, &rect);
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetDCBrushColor(dc, surface);
        FillRect(dc, &rect, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return 1;
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

LRESULT CALLBACK ReadonlyEditPaint(HWND window, UINT message, WPARAM w_param,
                                   LPARAM l_param, UINT_PTR subclass, DWORD_PTR) {
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(window, ReadonlyEditPaint, subclass);
    const bool readonly = (GetWindowLongPtrW(window, GWL_STYLE) & ES_READONLY) != 0;
    if (readonly && message == WM_ERASEBKGND) return 1;
    if (readonly && message == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT rect{}; GetClientRect(window, &rect);
        HBRUSH dc_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc, surface);
        FillRect(dc, &rect, dc_brush);
        SetDCBrushColor(dc, selected);
        FrameRect(dc, &rect, dc_brush);
        HFONT old = reinterpret_cast<HFONT>(SelectObject(dc,
            reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0))));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, muted);
        rect.left += 9; rect.right -= 9;
        DrawTextW(dc, L"仅自选模式使用；切换练习强度后输入编号", -1, &rect,
            DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
        EndPaint(window, &paint);
        return 0;
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

std::filesystem::path ChooseFolder(HWND owner, const wchar_t* caption) {
    BROWSEINFOW info{};
    info.hwndOwner = owner;
    info.lpszTitle = caption;
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    const PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&info);
    if (!id) return {};
    wchar_t buffer[MAX_PATH]{};
    const bool valid = SHGetPathFromIDListW(id, buffer) == TRUE;
    CoTaskMemFree(id);
    return valid ? std::filesystem::path(buffer) : std::filesystem::path{};
}

bool IsModsFolder(const std::filesystem::path& folder) {
    auto name = folder.filename().wstring();
    std::transform(name.begin(), name.end(), name.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return name == L"mods";
}

struct Panel {
    HWND window = nullptr;
    HWND owner = nullptr;
    std::filesystem::path export_root;
    std::array<HWND, count> controls{};
    HFONT font = nullptr, heading = nullptr;
    HBRUSH bg = CreateSolidBrush(background), field = CreateSolidBrush(surface);

    ~Panel() {
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        DeleteObject(bg);
        DeleteObject(field);
    }

    int Scale(int value) const { return MulDiv(value, static_cast<int>(GetDpiForWindow(window)), 96); }
    HWND H(int id) const { return controls[static_cast<std::size_t>(id)]; }
    HWND Make(int id, const wchar_t* cls, const wchar_t* text, DWORD style, DWORD ex = 0) {
        return controls[static_cast<std::size_t>(id)] = CreateWindowExW(ex, cls, text,
            WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    }
    void Fonts() {
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        font = CreateFontW(-Scale(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        heading = CreateFontW(-Scale(22), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        for (HWND c : controls) if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(H(title), WM_SETFONT, reinterpret_cast<WPARAM>(heading), FALSE);
        SendMessageW(H(boss_title), WM_SETFONT, reinterpret_cast<WPARAM>(heading), FALSE);
        SendMessageW(H(boss_list), LB_SETITEMHEIGHT, 0, Scale(33));
        SendMessageW(H(boss_list), LB_SETTOPINDEX, 0, 0);
    }
    void CreateControls() {
        Make(title, L"STATIC", L"Boss 练习场", SS_LEFT | SS_NOPREFIX);
        Make(intro, L"STATIC", L"先选对手、角色和练习强度；生成后从游戏“自定义挑战”进入，不改动当前局。\r\n安装前请关闭游戏；不确定 Mods 在哪时，先选“生成练习包”。", SS_LEFT | SS_NOPREFIX);
        Make(boss_label, L"STATIC", L"选择目标 Boss", SS_LEFT | SS_NOPREFIX);
        Make(boss_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, WS_EX_CLIENTEDGE);
        for (const auto& entry : boss_practice::Bosses())
            SendMessageW(H(boss_list), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.name));
        SendMessageW(H(boss_list), LB_SETCURSEL, 0, 0);
        Make(boss_title, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        Make(boss_detail, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        Make(character_label, L"STATIC", L"角色", SS_LEFT | SS_NOPREFIX);
        Make(character, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
        for (const auto& entry : boss_practice::Characters())
            SendMessageW(H(character), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.name));
        SendMessageW(H(character), CB_SETCURSEL, 0, 0);
        Make(difficulty_label, L"STATIC", L"游戏难度", SS_LEFT | SS_NOPREFIX);
        Make(difficulty, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
        for (auto label : {L"普通", L"困难"})
            SendMessageW(H(difficulty), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(H(difficulty), CB_SETCURSEL, 0, 0);
        Make(kit_label, L"STATIC", L"练习强度", SS_LEFT | SS_NOPREFIX);
        Make(kit, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
        for (auto label : {L"原生角色 · 不额外配装", L"新手练习 · 多 3 颗魂心 + 洋葱",
                           L"宽容练习 · 多 5 颗魂心 + 洋葱 + 板球的头", L"自选道具编号 · 进阶"})
            SendMessageW(H(kit), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(H(kit), CB_SETCURSEL, 1, 0);
        Make(items_label, L"STATIC", L"自选道具编号（最多 8 件）", SS_LEFT | SS_NOPREFIX);
        Make(items, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(items), EM_SETCUEBANNER, TRUE,
            reinterpret_cast<LPARAM>(L"仅自选模式使用，例如 1,4,25"));
        Make(safety, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        Make(export_button, L"BUTTON", L"生成练习包", BS_OWNERDRAW | WS_TABSTOP);
        Make(install_button, L"BUTTON", L"选择 Mods 目录安装", BS_OWNERDRAW | WS_TABSTOP);
        Make(open_button, L"BUTTON", L"打开生成目录", BS_OWNERDRAW | WS_TABSTOP);
        Make(status, L"STATIC", L"尚未生成。游戏测试尚未完成；首次使用请备份存档。", SS_LEFT | SS_NOPREFIX);
        for (HWND c : controls) if (c) SetWindowTheme(c, L"DarkMode_Explorer", nullptr);
        for (int id : {character, difficulty, kit})
            item_library_controls::InstallDarkPopupCombo(H(id), 700 + id);
        for (int id : {character, difficulty, kit})
            SetWindowSubclass(H(id), ComboPaint, 800 + id, 0);
        SetWindowSubclass(H(boss_list), ListBackground, 900, 0);
        SetWindowSubclass(H(items), ReadonlyEditPaint, 901, 0);
        Fonts();
        Refresh();
    }
    void Layout() {
        RECT rect{}; GetClientRect(window, &rect);
        const int width = rect.right, height = rect.bottom;
        const int p = Scale(18), gap = Scale(18), line = Scale(33);
        const int left = std::max(Scale(260), (width - p * 2 - gap) * 38 / 100);
        const int right_x = p + left + gap;
        const int right = width - p - right_x;
        const int top = Scale(109);
        auto move = [&](int id, int x, int y, int w, int h) {
            ui::MoveWindowIfChanged(H(id), x, y, std::max(1, w), std::max(1, h), TRUE);
        };
        move(title, p, p, width - p * 2, Scale(34));
        move(intro, p, p + Scale(42), width - p * 2, Scale(45));
        move(boss_label, p, top, left, Scale(22));
        const int list_height = height - top - Scale(150);
        move(boss_list, p, top + Scale(29), left, list_height);
        const int rows = static_cast<int>(boss_practice::Bosses().size());
        if (rows > 0) {
            const int item_height = std::max(Scale(31), (list_height + rows - 1) / rows);
            if (SendMessageW(H(boss_list), LB_GETITEMHEIGHT, 0, 0) != item_height) {
                SendMessageW(H(boss_list), LB_SETITEMHEIGHT, 0, item_height);
                SendMessageW(H(boss_list), LB_SETTOPINDEX, 0, 0);
            }
        }
        move(boss_title, right_x, top, right, Scale(35));
        move(boss_detail, right_x, top + Scale(38), right, Scale(68));
        move(character_label, right_x, top + Scale(115), right, Scale(21));
        move(character, right_x, top + Scale(139), right, Scale(240));
        move(difficulty_label, right_x, top + Scale(182), right, Scale(21));
        move(difficulty, right_x, top + Scale(206), right, Scale(240));
        move(kit_label, right_x, top + Scale(249), right, Scale(21));
        move(kit, right_x, top + Scale(273), right, Scale(240));
        move(items_label, right_x, top + Scale(316), right, Scale(21));
        move(items, right_x, top + Scale(340), right, line);
        move(safety, right_x, top + Scale(385), right, Scale(73));
        const int action_y = height - Scale(111);
        const int action_width = (width - p * 2 - gap * 2) / 3;
        move(export_button, p, action_y, action_width, Scale(38));
        move(install_button, p + action_width + gap, action_y, action_width, Scale(38));
        move(open_button, p + (action_width + gap) * 2, action_y, action_width, Scale(38));
        move(status, p, action_y + Scale(47), width - p * 2, Scale(50));
    }
    boss_practice::Options Current() const {
        boss_practice::Options options;
        options.boss_index = static_cast<int>(SendMessageW(H(boss_list), LB_GETCURSEL, 0, 0));
        options.character_index = static_cast<int>(SendMessageW(H(character), CB_GETCURSEL, 0, 0));
        options.difficulty = static_cast<int>(SendMessageW(H(difficulty), CB_GETCURSEL, 0, 0));
        options.kit = static_cast<int>(SendMessageW(H(kit), CB_GETCURSEL, 0, 0));
        options.custom_items = Text(H(items));
        return options;
    }
    void Refresh() {
        const auto options = Current();
        const auto& bosses = boss_practice::Bosses();
        if (options.boss_index < 0 || options.boss_index >= static_cast<int>(bosses.size())) return;
        const auto& boss = bosses[static_cast<std::size_t>(options.boss_index)];
        ui::SetText(H(boss_title), boss.name);
        ui::SetText(H(boss_detail), std::wstring(L"地点：") + boss.area + L"\r\n" + boss.note);
        std::wstring caution = boss.experimental ?
            L"特殊机制：跳过剧情或前置战斗后，Boss 行为可能与正常流程不同。建议先从普通头目练习。" :
            L"练习挑战会自动切层并进入战斗布局；按住 R 可从头再试。仅限单人离线，不用于每日挑战。";
        const int character_id = options.character_index >= 0 &&
            options.character_index < static_cast<int>(boss_practice::Characters().size()) ?
            boss_practice::Characters()[static_cast<std::size_t>(options.character_index)].id : 0;
        if (character_id == 10 || character_id == 31)
            caution += L" 游魂系不会按普通角色方式获得额外魂心。";
        ui::SetText(H(safety), caution);
        const bool custom_kit = options.kit == 3;
        SendMessageW(H(items), EM_SETREADONLY, custom_kit ? FALSE : TRUE, 0);
        InvalidateRect(H(items), nullptr, FALSE);
        ui::SetControlEnabled(H(open_button), !last_export_path.empty());
    }
    void Generate(bool install) {
        const auto options = Current();
        std::vector<int> item_ids;
        std::wstring error;
        if (!boss_practice::Validate(options, item_ids, error)) {
            ui::SetText(H(status), error); return;
        }
        std::filesystem::path folder = export_root;
        if (install) {
            folder = ChooseFolder(window, L"请选择当前游戏版本正在使用的 mods 文件夹。Steam 可从游戏属性的“浏览本地文件”进入；非 Steam 请检查游戏安装目录。每次只新建目录，不覆盖旧模组。");
            if (folder.empty()) return;
            if (!IsModsFolder(folder)) {
                ui::SetText(H(status), L"所选文件夹不是 mods。请进入游戏目录或对应版本的文档目录，选中 mods 文件夹本身。");
                return;
            }
        }
        const auto& boss = boss_practice::Bosses()[static_cast<std::size_t>(options.boss_index)];
        std::wstring confirmation = std::wstring(L"将为「") + boss.name + L"」创建全新的练习模组。\r\n\r\n位置：" +
            folder.wstring() + L"\r\n\r\n请先完全关闭游戏。不会覆盖现有文件，也不会立即启动游戏。"
            L"本功能未经实机验证，请先备份存档；不要在每日挑战或联机中使用。";
        if (MessageBoxW(window, confirmation.c_str(), install ? L"确认生成到 Mods" : L"确认生成练习包",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        std::filesystem::path result;
        if (!boss_practice::Export(folder, options, result, error)) {
            ui::SetText(H(status), error); return;
        }
        last_export_path = result;
        ui::SetText(H(status), install ?
            L"已生成到 Mods。关闭并重新启动游戏 → 挑战 → 自定义挑战 → Isaac Lens Drill；按住 R 重练。" :
            L"练习包已生成。把整个文件夹复制到对应游戏版本的 mods，重启游戏后从自定义挑战进入。");
        Refresh();
        ShellExecuteW(window, L"open", result.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    void Draw(const DRAWITEMSTRUCT& item) {
        const bool disabled = (item.itemState & ODS_DISABLED) != 0;
        const bool highlighted = (item.itemState & ODS_SELECTED) != 0;
        const COLORREF fill = item.CtlID == boss_list ? (highlighted ? selected : surface) :
            disabled ? surface : item.CtlID == export_button ? red : selected;
        SetDCBrushColor(item.hDC, fill);
        FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, disabled ? muted : ink);
        SelectObject(item.hDC, font);
        RECT text_rect = item.rcItem;
        if (item.CtlID == boss_list) {
            if (item.itemID >= boss_practice::Bosses().size()) return;
            const auto& boss = boss_practice::Bosses()[item.itemID];
            text_rect.left += Scale(10); text_rect.right -= Scale(7);
            std::wstring label = boss.name;
            if (boss.experimental) label += L"  ·  特殊战";
            DrawTextW(item.hDC, label.c_str(), -1, &text_rect,
                DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        } else {
            const auto label = Text(item.hwndItem);
            DrawTextW(item.hDC, label.c_str(), -1, &text_rect,
                DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (item.itemState & ODS_FOCUS) DrawFocusRect(item.hDC, &item.rcItem);
    }
};

LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        panel = static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(l_param)->lpCreateParams);
        panel->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(panel));
    }
    if (!panel) return DefWindowProcW(window, message, w_param, l_param);
    switch (message) {
    case WM_CREATE: panel->CreateControls(); return 0;
    case WM_SIZE: panel->Layout(); return 0;
    case WM_DPICHANGED: {
        const RECT* suggested = reinterpret_cast<const RECT*>(l_param);
        SetWindowPos(window, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        panel->Fonts(); panel->Layout(); return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        limits->ptMinTrackSize = POINT{panel->Scale(900), panel->Scale(690)};
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, panel->bg);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        HWND control = reinterpret_cast<HWND>(l_param);
        const bool plain = control != panel->H(items) && control != panel->H(boss_list);
        SetBkColor(dc, plain ? background : surface);
        SetTextColor(dc, control == panel->H(intro) || control == panel->H(status) ||
            control == panel->H(safety) ? muted : ink);
        return reinterpret_cast<LRESULT>(plain ? panel->bg : panel->field);
    }
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(l_param);
        if (item->CtlType == ODT_MENU) item_library_controls::DrawDarkPopupMenuItem(*item);
        else panel->Draw(*item);
        return TRUE;
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(l_param);
        if (item->CtlType == ODT_MENU) item_library_controls::MeasureDarkPopupMenuItem(*item);
        else item->itemHeight = panel->Scale(41);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w_param), event = HIWORD(w_param);
        if ((id == boss_list && event == LBN_SELCHANGE) ||
            ((id == character || id == difficulty || id == kit) && event == CBN_SELCHANGE)) panel->Refresh();
        else if (id == export_button && event == BN_CLICKED) panel->Generate(false);
        else if (id == install_button && event == BN_CLICKED) panel->Generate(true);
        else if (id == open_button && event == BN_CLICKED && !last_export_path.empty())
            ShellExecuteW(window, L"open", last_export_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return 0;
    }
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_NCDESTROY:
        open_window = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        delete panel;
        return DefWindowProcW(window, message, w_param, l_param);
    default: return DefWindowProcW(window, message, w_param, l_param);
    }
}

} // namespace

void Show(HWND owner, const std::filesystem::path& export_root) {
    if (open_window && IsWindow(open_window)) {
        ShowWindow(open_window, SW_RESTORE);
        SetForegroundWindow(open_window);
        return;
    }
    WNDCLASSW cls{};
    cls.lpfnWndProc = Procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"IsaacLens.BossPractice";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    auto panel = new Panel();
    panel->owner = owner;
    wchar_t documents[MAX_PATH]{};
    panel->export_root = SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr,
        SHGFP_TYPE_CURRENT, documents)) ?
        std::filesystem::path(documents) / L"Isaac Lens" / L"练习包" : export_root;
    const int width = MulDiv(940, GetDpiForWindow(owner), 96);
    const int height = MulDiv(720, GetDpiForWindow(owner), 96);
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName,
        L"Isaac Lens · Boss 练习场", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height, owner, nullptr, cls.hInstance, panel);
    if (!window) return;
    open_window = window;
    const BOOL dark_caption = TRUE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE,
        &dark_caption, sizeof dark_caption);
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);
}

bool HandleMessage(MSG& message) {
    return open_window && IsWindow(open_window) &&
        (message.hwnd == open_window || IsChild(open_window, message.hwnd)) &&
        IsDialogMessageW(open_window, &message) != FALSE;
}

} // namespace isaac_lens::controller::boss_practice_panel
