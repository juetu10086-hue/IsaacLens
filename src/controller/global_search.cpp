#include "global_search.h"

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <utility>

#include <Dwmapi.h>
#include <Uxtheme.h>

#if __has_include("isaacbox_search_keywords.h")
#include "isaacbox_search_keywords.h"
#else
// The optional upstream keyword dataset is not part of the source checkout.
namespace isaac_lens::controller::isaacbox_search {
inline std::wstring_view KeywordsFor(char, int) noexcept { return {}; }
}
#endif
#include "text_utils.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"

namespace isaac_lens::controller::global_search {
namespace {

constexpr wchar_t kClassName[] = L"IsaacLens.GlobalSearch";
constexpr UINT_PTR kSearchTimer = 1;
constexpr UINT kSearchDelay = 150;
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);

HBRUSH Brush(COLORREF color) {
    static HBRUSH background = CreateSolidBrush(kBackground);
    static HBRUSH field = CreateSolidBrush(kField);
    return color == kField ? field : background;
}

std::wstring SearchText(std::wstring_view name, std::wstring_view english,
                        std::wstring_view number, std::wstring_view extra,
                        std::wstring_view keywords = {}) {
    return text::Lowercase(std::wstring(name) + L"\n" + std::wstring(english) +
        L"\n" + std::wstring(number) + L"\n" + std::wstring(extra) +
        L"\n" + std::wstring(keywords));
}

void Add(std::vector<Entry>& rows, Entry entry) {
    entry.compact_search_text = text::CompactSearchKey(entry.search_text);
    entry.normalized_name = text::Lowercase(entry.name);
    rows.push_back(std::move(entry));
}

int MatchRank(const Entry& entry, std::wstring_view query,
              std::wstring_view compact) {
    // BuildEntries/UpdateEntries prepare this once. Retain a fallback for
    // callers constructing entries directly (including offline fixtures).
    const std::wstring fallback = entry.normalized_name.empty()
        ? text::Lowercase(entry.name) : std::wstring{};
    const std::wstring& name = entry.normalized_name.empty()
        ? fallback : entry.normalized_name;
    if (query == name || query == entry.number) return 0;
    if (name.starts_with(query)) return 1;
    if (entry.search_text.find(query) != std::wstring::npos) return 2;
    if (!compact.empty() &&
        entry.compact_search_text.find(compact) != std::wstring::npos) return 3;
    return 4;
}

std::wstring ResultLine(const Entry& entry) {
    return L"[" + entry.kind + L"]  " + entry.name + L"    #" + entry.number;
}

bool MatchesKindFilter(const Entry& entry, int kind_filter) noexcept {
    using room_entity_inspector::ReferenceKind;
    switch (kind_filter) {
    case 1: return entry.reference.kind == ReferenceKind::collectible;
    case 2: return entry.reference.kind == ReferenceKind::trinket;
    case 3: return entry.reference.kind == ReferenceKind::enemy;
    case 4: return entry.reference.kind == ReferenceKind::pocket ||
                   entry.reference.kind == ReferenceKind::pickup_catalog;
    default: return true;
    }
}

COLORREF KindBadgeColor(const Entry& entry) noexcept {
    using room_entity_inspector::ReferenceKind;
    switch (entry.reference.kind) {
    case ReferenceKind::collectible: return RGB(148, 102, 42);
    case ReferenceKind::trinket: return RGB(114, 84, 58);
    case ReferenceKind::enemy: return entry.kind == L"头目" ? RGB(148, 48, 42) : RGB(122, 62, 48);
    case ReferenceKind::pocket: return RGB(94, 70, 128);
    case ReferenceKind::pickup_catalog: return RGB(66, 108, 84);
    default: return RGB(84, 72, 64);
    }
}

} // namespace

