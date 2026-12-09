#include "item_library_controls.h"

#include <CommCtrl.h>
#include <Uxtheme.h>
#include <Windowsx.h>

#include <array>
#include <algorithm>
#include <cwchar>
#include <string>

#include "controller_types.h"
#include "ui_control_style.h"
#include "ui_dark_theme.h"
#include "ui_item_drawing.h"
#include "ui_paint_buffer.h"
#include "ui_types.h"

namespace isaac_lens::controller::item_library_controls {
namespace {

constexpr std::array<const wchar_t*, 9> kQualityFilterLabels{
    L"品质：全部", L"品质：0", L"品质：1", L"品质：2", L"品质：3", L"品质：4", L"品质：未标注",
    L"★ 仅看收藏", L"🛒 仅看清单",
};
constexpr std::array<const wchar_t*, 4> kTypeFilterLabels{
    L"类型：全部", L"类型：被动", L"类型：主动", L"类型：跟班",
};
constexpr std::array<TagFilterOption, 12> kTagFilterOptions{{
    {L"标签：全部", L""}, {L"标签：攻击", L"offensive"},
    {L"标签：泪弹", L"tearsup"}, {L"标签：跟班", L"summonable"},
    {L"标签：蘑菇", L"mushroom"}, {L"标签：书籍", L"book"},
    {L"标签：电池", L"battery"}, {L"标签：食物", L"food"},
    {L"标签：爆炸", L"explosive"}, {L"标签：恶魔", L"devil"},
    {L"标签：天使", L"angel"}, {L"标签：任务", L"quest"},
}};
constexpr std::array<const wchar_t*, 5> kDlcFilterLabels{
    L"内容版本：全部", L"内容版本：原版", L"内容版本：胎衣", L"内容版本：胎衣+", L"内容版本：忏悔",
};
constexpr std::array<const wchar_t*, 4> kDlcValues{
    L"原版", L"Afterbirth", L"Afterbirth+", L"Repentance",
};
constexpr std::array<const wchar_t*, 5> kOwnedFilterLabels{
    L"持有：全部", L"持有：当前持有", L"持有：未持有", L"★ 仅看收藏", L"🛒 仅看清单",
};
constexpr std::array<const wchar_t*, 3> kRecommendationFilterLabels{
    L"推荐：全部", L"推荐项", L"非推荐",
};
constexpr std::array<const wchar_t*, 6> kSortLabels{
    L"排序：ID 低到高", L"排序：ID 高到低", L"排序：品质高到低",
    L"排序：品质低到高", L"排序：名称", L"排序：推荐分",
};
constexpr COLORREF kPopupBackground = RGB(31, 25, 24);
constexpr COLORREF kPopupSelected = RGB(90, 55, 45);
constexpr COLORREF kPopupBorder = RGB(111, 82, 62);
constexpr COLORREF kPopupText = RGB(246, 235, 214);
constexpr COLORREF kPopupMuted = RGB(190, 161, 126);
constexpr wchar_t kComboHotProperty[] = L"IsaacLens.Combo.Hot";

HBRUSH DarkPopupBrush() noexcept {
    static HBRUSH brush = CreateSolidBrush(kPopupBackground);
    return brush;
}

HBRUSH DarkComboFieldBrush() noexcept {
    static HBRUSH brush = CreateSolidBrush(ui::controls::field);
    return brush;
}

HFONT FallbackPopupFont(UINT dpi) noexcept {
    thread_local UINT cached_dpi = 0;
    thread_local HFONT cached_font = nullptr;
    const UINT target_dpi = dpi == 0 ? 96 : dpi;
    if (cached_font == nullptr || cached_dpi != target_dpi) {
        if (cached_font != nullptr) DeleteObject(cached_font);
        cached_font = CreateFontW(
            -MulDiv(15, static_cast<int>(target_dpi), 96), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
            L"Microsoft YaHei UI");
        cached_dpi = target_dpi;
    }
    return cached_font;
}

HDC CachedMeasureDc() noexcept {
    struct ThreadDc {
        HDC dc = CreateCompatibleDC(nullptr);
        ~ThreadDc() { if (dc) DeleteDC(dc); }
    };
    thread_local ThreadDc holder{};
    return holder.dc;
}

struct PopupStyle {
    HWND combo = nullptr;
    HFONT font = nullptr;
    UINT dpi = 96;
    int Scale(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }
};

// TrackPopupMenu runs a nested message loop. Keep styles stacked so a nested
// popup cannot overwrite the font/DPI of the one that owns these menu rows.
thread_local std::vector<PopupStyle> popup_styles;
struct ScopedPopupStyle {
    explicit ScopedPopupStyle(HWND combo) {
        const UINT dpi = combo ? GetDpiForWindow(combo) : GetDpiForSystem();
        const UINT resolved_dpi = dpi == 0 ? 96 : dpi;
        const auto font = combo
            ? reinterpret_cast<HFONT>(SendMessageW(combo, WM_GETFONT, 0, 0))
            : nullptr;
        popup_styles.push_back({combo, font ? font : FallbackPopupFont(resolved_dpi), resolved_dpi});
    }
    ~ScopedPopupStyle() { popup_styles.pop_back(); }
};

PopupStyle CurrentPopupStyle() {
    if (!popup_styles.empty()) return popup_styles.back();
    HWND active = GetActiveWindow();
    if (!active) active = GetForegroundWindow();
    const UINT dpi = active ? GetDpiForWindow(active) : GetDpiForSystem();
    const UINT resolved_dpi = dpi == 0 ? 96 : dpi;
    return {active, FallbackPopupFont(resolved_dpi), resolved_dpi};
}
struct PoolFilterOption {
    const wchar_t* label;
    const wchar_t* key;
};
constexpr std::array<PoolFilterOption, 35> kPoolFilterOptions{{
    {L"道具池：全部", L""},
    {L"道具池：宝箱房", L"treasure"}, {L"道具池：商店", L"shop"},
    {L"道具池：头目房", L"boss"}, {L"道具池：恶魔房", L"devil"},
    {L"道具池：天使房", L"angel"}, {L"道具池：隐藏房", L"secret"},
    {L"道具池：图书馆", L"library"}, {L"道具池：赌博乞丐", L"shellGame"},
    {L"道具池：金箱子", L"goldenChest"}, {L"道具池：红箱子", L"redChest"},
    {L"道具池：乞丐", L"beggar"}, {L"道具池：恶魔乞丐", L"demonBeggar"},
    {L"道具池：诅咒房", L"curse"}, {L"道具池：钥匙乞丐", L"keyMaster"},
    {L"道具池：电池乞丐", L"batteryBum"}, {L"道具池：妈妈的箱子", L"momsChest"},
    {L"道具池：贪婪宝箱房", L"greedTreasure"}, {L"道具池：贪婪头目房", L"greedBoss"},
    {L"道具池：贪婪商店", L"greedShop"}, {L"道具池：贪婪诅咒房", L"greedCurse"},
    {L"道具池：贪婪恶魔房", L"greedDevil"}, {L"道具池：贪婪天使房", L"greedAngel"},
    {L"道具池：贪婪隐藏房", L"greedSecret"}, {L"道具池：贪婪图书馆", L"greedLibrary"},
    {L"道具池：贪婪金箱子", L"greedGoldenChest"}, {L"道具池：夹娃娃机", L"craneGame"},
    {L"道具池：究极隐藏房", L"ultraSecret"}, {L"道具池：炸弹乞丐", L"bombBum"},
    {L"道具池：星象房", L"planetarium"}, {L"道具池：旧箱子", L"oldChest"},
    {L"道具池：宝宝商店", L"babyShop"}, {L"道具池：木箱子", L"woodenChest"},
    {L"道具池：腐烂乞丐", L"rottenBeggar"}, {L"道具池：无随机池", L"__none__"},
}};

constexpr std::array<int, 7> kFilterControlIds{
    id_filter_quality, id_filter_type, id_filter_tag, id_filter_dlc,
    id_filter_owned, id_filter_recommended, id_filter_pool,
};

int ComboSelection(HWND combo) {
    if (combo == nullptr) return 0;
    const LRESULT result = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return result == CB_ERR ? 0 : static_cast<int>(result);
}

template <std::size_t N>
void FillCombo(HWND combo, const std::array<const wchar_t*, N>& labels) {
    if (combo == nullptr) return;
    for (const wchar_t* label : labels) {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    }
    SendMessageW(combo, CB_SETCURSEL, 0, 0);
}

void ShowFilterPopupMenu(HWND combo) {
    if (combo == nullptr || !IsWindowEnabled(combo)) return;
    const int count = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
    if (count <= 0) return;

    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) return;
    const ScopedPopupStyle popup_style(combo);
    std::vector<std::wstring> labels;
    labels.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        const LRESULT length = SendMessageW(combo, CB_GETLBTEXTLEN,
                                            static_cast<WPARAM>(index), 0);
        if (length == CB_ERR) continue;
        labels.emplace_back(static_cast<std::size_t>(length) + 1, L'\0');
        SendMessageW(combo, CB_GETLBTEXT, static_cast<WPARAM>(index),
                     reinterpret_cast<LPARAM>(labels.back().data()));
        labels.back().resize(std::wcslen(labels.back().c_str()));
        MENUITEMINFOW item{sizeof(item)};
        item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_DATA;
        item.fType = MFT_OWNERDRAW;
        item.wID = static_cast<UINT>(index + 1);
        item.dwItemData = reinterpret_cast<ULONG_PTR>(labels.back().c_str());
        InsertMenuItemW(menu, static_cast<UINT>(index), TRUE, &item);
    }

