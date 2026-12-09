#include "room_entity_inspector.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <utility>

#include <Uxtheme.h>
#include <Dwmapi.h>

#include "encyclopedia_controller.h"
#include "item_library_controller.h"
#include "item_library_controls.h"
#include "pickup_catalog.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"

namespace isaac_lens::controller::room_entity_inspector {
namespace {

constexpr wchar_t kWindowClass[] = L"IsaacLens.RoomEntityInspector";
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kSurface = RGB(55, 41, 35);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);

HBRUSH Brush(COLORREF color) {
    static HBRUSH background = CreateSolidBrush(kBackground);
    static HBRUSH field = CreateSolidBrush(kField);
    static HBRUSH surface = CreateSolidBrush(kSurface);
    if (color == kField) return field;
    if (color == kSurface) return surface;
    return background;
}

std::wstring EntityNumber(const isaac_lens::RoomEntityStack& entity) {
    return std::to_wstring(entity.type) + L"." +
        std::to_wstring(entity.variant) + L"." +
        std::to_wstring(entity.subtype);
}

std::wstring GenericName(const isaac_lens::RoomEntityStack& entity) {
    switch (entity.type) {
    case 1: return L"玩家实体";
    case 2: return L"眼泪";
    case 3: return L"跟班";
    case 4: return L"炸弹实体";
    case 5: return L"未收录掉落物";
    case 6: return L"机器或乞丐";
    case 7: return L"激光";
    case 8: return L"妈刀";
    case 9: return L"敌方弹幕";
    case 965:
        if (entity.variant == 1) return entity.subtype == 1 ? L"警车（Crime Mode）" : L"汽车（Crime Mode）";
        if (entity.variant == 10) return L"任务矿车";
        return L"矿车";
    case 1000:
        if (entity.variant == 205) return L"手持枪械特效（Crime Mode）";
        return L"视觉或临时效果";
    default:
        return entity.type >= 10 && entity.type < 1000
            ? L"未收录怪物实体" : L"其他房间实体";
    }
}

std::wstring BuildSignature(const InventorySnapshot& snapshot) {
    std::wstring result = snapshot.active ? L"1|" : L"0|";
    result += std::to_wstring(snapshot.context_flags) + L"|" +
        std::to_wstring(snapshot.total_room_entity_types) + L"|" +
        std::to_wstring(snapshot.total_room_entities);
    for (const auto& entity : snapshot.room_entities) {
        result += L"|" + EntityNumber(entity) + L"x" +
            std::to_wstring(entity.count);
    }
    return result;
}

std::array<std::int32_t, 3> RowKey(const Row& row) noexcept {
    return {row.entity.type, row.entity.variant, row.entity.subtype};
}

} // namespace

Category Classify(std::int32_t type) noexcept {
    if (type == 5) return Category::pickups;
    if (type >= 10 && type < 1000) return Category::enemies;
    return Category::effects_other;
}

const wchar_t* CategoryLabel(Category category) noexcept {
    switch (category) {
    case Category::all: return L"全部实体";
    case Category::enemies: return L"怪物";
    case Category::pickups: return L"掉落物";
    case Category::effects_other: return L"效果与其他";
    default: return L"全部实体";
    }
}