std::vector<Entry> BuildEntries(const std::vector<SearchEntry>& items,
                                const std::vector<EnemyEntry>& enemies,
                                const std::vector<PocketEntry>& pockets,
                                const pickups::Catalog& pickup_catalog,
                                const trinkets::Catalog& trinket_catalog) {
    std::vector<Entry> rows;
    rows.reserve(items.size() + enemies.size() + pockets.size() +
                 pickup_catalog.Entries().size() + trinket_catalog.Entries().size());
    for (const SearchEntry& item : items) {
        if (item.id <= 0) continue;
        Entry row;
        row.kind = L"道具";
        row.name = item.display;
        if (const std::size_t suffix = row.name.rfind(L"  [");
            suffix != std::wstring::npos) row.name.resize(suffix);
        row.number = std::to_wstring(item.id);
        row.search_text = item.searchable;
        row.reference.kind = room_entity_inspector::ReferenceKind::collectible;
        row.reference.id = item.id;
        row.key = {library_collection::Kind::item, item.id};
        Add(rows, std::move(row));
    }
    for (std::size_t index = 0; index < enemies.size(); ++index) {
        const EnemyEntry& enemy = enemies[index];
        Entry row;
        row.kind = enemy.boss ? L"头目" : L"怪物";
        row.name = enemy.name;
        row.number = std::to_wstring(enemy.type) + L"." +
            std::to_wstring(enemy.variant) + L"." + std::to_wstring(enemy.subtype);
        row.search_text = enemy.search_index.empty()
            ? SearchText(enemy.name, enemy.english_name, row.number, enemy.category)
            : enemy.search_index + L"\n" + row.number;
        row.reference.kind = room_entity_inspector::ReferenceKind::enemy;
        row.reference.database_index = index;
        row.key = {library_collection::Kind::enemy, enemy.type, enemy.variant, enemy.subtype};
        Add(rows, std::move(row));
    }
    for (std::size_t index = 0; index < pockets.size(); ++index) {
        const PocketEntry& pocket = pockets[index];
        Entry row;
        switch (pocket.kind) {
        case PocketKind::card: row.kind = L"卡牌"; break;
        case PocketKind::rune: row.kind = L"符文"; break;
        case PocketKind::soul: row.kind = L"魂石"; break;
        case PocketKind::pill: row.kind = L"胶囊"; break;
        }
        row.name = pocket.name;
        row.number = std::to_wstring(pocket.id);
        row.search_text = SearchText(pocket.name, pocket.english_name,
            row.number, pocket.effect,
            isaacbox_search::KeywordsFor(
                pocket.kind == PocketKind::pill ? 'p' : 'k', pocket.id));
        row.reference.kind = room_entity_inspector::ReferenceKind::pocket;
        row.reference.database_index = index;
        row.reference.pocket_kind = pocket.kind;
        row.reference.id = pocket.id;
        row.key = {library_collection::Kind::pocket, pocket.id, 0, 0,
                   static_cast<int>(pocket.kind)};
        Add(rows, std::move(row));
    }
    for (const trinkets::Entry& trinket : trinket_catalog.Entries()) {
        Entry row;
        row.kind = L"饰品";
        row.name = trinket.name; // Formal Wiki name; aliases are search-only.
        row.number = L"5.350." + std::to_wstring(trinket.id);
        row.search_text = SearchText(trinket.name, trinket.english_name, row.number,
            trinket.subtitle + L"\n" + trinket.effect + L"\n" + trinket.source +
                L"\nT" + std::to_wstring(trinket.id) + L"\n" + std::to_wstring(trinket.id),
            trinket.aliases + L"\n" + std::wstring(isaacbox_search::KeywordsFor('t', trinket.id)));
        row.reference = room_entity_inspector::TrinketReference(trinket_catalog, trinket.id);
        // Keep the existing pickup identity so old favorites still resolve.
        row.key = {library_collection::Kind::pickup, 0, 350, trinket.id};
        Add(rows, std::move(row));
    }
    for (const pickups::Entry& pickup : pickup_catalog.Entries()) {
        // Cards and pill effects already have richer entries in the pocket
        // encyclopedia; keep one result per logical item in global search.
        if (pickup.category == pickups::Category::cards ||
            pickup.category == pickups::Category::runes ||
            pickup.category == pickups::Category::souls ||
            pickup.category == pickups::Category::pills) continue;
        if (pickup.variant == 350 && trinket_catalog.Find(pickup.subtype)) continue;
        Entry row;
        row.kind = pickup.category == pickups::Category::trinkets
            ? L"饰品" : pickups::CategoryLabel(pickup.category);
        row.name = pickup.name;
        row.number = pickups::EntityNumber(pickup);
        row.search_text = SearchText(pickup.name, pickup.english_name,
            row.number, pickup.source,
            pickup.category == pickups::Category::trinkets
                ? isaacbox_search::KeywordsFor('t', pickup.subtype)
                : std::wstring_view{});
        row.reference.kind = room_entity_inspector::ReferenceKind::pickup_catalog;
        row.reference.variant = pickup.variant;
        row.reference.subtype = pickup.subtype;
        row.key = {library_collection::Kind::pickup, 0, pickup.variant, pickup.subtype};
        Add(rows, std::move(row));
    }
    return rows;
}

std::vector<std::size_t> Find(const std::vector<Entry>& entries,
                              std::wstring_view query, std::size_t limit) {
    const std::wstring normalized = text::Lowercase(std::wstring(query));
    const std::wstring compact = text::CompactSearchKey(normalized);
    if (compact.empty() || limit == 0) return {};
    std::vector<std::pair<int, std::size_t>> ranked;
    ranked.reserve(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const int rank = MatchRank(entries[index], normalized, compact);
        if (rank < 4) ranked.emplace_back(rank, index);
    }
    const auto result_count = std::min(limit, ranked.size());
    std::partial_sort(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(result_count),
                     ranked.end(), [&](const auto& left, const auto& right) {
        if (left.first != right.first) return left.first < right.first;
        if (entries[left.second].name != entries[right.second].name)
            return entries[left.second].name < entries[right.second].name;
        return left.second < right.second; // Preserve stable catalogue order.
    });
    std::vector<std::size_t> result;
    result.reserve(std::min(limit, ranked.size()));
    for (std::size_t index = 0; index < ranked.size() && result.size() < limit;
         ++index) result.push_back(ranked[index].second);
    return result;
}