    MENUINFO menu_info{sizeof(menu_info)};
    menu_info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    menu_info.hbrBack = DarkPopupBrush();
    SetMenuInfo(menu, &menu_info);

    const LRESULT selected = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (selected != CB_ERR) {
        SetMenuDefaultItem(menu, static_cast<UINT>(selected + 1), FALSE);
        CheckMenuItem(menu, static_cast<UINT>(selected + 1), MF_BYCOMMAND | MF_CHECKED);
    }
    RECT rect{};
    GetWindowRect(combo, &rect);
    const int command = static_cast<int>(TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
        rect.left, rect.bottom, GetParent(combo), nullptr));
    if (command >= 1 && command <= count && command - 1 != selected) {
        SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(command - 1), 0);
        InvalidateRect(combo, nullptr, FALSE);
        HWND parent = GetParent(combo);
        if (parent != nullptr) {
            SendMessageW(parent, WM_COMMAND,
                         MAKEWPARAM(GetDlgCtrlID(combo), CBN_SELCHANGE),
                         reinterpret_cast<LPARAM>(combo));
        }
    }
    DestroyMenu(menu);
}

void OpenComboDropdown(HWND combo) {
    if (combo == nullptr || !IsWindowEnabled(combo)) return;
    const int count = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
    if (count <= 0) return;
    const DWORD combo_type = static_cast<DWORD>(GetWindowLongPtrW(combo, GWL_STYLE)) & 0x3u;
    // 超过 16 项的大列表（如 150+ 项掉落物、35 项道具池、章节/房型列表）或可编辑下拉框
    // 直接打开已暗色化的原生可滚轮列表，零卡顿且支持鼠标滚轮快速浏览
    if (combo_type != CBS_DROPDOWNLIST || count > 16) {
        const UINT dpi = GetDpiForWindow(combo);
        const int resolved_dpi = static_cast<int>(dpi == 0 ? 96 : dpi);
        RECT bounds{};
        GetWindowRect(combo, &bounds);
        const int min_drop_w = std::max(
            static_cast<int>(bounds.right - bounds.left), MulDiv(220, resolved_dpi, 96));
        if (SendMessageW(combo, CB_GETDROPPEDWIDTH, 0, 0) < min_drop_w) {
            SendMessageW(combo, CB_SETDROPPEDWIDTH, static_cast<WPARAM>(min_drop_w), 0);
        }
        SendMessageW(combo, CB_SETMINVISIBLE, 14, 0);
        const BOOL dropped = SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
        SendMessageW(combo, CB_SHOWDROPDOWN, dropped ? FALSE : TRUE, 0);
        InvalidateRect(combo, nullptr, FALSE);
        return;
    }
    ShowFilterPopupMenu(combo);
    InvalidateRect(combo, nullptr, FALSE);
}