std::vector<Row> BuildRows(const InventorySnapshot& snapshot,
                           const ItemLibraryController& items,
                           const EncyclopediaController& encyclopedia,
                           const pickups::Catalog& pickup_catalog,
                           const trinkets::Catalog& trinket_catalog) {
    std::vector<Row> rows;
    rows.reserve(snapshot.room_entities.size());
    const auto& enemies = encyclopedia.Enemies();
    const auto& pockets = encyclopedia.Pockets();
    for (const auto& entity : snapshot.room_entities) {
        Row row;
        row.entity = entity;
        row.category = Classify(entity.type);
        row.name = GenericName(entity);
        row.source = L"实时房间快照";
        row.safety = L"只读安全 · 未匹配离线资料";

        if (entity.type == 5 && entity.variant == 100 && entity.subtype > 0) {
            row.name = items.DisplayName(entity.subtype);
            row.source = L"道具仓库 · 收藏品资料";
            row.safety = L"只读安全 · 资料已匹配";
            row.reference.kind = ReferenceKind::collectible;
            row.reference.id = entity.subtype;
        } else if (entity.type == 5) {
            if (const pickups::Entry* pickup =
                    pickup_catalog.Find(entity.variant, entity.subtype)) {
                row.name = pickup->name;
                row.source = L"基础掉落目录 · 中文映射";
                row.safety = L"只读安全 · 资料已匹配";
                row.reference.kind = ReferenceKind::pickup_catalog;
                row.reference.variant = entity.variant;
                row.reference.subtype = entity.subtype;
            }
            if (entity.variant == 350) {
                const auto reference = TrinketReference(trinket_catalog, entity.subtype);
                if (reference.kind == ReferenceKind::trinket) {
                    const auto* trinket = trinket_catalog.Find(entity.subtype & kTrinketIdMask);
                    row.name = (entity.subtype & kTrinketGoldenFlag ? L"金色 · " : L"") + trinket->name;
                    row.source = L"饰品仓库 · 完整离线资料";
                    row.safety = L"只读安全 · 资料已匹配";
                    row.reference = reference;
                }
            }
            if (entity.variant == 300 && entity.subtype > 0) {
                const auto pocket = std::find_if(pockets.begin(), pockets.end(),
                    [&entity](const PocketEntry& entry) {
                        return entry.kind != PocketKind::pill && entry.id == entity.subtype;
                    });
                if (pocket != pockets.end()) {
                    row.name = pocket->name;
                    row.source = L"口袋图鉴 · 卡牌 / 符文 / 魂石";
                    row.safety = L"只读安全 · 资料已匹配";
                    row.reference.kind = ReferenceKind::pocket;
                    row.reference.database_index = static_cast<std::size_t>(
                        std::distance(pockets.begin(), pocket));
                    row.reference.pocket_kind = pocket->kind;
                    row.reference.id = pocket->id;
                }
            }
        } else if (row.category == Category::enemies) {
            auto enemy = std::find_if(enemies.begin(), enemies.end(),
                [&entity](const EnemyEntry& entry) {
                    return entry.type == entity.type && entry.variant == entity.variant &&
                        entry.subtype == entity.subtype;
                });
            if (enemy == enemies.end()) {
                enemy = std::find_if(enemies.begin(), enemies.end(),
                    [&entity](const EnemyEntry& entry) {
                        return entry.type == entity.type && entry.variant == entity.variant;
                    });
            }
            if (enemy != enemies.end()) {
                row.name = enemy->name;
                row.source = enemy->boss ? L"怪物图鉴 · 头目资料" : L"怪物图鉴 · 中文资料";
                row.safety = L"只读安全 · 资料已匹配";
                row.reference.kind = ReferenceKind::enemy;
                row.reference.database_index = static_cast<std::size_t>(
                    std::distance(enemies.begin(), enemy));
            }
        }
        rows.push_back(std::move(row));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& left, const Row& right) {
        if (left.category != right.category) return left.category < right.category;
        if (left.entity.type != right.entity.type) return left.entity.type < right.entity.type;
        if (left.entity.variant != right.entity.variant)
            return left.entity.variant < right.entity.variant;
        return left.entity.subtype < right.entity.subtype;
    });
    return rows;
}

Dialog::~Dialog() noexcept {
    Close();
    if (body_font_ != nullptr) DeleteObject(body_font_);
    if (heading_font_ != nullptr) DeleteObject(heading_font_);
}

bool Dialog::Show(HWND owner, const InventorySnapshot& snapshot,
                  const ItemLibraryController& items,
                  const EncyclopediaController& encyclopedia,
                  const pickups::Catalog& pickup_catalog,
                  const trinkets::Catalog& trinket_catalog,
                  std::function<void()> request_refresh,
                  std::function<void(const Reference&)> open_reference) {
    if (owner == nullptr) return false;
    Update(snapshot, items, encyclopedia, pickup_catalog, trinket_catalog, true);
    request_refresh_ = std::move(request_refresh);
    open_reference_ = std::move(open_reference);
    if (window_ != nullptr) {
        ShowWindow(window_, SW_SHOWNORMAL);
        SetForegroundWindow(window_);
        return true;
    }
    dpi_ = GetDpiForWindow(owner);
    if (dpi_ == 0) dpi_ = 96;
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    if (!GetClassInfoExW(GetModuleHandleW(nullptr), kWindowClass, &window_class)) {
        window_class.lpfnWndProc = WindowProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = Brush(kBackground);
        window_class.lpszClassName = kWindowClass;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    }
    owner_ = owner;
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    const int width = std::min<int>(MulDiv(860, dpi_, 96), monitor.rcWork.right - monitor.rcWork.left);
    const int height = std::min<int>(MulDiv(650, dpi_, 96), monitor.rcWork.bottom - monitor.rcWork.top);
    const int x = std::clamp(static_cast<int>(owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2),
        static_cast<int>(monitor.rcWork.left), static_cast<int>(monitor.rcWork.right) - width);
    const int y = std::clamp(static_cast<int>(owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2),
        static_cast<int>(monitor.rcWork.top), static_cast<int>(monitor.rcWork.bottom) - height);
    window_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT, kWindowClass,
        L"当前房间实体检查器",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
        x, y, width, height, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (window_ == nullptr) {
        owner_ = nullptr;
        return false;
    }
    ui::dark::ShowWindowZeroFlash(window_, SW_SHOW);
    SetForegroundWindow(window_);
    return true;
}