std::vector<std::size_t> FindCollection(
    const std::vector<Entry>& entries, std::wstring_view query,
    const std::vector<library_collection::Key>& keys, std::size_t limit) {
    const std::wstring normalized = text::Lowercase(std::wstring(query));
    const std::wstring compact = text::CompactSearchKey(normalized);
    std::vector<std::size_t> result;
    if (limit == 0 || keys.empty()) return result;
    result.reserve(std::min(limit, keys.size()));
    std::unordered_map<library_collection::Key, std::size_t, library_collection::KeyHash> index_by_key;
    index_by_key.reserve(entries.size());
    for (std::size_t index = 0; index < entries.size(); ++index)
        index_by_key.try_emplace(entries[index].key, index); // First row owns a duplicate identity.
    std::vector<bool> included(entries.size(), false);
    for (const auto& key : keys) {
        if (result.size() >= limit) break;
        if (!library_collection::Valid(key)) continue;
        const auto found = index_by_key.find(key);
        if (found == index_by_key.end()) continue;
        const std::size_t index = found->second;
        if (included[index] || (!compact.empty() &&
            MatchRank(entries[index], normalized, compact) >= 4)) continue;
        included[index] = true;
        result.push_back(index);
    }
    return result;
}

Dialog::~Dialog() noexcept {
    Close();
    if (font_ != nullptr) DeleteObject(font_);
    if (heading_font_ != nullptr) DeleteObject(heading_font_);
    if (small_font_ != nullptr) DeleteObject(small_font_);
}

bool Dialog::Show(HWND owner, std::vector<Entry> entries,
                  std::function<void(const room_entity_inspector::Reference&)> open_reference,
                  library_collection::Store* collection,
                  QuickActionCallbacks quick_action) {
    open_reference_ = std::move(open_reference);
    quick_action_ = std::move(quick_action);
    collection_ = collection;
    UpdateEntries(std::move(entries));
    if (window_ != nullptr) {
        ShowWindow(window_, SW_SHOWNORMAL);
        SetForegroundWindow(window_);
        SetFocus(search_);
        return true;
    }
    if (owner == nullptr) return false;
    dpi_ = GetDpiForWindow(owner);
    if (dpi_ == 0) dpi_ = 96;
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    if (!GetClassInfoExW(GetModuleHandleW(nullptr), kClassName, &window_class)) {
        window_class.lpfnWndProc = WindowProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = Brush(kBackground);
        window_class.lpszClassName = kClassName;
        if (RegisterClassExW(&window_class) == 0 &&
            GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    }
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    const int width = std::min<int>(MulDiv(720, dpi_, 96),
        std::max(1L, monitor.rcWork.right - monitor.rcWork.left));
    const int height = std::min<int>(MulDiv(570, dpi_, 96),
        std::max(1L, monitor.rcWork.bottom - monitor.rcWork.top));
    const int x = std::clamp(static_cast<int>(owner_rect.left +
        ((owner_rect.right - owner_rect.left) - width) / 2),
        static_cast<int>(monitor.rcWork.left), static_cast<int>(monitor.rcWork.right) - width);
    const int y = std::clamp(static_cast<int>(owner_rect.top +
        ((owner_rect.bottom - owner_rect.top) - height) / 2),
        static_cast<int>(monitor.rcWork.top), static_cast<int>(monitor.rcWork.bottom) - height);
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_CONTROLPARENT,
        kClassName, L"全局搜索", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
        WS_THICKFRAME | WS_CLIPCHILDREN, x, y, width, height, owner, nullptr,
        GetModuleHandleW(nullptr), this);
    if (window_ == nullptr) return false;
    ui::dark::ShowWindowZeroFlash(window_, SW_SHOW);
    SetForegroundWindow(window_);
    SetFocus(search_);
    return true;
}

void Dialog::UpdateEntries(std::vector<Entry> entries) {
    std::optional<library_collection::Key> selected_key, top_key;
    if (results_ != nullptr) {
        const auto key_at = [&](LRESULT row) -> std::optional<library_collection::Key> {
            if (row < 0 || static_cast<std::size_t>(row) >= visible_.size()) return {};
            const std::size_t index = visible_[static_cast<std::size_t>(row)];
            return index < entries_.size() ? std::optional(entries_[index].key) : std::nullopt;
        };
        selected_key = key_at(SendMessageW(results_, LB_GETCURSEL, 0, 0));
        top_key = key_at(SendMessageW(results_, LB_GETTOPINDEX, 0, 0));
    }
    for (auto& entry : entries) entry.normalized_name = text::Lowercase(entry.name);
    entries_ = std::move(entries);
    // Old list rows refer to the previous projection. Only stable keys are
    // allowed across a catalogue refresh; never dereference those old indices.
    visible_.clear();
    results_valid_ = false;
    labels_dirty_ = true;
    if (window_ != nullptr) RefreshResults(selected_key, top_key);
}