std::wstring ReadComboDisplayText(HWND combo) {
    const LRESULT selected = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (selected != CB_ERR) {
        const LRESULT len = SendMessageW(combo, CB_GETLBTEXTLEN,
                                         static_cast<WPARAM>(selected), 0);
        if (len != CB_ERR && len >= 0) {
            std::wstring text(static_cast<std::size_t>(len) + 1, L'\0');
            if (SendMessageW(combo, CB_GETLBTEXT, static_cast<WPARAM>(selected),
                             reinterpret_cast<LPARAM>(text.data())) != CB_ERR) {
                text.resize(std::wcslen(text.c_str()));
                return text;
            }
        }
    }
    const int win_len = GetWindowTextLengthW(combo);
    if (win_len <= 0) return {};
    std::wstring fallback(static_cast<std::size_t>(win_len) + 1, L'\0');
    GetWindowTextW(combo, fallback.data(), win_len + 1);
    fallback.resize(std::wcslen(fallback.c_str()));
    return fallback;
}

void PaintDarkComboToDc(HWND window, HDC target_dc) {
    if (!target_dc) return;
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    COMBOBOXINFO cb_info{sizeof(cb_info)};
    const bool has_info = GetComboBoxInfo(window, &cb_info) != FALSE;
    const DWORD combo_type = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE)) & 0x3u;
    const bool editable = combo_type == CBS_DROPDOWN && has_info && cb_info.hwndItem != nullptr;
    const bool disabled = !IsWindowEnabled(window);
    const HWND focus_hwnd = GetFocus();
    const bool focused = focus_hwnd == window || (editable && focus_hwnd == cb_info.hwndItem) ||
        SendMessageW(window, CB_GETDROPPEDSTATE, 0, 0) != FALSE;
    const bool hot = !disabled && GetPropW(window, kComboHotProperty) != nullptr;

    const COLORREF fill = disabled ? RGB(31, 26, 24)
        : hot ? RGB(36, 29, 27) : ui::controls::field;
    const COLORREF outline = disabled ? RGB(58, 45, 39)
        : focused ? ui::controls::focus
        : hot ? RGB(96, 74, 63) : ui::controls::hairline;
    const COLORREF text_color = disabled ? ui::controls::muted : ui::controls::ink;
    const COLORREF chevron_color = disabled ? RGB(116, 98, 84)
        : (hot || focused) ? ui::controls::ink : ui::controls::muted;

    ui::paint::Buffer buffer(target_dc, width, height);
    const HDC dc = buffer.Get() ? buffer.Get() : target_dc;

    SetDCBrushColor(dc, fill);
    FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, outline);
    FrameRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    const UINT dpi = GetDpiForWindow(window);
    const auto scale = [dpi](int v) {
        return MulDiv(v, static_cast<int>(dpi == 0 ? 96 : dpi), 96);
    };
    const int arrow_zone = scale(18);

    if (editable) {
        const int sep_x = std::max(1, width - arrow_zone);
        const HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
        SetDCPenColor(dc, ui::controls::hairline);
        MoveToEx(dc, sep_x, 2, nullptr);
        LineTo(dc, sep_x, height - 2);
        SelectObject(dc, old_pen);
    } else {
        const auto font = reinterpret_cast<HFONT>(SendMessageW(window, WM_GETFONT, 0, 0));
        const HGDIOBJ old_font = SelectObject(
            dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, text_color);
        RECT text_rect{
            client.left + scale(6),
            client.top + 1,
            std::max(client.left + scale(8), client.right - arrow_zone),
            client.bottom - 1,
        };
        const std::wstring label = ReadComboDisplayText(window);
        DrawTextW(dc, label.c_str(), -1, &text_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old_font);
    }

    // 绘制右侧下拉箭头 ▾
    const int cx = width - arrow_zone / 2 - 1;
    const int cy = height / 2;
    const int half = std::max(3, scale(3));
    HPEN chevron_pen = CreatePen(PS_SOLID, std::max(1, scale(1)), chevron_color);
    const HGDIOBJ old_pen = SelectObject(dc, chevron_pen);
    MoveToEx(dc, cx - half, cy - half / 2, nullptr);
    LineTo(dc, cx, cy + (half + 1) / 2);
    LineTo(dc, cx + half + 1, cy - half / 2 - 1);
    SelectObject(dc, old_pen);
    DeleteObject(chevron_pen);

    if (dc != target_dc) {
        if (editable && IsWindowVisible(cb_info.hwndItem)) {
            RECT edit_rc{};
            if (GetWindowRect(cb_info.hwndItem, &edit_rc)) {
                MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&edit_rc), 2);
                ExcludeClipRect(target_dc, edit_rc.left, edit_rc.top,
                                edit_rc.right, edit_rc.bottom);
            }
        }
        BitBlt(target_dc, 0, 0, width, height, dc, 0, 0, SRCCOPY);
    }
}