void Dialog::Update(const InventorySnapshot& snapshot,
                    const ItemLibraryController& items,
                    const EncyclopediaController& encyclopedia,
                    const pickups::Catalog& pickup_catalog,
                    const trinkets::Catalog& trinket_catalog, bool force_catalog_refresh) {
    const std::wstring next_signature = BuildSignature(snapshot);
    if (next_signature == signature_ && !force_catalog_refresh &&
        (window_ == nullptr || list_valid_)) return;
    RememberPosition();
    signature_ = next_signature;
    available_ = snapshot.active &&
        (snapshot.context_flags & isaac_lens::game_context_room_entities) != 0;
    total_types_ = snapshot.total_room_entity_types;
    total_entities_ = snapshot.total_room_entities;
    truncated_ = snapshot.total_room_entity_types > snapshot.room_entities.size();
    rows_ = available_ ? BuildRows(snapshot, items, encyclopedia, pickup_catalog, trinket_catalog)
                       : std::vector<Row>{};
    list_valid_ = false;
    if (window_ != nullptr) RefreshList(true);
}

void Dialog::Reset() noexcept {
    signature_.clear();
    rows_.clear();
    visible_rows_.clear();
    selected_key_.reset();
    top_key_.reset();
    list_valid_ = false;
    total_types_ = 0;
    total_entities_ = 0;
    available_ = false;
    truncated_ = false;
    if (window_ != nullptr) RefreshList(false);
}

void Dialog::Close() noexcept {
    if (window_ != nullptr) CloseFromWindow();
}