void Dialog::Close() noexcept {
    if (window_ != nullptr) CloseFromWindow();
}

bool Dialog::HandleDialogMessage(MSG& message) noexcept {
    if (window_ == nullptr ||
        (message.hwnd != window_ && !IsChild(window_, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const HWND focus = GetFocus();
        if (ui::IsImeComposing(focus)) return false;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            ExecuteQuickAction();
            return true;
        }
        wchar_t class_name[32]{};
        GetClassNameW(focus, class_name, 32);
        if (_wcsicmp(class_name, L"BUTTON") == 0) {
            if (IsWindowEnabled(focus)) SendMessageW(focus, BM_CLICK, 0, 0);
        } else OpenSelection();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        if (ui::IsImeComposing(GetFocus())) return false;
        CloseFromWindow();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.hwnd == search_ &&
        (message.wParam == VK_DOWN || message.wParam == VK_UP ||
         message.wParam == VK_NEXT || message.wParam == VK_PRIOR) &&
        !ui::IsImeComposing(search_)) {
        if (!FlushPendingSearch() || visible_.empty()) return true;
        const LRESULT current = SendMessageW(results_, LB_GETCURSEL, 0, 0);
        const LRESULT delta = message.wParam == VK_DOWN ? 1 :
            message.wParam == VK_UP ? -1 :
            message.wParam == VK_NEXT ? 8 : -8;
        const LRESULT next = std::clamp<LRESULT>(
            current == LB_ERR ? 0 : current + delta,
            0, static_cast<LRESULT>(visible_.size() - 1));
        SendMessageW(results_, LB_SETCURSEL, next, 0);
        UpdateSelectionActions();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == 'D' &&
        (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
        ToggleFavorite();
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
    case WM_CREATE: {
        CreateControls(window);
        BOOL dark_title = TRUE;
        DwmSetWindowAttribute(window, 20, &dark_title, sizeof(dark_title));
        RefreshResults();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l_param);
        if (info != nullptr) {
            MONITORINFO monitor{sizeof(monitor)};
            GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
            info->ptMinTrackSize.x = std::min<LONG>(MulDiv(560, dpi_, 96), monitor.rcWork.right - monitor.rcWork.left);
            info->ptMinTrackSize.y = std::min<LONG>(MulDiv(410, dpi_, 96), monitor.rcWork.bottom - monitor.rcWork.top);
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
        const int notice = HIWORD(w_param);
        if (id == 1 && notice == EN_CHANGE) { ScheduleSearch(); return 0; }
        if (id == 3 && notice == LBN_DBLCLK) {
            // A double-click on old rows must not open a different row after
            // the pending query changes the result set.
            if (search_pending_ || !results_valid_) FlushPendingSearch();
            else OpenSelection();
            return 0;
        }
        if (id == 3 && notice == LBN_SELCHANGE) { UpdateSelectionActions(); return 0; }
        if (id == 4 && notice == BN_CLICKED) { OpenSelection(); return 0; }
        if (id == 5 && notice == BN_CLICKED) { CloseFromWindow(); return 0; }
        if (id == 6 && notice == BN_CLICKED) { ToggleFavorite(); return 0; }
        if (id == 10 && notice == BN_CLICKED) { ExecuteQuickAction(); return 0; }
        if (id >= 7 && id <= 9 && notice == BN_CLICKED) {
            const int previous = view_;
            view_ = id - 7;
            if (previous != view_) {
                InvalidateRect(views_[previous], nullptr, FALSE);
                InvalidateRect(views_[view_], nullptr, FALSE);
                RefreshResults();
            }
            return 0;
        }
        if (id >= 11 && id <= 15 && notice == BN_CLICKED) {
            const int previous = kind_filter_;
            kind_filter_ = id - 11;
            if (previous != kind_filter_) {
                InvalidateRect(kind_buttons_[previous], nullptr, FALSE);
                InvalidateRect(kind_buttons_[kind_filter_], nullptr, FALSE);
                RefreshResults();
            }
            return 0;
        }
        break;
    }
    case WM_TIMER:
        if (w_param == kSearchTimer) {
            if (!ui::IsImeComposing(search_)) FlushPendingSearch();
            return 0;
        }
        break;
    case WM_DESTROY:
        KillTimer(window, kSearchTimer);
        search_pending_ = false;
        return 0;
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        if (item != nullptr && item->CtlType == ODT_LISTBOX && item->CtlID == 3) {
            DrawResultRow(*item);
            return TRUE;
        }
        if (item != nullptr && item->CtlType == ODT_BUTTON) {
            const bool active = item->CtlID == static_cast<UINT>(view_ + 7) ||
                item->CtlID == static_cast<UINT>(kind_filter_ + 11);
            const auto role = (item->CtlID >= 7 && item->CtlID <= 9) ||
                              (item->CtlID >= 11 && item->CtlID <= 15)
                ? ui::controls::ButtonRole::utility
                : (item->CtlID == 4 || item->CtlID == 10)
                ? ui::controls::ButtonRole::primary : ui::controls::ButtonRole::neutral;
            ui::controls::DrawControlButton(*item, font_, role, active, dpi_);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(w_param);
        SetTextColor(dc, kMuted);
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
    search_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(1), nullptr, nullptr);
    SendMessageW(search_, EM_SETCUEBANNER, TRUE,
        reinterpret_cast<LPARAM>(L"搜索道具、饰品、怪物、卡牌、符文、魂石、胶囊或掉落物"));
    SendMessageW(search_, EM_SETLIMITTEXT, 256, 0);
    status_ = CreateWindowExW(0, L"STATIC", L"输入名称、俗称、拼音或编号",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(2), nullptr, nullptr);
    results_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY |
        LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS, 0, 0, 0, 0,
        window, reinterpret_cast<HMENU>(3), nullptr, nullptr);
    hint_ = CreateWindowExW(0, L"STATIC",
        L"回车跳转资料 · Ctrl+回车直接给予/生成 · Ctrl+D 收藏 · ↑/↓ 选择",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 0, 0, 0, 0,
        window, nullptr, nullptr, nullptr);
    open_ = CreateWindowExW(0, L"BUTTON", L"定位到资料",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(4), nullptr, nullptr);
    quick_action_button_ = CreateWindowExW(0, L"BUTTON", L"立即给予",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(10), nullptr, nullptr);
    close_ = CreateWindowExW(0, L"BUTTON", L"关闭",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(5), nullptr, nullptr);
    favorite_ = CreateWindowExW(0, L"BUTTON", L"收藏",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(6), nullptr, nullptr);
    const wchar_t* labels[] = {L"全部资料", L"我的收藏", L"最近浏览"};
    for (int index = 0; index < 3; ++index) {
        views_[index] = CreateWindowExW(0, L"BUTTON", labels[index],
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(index + 7), nullptr, nullptr);
        EnableWindow(views_[index], index == 0 || collection_ != nullptr);
    }
    const wchar_t* kind_labels[] = {L"全类型", L"道具", L"饰品", L"怪物", L"口袋/掉落"};
    for (int index = 0; index < 5; ++index) {
        kind_buttons_[index] = CreateWindowExW(0, L"BUTTON", kind_labels[index],
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(index + 11), nullptr, nullptr);
    }
    RecreateFonts();
    SetWindowTheme(results_, L"DarkMode_Explorer", nullptr);
    SetWindowTheme(search_, L"DarkMode_Explorer", nullptr);
    ui::controls::InstallControlFeedbackTree(window);
}

void Dialog::RecreateFonts() {
    const HFONT old_body = font_, old_heading = heading_font_, old_small = small_font_;
    const auto make = [&](int height, int weight) {
        return CreateFontW(-MulDiv(height, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
    };
    if (const HFONT next = make(15, FW_NORMAL)) font_ = next;
    if (const HFONT next = make(17, FW_SEMIBOLD)) heading_font_ = next;
    if (const HFONT next = make(13, FW_NORMAL)) small_font_ = next;
    for (HWND control : {search_, status_, results_, hint_, open_, quick_action_button_,
                         close_, favorite_, views_[0], views_[1], views_[2],
                         kind_buttons_[0], kind_buttons_[1], kind_buttons_[2],
                         kind_buttons_[3], kind_buttons_[4]}) {
        if (control != nullptr) {
            SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(control == status_ ? heading_font_ : font_), FALSE);
            InvalidateRect(control, nullptr, FALSE);
        }
    }
    if (results_ != nullptr) {
        SendMessageW(results_, LB_SETITEMHEIGHT, 0, MulDiv(34, dpi_, 96));
    }
    if (old_body != nullptr && old_body != font_) DeleteObject(old_body);
    if (old_heading != nullptr && old_heading != heading_font_) DeleteObject(old_heading);
    if (old_small != nullptr && old_small != small_font_) DeleteObject(old_small);
}

void Dialog::Layout(int width, int height) {
    const auto S = [&](int value) { return MulDiv(value, dpi_, 96); };
    const int margin = S(18), content_width = std::max(S(100), width - margin * 2);
    ui::MoveWindowIfChanged(search_, margin, S(16), content_width, S(34), TRUE);
    for (int index = 0; index < 3; ++index)
        ui::MoveWindowIfChanged(views_[index], margin + index * S(104), S(58), S(96), S(28), TRUE);
    const int kind_widths[5] = {S(64), S(54), S(54), S(54), S(82)};
    int kind_x = margin;
    const int kind_y = S(92);
    for (int index = 0; index < 5; ++index) {
        ui::MoveWindowIfChanged(kind_buttons_[index], kind_x, kind_y, kind_widths[index], S(26), TRUE);
        kind_x += kind_widths[index] + S(6);
    }
    ui::MoveWindowIfChanged(status_, margin, S(124), content_width, S(24), TRUE);
    const int bottom = std::max(S(290), height - S(56));
    ui::MoveWindowIfChanged(results_, margin, S(154), content_width,
               std::max(S(64), bottom - S(190)), TRUE);
    ui::MoveWindowIfChanged(hint_, margin, bottom - S(28), content_width, S(24), TRUE);
    ui::MoveWindowIfChanged(open_, margin, bottom, S(122), S(32), TRUE);
    ui::MoveWindowIfChanged(quick_action_button_, margin + S(130), bottom, S(140), S(32), TRUE);
    ui::MoveWindowIfChanged(favorite_, margin + S(278), bottom, S(104), S(32), TRUE);
    ui::MoveWindowIfChanged(close_, width - margin - S(96), bottom, S(96), S(32), TRUE);
    InvalidateRect(GetParent(search_), nullptr, FALSE);
}

void Dialog::RefreshResults(std::optional<library_collection::Key> selected_hint,
                            std::optional<library_collection::Key> top_hint) {
    if (search_ == nullptr || results_ == nullptr) return;
    if (ui::IsImeComposing(search_)) { ScheduleSearch(); return; }
    KillTimer(GetParent(search_), kSearchTimer);
    search_pending_ = false;
    const int length = GetWindowTextLengthW(search_);
    std::wstring query(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(search_, query.data(), length + 1);
    query.resize(static_cast<std::size_t>(length));
    std::vector<std::size_t> next;
    const bool empty_query = text::CompactSearchKey(query).empty();
    bool recent_preview = false;
    if (collection_ != nullptr && view_ == 1)
        next = FindCollection(entries_, query, collection_->Favorites(),
                              kind_filter_ == 0 ? 200 : entries_.size());
    else if (collection_ != nullptr && view_ == 2)
        next = FindCollection(entries_, query, collection_->Recent(),
                              kind_filter_ == 0 ? 200 : entries_.size());
    else if (!empty_query)
        next = Find(entries_, query, kind_filter_ == 0 ? 200 : entries_.size());
    else {
        if (collection_ != nullptr)
            next = FindCollection(entries_, {}, collection_->Recent(),
                                  kind_filter_ == 0 ? 200 : entries_.size());
        recent_preview = !next.empty();
        if (next.empty()) {
            next.reserve(std::min<std::size_t>(200, entries_.size()));
            for (std::size_t i = 0; i < entries_.size() && next.size() < 200; ++i) {
                if (MatchesKindFilter(entries_[i], kind_filter_)) next.push_back(i);
            }
        }
    }
    if (kind_filter_ != 0) {
        std::vector<std::size_t> filtered;
        filtered.reserve(std::min<std::size_t>(200, next.size()));
        for (std::size_t idx : next) {
            if (idx < entries_.size() && MatchesKindFilter(entries_[idx], kind_filter_)) {
                filtered.push_back(idx);
                if (filtered.size() >= 200) break;
            }
        }
        next = std::move(filtered);
    }
    if (results_valid_ && next == visible_ && query == last_query_ &&
        view_ == rendered_view_ && kind_filter_ == rendered_kind_filter_ &&
        !labels_dirty_) { UpdateSelectionActions(); return; }
    std::optional<library_collection::Key> selected_key = selected_hint;
    const LRESULT selection = SendMessageW(results_, LB_GETCURSEL, 0, 0);
    if (!selected_key && selection >= 0 && static_cast<std::size_t>(selection) < visible_.size())
        selected_key = entries_[visible_[static_cast<std::size_t>(selection)]].key;
    const LRESULT previous_top = SendMessageW(results_, LB_GETTOPINDEX, 0, 0);
    if (!top_hint && previous_top >= 0 && static_cast<std::size_t>(previous_top) < visible_.size())
        top_hint = entries_[visible_[static_cast<std::size_t>(previous_top)]].key;
    const bool rows_changed = !results_valid_ || next != visible_ || labels_dirty_;
    if (rows_changed) {
        std::vector<ui::StableListRow> rows;
        rows.reserve(next.size());
        for (std::size_t index : next) {
            const std::wstring label = (collection_ != nullptr &&
                collection_->IsFavorite(entries_[index].key) ? L"[已收藏] " : L"") +
                ResultLine(entries_[index]);
            rows.push_back({label, static_cast<LPARAM>(index)});
        }
        if (ui::ApplyStableListRowsChecked(results_, rows) == ui::StableListUpdate::failed) {
            results_valid_ = false;
            ui::SetText(status_, L"搜索结果未更新，请重新输入关键词或切换分类。");
            UpdateSelectionActions();
            return;
        }
    }
    visible_ = std::move(next);
    results_valid_ = true;
    if (rows_changed && !visible_.empty()) {
        std::size_t row = 0;
        if (selected_key) {
            const auto found = std::find_if(visible_.begin(), visible_.end(),
                [&](std::size_t index) { return entries_[index].key == *selected_key; });
            if (found != visible_.end()) row = static_cast<std::size_t>(found - visible_.begin());
        }
        SendMessageW(results_, LB_SETCURSEL, row, 0);
        if (rendered_view_ == view_ && last_query_ == query && top_hint) {
            const auto top = std::find_if(visible_.begin(), visible_.end(),
                [&](std::size_t index) { return entries_[index].key == *top_hint; });
            if (top != visible_.end()) SendMessageW(results_, LB_SETTOPINDEX,
                static_cast<WPARAM>(top - visible_.begin()), 0);
        }
    }
    const std::wstring status = view_ == 1 && visible_.empty() && empty_query
        ? L"还没有收藏 · 选中资料后点击“收藏”"
        : view_ == 2 && visible_.empty() && empty_query
        ? L"还没有浏览记录 · 打开一条资料后会记录在这里"
        : empty_query && view_ == 0
        ? (recent_preview ? L"最近浏览 · " : L"全部资料 · ") +
          std::to_wstring(visible_.size()) + L" 条（名称、俗称、拼音或编号均可搜索）"
        : visible_.empty() ? L"未找到结果，请换个名称或编号"
        : L"找到 " + std::to_wstring(visible_.size()) +
          (visible_.size() == 200 ? L" 条结果（显示前 200 条）" : L" 条结果");
    ui::SetText(status_, status);
    last_query_ = query;
    rendered_view_ = view_;
    rendered_kind_filter_ = kind_filter_;
    labels_dirty_ = false;
    UpdateSelectionActions();
}

void Dialog::ScheduleSearch() {
    if (search_ == nullptr) return;
    search_pending_ = true;
    UpdateSelectionActions();
    if (SetTimer(GetParent(search_), kSearchTimer, kSearchDelay, nullptr) == 0 &&
        !ui::IsImeComposing(search_)) RefreshResults();
}

bool Dialog::FlushPendingSearch() {
    if (ui::IsImeComposing(search_)) return false;
    if (search_pending_ || !results_valid_) RefreshResults();
    return !search_pending_ && results_valid_;
}

void Dialog::OpenSelection() {
    if (!FlushPendingSearch()) return;
    if (results_ == nullptr) return;
    const LRESULT selected = SendMessageW(results_, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR || static_cast<std::size_t>(selected) >= visible_.size()) return;
    const room_entity_inspector::Reference reference =
        entries_[visible_[static_cast<std::size_t>(selected)]].reference;
    if (open_reference_) open_reference_(reference);
    CloseFromWindow();
}

void Dialog::ExecuteQuickAction() {
    if (!FlushPendingSearch()) return;
    if (results_ == nullptr || !quick_action_.execute) return;
    const LRESULT selected = SendMessageW(results_, LB_GETCURSEL, 0, 0);
    if (selected == LB_ERR || static_cast<std::size_t>(selected) >= visible_.size()) return;
    const room_entity_inspector::Reference reference =
        entries_[visible_[static_cast<std::size_t>(selected)]].reference;
    if (quick_action_.label && quick_action_.label(reference).empty()) return;
    quick_action_.execute(reference);
}

void Dialog::UpdateSelectionActions() {
    const LRESULT selected = results_ == nullptr ? LB_ERR :
        SendMessageW(results_, LB_GETCURSEL, 0, 0);
    const bool has_selection = selected >= 0 &&
        static_cast<std::size_t>(selected) < visible_.size();
    const bool valid = results_valid_ && !search_pending_ && has_selection;
    ui::SetControlEnabled(open_, valid);
    ui::SetControlEnabled(favorite_, valid && collection_ != nullptr);
    const bool favorite = has_selection && collection_ != nullptr && collection_->IsFavorite(
        entries_[visible_[static_cast<std::size_t>(selected)]].key);
    ui::SetText(favorite_, favorite ? L"取消收藏" : L"收藏");
    if (quick_action_button_ != nullptr) {
        std::wstring action_label;
        if (valid && quick_action_.label && quick_action_.execute) {
            action_label = quick_action_.label(
                entries_[visible_[static_cast<std::size_t>(selected)]].reference);
        }
        ui::SetText(quick_action_button_,
                    action_label.empty() ? L"直接执行（需进局）" : action_label);
        ui::SetControlEnabled(quick_action_button_, !action_label.empty());
    }
}

void Dialog::DrawResultRow(const DRAWITEMSTRUCT& item) const {
    if (item.itemID == static_cast<UINT>(-1) || item.itemID >= visible_.size()) return;
    const std::size_t entry_index = visible_[item.itemID];
    if (entry_index >= entries_.size()) return;
    const Entry& entry = entries_[entry_index];
    const auto S = [&](int value) { return MulDiv(value, dpi_, 96); };
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const HBRUSH dc_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, selected ? RGB(76, 51, 41) :
        (item.itemID % 2 == 0 ? kField : RGB(31, 26, 24)));
    FillRect(item.hDC, &item.rcItem, dc_brush);
    if (selected) {
        RECT accent{item.rcItem.left, item.rcItem.top,
                    item.rcItem.left + S(3), item.rcItem.bottom};
        SetDCBrushColor(item.hDC, RGB(190, 69, 50));
        FillRect(item.hDC, &accent, dc_brush);
    }

    const int badge_h = S(20);
    const int badge_w = S(52);
    const int badge_y = (item.rcItem.top + item.rcItem.bottom - badge_h) / 2;
    const RECT badge_rect{item.rcItem.left + S(10), badge_y,
                          item.rcItem.left + S(10) + badge_w, badge_y + badge_h};
    const HGDIOBJ old_brush = SelectObject(item.hDC, dc_brush);
    const HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    SetDCBrushColor(item.hDC, KindBadgeColor(entry));
    RoundRect(item.hDC, badge_rect.left, badge_rect.top,
              badge_rect.right, badge_rect.bottom, S(6), S(6));
    SelectObject(item.hDC, old_pen);
    SelectObject(item.hDC, old_brush);

    SetBkMode(item.hDC, TRANSPARENT);
    const HGDIOBJ old_font = SelectObject(item.hDC, small_font_ != nullptr ? small_font_ : font_);
    SetTextColor(item.hDC, RGB(252, 243, 226));
    RECT badge_text = badge_rect;
    DrawTextW(item.hDC, entry.kind.c_str(), static_cast<int>(entry.kind.size()),
              &badge_text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    const std::wstring number_text = L"#" + entry.number;
    RECT number_rect{item.rcItem.right - S(96), item.rcItem.top,
                     item.rcItem.right - S(12), item.rcItem.bottom};
    SetTextColor(item.hDC, kMuted);
    DrawTextW(item.hDC, number_text.c_str(), static_cast<int>(number_text.size()),
              &number_rect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    int name_left = badge_rect.right + S(10);
    const bool is_fav = collection_ != nullptr && collection_->IsFavorite(entry.key);
    SelectObject(item.hDC, font_);
    if (is_fav) {
        RECT star_rect{name_left, item.rcItem.top, name_left + S(18), item.rcItem.bottom};
        SetTextColor(item.hDC, RGB(246, 214, 132));
        DrawTextW(item.hDC, L"★", 1, &star_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        name_left += S(18);
    }
    RECT name_rect{name_left, item.rcItem.top, number_rect.left - S(8), item.rcItem.bottom};
    SetTextColor(item.hDC, selected ? RGB(255, 244, 222) : kText);
    DrawTextW(item.hDC, entry.name.c_str(), static_cast<int>(entry.name.size()),
              &name_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(item.hDC, old_font);
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        RECT focus = item.rcItem;
        InflateRect(&focus, -1, -1);
        DrawFocusRect(item.hDC, &focus);
    }
}

void Dialog::ToggleFavorite() {
    if (!FlushPendingSearch()) return;
    if (results_ == nullptr || collection_ == nullptr) return;
    const LRESULT selected = SendMessageW(results_, LB_GETCURSEL, 0, 0);
    if (selected < 0 || static_cast<std::size_t>(selected) >= visible_.size()) return;
    std::wstring error;
    if (!collection_->ToggleFavorite(entries_[visible_[static_cast<std::size_t>(selected)]].key, error)) {
        ui::SetText(status_, error);
        return;
    }
    labels_dirty_ = true;
    RefreshResults();
}

void Dialog::CloseFromWindow() noexcept {
    if (window_ == nullptr) return;
    HWND current = window_;
    window_ = nullptr;
    KillTimer(current, kSearchTimer);
    search_pending_ = false;
    DestroyWindow(current);
    search_ = nullptr;
    status_ = nullptr;
    results_ = nullptr;
    hint_ = nullptr;
    open_ = nullptr;
    quick_action_button_ = nullptr;
    close_ = nullptr;
    favorite_ = nullptr;
    for (HWND& view : views_) view = nullptr;
    for (HWND& kind : kind_buttons_) kind = nullptr;
    visible_.clear();
    rendered_view_ = -1;
    rendered_kind_filter_ = -1;
    results_valid_ = false;
    last_query_.clear();
}

} // namespace isaac_lens::controller::global_search