void PaintDarkCombo(HWND window) {
    PAINTSTRUCT paint{};
    const HDC target_dc = BeginPaint(window, &paint);
    if (!target_dc) return;
    PaintDarkComboToDc(window, target_dc);
    EndPaint(window, &paint);
}

LRESULT CALLBACK SearchFilterComboSubclassProc(HWND window, UINT message,
                                               WPARAM w_param, LPARAM l_param,
                                               UINT_PTR subclass_id,
                                               DWORD_PTR ref_data) {
    (void)ref_data;
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCPAINT:
        return 0;
    case WM_PAINT:
        PaintDarkCombo(window);
        return 0;
    case WM_PRINT:
    case WM_PRINTCLIENT:
        if (w_param != 0) PaintDarkComboToDc(window, reinterpret_cast<HDC>(w_param));
        return 0;
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
        const HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, ui::controls::ink);
        SetBkColor(dc, ui::controls::field);
        return reinterpret_cast<LRESULT>(DarkComboFieldBrush());
    }
    case WM_MOUSEMOVE:
        if (!GetPropW(window, kComboHotProperty) && IsWindowEnabled(window)) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            if (TrackMouseEvent(&tracking)) {
                SetPropW(window, kComboHotProperty, reinterpret_cast<HANDLE>(1));
                InvalidateRect(window, nullptr, FALSE);
            }
        }
        break;
    case WM_MOUSELEAVE:
    case WM_CANCELMODE:
        if (RemovePropW(window, kComboHotProperty)) {
            InvalidateRect(window, nullptr, FALSE);
        }
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        SetFocus(window);
        OpenComboDropdown(window);
        return 0;
    case WM_LBUTTONUP:
        if ((GetWindowLongPtrW(window, GWL_STYLE) & 0x3u) == CBS_DROPDOWNLIST) return 0;
        break;
    case WM_KEYDOWN:
        if ((GetWindowLongPtrW(window, GWL_STYLE) & 0x3u) == CBS_DROPDOWNLIST &&
            (w_param == VK_DOWN || w_param == VK_RETURN || w_param == VK_SPACE || w_param == VK_F4)) {
            OpenComboDropdown(window);
            return 0;
        }
        if (w_param == VK_F4) {
            OpenComboDropdown(window);
            return 0;
        }
        break;
    case WM_SYSKEYDOWN:
        if (w_param == VK_DOWN) {
            OpenComboDropdown(window);
            return 0;
        }
        break;
    case WM_NCDESTROY:
        RemovePropW(window, kComboHotProperty);
        RemoveWindowSubclass(window, SearchFilterComboSubclassProc, subclass_id);
        return DefSubclassProc(window, message, w_param, l_param);
    default:
        break;
    }
    const LRESULT result = DefSubclassProc(window, message, w_param, l_param);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_ENABLE ||
        message == CB_SETCURSEL || message == WM_SETTEXT || message == WM_COMMAND) {
        if (message == WM_ENABLE && !w_param) {
            RemovePropW(window, kComboHotProperty);
        }
        InvalidateRect(window, nullptr, FALSE);
    }
    return result;
}