bool Dialog::HandleDialogMessage(MSG& message) noexcept {
    if (window_ == nullptr || (message.hwnd != window_ && !IsChild(window_, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        CloseFromWindow();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const HWND focus = GetFocus();
        if (focus == filter_) return false;
        if (focus == refresh_ || focus == open_ || focus == close_) {
            if (IsWindowEnabled(focus)) SendMessageW(focus, BM_CLICK, 0, 0);
        } else OpenSelection();
        return true;
    }
    return IsDialogMessageW(window_, &message) != FALSE;
}

LRESULT CALLBACK Dialog::WindowProc(HWND window, UINT message,
                                    WPARAM w_param, LPARAM l_param) {
    auto* self = reinterpret_cast<Dialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        self = create == nullptr ? nullptr :
            reinterpret_cast<Dialog*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    return self == nullptr ? DefWindowProcW(window, message, w_param, l_param)
                           : self->HandleMessage(window, message, w_param, l_param);
}

LRESULT Dialog::HandleMessage(HWND window, UINT message,
                              WPARAM w_param, LPARAM l_param) {
    switch (message) {
    case WM_CREATE:
        CreateControls(window);
        {
            BOOL dark_title_bar = TRUE;
            DwmSetWindowAttribute(window, 20, &dark_title_bar,
                                  sizeof(dark_title_bar));
        }
        RefreshList(true);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(l_param);
        if (limits != nullptr) {
            MONITORINFO monitor{sizeof(monitor)};
            GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
            limits->ptMinTrackSize.x = std::min<LONG>(MulDiv(720, dpi_, 96), monitor.rcWork.right - monitor.rcWork.left);
            limits->ptMinTrackSize.y = std::min<LONG>(MulDiv(520, dpi_, 96), monitor.rcWork.bottom - monitor.rcWork.top);
        }
        return 0;
    }
    case WM_SIZE:
        Layout(LOWORD(l_param), HIWORD(l_param));
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(w_param);
        if (dpi_ == 0) dpi_ = 96;
        RecreateFonts();
        const auto* bounds = reinterpret_cast<const RECT*>(l_param);
        if (bounds != nullptr) SetWindowPos(window, nullptr, bounds->left, bounds->top,
            bounds->right - bounds->left, bounds->bottom - bounds->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
        RECT client{};
        GetClientRect(window, &client);
        Layout(client.right, client.bottom);
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w_param);
        const int notification = HIWORD(w_param);
        if (id == 1 && notification == CBN_SELCHANGE) {
            RememberPosition();
            const LRESULT selected = SendMessageW(filter_, CB_GETCURSEL, 0, 0);
            if (selected != CB_ERR)
                category_ = static_cast<Category>(SendMessageW(
                    filter_, CB_GETITEMDATA, static_cast<WPARAM>(selected), 0));
            RefreshList(false);
            return 0;
        }
        if (id == 2 && notification == BN_CLICKED) {
            if (request_refresh_) request_refresh_();
            return 0;
        }
        if (id == 3 && notification == LBN_SELCHANGE) {
            UpdateSelection();
            return 0;
        }
        if (id == 3 && notification == LBN_DBLCLK) {
            OpenSelection();
            return 0;
        }
        if (id == 4 && notification == BN_CLICKED) {
            OpenSelection();
            return 0;
        }
        if (id == 5 && notification == BN_CLICKED) {
            CloseFromWindow();
            return 0;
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
            ui::controls::DrawControlButton(*item, body_font_, item->CtlID == 4
                ? ui::controls::ButtonRole::primary : ui::controls::ButtonRole::neutral,
                false, dpi_);
            return TRUE;
        }
        break;
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(l_param);
        if (item != nullptr && item->CtlType == ODT_MENU) {
            item_library_controls::MeasureDarkPopupMenuItem(*item);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, reinterpret_cast<HWND>(l_param) == detail_ ? kText : kMuted);
        SetBkMode(dc, OPAQUE);
        SetBkColor(dc, kBackground);
        return reinterpret_cast<LRESULT>(Brush(kBackground));
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, kText);
        SetBkColor(dc, kField);
        return reinterpret_cast<LRESULT>(Brush(kField));
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, Brush(kBackground));
        EndPaint(window, &paint);
        return 1;
    }
    case WM_CLOSE:
        CloseFromWindow();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void Dialog::CreateControls(HWND window) {
    summary_ = CreateWindowExW(0, L"STATIC", L"等待房间快照",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0,
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    filter_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(1),
        GetModuleHandleW(nullptr), nullptr);
    for (Category category : {Category::all, Category::enemies,
                              Category::pickups, Category::effects_other}) {
        const LRESULT index = SendMessageW(filter_, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(CategoryLabel(category)));
        if (index != CB_ERR && index != CB_ERRSPACE)
            SendMessageW(filter_, CB_SETITEMDATA, static_cast<WPARAM>(index),
                         static_cast<LPARAM>(static_cast<std::uint8_t>(category)));
    }
    // The filter survives closing; its visible choice must agree with the
    // predicate used to build the list on the very first paint after reopen.
    SendMessageW(filter_, CB_SETCURSEL, static_cast<WPARAM>(category_), 0);
    item_library_controls::InstallDarkPopupCombo(filter_, 45);
    refresh_ = CreateWindowExW(0, L"BUTTON", L"刷新快照",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(2), GetModuleHandleW(nullptr), nullptr);
    header_ = CreateWindowExW(0, L"STATIC",
        L"中文名称 · 实体编号 · 数量 · 分类 · 资料状态",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0,
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    list_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY |
            LBS_NOINTEGRALHEIGHT | LBS_USETABSTOPS,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(3),
        GetModuleHandleW(nullptr), nullptr);
    detail_ = CreateWindowExW(0, L"STATIC", L"选择一行查看实体详情。",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0,
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    open_ = CreateWindowExW(0, L"BUTTON", L"定位到资料",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(4), GetModuleHandleW(nullptr), nullptr);
    close_ = CreateWindowExW(0, L"BUTTON", L"关闭",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(5), GetModuleHandleW(nullptr), nullptr);
    RecreateFonts();
    SetWindowTheme(list_, L"DarkMode_Explorer", nullptr);
    SetWindowTheme(filter_, L"DarkMode_Explorer", nullptr);
    ui::controls::InstallControlFeedbackTree(window);
}

void Dialog::RecreateFonts() {
    const HFONT old_body = body_font_, old_heading = heading_font_;
    const auto make = [&](int height, int weight) {
        return CreateFontW(-MulDiv(height, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    if (const HFONT next = make(16, FW_NORMAL)) body_font_ = next;
    if (const HFONT next = make(18, FW_SEMIBOLD)) heading_font_ = next;
    for (HWND control : {summary_, filter_, refresh_, header_, list_, detail_, open_, close_}) {
        if (control != nullptr) {
            SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(control == summary_ ? heading_font_ : body_font_), FALSE);
            InvalidateRect(control, nullptr, FALSE);
        }
    }
    if (old_body != nullptr && old_body != body_font_) DeleteObject(old_body);
    if (old_heading != nullptr && old_heading != heading_font_) DeleteObject(old_heading);
}

void Dialog::Layout(int width, int height) {
    const auto S = [&](int value) { return MulDiv(value, dpi_, 96); };
    const int margin = S(18), filter_width = S(180), button_width = S(116);
    const int content_width = std::max(S(100), width - margin * 2);
    ui::MoveWindowIfChanged(summary_, margin, S(16),
        std::max(S(100), content_width - filter_width - button_width - S(20)), S(28), TRUE);
    ui::MoveWindowIfChanged(filter_, width - margin - filter_width - button_width - S(10), S(14),
               filter_width, S(240), TRUE);
    ui::MoveWindowIfChanged(refresh_, width - margin - button_width, S(14), button_width, S(30), TRUE);
    ui::MoveWindowIfChanged(header_, margin + S(6), S(58), content_width - S(12), S(22), TRUE);
    const int buttons_y = std::max(S(300), height - S(58)), detail_y = buttons_y - S(82);
    ui::MoveWindowIfChanged(list_, margin, S(82), content_width,
               std::max(S(64), detail_y - S(92)), TRUE);
    ui::MoveWindowIfChanged(detail_, margin, detail_y, content_width, S(70), TRUE);
    ui::MoveWindowIfChanged(open_, margin, buttons_y, S(132), S(32), TRUE);
    ui::MoveWindowIfChanged(close_, width - margin - S(108), buttons_y, S(108), S(32), TRUE);
    const HDC dc = GetDC(list_);
    if (dc != nullptr) {
        const HGDIOBJ previous = SelectObject(dc,
            body_font_ != nullptr ? body_font_ : GetStockObject(DEFAULT_GUI_FONT));
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        SelectObject(dc, previous);
        ReleaseDC(list_, dc);
        const int unit = std::max(1L, metrics.tmAveCharWidth);
        const int tabs[] = {MulDiv(content_width * 42 / 100, 4, unit),
            MulDiv(content_width * 62 / 100, 4, unit), MulDiv(content_width * 71 / 100, 4, unit),
            MulDiv(content_width * 85 / 100, 4, unit)};
        SendMessageW(list_, LB_SETTABSTOPS, std::size(tabs), reinterpret_cast<LPARAM>(tabs));
    }
    InvalidateRect(GetParent(list_), nullptr, FALSE);
}

void Dialog::RememberPosition() noexcept {
    if (list_ == nullptr || !list_valid_) return;
    const std::size_t selected = SelectedRowIndex();
    if (selected < rows_.size()) selected_key_ = RowKey(rows_[selected]);
    const LRESULT top = SendMessageW(list_, LB_GETTOPINDEX, 0, 0);
    const LRESULT data = top >= 0 ? SendMessageW(list_, LB_GETITEMDATA, top, 0) : LB_ERR;
    if (data >= 0 && static_cast<std::size_t>(data) < rows_.size())
        top_key_ = RowKey(rows_[static_cast<std::size_t>(data)]);
}

void Dialog::RefreshList(bool preserve_position) {
    if (list_ == nullptr) return;
    const LRESULT previous_top = preserve_position
        ? SendMessageW(list_, LB_GETTOPINDEX, 0, 0) : 0;

    std::vector<std::size_t> next_visible;
    for (std::size_t index = 0; index < rows_.size(); ++index) {
        if (category_ == Category::all || rows_[index].category == category_)
            next_visible.push_back(index);
    }
    std::vector<ui::StableListRow> next_rows;
    next_rows.reserve(next_visible.size());
    int selection = -1;
    int top_row = -1;
    for (std::size_t visible = 0; visible < next_visible.size(); ++visible) {
        const Row& row = rows_[next_visible[visible]];
        const std::wstring line = row.name + L"\t" + EntityNumber(row.entity) +
            L"\t×" + std::to_wstring(row.entity.count) + L"\t" +
            CategoryLabel(row.category) + L"\t" +
            (row.reference.kind == ReferenceKind::none ? L"未收录" : L"已匹配");
        next_rows.push_back({line, static_cast<LPARAM>(next_visible[visible])});
        if (selected_key_ && RowKey(row) == *selected_key_) selection = static_cast<int>(visible);
        if (top_key_ && RowKey(row) == *top_key_) top_row = static_cast<int>(visible);
    }
    list_valid_ = ui::ApplyStableListRowsChecked(list_, next_rows) != ui::StableListUpdate::failed;
    if (!list_valid_) {
        ui::SetText(summary_, L"实体列表未更新，请点击“刷新快照”重试。");
        ui::SetText(detail_, L"暂不打开旧列表中的资料，避免与新快照对应错误。");
        ui::SetControlEnabled(open_, false);
        return;
    }
    visible_rows_ = std::move(next_visible);
    if (selection < 0 && !visible_rows_.empty()) selection = 0;
    if (selection >= 0) SendMessageW(list_, LB_SETCURSEL, selection, 0);
    if (top_row >= 0 && preserve_position) SendMessageW(list_, LB_SETTOPINDEX, top_row, 0);
    else if (previous_top != LB_ERR && previous_top >= 0)
        SendMessageW(list_, LB_SETTOPINDEX, previous_top, 0);

    std::wstring summary;
    if (!available_) {
        summary = L"房间实体快照不可用 · 请启动游戏并连接当前版本代理";
    } else {
        summary = L"当前房间共 " + std::to_wstring(total_entities_) + L" 个实体 · " +
            std::to_wstring(total_types_) + L" 种三元编号";
        if (truncated_) summary += L" · 列表已显示前 64 种";
    }
    ui::SetText(summary_, summary);
    UpdateSelection();
    RememberPosition();
}

std::size_t Dialog::SelectedRowIndex() const noexcept {
    if (list_ == nullptr || !list_valid_) return rows_.size();
    const LRESULT selected = SendMessageW(list_, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR) return rows_.size();
    const LRESULT data = SendMessageW(list_, LB_GETITEMDATA,
                                     static_cast<WPARAM>(selected), 0);
    return data == LB_ERR ? rows_.size() : static_cast<std::size_t>(data);
}

void Dialog::UpdateSelection() {
    const std::size_t index = SelectedRowIndex();
    if (index >= rows_.size()) {
        ui::SetText(detail_, available_
            ? L"当前筛选没有实体。可切换为“全部实体”，或点击“刷新快照”。"
            : L"检查器只读取游戏状态，不会修改或删除任何房间实体。连接代理后点击“刷新快照”。");
        ui::SetControlEnabled(open_, false);
        return;
    }
    const Row& row = rows_[index];
    const std::wstring text = row.name + L" · " + EntityNumber(row.entity) +
        L" · 数量 " + std::to_wstring(row.entity.count) + L"\r\n" +
        row.source + L" · " + row.safety + L"\r\n" +
        (row.reference.kind == ReferenceKind::none
            ? L"离线数据库没有对应条目；仍保留真实三元编号，便于后续核对。"
            : L"可双击此行或点击“定位到资料”打开对应中文图鉴。 ");
    ui::SetText(detail_, text);
    ui::SetControlEnabled(open_, row.reference.kind != ReferenceKind::none);
}

void Dialog::OpenSelection() {
    const std::size_t index = SelectedRowIndex();
    if (index >= rows_.size() || rows_[index].reference.kind == ReferenceKind::none ||
        !open_reference_) return;
    open_reference_(rows_[index].reference);
}

void Dialog::CloseFromWindow() noexcept {
    RememberPosition();
    HWND current = window_;
    window_ = nullptr;
    owner_ = nullptr;
    request_refresh_ = {};
    open_reference_ = {};
    summary_ = filter_ = refresh_ = header_ = list_ = detail_ = open_ = close_ = nullptr;
    list_valid_ = false;
    visible_rows_.clear();
    if (current != nullptr) DestroyWindow(current);
    if (body_font_ != nullptr) {
        DeleteObject(body_font_);
        body_font_ = nullptr;
    }
    if (heading_font_ != nullptr) {
        DeleteObject(heading_font_);
        heading_font_ = nullptr;
    }
}

} // namespace isaac_lens::controller::room_entity_inspector