LRESULT CALLBACK FilterResetButtonSubclassProc(HWND window, UINT message,
                                               WPARAM w_param, LPARAM l_param,
                                               UINT_PTR subclass_id,
                                               DWORD_PTR ref_data) {
    (void)ref_data;
    // Let BUTTON own capture, drag-out cancellation and Space activation.
    // The host is not a dialog, so explicitly provide Enter activation once.
    if (message == WM_KEYDOWN && w_param == VK_RETURN) {
        if ((l_param & (static_cast<LPARAM>(1) << 30)) == 0 &&
            IsWindowEnabled(window)) SendMessageW(window, BM_CLICK, 0, 0);
        return 0;
    }
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, FilterResetButtonSubclassProc, subclass_id);
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

} // namespace

HMENU CreateDarkActionMenu(std::span<const PopupAction> actions) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return nullptr;
    for (const auto& action : actions) {
        MENUITEMINFOW item{sizeof(item)};
        item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_DATA | MIIM_STATE | MIIM_STRING;
        item.fType = MFT_OWNERDRAW;
        item.wID = action.command;
        item.dwItemData = reinterpret_cast<ULONG_PTR>(action.label);
        item.dwTypeData = const_cast<wchar_t*>(action.label);
        item.fState = (action.enabled ? MFS_ENABLED : MFS_DISABLED) |
                      (action.checked ? MFS_CHECKED : MFS_UNCHECKED);
        if (!InsertMenuItemW(menu, static_cast<UINT>(GetMenuItemCount(menu)), TRUE, &item)) {
            DestroyMenu(menu);
            return nullptr;
        }
    }
    MENUINFO info{sizeof(info)};
    info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    info.hbrBack = DarkPopupBrush();
    SetMenuInfo(menu, &info);
    return menu;
}

std::array<PopupAction, 4> DetailPopupActions(const AppState& app) {
    return {{{id_detail_back, L"返回上一条", IsWindowEnabled(app.detail_back) != FALSE},
             {id_detail_clear, L"清除正文搜索", IsWindowEnabled(app.detail_clear) != FALSE},
             {id_source_copy, L"复制来源地址", IsWindowEnabled(app.source_copy) != FALSE},
             {id_detail_compact_toggle, L"紧凑资料头", true, app.detail_header_compact}}};
}

void ShowDetailActions(AppState& app) {
    if (!IsWindow(app.window) || !IsWindowVisible(app.detail_more) ||
        !IsWindowEnabled(app.detail_more)) return;
    const auto page = app.active_page;
    const auto actions = DetailPopupActions(app);
    const ScopedPopupStyle style(app.detail_more);
    struct MenuResources {
        HMENU menu = nullptr;
        ~MenuResources() { if (menu) DestroyMenu(menu); }
    } resources{CreateDarkActionMenu(actions)};
    if (!resources.menu) return;
    RECT rect{};
    if (!GetWindowRect(app.detail_more, &rect)) return;
    const UINT command = TrackPopupMenuEx(resources.menu,
        TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN,
        rect.right, rect.bottom, app.window, nullptr);
    // A menu has a nested message loop. Recheck availability and the page
    // before delegating to the incumbent action handler, never a new path.
    if (!command || !IsWindow(app.window) || app.active_page != page ||
        !IsWindowVisible(app.detail_more)) return;
    for (const auto& action : DetailPopupActions(app)) {
        if (action.command == command && action.enabled) {
            SendMessageW(app.window, WM_COMMAND, MAKEWPARAM(command, BN_CLICKED),
                reinterpret_cast<LPARAM>(GetDlgItem(app.window, static_cast<int>(command))));
            break;
        }
    }
}

void InstallDarkPopupCombo(HWND combo, UINT_PTR subclass_id) {
    if (combo == nullptr) return;
    const LONG_PTR style = GetWindowLongPtrW(combo, GWL_STYLE);
    const LONG_PTR ex_style = GetWindowLongPtrW(combo, GWL_EXSTYLE);
    bool frame_changed = false;
    if ((style & WS_BORDER) != 0) {
        SetWindowLongPtrW(combo, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_BORDER));
        frame_changed = true;
    }
    if ((ex_style & WS_EX_CLIENTEDGE) != 0) {
        SetWindowLongPtrW(combo, GWL_EXSTYLE, ex_style & ~static_cast<LONG_PTR>(WS_EX_CLIENTEDGE));
        frame_changed = true;
    }
    if (frame_changed) {
        SetWindowPos(combo, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ui::dark::AllowDarkWindow(combo);
    COMBOBOXINFO cb_info{sizeof(cb_info)};
    if (GetComboBoxInfo(combo, &cb_info)) {
        if (cb_info.hwndList != nullptr) {
            ui::dark::AllowDarkWindow(cb_info.hwndList);
            ui::controls::InstallControlFeedback(cb_info.hwndList, false);
        }
        if (cb_info.hwndItem != nullptr && cb_info.hwndItem != combo) {
            const LONG_PTR edit_style = GetWindowLongPtrW(cb_info.hwndItem, GWL_STYLE);
            const LONG_PTR edit_ex = GetWindowLongPtrW(cb_info.hwndItem, GWL_EXSTYLE);
            if ((edit_style & WS_BORDER) != 0 || (edit_ex & WS_EX_CLIENTEDGE) != 0) {
                SetWindowLongPtrW(cb_info.hwndItem, GWL_STYLE,
                                  edit_style & ~static_cast<LONG_PTR>(WS_BORDER));
                SetWindowLongPtrW(cb_info.hwndItem, GWL_EXSTYLE,
                                  edit_ex & ~static_cast<LONG_PTR>(WS_EX_CLIENTEDGE));
                SetWindowPos(cb_info.hwndItem, nullptr, 0, 0, 0, 0,
                             SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                                 SWP_NOZORDER | SWP_NOACTIVATE);
            }
            ui::dark::AllowDarkWindow(cb_info.hwndItem);
        }
    }
    SetWindowSubclass(combo, SearchFilterComboSubclassProc, subclass_id, 0);
}

void FillAbilityMatchCombo(HWND combo, bool match_all, UINT dpi, HFONT font) {
    if (combo == nullptr) return;
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const wchar_t* label : {L"全部满足（AND）", L"任一满足（OR）"})
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(combo, CB_SETCURSEL, match_all ? 0 : 1, 0);
    SendMessageW(combo, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), MulDiv(26, dpi, 96));
    InstallDarkPopupCombo(combo, 41);
}

void MeasureDarkPopupMenuItem(MEASUREITEMSTRUCT& item) {
    const PopupStyle style = CurrentPopupStyle();
    if (item.itemData == 0) {
        item.itemHeight = style.Scale(28);
        item.itemWidth = style.Scale(160);
        return;
    }
    const auto* text = reinterpret_cast<const wchar_t*>(item.itemData);
    const HDC dc = CachedMeasureDc();
    SIZE size{};
    if (dc != nullptr) {
        const HGDIOBJ previous = SelectObject(dc,
            style.font != nullptr ? style.font : GetStockObject(DEFAULT_GUI_FONT));
        GetTextExtentPoint32W(dc, text, static_cast<int>(std::wcslen(text)), &size);
        SelectObject(dc, previous);
    }
    item.itemHeight = static_cast<UINT>(std::max(style.Scale(28), static_cast<int>(size.cy) + style.Scale(10)));
    item.itemWidth = static_cast<UINT>(std::max(style.Scale(160), static_cast<int>(size.cx) + style.Scale(44)));
}

void DrawDarkPopupMenuItem(const DRAWITEMSTRUCT& item) {
    const PopupStyle style = CurrentPopupStyle();
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const COLORREF prev_brush = SetDCBrushColor(item.hDC, selected ? kPopupSelected : kPopupBackground);
    FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(item.hDC, prev_brush);
    if (selected) {
        const HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(DC_PEN));
        const COLORREF prev_pen = SetDCPenColor(item.hDC, kPopupBorder);
        MoveToEx(item.hDC, item.rcItem.left, item.rcItem.bottom - 1, nullptr);
        LineTo(item.hDC, item.rcItem.right, item.rcItem.bottom - 1);
        SetDCPenColor(item.hDC, prev_pen);
        SelectObject(item.hDC, old_pen);
    }
    const auto* text = reinterpret_cast<const wchar_t*>(item.itemData);
    if (text == nullptr) return;
    const HGDIOBJ old_font = SelectObject(item.hDC,
        style.font != nullptr ? style.font : GetStockObject(DEFAULT_GUI_FONT));
    RECT text_rect = item.rcItem;
    text_rect.left += style.Scale(28);
    text_rect.right -= style.Scale(10);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, disabled ? kPopupMuted : kPopupText);
    DrawTextW(item.hDC, text, -1, &text_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if ((item.itemState & ODS_CHECKED) != 0) {
        const int x = item.rcItem.left + style.Scale(9);
        const int y = (item.rcItem.top + item.rcItem.bottom) / 2;
        HPEN check = CreatePen(PS_SOLID, std::max(1, style.Scale(2)), kPopupText);
        const HGDIOBJ old = SelectObject(item.hDC, check);
        MoveToEx(item.hDC, x, y, nullptr);
        LineTo(item.hDC, x + style.Scale(4), y + style.Scale(4));
        LineTo(item.hDC, x + style.Scale(10), y - style.Scale(4));
        SelectObject(item.hDC, old);
        DeleteObject(check);
    }
    SelectObject(item.hDC, old_font);
}

search::FilterOptions ReadFilterOptions(const AppState& app) {
    search::FilterOptions options{};
    options.quality_filter = ComboSelection(app.search_filters[0]);
    const int type_filter = ComboSelection(app.search_filters[1]);
    constexpr std::array<const wchar_t*, 3> wanted_types{
        L"passive", L"active", L"familiar"};
    if (type_filter > 0 && type_filter <= static_cast<int>(wanted_types.size())) {
        options.type_value = wanted_types[static_cast<std::size_t>(type_filter - 1)];
    }
    const int tag_filter = ComboSelection(app.search_filters[2]);
    if (tag_filter > 0 && tag_filter < static_cast<int>(kTagFilterOptions.size())) {
        options.tag_token = kTagFilterOptions[static_cast<std::size_t>(tag_filter)].token;
    }
    const int dlc_filter = ComboSelection(app.search_filters[3]);
    if (dlc_filter > 0 && dlc_filter <= static_cast<int>(kDlcValues.size())) {
        options.dlc_value = kDlcValues[static_cast<std::size_t>(dlc_filter - 1)];
    }
    const int pool_filter = ComboSelection(app.search_filters[6]);
    if (pool_filter > 0 && pool_filter < static_cast<int>(kPoolFilterOptions.size())) {
        options.pool_value = kPoolFilterOptions[static_cast<std::size_t>(pool_filter)].key;
    }
    options.owned_filter = ComboSelection(app.search_filters[4]);
    options.recommendation_filter = ComboSelection(app.search_filters[5]);
    return options;
}

int ReadSortMode(const AppState& app) {
    return ComboSelection(app.search_sort);
}

int SelectedItemId(const AppState& app,
                   const std::vector<int>& search_result_ids,
                   HWND list) {
    if (list == nullptr) return 0;
    const LRESULT selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) return 0;
    if (list == app.search_results) {
        const std::size_t index = static_cast<std::size_t>(selected);
        return index < search_result_ids.size() ? search_result_ids[index] : 0;
    }
    const LRESULT data = SendMessageW(
        list, LB_GETITEMDATA, static_cast<WPARAM>(selected), 0);
    return data == LB_ERR ? 0 : static_cast<int>(data);
}

void CreateSearchFilterControls(AppState& app, HWND window, UINT dpi,
                                HFONT body_font, HFONT small_font) {
    for (std::size_t index = 0; index < app.search_filters.size(); ++index) {
        const int control_id = kFilterControlIds[index];
        app.search_filters[index] = CreateWindowExW(
            0, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(control_id)),
            nullptr, nullptr);
        SendMessageW(app.search_filters[index], WM_SETFONT,
                     reinterpret_cast<WPARAM>(body_font), TRUE);
        switch (index) {
        case 0: FillCombo(app.search_filters[index], kQualityFilterLabels); break;
        case 1: FillCombo(app.search_filters[index], kTypeFilterLabels); break;
        case 2:
            for (const auto& option : kTagFilterOptions) {
                SendMessageW(app.search_filters[index], CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(option.label));
            }
            SendMessageW(app.search_filters[index], CB_SETCURSEL, 0, 0);
            break;
        case 3: FillCombo(app.search_filters[index], kDlcFilterLabels); break;
        case 4: FillCombo(app.search_filters[index], kOwnedFilterLabels); break;
        case 5: FillCombo(app.search_filters[index], kRecommendationFilterLabels); break;
        case 6:
            for (const auto& option : kPoolFilterOptions) {
                SendMessageW(app.search_filters[index], CB_ADDSTRING, 0,
                             reinterpret_cast<LPARAM>(option.label));
            }
            SendMessageW(app.search_filters[index], CB_SETCURSEL, 0, 0);
            break;
        default: break;
        }
        SendMessageW(app.search_filters[index], CB_SETMINVISIBLE, 8, 0);
        const int item_height = MulDiv(24, static_cast<int>(dpi), 96);
        SendMessageW(app.search_filters[index], CB_SETITEMHEIGHT,
                     static_cast<WPARAM>(-1), static_cast<LPARAM>(item_height));
        SendMessageW(app.search_filters[index], CB_SETITEMHEIGHT, 0,
                     static_cast<LPARAM>(item_height));
        SendMessageW(app.search_filters[index], CB_SETDROPPEDWIDTH,
                     static_cast<WPARAM>(MulDiv(index == 6 ? 200 : 132, static_cast<int>(dpi), 96)), 0);
        InstallDarkPopupCombo(app.search_filters[index], static_cast<UINT_PTR>(index + 1));
        SendMessageW(app.search_filters[index], CB_SETEXTENDEDUI, FALSE, 0);
        SendMessageW(app.search_filters[index], WM_SETFONT,
                     reinterpret_cast<WPARAM>(small_font), TRUE);
    }

    app.search_filter_reset = CreateWindowExW(
        0, L"BUTTON", L"清除筛选",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_filter_reset),
        nullptr, nullptr);
    SetWindowSubclass(app.search_filter_reset, FilterResetButtonSubclassProc, 1, 0);
    app.search_filter_status = CreateWindowExW(
        0, L"STATIC", L"当前筛选 0 / 0",
        WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_filter_status),
        nullptr, nullptr);
    app.search_sort = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search_sort),
        nullptr, nullptr);
    FillCombo(app.search_sort, kSortLabels);
    SendMessageW(app.search_sort, CB_SETMINVISIBLE, 8, 0);
    const int sort_item_height = MulDiv(24, static_cast<int>(dpi), 96);
    SendMessageW(app.search_sort, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1),
                 static_cast<LPARAM>(sort_item_height));
    SendMessageW(app.search_sort, CB_SETITEMHEIGHT, 0,
                 static_cast<LPARAM>(sort_item_height));
    SendMessageW(app.search_sort, CB_SETDROPPEDWIDTH,
                 static_cast<WPARAM>(MulDiv(132, static_cast<int>(dpi), 96)), 0);
    InstallDarkPopupCombo(app.search_sort, 8);
    SendMessageW(app.search_sort, CB_SETEXTENDEDUI, FALSE, 0);

    SendMessageW(app.search_filter_reset, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SendMessageW(app.search_filter_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SendMessageW(app.search_sort, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SendMessageW(app.room_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SendMessageW(app.room_capability, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SendMessageW(app.source_copy, WM_SETFONT,
                 reinterpret_cast<WPARAM>(small_font), TRUE);
    SetWindowTheme(app.search_filter_reset, L"DarkMode_Explorer", nullptr);
}

namespace {

int HitTestItemHeaderAction(HWND header, LPARAM l_param) noexcept {
    RECT client{};
    if (!GetClientRect(header, &client)) return 0;
    const UINT dpi = GetDpiForWindow(header);
    const auto rects = ui::ComputeDetailHeaderActionRects(client, dpi ? dpi : 96);
    if (!rects.visible) return 0;
    const POINT pt{GET_X_LPARAM(l_param), GET_Y_LPARAM(l_param)};
    if (PtInRect(&rects.give, pt)) return 1;
    if (PtInRect(&rects.basket, pt)) return 2;
    if (PtInRect(&rects.favorite, pt)) return 3;
    return 0;
}

LRESULT CALLBACK ItemHeaderActionsSubclassProc(HWND window, UINT message,
                                               WPARAM w_param, LPARAM l_param,
                                               UINT_PTR subclass_id,
                                               DWORD_PTR ref_data) {
    auto* app = reinterpret_cast<AppState*>(ref_data);
    if (!app) return DefSubclassProc(window, message, w_param, l_param);
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_SETCURSOR:
        if (app->detail_has_selection && app->detail_header_hover_action != 0) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        const int hit = app->detail_has_selection ? HitTestItemHeaderAction(window, l_param) : 0;
        if (hit != 0 && app->detail_header_hover_action == 0) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, window, 0};
            TrackMouseEvent(&tme);
        }
        if (app->detail_header_hover_action != hit) {
            app->detail_header_hover_action = hit;
            InvalidateRect(window, nullptr, FALSE);
        }
        break;
    }
    case WM_MOUSELEAVE:
    case WM_CANCELMODE:
        if (app->detail_header_hover_action != 0 || app->detail_header_press_action != 0) {
            app->detail_header_hover_action = 0;
            app->detail_header_press_action = 0;
            InvalidateRect(window, nullptr, FALSE);
        }
        break;
    case WM_LBUTTONDOWN: {
        const int hit = app->detail_has_selection ? HitTestItemHeaderAction(window, l_param) : 0;
        if (hit != 0) {
            SetCapture(window);
            app->detail_header_press_action = hit;
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        break;
    }
    case WM_LBUTTONUP: {
        const int pressed = app->detail_header_press_action;
        if (GetCapture() == window) ReleaseCapture();
        if (pressed != 0) {
            app->detail_header_press_action = 0;
            const int hit = app->detail_has_selection ? HitTestItemHeaderAction(window, l_param) : 0;
            app->detail_header_hover_action = hit;
            InvalidateRect(window, nullptr, FALSE);
            if (hit == pressed) {
                const UINT cmd = hit == 1 ? id_detail_header_give
                    : hit == 2 ? id_detail_header_basket : id_detail_header_fav;
                if (const HWND parent = GetParent(window)) {
                    SendMessageW(parent, WM_COMMAND, MAKEWPARAM(cmd, BN_CLICKED),
                                 reinterpret_cast<LPARAM>(window));
                }
            }
            return 0;
        }
        break;
    }
    case WM_NCDESTROY:
        app->detail_header_hover_action = 0;
        app->detail_header_press_action = 0;
        RemoveWindowSubclass(window, ItemHeaderActionsSubclassProc, subclass_id);
        break;
    default:
        break;
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

} // namespace

void InstallItemHeaderActions(HWND header, AppState* app) {
    if (!header || !app) return;
    SetWindowSubclass(header, ItemHeaderActionsSubclassProc, 91,
                      reinterpret_cast<DWORD_PTR>(app));
}

} // namespace isaac_lens::controller::item_library_controls
