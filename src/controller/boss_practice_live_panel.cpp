// Direct, single-player boss practice. No mod files are created or installed.
#include "boss_practice_live_panel.h"

#include "boss_practice_presets.h"
#include "item_library_controls.h"
#include "teleport_rules.h"
#include "room_catalog.h"
#include "catalog_interaction_rules.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"

#include <CommCtrl.h>
#include <dwmapi.h>
#include <Uxtheme.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <cwctype>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>
#include <tuple>

#pragma comment(lib, "Dwmapi.lib")

namespace isaac_lens::controller::boss_practice_live_panel {
namespace {
constexpr COLORREF background = RGB(24, 19, 18), surface = RGB(39, 30, 27);
constexpr COLORREF selected = RGB(70, 48, 40), ink = RGB(246, 235, 214);
constexpr COLORREF muted = RGB(190, 161, 126), red = RGB(145, 48, 39);

enum Id : int { title = 1, intro, boss_label, boss_list, layout_label, layout_list,
    detail, preview, teleport_button, arrived_button, item_label, item_search,
    item_list, queue_button, queue_label, queue_list, remove_button, add_button,
    pedestal_button, stop_button, enemy_label, enemy_search, enemy_list, enemy_count,
    enemy_button, status, plan_label, plan_name, plan_save, plan_list, plan_load, count };

LRESULT CALLBACK SearchEditNavProc(HWND w, UINT m, WPARAM wp, LPARAM lp,
                                   UINT_PTR sid, DWORD_PTR data) {
    if (m == WM_NCDESTROY) RemoveWindowSubclass(w, SearchEditNavProc, sid);
    if (m == WM_KEYDOWN) {
        const int list_id = static_cast<int>(LOWORD(data));
        const int btn_id = static_cast<int>(HIWORD(data));
        if (HWND parent = GetParent(w); parent != nullptr &&
            ui::HandleSearchEditNavigation(w, GetDlgItem(parent, list_id), wp,
                                           btn_id != 0 ? GetDlgItem(parent, btn_id) : nullptr)) {
            return 0;
        }
    }
    return DefSubclassProc(w, m, wp, lp);
}

struct Target {
    const wchar_t* name;
    const wchar_t* area;
    const wchar_t* note;
    const wchar_t* enemy_token;
    int route, file, type, first, last;
    const char* key;
};
constexpr Target targets[] = {
    {L"妈妈", L"深牢二层", L"主线头目；进入后可能立即开战。", L"妈妈", 43, 0, 5, 1060, 1064, "mom"},
    {L"妈妈的心脏", L"子宫二层", L"不同布局会改变敌人或障碍位置。", L"妈妈的心脏", 46, 0, 5, 1080, 1084, "moms_heart"},
    {L"它还活着", L"子宫二层", L"进入后可能触发结局路线。", L"它还活着", 46, 0, 5, 1090, 1094, "it_lives"},
    {L"以撒", L"教堂", L"主线终点之一。", L"以撒", 15, 0, 5, 3380, 3383, "isaac"},
    {L"撒但", L"阴间", L"主线终点之一。", L"撒但", 14, 0, 5, 3600, 3600, "satan"},
    {L"羔羊", L"暗室", L"进入后可能触发结局。", L"羔羊", 16, 0, 5, 5130, 5130, "lamb"},
    {L"死寂", L"蓝子宫", L"专属战斗场景；请先准备生命。", L"死寂", 13, 13, 5, 0, 0, "hush"},
    {L"精神错乱", L"虚空", L"特殊战，跳过前置流程可能影响行为。", L"精神错乱", 26, 0, 5, 3414, 3414, "delirium"},
    {L"母亲（腐妈）", L"尸宫二层", L"支线终点；不会补齐前置剧情。", L"母亲", 33, 33, 5, 1, 1, "mother"},
    {L"超级撒但", L"暗室", L"可能立即结束本局；请备份存档。", L"超级撒但", 16, 0, 5, 5000, 5000, "mega_satan"},
    {L"教条", L"入睡后的家", L"特殊剧情战；跳过前置流程可能影响行为。", L"教条", 56, 35, 1, 1000, 1000, "dogma"},
    {L"祸兽", L"家", L"横版试炼布局；单独进入可能不具备完整过场。", L"祸兽", 35, 35, 16, 671, 671, "beast"},
};

struct Layout {
    int file = 0, type = 0, variant = 0, shape = 1, width = 15, height = 9;
    std::wstring enemies;
    std::vector<room_catalog::Point> points;
    bool operator==(const Layout&) const = default;
};
struct Config {
    std::filesystem::path catalog;
    ReadState read;
    SendTeleport teleport;
    SendItem item;
    SendEnemy enemy;
    ReadItemCount read_item_count;
    std::vector<Item> items;
    std::vector<Enemy> enemies;
};
Config config;
HWND open_window = nullptr;

bool HasRoomContext(const ViewState& state) {
    constexpr auto required = isaac_lens::game_context_floor_room;
    return (state.context_flags & required) == required;
}

bool HasModeContext(const ViewState& state) {
    return (state.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
        state.difficulty >= 0 && state.difficulty <= 3;
}

bool IsGreedMode(const ViewState& state) {
    return HasModeContext(state) && (state.difficulty == 2 || state.difficulty == 3);
}

bool TeleportReady(const ViewState& state) {
    return state.connected && state.active && state.advanced &&
        state.session != 0 && state.teleport_ready && HasRoomContext(state) &&
        !IsGreedMode(state);
}

std::wstring Text(HWND control) {
    if (!control) return {};
    const int length = GetWindowTextLengthW(control);
    std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, result.data(), length + 1);
    result.resize(static_cast<std::size_t>(length));
    return result;
}
std::wstring Widen(const std::string& bytes) {
    if (bytes.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), result.data(), size);
    return result;
}
bool Match(std::wstring_view haystack, std::wstring_view query) {
    if (query.empty()) return true;
    if (haystack.empty()) return false;
    return FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE,
        haystack.data(), static_cast<int>(haystack.size()), query.data(),
        static_cast<int>(query.size()), nullptr, nullptr, nullptr, 0) >= 0;
}
struct ListRedrawScope {
    HWND list;
    bool suspended;
    explicit ListRedrawScope(HWND control, bool changed = true)
        : list(control), suspended(changed && ui::SuspendRedrawIfVisible(control)) {}
    ~ListRedrawScope() { ui::ResumeRedrawIfSuspended(list, suspended); }
};
// Keep the native item text for accessibility and retain the panel's full
// postcondition check in addition to checked native edits.
bool UpdateAndVerifyRows(HWND list, const std::vector<ui::StableListRow>& rows) {
    if (ui::ApplyStableListRowsChecked(list, rows) == ui::StableListUpdate::failed) return false;
    if (SendMessageW(list, LB_GETCOUNT, 0, 0) != static_cast<LRESULT>(rows.size())) return false;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (SendMessageW(list, LB_GETITEMDATA, i, 0) != rows[i].data) return false;
        const auto length = SendMessageW(list, LB_GETTEXTLEN, i, 0);
        if (length != static_cast<LRESULT>(rows[i].text.size())) return false;
        std::wstring text(rows[i].text.size() + 1, L'\0');
        if (SendMessageW(list, LB_GETTEXT, i, reinterpret_cast<LPARAM>(text.data())) != length) return false;
        text.resize(rows[i].text.size());
        if (text != rows[i].text) return false;
    }
    return true;
}
std::vector<Layout> LoadLayouts(const std::filesystem::path& path, const Target& target,
                               bool* retained = nullptr) {
    // All twelve targets share the same 9 MB catalog. Parse it once rather
    // than scanning the full file on each Boss selection or plan validation.
    static std::filesystem::path cached_path;
    static std::filesystem::file_time_type cached_stamp{};
    static std::uintmax_t cached_bytes = 0;
    static std::array<std::vector<Layout>, std::size(targets)> cached;
    if (retained) *retained = false;
    const auto previous = [&]() -> std::vector<Layout> {
        if (cached_path != path) return {};
        for (std::size_t i = 0; i < std::size(targets); ++i)
            if (std::string_view(targets[i].key) == target.key) return cached[i];
        return {};
    };
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    const bool stamp_valid = !ec;
    const auto bytes = std::filesystem::file_size(path, ec);
    if (stamp_valid && !ec && cached_path == path && cached_stamp == stamp && cached_bytes == bytes)
        return previous();
    try {
        const auto catalog = room_catalog::ReadFile(path);
        if (!catalog.CanCommit()) {
            if (retained) *retained = cached_path == path;
            return previous();
        }
        std::array<std::vector<Layout>, std::size(targets)> next;
        for (const auto& row : catalog.records) {
            if (row.greed) continue;
            const int file = row.file, type = row.type, variant = row.variant;
            const bool relevant = std::any_of(std::begin(targets), std::end(targets),
                [&](const Target& candidate) {
                    return file == candidate.file && type == candidate.type &&
                        variant >= candidate.first && variant <= candidate.last;
                });
            if (!relevant) continue;
            const auto& enemies = row.enemies;
            // The Blue Womb Hush room is labelled "???（变种）" in the offline
            // extraction, so its exact file/type/variant is the authority.
            Layout layout;
            layout.file = file; layout.type = type; layout.variant = variant;
            layout.shape = row.shape; layout.width = row.width;
            layout.height = row.height; layout.enemies = enemies;
            layout.points = row.points;
            for (std::size_t i = 0; i < std::size(targets); ++i) {
                const auto& candidate = targets[i];
                if (file == candidate.file && type == candidate.type && variant >= candidate.first &&
                    variant <= candidate.last && (candidate.file == 13 || Match(enemies, candidate.enemy_token)))
                    next[i].push_back(layout);
            }
        }
        for (auto& result : next) {
            std::stable_sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.variant < b.variant; });
            result.erase(std::unique(result.begin(), result.end(), [](const auto& a, const auto& b) {
                return a.variant == b.variant;
            }), result.end());
        }
        auto next_path = path;
        cached.swap(next); cached_path.swap(next_path);
        cached_stamp = catalog.stamp; cached_bytes = catalog.file_bytes;
    } catch (const std::exception&) {
        if (retained) *retained = cached_path == path;
    }
    return previous();
}

struct Panel {
    HWND window = nullptr, owner = nullptr;
    HWND tooltip = nullptr;
    std::array<HWND, count> controls{};
    HFONT font = nullptr, heading = nullptr;
    HBRUSH bg = CreateSolidBrush(background), field = CreateSolidBrush(surface);
    std::vector<Layout> layouts;
    std::vector<std::size_t> item_filter, enemy_filter;
    std::vector<boss_practice_presets::SavedPlan> saved_plans;
    std::vector<boss_practice_presets::Layout> plan_layouts;
    bool plan_layouts_loaded = false;
    std::vector<int> queue;
    std::vector<std::wstring> painted_queue;
    std::vector<int> running_items;
    std::vector<bool> running_sent;
    std::size_t running_index = 0;
    bool running = false, waiting_stage = false, await_arrival = false, arrived = false;
    bool retry_available = false, item_outcome_unknown = false;
    bool teleport_accepted = false;
    bool queue_stop_requested = false, teleport_stop_requested = false;
    bool filtering = false;
    bool item_list_valid = true, enemy_list_valid = true, layout_list_valid = true;
    bool plans_valid = true, queue_list_valid = true, item_search_dirty = false, enemy_search_dirty = false;
    bool plans_refresh_pending = true;
    ULONGLONG item_search_due = 0, enemy_search_due = 0;
    int displayed_boss = -1;
    int rendered_boss = -1;
    std::optional<Layout> rendered_layout;
    bool layout_rendered = false;
    std::vector<std::wstring> painted_plans;
    std::optional<int> deferred_item, deferred_item_top;
    std::optional<Enemy> deferred_enemy, deferred_enemy_top;
    int pending_route = 0, arrived_room = 0, arrived_stage = 0, arrived_stage_type = 0;
    std::uint32_t queue_player = 0;
    Layout pending_layout;
    std::uint64_t session = 0, sent_sequence = 0;
    std::uint64_t queue_session = 0, item_request_id = 0, item_sent_sequence = 0;
    std::uint64_t teleport_request_id = 0;
    std::uint64_t run_boundary_generation = 0;
    int item_before_count = -1;
    std::optional<isaac_lens::CommandResultPacket> item_result;
    ULONGLONG started = 0, last_sent = 0;
    std::wstring message = L"选择 Boss 与现有布局；可先配装，再直接传送。";
    std::wstring tooltip_text;

    ~Panel() {
        if (window) for (int timer : {1, 2, 3}) KillTimer(window, timer);
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        DeleteObject(bg); DeleteObject(field);
    }
    int Scale(int n) const { return MulDiv(n, static_cast<int>(GetDpiForWindow(window)), 96); }
    HWND H(int id) const { return controls[static_cast<std::size_t>(id)]; }
    HWND Make(int id, const wchar_t* cls, const wchar_t* value, DWORD style, DWORD ex = 0) {
        return controls[static_cast<std::size_t>(id)] = CreateWindowExW(ex, cls, value,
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
        for (HWND control : controls) if (control)
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(H(title), WM_SETFONT, reinterpret_cast<WPARAM>(heading), FALSE);
        if (H(plan_list)) SendMessageW(H(plan_list), CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), Scale(26));
        if (tooltip) {
            SendMessageW(tooltip, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, Scale(450));
        }
    }
    void CreateControls() {
        Make(title, L"STATIC", L"Boss 练习场 · 直接进入当前游戏", SS_LEFT | SS_NOPREFIX);
        Make(intro, L"STATIC", L"① 选 Boss 和游戏已有的战斗布局  →  ② 可先添加道具  →  ③ 传送并在游戏中确认抵达  →  ④ 按需追加底座或小怪。\r\n只用于已备份存档的单人普通局；不生成模组，不适用于每日挑战和联机。", SS_LEFT | SS_NOPREFIX);
        Make(plan_label, L"STATIC", L"方案", SS_LEFT | SS_NOPREFIX);
        Make(plan_name, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(plan_name), EM_SETLIMITTEXT, 80, 0);
        SendMessageW(H(plan_name), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"给当前练习方案起个名字"));
        Make(plan_save, L"BUTTON", L"另存方案", BS_OWNERDRAW | WS_TABSTOP);
        Make(plan_list, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
        item_library_controls::InstallDarkPopupCombo(H(plan_list), 81);
        Make(plan_load, L"BUTTON", L"载入草稿", BS_OWNERDRAW | WS_TABSTOP);
        Make(boss_label, L"STATIC", L"目标 Boss", SS_LEFT | SS_NOPREFIX);
        Make(boss_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        for (const auto& target : targets)
            SendMessageW(H(boss_list), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(target.name));
        SendMessageW(H(boss_list), LB_SETCURSEL, 0, 0);
        Make(layout_label, L"STATIC", L"现有战斗布局 · 选择地形", SS_LEFT | SS_NOPREFIX);
        Make(layout_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        Make(detail, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        Make(preview, L"STATIC", L"", SS_OWNERDRAW);
        Make(teleport_button, L"BUTTON", L"直接传送到战斗房", BS_OWNERDRAW | WS_TABSTOP);
        Make(arrived_button, L"BUTTON", L"我已在游戏中确认抵达", BS_OWNERDRAW | WS_TABSTOP);
        Make(item_label, L"STATIC", L"自选道具 · 从中文资料库找", SS_LEFT | SS_NOPREFIX);
        Make(item_search, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(item_search), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"搜索中文名或道具编号"));
        SendMessageW(H(item_search), EM_SETLIMITTEXT, 512, 0);
        SetWindowSubclass(H(item_search), SearchEditNavProc, 901,
                          MAKELPARAM(item_list, queue_button));
        Make(item_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        Make(queue_button, L"BUTTON", L"加入配装清单 →", BS_OWNERDRAW | WS_TABSTOP);
        Make(queue_label, L"STATIC", L"配装清单 · 最多 8 件", SS_LEFT | SS_NOPREFIX);
        Make(queue_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        Make(remove_button, L"BUTTON", L"从清单移除", BS_OWNERDRAW | WS_TABSTOP);
        Make(add_button, L"BUTTON", L"依次添加到角色", BS_OWNERDRAW | WS_TABSTOP);
        Make(pedestal_button, L"BUTTON", L"在战斗房生成所选底座", BS_OWNERDRAW | WS_TABSTOP);
        Make(stop_button, L"BUTTON", L"停止后续发送", BS_OWNERDRAW | WS_TABSTOP);
        Make(enemy_label, L"STATIC", L"追加小怪 · 当前战斗房", SS_LEFT | SS_NOPREFIX);
        Make(enemy_search, L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(enemy_search), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"搜索小怪中文名或实体编号"));
        SendMessageW(H(enemy_search), EM_SETLIMITTEXT, 512, 0);
        SetWindowSubclass(H(enemy_search), SearchEditNavProc, 902,
                          MAKELPARAM(enemy_list, enemy_button));
        Make(enemy_list, L"LISTBOX", L"", LBS_NOTIFY | LBS_OWNERDRAWFIXED |
            LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        Make(enemy_count, L"EDIT", L"1", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP, WS_EX_CLIENTEDGE);
        SendMessageW(H(enemy_count), EM_SETLIMITTEXT, 2, 0);
        Make(enemy_button, L"BUTTON", L"生成所选小怪", BS_OWNERDRAW | WS_TABSTOP);
        Make(status, L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
        for (HWND control : controls) if (control) SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
        ui::controls::InstallControlFeedbackTree(window);
        Fonts();
        tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
            CW_USEDEFAULT, CW_USEDEFAULT, window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (tooltip) {
            SetWindowTheme(tooltip, L"", nullptr);
            SendMessageW(tooltip, TTM_SETTIPBKCOLOR, surface, 0);
            SendMessageW(tooltip, TTM_SETTIPTEXTCOLOR, ink, 0);
            SendMessageW(tooltip, TTM_SETMAXTIPWIDTH, 0, Scale(450));
            SendMessageW(tooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 14000);
            SendMessageW(tooltip, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
            for (int action : {teleport_button, arrived_button, add_button, pedestal_button, enemy_button, plan_save, plan_load}) {
                TOOLINFOW tool{sizeof(tool)};
                // Rect-based tools also explain disabled actions; a disabled
                // child does not receive the native subclass mouse messages.
                tool.hwnd = window; tool.uId = static_cast<UINT_PTR>(action);
                tool.lpszText = LPSTR_TEXTCALLBACKW;
                SendMessageW(tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
            }
        }
        FilterItems(); FilterEnemies(); SelectBoss(); RefreshPlans();
        if (config.items.empty() && config.enemies.empty()) {
            message = L"离线道具与怪物资料正在后台读取；Boss 和布局仍可浏览。";
            Tick();
        }
        SetTimer(window, 1, 300, nullptr);
    }
    void LayoutControls() {
        RECT rect{}; GetClientRect(window, &rect);
        const int w = rect.right, h = rect.bottom, p = Scale(18), gap = Scale(13);
        const int left = std::max(Scale(190), (w - p * 2 - gap * 2) * 22 / 100);
        const int middle = std::max(Scale(220), (w - p * 2 - gap * 2) * 25 / 100);
        const int x2 = p + left + gap, x3 = x2 + middle + gap;
        const int right = w - p - x3;
        const int top = Scale(146), top_list = top + Scale(27);
        // Reserve the lower action rows and status even on a 768px display;
        // the preview may shrink, but the buttons must never overlap.
        const int top_bottom = std::min(std::clamp(h * 52 / 100 + Scale(24), Scale(363), Scale(402)),
            h - Scale(313));
        const int action_y = top_bottom + Scale(8);
        const int lower = action_y + Scale(55), lower_list = lower + Scale(57);
        const int item_width = (w - p * 2 - gap * 2) * 42 / 100;
        const int queue_width = (w - p * 2 - gap * 2) * 25 / 100;
        const int qx = p + item_width + gap, ex = qx + queue_width + gap;
        const int enemy_width = w - p - ex;
        const int list_height = std::max(Scale(70), h - lower_list - Scale(119));
        auto move = [&](int id, int x, int y, int ww, int hh) {
            ui::MoveWindowIfChanged(H(id), x, y, std::max(1, ww), std::max(1, hh), TRUE);
        };
        move(title, p, p, w - p * 2, Scale(35));
        move(intro, p, p + Scale(39), w - p * 2, Scale(49));
        const int plan_y = Scale(105), plan_gap = Scale(8), button_width = Scale(92);
        const int name_width = std::max(Scale(170), (w - p * 2) * 25 / 100);
        const int name_x = p + Scale(41), save_x = name_x + name_width + plan_gap;
        const int list_x = save_x + button_width + plan_gap;
        const int load_x = w - p - button_width;
        move(plan_label, p, plan_y + Scale(5), Scale(38), Scale(25));
        move(plan_name, name_x, plan_y, name_width, Scale(30));
        move(plan_save, save_x, plan_y, button_width, Scale(30));
        move(plan_list, list_x, plan_y, load_x - list_x - plan_gap, Scale(30));
        move(plan_load, load_x, plan_y, button_width, Scale(30));
        move(boss_label, p, top, left, Scale(22));
        move(boss_list, p, top_list, left, top_bottom - top_list);
        move(layout_label, x2, top, middle, Scale(22));
        move(layout_list, x2, top_list, middle, top_bottom - top_list);
        move(detail, x3, top, right, Scale(140));
        move(preview, x3, top + Scale(148), right, top_bottom - top - Scale(148));
        move(teleport_button, p, action_y, left + middle + gap, Scale(38));
        move(arrived_button, x3, action_y, right, Scale(38));
        move(item_label, p, lower, item_width, Scale(23));
        move(item_search, p, lower + Scale(25), item_width, Scale(30));
        move(item_list, p, lower_list, item_width, list_height);
        move(queue_label, qx, lower, queue_width, Scale(23));
        move(queue_button, qx, lower + Scale(25), queue_width, Scale(30));
        move(queue_list, qx, lower_list, queue_width, list_height);
        move(enemy_label, ex, lower, enemy_width, Scale(23));
        move(enemy_search, ex, lower + Scale(25), enemy_width, Scale(30));
        move(enemy_list, ex, lower_list, enemy_width, list_height);
        const int bottom = lower_list + list_height + Scale(7);
        move(remove_button, qx, bottom, queue_width, Scale(30));
        move(add_button, p, bottom, item_width, Scale(30));
        move(pedestal_button, p, bottom + Scale(35), item_width, Scale(30));
        move(stop_button, qx, bottom + Scale(35), queue_width, Scale(30));
        move(enemy_count, ex, bottom, Scale(44), Scale(30));
        move(enemy_button, ex + Scale(51), bottom, enemy_width - Scale(51), Scale(30));
        move(status, p, h - Scale(41), w - p * 2, Scale(38));
        if (tooltip) for (int action : {teleport_button, arrived_button, add_button, pedestal_button, enemy_button, plan_save, plan_load}) {
            TOOLINFOW tool{sizeof(tool)}; tool.hwnd = window; tool.uId = static_cast<UINT_PTR>(action);
            GetWindowRect(H(action), &tool.rect);
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&tool.rect), 2);
            SendMessageW(tooltip, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&tool));
        }
    }
    int BossIndex() const {
        const auto index = SendMessageW(H(boss_list), LB_GETCURSEL, 0, 0);
        return index >= 0 && index < static_cast<LRESULT>(std::size(targets)) ? static_cast<int>(index) : -1;
    }
    const Layout* SelectedLayout() const {
        const auto index = SendMessageW(H(layout_list), LB_GETCURSEL, 0, 0);
        return layout_list_valid && displayed_boss == BossIndex() && index >= 0 &&
            index < static_cast<LRESULT>(layouts.size()) ? &layouts[index] : nullptr;
    }
    const Item* ItemAt(LRESULT row) const {
        const auto source = ui::ProjectionSourceAt(item_filter, config.items.size(),
            static_cast<int>(row), item_list_valid);
        return source ? &config.items[*source] : nullptr;
    }
    const Enemy* EnemyAt(LRESULT row) const {
        const auto source = ui::ProjectionSourceAt(enemy_filter, config.enemies.size(),
            static_cast<int>(row), enemy_list_valid);
        return source ? &config.enemies[*source] : nullptr;
    }
    const Item* SelectedItem() const {
        return ItemAt(SendMessageW(H(item_list), LB_GETCURSEL, 0, 0));
    }
    const Enemy* SelectedEnemy() const {
        return EnemyAt(SendMessageW(H(enemy_list), LB_GETCURSEL, 0, 0));
    }
    bool ItemChoiceReady() const {
        return item_list_valid && ui::CatalogueActionReady(false, item_search_dirty,
            ui::IsImeComposing(H(item_search)));
    }
    bool EnemyChoiceReady() const {
        return enemy_list_valid && ui::CatalogueActionReady(false, enemy_search_dirty,
            ui::IsImeComposing(H(enemy_search)));
    }
    std::wstring ItemName(int id) const {
        const auto it = std::find_if(config.items.begin(), config.items.end(),
            [id](const Item& item) { return item.id == id; });
        return it == config.items.end() ? L"道具 #" + std::to_wstring(id) : it->name;
    }
    boss_practice_presets::Catalog PlanCatalog() {
        if (!plan_layouts_loaded) {
            // This validation snapshot is independent of whichever Boss the
            // user is currently browsing, and is built only once per panel.
            std::vector<boss_practice_presets::Layout> next;
            for (const auto& boss : targets) for (const auto& layout : LoadLayouts(config.catalog, boss))
                next.push_back({boss.key, boss.route, layout.file, layout.type, layout.variant});
            if (!next.empty()) { plan_layouts.swap(next); plan_layouts_loaded = true; }
        }
        boss_practice_presets::Catalog catalog;
        catalog.layouts = plan_layouts;
        for (const auto& item : config.items) catalog.items.push_back(item.id);
        for (const auto& enemy : config.enemies)
            catalog.enemies.push_back({enemy.type, enemy.variant, enemy.subtype});
        return catalog;
    }
    std::filesystem::path PlanDirectory() const {
        return config.catalog.parent_path() / L"boss_practice_plans";
    }
    bool ReadQuantity(int& quantity) const {
        const auto value = Text(H(enemy_count));
        if (value.empty() || !std::all_of(value.begin(), value.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) return false;
        wchar_t* end = nullptr;
        const long result = value.empty() ? 0 : std::wcstol(value.c_str(), &end, 10);
        if (value.empty() || end == value.c_str() || *end != L'\0' || result < 1 || result > 16) return false;
        quantity = static_cast<int>(result);
        return true;
    }
    bool RefreshPlans(const std::filesystem::path& selected_path = {}, bool tick = true) {
        plans_refresh_pending = true;
        try {
        std::filesystem::path previous = selected_path;
        const auto index = SendMessageW(H(plan_list), CB_GETCURSEL, 0, 0);
        if (plans_valid && previous.empty() && index >= 0 && index < static_cast<LRESULT>(saved_plans.size()))
            previous = saved_plans[index].path;
        std::wstring error;
        bool complete = false;
        auto next = boss_practice_presets::List(PlanDirectory(), PlanCatalog(), error, &complete);
        if (!complete) {
            message = L"方案目录读取未完成，已保留原列表；请检查目录权限后重新打开。";
            if (tick) Tick(false);
            return false;
        }
        std::vector<std::wstring> labels;
        labels.reserve(std::max<std::size_t>(1, next.size()));
        int selection = 0;
        for (std::size_t i = 0; i < next.size(); ++i) {
            const auto& entry = next[i];
            auto stamp = entry.path.stem().wstring();
            // Immutable revisions with the same name remain distinguishable.
            if (stamp.starts_with(L"Plan_") && stamp.size() >= 24) {
                const auto revision = stamp.substr(stamp.find_last_of(L'_') + 1);
                stamp = stamp.substr(5, 4) + L"-" + stamp.substr(9, 2) + L"-" + stamp.substr(11, 2) +
                    L" " + stamp.substr(14, 2) + L":" + stamp.substr(16, 2) + L":" + stamp.substr(18, 2) +
                    L"." + stamp.substr(21, 3) + L" · " + revision;
            }
            labels.push_back(entry.plan.name + L" · " + stamp);
            if (entry.path == previous) selection = static_cast<int>(i);
        }
        if (next.empty()) {
            const wchar_t* label = config.items.empty() && config.enemies.empty()
                ? L"资料读取中 · 完成后显示方案" : L"还没有保存的练习方案";
            labels.emplace_back(label);
        }
        const bool changed = !plans_valid || labels != painted_plans;
        saved_plans.swap(next);
        if (changed) {
            const bool suspended = ui::SuspendRedrawIfVisible(H(plan_list));
            SendMessageW(H(plan_list), CB_RESETCONTENT, 0, 0);
            plans_valid = true;
            for (std::size_t i = 0; i < labels.size(); ++i) {
                const auto row = SendMessageW(H(plan_list), CB_ADDSTRING, 0,
                    reinterpret_cast<LPARAM>(labels[i].c_str()));
                if (row != static_cast<LRESULT>(i)) { plans_valid = false; break; }
            }
            ui::ResumeRedrawIfSuspended(H(plan_list), suspended);
            if (!plans_valid) {
                message = L"方案列表刷新失败，原方案文件未改动；请重新打开后再载入。";
                if (tick) Tick(false);
                return false;
            }
            painted_plans.swap(labels);
        }
        if (SendMessageW(H(plan_list), CB_GETCURSEL, 0, 0) != selection)
            SendMessageW(H(plan_list), CB_SETCURSEL, selection, 0);
        if (!error.empty() && !(config.items.empty() && config.enemies.empty())) message = error;
        plans_refresh_pending = false;
        if (tick) Tick(false);
        return true;
        } catch (const std::exception&) {
            plans_valid = false;
            message = L"方案列表读取或刷新失败，原文件未改动；请重新打开后再载入。";
            if (tick) Tick(false);
            return false;
        }
    }
    void SavePlan() {
        if (!EnemyChoiceReady()) { message = L"小怪搜索结果尚未就绪，方案未保存；请等待搜索完成后再试。"; Tick(false); return; }
        const int index = BossIndex();
        const auto* layout = SelectedLayout();
        if (index < 0 || !layout) { message = L"请先选一个可用的 Boss 布局，再保存方案。"; Tick(); return; }
        boss_practice_presets::Plan draft;
        draft.name = Text(H(plan_name));
        draft.layout = {targets[index].key, targets[index].route, layout->file, layout->type, layout->variant};
        draft.items = queue;
        if (const auto* enemy = SelectedEnemy()) draft.enemy = {enemy->type, enemy->variant, enemy->subtype};
        if (!ReadQuantity(draft.quantity)) { message = L"小怪数量必须为 1–16；方案未保存。"; Tick(); return; }
        std::filesystem::path path;
        std::wstring error;
        if (!boss_practice_presets::SaveNew(PlanDirectory(), draft, PlanCatalog(), path, error)) {
            message = error; Tick(); return;
        }
        if (!RefreshPlans(path)) {
            message = L"方案已另存，原文件未覆盖；列表刷新未完成，请重新打开练习场后载入。";
            Tick(false); return;
        }
        message = L"方案「" + draft.name + L"」已另存；包含 Boss、布局、配装和小怪选择。旧方案未覆盖，没有发送游戏指令。";
        Tick();
    }
    void LoadPlan() {
        if (running || waiting_stage || await_arrival || item_outcome_unknown || item_request_id != 0) {
            message = L"当前操作仍在等待结果；完成或停止后续发送后，才能载入另一份草稿。"; Tick(); return;
        }
        const auto index = SendMessageW(H(plan_list), CB_GETCURSEL, 0, 0);
        if (!plans_valid || index < 0 || index >= static_cast<LRESULT>(saved_plans.size())) {
            message = L"请先选择已保存的练习方案；载入不会立即执行。"; Tick(); return;
        }
        boss_practice_presets::Plan draft;
        std::wstring error;
        if (!boss_practice_presets::Load(saved_plans[index].path, PlanCatalog(), draft, error)) {
            message = error; Tick(); return;
        }
        const auto boss = std::find_if(std::begin(targets), std::end(targets),
            [&](const Target& target) { return draft.layout.boss == target.key; });
        if (boss == std::end(targets)) { message = L"方案的 Boss 不在当前练习目录；草稿未改变。"; Tick(); return; }
        // Validate the exact destination before touching any controls.
        const auto candidates = LoadLayouts(config.catalog, *boss);
        const auto destination = std::find_if(candidates.begin(), candidates.end(), [&](const Layout& candidate) {
            return candidate.file == draft.layout.file && candidate.type == draft.layout.type &&
                candidate.variant == draft.layout.variant;
        });
        if (destination == candidates.end()) { message = L"方案布局当前不可用；草稿未改变。"; Tick(); return; }
        arrived = false;
        SendMessageW(H(boss_list), LB_SETCURSEL, boss - std::begin(targets), 0);
        if (!SelectBoss()) { message = L"方案布局刷新未完成；原配装清单仍保留，请重新打开后再载入。"; Tick(false); return; }
        const auto selected_layout = std::find_if(layouts.begin(), layouts.end(), [&](const Layout& entry) {
            return entry.variant == draft.layout.variant && entry.type == draft.layout.type && entry.file == draft.layout.file;
        });
        if (selected_layout == layouts.end()) { message = L"方案布局已经变化；原配装清单仍保留，请重新选择。"; Tick(false); return; }
        SendMessageW(H(layout_list), LB_SETCURSEL, selected_layout - layouts.begin(), 0);
        ui::SetText(H(plan_name), draft.name);
        ui::SetText(H(item_search), L""); ui::SetText(H(enemy_search), L"");
        FilterItems(); FilterEnemies();
        if (!ItemChoiceReady() || !EnemyChoiceReady()) {
            message = L"方案搜索列表尚未就绪；原配装清单未替换，请重新打开后再载入。";
            Tick(false); return;
        }
        bool enemy_found = draft.enemy.type == 0;
        for (std::size_t i = 0; i < enemy_filter.size(); ++i) {
            const auto& enemy = config.enemies[enemy_filter[i]];
            if (enemy.type == draft.enemy.type && enemy.variant == draft.enemy.variant && enemy.subtype == draft.enemy.subtype) {
                SendMessageW(H(enemy_list), LB_SETCURSEL, i, 0);
                enemy_found = true;
            }
        }
        if (!enemy_found) { message = L"方案的小怪资料已经变化；原配装清单未替换。"; Tick(false); return; }
        if (draft.enemy.type == 0) SendMessageW(H(enemy_list), LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        ui::SetText(H(enemy_count), std::to_wstring(draft.quantity));
        PrepareQueueEdit();
        queue = std::move(draft.items);
        RefreshQueue(false); SelectLayout();
        if (!queue_list_valid) {
            message = L"方案草稿已载入，但配装清单显示尚未恢复；未发送游戏指令，请重新打开练习场后再操作。";
            Tick(false); return;
        }
        message = L"已载入「" + draft.name + L"」草稿；尚未传送、添加道具或生成小怪。请按需要点击操作按钮。";
        Tick();
    }
    bool SelectBoss() {
        if (waiting_stage || await_arrival) return false;
        try {
        const int index = BossIndex();
        if (index < 0) return false;
        const bool same_boss = displayed_boss == index;
        const auto* previous = SelectedLayout();
        const int selected_variant = previous ? previous->variant : -1;
        const auto old_top = SendMessageW(H(layout_list), LB_GETTOPINDEX, 0, 0);
        const int top_variant = same_boss && layout_list_valid && old_top >= 0 &&
            old_top < static_cast<LRESULT>(layouts.size()) ? layouts[old_top].variant : -1;
        bool retained = false;
        auto next = LoadLayouts(config.catalog, targets[index], &retained);
        if (retained) message = L"房间资料重载未完成，当前显示上次成功读取的布局；请检查完整发布包后重新打开。";
        const bool changed = !same_boss || !layout_list_valid || next != layouts;
        std::vector<ui::StableListRow> rows;
        if (changed) for (const auto& layout : next)
            rows.push_back({L"布局 " + std::to_wstring(layout.variant) + L" · " +
                std::to_wstring(layout.width) + L"×" + std::to_wstring(layout.height),
                static_cast<LPARAM>(layout.variant) + 1});
        ListRedrawScope redraw(H(layout_list), changed);
        if (changed) {
            layouts.swap(next); displayed_boss = index;
            layout_list_valid = false;
            if (!UpdateAndVerifyRows(H(layout_list), rows)) {
                layouts.swap(next); layout_list_valid = false;
                SelectLayout();
                message = L"战斗布局列表刷新失败，未发送游戏指令；请重新选择 Boss 后再试。";
                Tick(false); return false;
            }
            layout_list_valid = true;
        }
        int selection = layouts.empty() ? -1 : 0, top = 0;
        if (same_boss) for (std::size_t i = 0; i < layouts.size(); ++i) {
            if (layouts[i].variant == selected_variant) selection = static_cast<int>(i);
            if (layouts[i].variant == top_variant) top = static_cast<int>(i);
        }
        if (SendMessageW(H(layout_list), LB_GETCURSEL, 0, 0) != selection)
            SendMessageW(H(layout_list), LB_SETCURSEL, selection, 0);
        if (!layouts.empty() && SendMessageW(H(layout_list), LB_GETTOPINDEX, 0, 0) != top)
            SendMessageW(H(layout_list), LB_SETTOPINDEX, top, 0);
        SelectLayout();
        return true;
        } catch (const std::exception&) {
            layout_list_valid = false; arrived = false;
            message = L"战斗布局读取或刷新未完成，未发送传送指令；请重新选择 Boss。";
            Tick(false); return false;
        }
    }
    void SelectLayout() {
        if (waiting_stage || await_arrival) return;
        const int index = BossIndex();
        if (index < 0) return;
        const auto& boss = targets[index];
        const auto* layout = SelectedLayout();
        const bool changed = !layout_rendered || rendered_boss != index ||
            rendered_layout.has_value() != (layout != nullptr) ||
            (layout && rendered_layout && *layout != *rendered_layout);
        if (!changed) { Tick(false); return; }
        std::optional<Layout> next_layout;
        if (layout) next_layout = *layout;
        std::wstring text = std::wstring(L"地点：") + boss.area + L"\r\n" + boss.note;
        if (layout) {
            const auto code = teleport::LayoutCommand(layout->variant, layout->type, layout->file);
            text += L"\r\n布局 " + std::to_wstring(layout->variant) + L" · " +
                std::to_wstring(layout->width) + L"×" + std::to_wstring(layout->height) +
                L" · 形状 " + std::to_wstring(layout->shape);
            if (!layout->enemies.empty()) text += L"\r\n原生敌人：" + layout->enemies;
            text += L"\r\n传送编码：" + Widen(code);
        } else text += L"\r\n没有找到经核对的布局；请使用含 room_catalog.tsv 的完整发布包。";
        if (arrived) {
            arrived = false;
            message = L"战斗布局选择已变化；追加实体前请重新传送并确认抵达。";
        }
        ui::SetText(H(detail), text);
        InvalidateRect(H(preview), nullptr, FALSE);
        rendered_layout = std::move(next_layout); rendered_boss = index; layout_rendered = true;
        Tick(false);
    }
    bool ApplyProjection(HWND list, std::vector<std::size_t>& projection,
                         std::vector<std::size_t>& next, bool& valid,
                         const ui::ProjectionPosition& position, bool force, bool enemy) {
        const bool changed = force || !valid || projection != next;
        std::vector<ui::StableListRow> rows;
        if (changed) {
            rows.reserve(next.size());
            for (const auto source : next)
                rows.push_back({enemy ? config.enemies[source].name : config.items[source].name,
                    static_cast<LPARAM>(source) + 1});
        }
        ListRedrawScope redraw(list, changed);
        if (changed) {
            projection.swap(next);
            valid = false;
            if (!UpdateAndVerifyRows(list, rows)) {
                projection.swap(next); valid = false;
                return false;
            }
            valid = true;
        }
        if (SendMessageW(list, LB_GETCURSEL, 0, 0) != position.selected)
            SendMessageW(list, LB_SETCURSEL, position.selected, 0);
        if (!projection.empty() && SendMessageW(list, LB_GETTOPINDEX, 0, 0) != position.top)
            SendMessageW(list, LB_SETTOPINDEX, position.top, 0);
        return true;
    }
    void ScheduleSearch(bool enemy) {
        (enemy ? enemy_search_dirty : item_search_dirty) = true;
        (enemy ? enemy_search_due : item_search_due) = GetTickCount64() + 140;
        if (!SetTimer(window, enemy ? 3 : 2, 140, nullptr) &&
            !ui::IsImeComposing(H(enemy ? enemy_search : item_search))) {
            if (enemy) FilterEnemies(std::nullopt, false); else FilterItems(-1, false);
        }
        Tick(false);
    }
    void ProcessSearches() {
        const auto now = GetTickCount64();
        if (item_search_dirty && now >= item_search_due && !ui::IsImeComposing(H(item_search)))
            FilterItems(-1, false);
        if (enemy_search_dirty && now >= enemy_search_due && !ui::IsImeComposing(H(enemy_search)))
            FilterEnemies(std::nullopt, false);
    }
    void FilterItems(int preserved_id = -1, bool tick = true, int preserved_top = -1, bool force = false) {
        if (filtering || ui::IsImeComposing(H(item_search))) return;
        filtering = true;
        try {
            const auto* chosen_item = SelectedItem();
            const auto* top = ItemAt(SendMessageW(H(item_list), LB_GETTOPINDEX, 0, 0));
            const int selected_id = preserved_id >= 0 ? preserved_id : deferred_item ? *deferred_item : chosen_item ? chosen_item->id : 0;
            const int top_id = preserved_top >= 0 ? preserved_top : deferred_item_top ? *deferred_item_top : top ? top->id : 0;
            deferred_item = selected_id; deferred_item_top = top_id;
            const auto query = Text(H(item_search));
            std::vector<std::size_t> next;
            std::optional<std::size_t> selected_source, top_source;
            next.reserve(config.items.size());
            for (std::size_t i = 0; i < config.items.size(); ++i) {
                const auto& item = config.items[i];
                if (item.id == selected_id) selected_source = i;
                if (item.id == top_id) top_source = i;
                if (!query.empty() && !Match(item.name, query) && !Match(std::to_wstring(item.id), query)) continue;
                next.push_back(i);
            }
            const bool recovered = !item_list_valid;
            if (!ApplyProjection(H(item_list), item_filter, next, item_list_valid,
                ui::RestoreProjectionPosition(next, selected_source, top_source), force, false))
                message = L"道具列表刷新失败，未改动配装清单；请重新搜索后再操作。";
            else {
                deferred_item.reset(); deferred_item_top.reset();
                if (recovered) message = L"道具列表已恢复，可以重新选择。";
            }
        } catch (const std::exception&) {
            item_list_valid = false;
            message = L"道具搜索未完成，配装清单仍保留；请重新搜索后再操作。";
        }
        KillTimer(window, 2); item_search_dirty = false; filtering = false;
        if (tick) Tick(false);
    }
    void FilterEnemies(std::optional<Enemy> preserved = std::nullopt, bool tick = true,
                       std::optional<Enemy> preserved_top = std::nullopt, bool force = false) {
        if (filtering || ui::IsImeComposing(H(enemy_search))) return;
        filtering = true;
        try {
            const auto* chosen_enemy = SelectedEnemy();
            const auto* top = EnemyAt(SendMessageW(H(enemy_list), LB_GETTOPINDEX, 0, 0));
            const Enemy previous = preserved ? *preserved : deferred_enemy ? *deferred_enemy : chosen_enemy ? *chosen_enemy : Enemy{};
            const Enemy previous_top = preserved_top ? *preserved_top : deferred_enemy_top ? *deferred_enemy_top : top ? *top : Enemy{};
            deferred_enemy = previous; deferred_enemy_top = previous_top;
            const auto query = Text(H(enemy_search));
            std::vector<std::size_t> next;
            std::optional<std::size_t> selected_source, top_source;
            next.reserve(config.enemies.size());
            for (std::size_t i = 0; i < config.enemies.size(); ++i) {
                const auto& enemy = config.enemies[i];
                if (std::tie(enemy.type, enemy.variant, enemy.subtype) ==
                    std::tie(previous.type, previous.variant, previous.subtype)) selected_source = i;
                if (std::tie(enemy.type, enemy.variant, enemy.subtype) ==
                    std::tie(previous_top.type, previous_top.variant, previous_top.subtype)) top_source = i;
                if (!query.empty() && !Match(enemy.name, query)) {
                    const auto code = std::to_wstring(enemy.type) + L"." +
                        std::to_wstring(enemy.variant) + L"." + std::to_wstring(enemy.subtype);
                    if (!Match(code, query)) continue;
                }
                next.push_back(i);
            }
            const bool recovered = !enemy_list_valid;
            if (!ApplyProjection(H(enemy_list), enemy_filter, next, enemy_list_valid,
                ui::RestoreProjectionPosition(next, selected_source, top_source), force, true))
                message = L"小怪列表刷新失败，未发送生成指令；请重新搜索后再操作。";
            else {
                deferred_enemy.reset(); deferred_enemy_top.reset();
                if (recovered) message = L"小怪列表已恢复，可以重新选择。";
            }
        } catch (const std::exception&) {
            enemy_list_valid = false;
            message = L"小怪搜索未完成，未发送生成指令；请重新搜索后再操作。";
        }
        KillTimer(window, 3); enemy_search_dirty = false; filtering = false;
        if (tick) Tick(false);
    }
    std::wstring QueueLabel(std::size_t index) const {
        const std::wstring name = ItemName(queue[index]) + L"  #" + std::to_wstring(queue[index]);
        if (queue != running_items) return L"未发送 · " + name;
        if (index < running_index) return L"已完成 · " + name;
        if (index == running_index && item_request_id != 0)
            return (item_outcome_unknown ? L"待核对 · " : L"在途回读 · ") + name;
        if (index == running_index && item_outcome_unknown) return L"待核对 · " + name;
        if (index < running_sent.size() && running_sent[index]) return L"未完成 · " + name;
        return L"未发送 · " + name;
    }
    void RefreshQueue(bool tick = true) {
        try {
        std::vector<std::wstring> labels;
        for (std::size_t i = 0; i < queue.size(); ++i) labels.push_back(QueueLabel(i));
        if (queue_list_valid && labels == painted_queue) { if (tick) Tick(); return; }
        const auto selected_index = SendMessageW(H(queue_list), LB_GETCURSEL, 0, 0);
        const auto top_index = SendMessageW(H(queue_list), LB_GETTOPINDEX, 0, 0);
        std::vector<ui::StableListRow> rows;
        for (std::size_t i = 0; i < labels.size(); ++i)
            rows.push_back({labels[i], static_cast<LPARAM>(i) + 1});
        ListRedrawScope redraw(H(queue_list));
        queue_list_valid = false;
        if (!UpdateAndVerifyRows(H(queue_list), rows)) {
            queue_list_valid = false;
            message = L"配装清单显示未完成，清单数据仍保留；后续道具不会自动发送，请重新打开后再操作。";
            if (tick) Tick(false);
            return;
        }
        queue_list_valid = true;
        const LRESULT selection = queue.empty() ? -1 : selected_index >= 0 &&
            selected_index < static_cast<LRESULT>(queue.size()) ? selected_index :
            static_cast<LRESULT>(queue.size() - 1);
        SendMessageW(H(queue_list), LB_SETCURSEL, selection, 0);
        if (!queue.empty() && top_index >= 0)
            SendMessageW(H(queue_list), LB_SETTOPINDEX,
                std::min(top_index, static_cast<LRESULT>(queue.size() - 1)), 0);
        painted_queue = std::move(labels);
        if (tick) Tick();
        } catch (const std::exception&) {
            queue_list_valid = false;
            message = L"配装清单显示未完成，清单数据和在途请求仍保留；后续道具不会自动发送，请重新打开后再操作。";
            if (tick) Tick(false);
        }
    }
    std::size_t PrepareQueueEdit() {
        // Editing a partial loadout starts from only the uncompleted portion;
        // it must not silently re-add items already acknowledged by the game.
        const std::size_t completed = queue == running_items ? running_index : 0;
        if (completed <= queue.size()) queue.erase(queue.begin(), queue.begin() + completed);
        running_items.clear(); running_sent.clear(); running_index = 0; retry_available = false;
        queue_stop_requested = false;
        return completed;
    }
    void AddToQueue() {
        if (!queue_list_valid) { message = L"配装清单显示尚未恢复，请重新打开练习场后再操作。"; Tick(false); return; }
        if (!ItemChoiceReady()) { message = L"道具搜索结果尚未就绪，请等待搜索完成后再选择。"; Tick(false); return; }
        const auto* item = SelectedItem();
        if (!item || running || item_outcome_unknown) return;
        PrepareQueueEdit();
        if (queue.size() >= 8) { message = L"配装清单最多 8 件；先移除一件。"; Tick(); return; }
        queue.push_back(item->id);
        RefreshQueue();
    }
    void RemoveFromQueue() {
        if (!queue_list_valid || running || item_outcome_unknown) return;
        const auto index = SendMessageW(H(queue_list), LB_GETCURSEL, 0, 0);
        if (index < 0 || index >= static_cast<LRESULT>(queue.size())) return;
        const auto completed = PrepareQueueEdit();
        if (static_cast<std::size_t>(index) >= completed)
            queue.erase(queue.begin() + index - completed);
        RefreshQueue();
    }
    bool SameSession(const ViewState& state) const { return state.session != 0 && state.session == session; }
    std::wstring CommonActionReason(const ViewState& state) const {
        if (!state.connected || state.session == 0) return L"尚未连接代理；请在主窗口连接游戏代理。";
        if (!state.active) return L"请先进入一局游戏，等待角色状态回读。";
        if (!state.advanced) return L"写入命令已停止，请重新连接代理。";
        if (!HasRoomContext(state)) return L"楼层信息尚未回读；保持游戏运行后再试。";
        if (IsGreedMode(state)) return L"当前是贪婪模式；此页的 Boss 布局适用于普通或困难模式。";
        if (state.busy || running || waiting_stage) return L"上一项操作还在等待游戏结果；请等待，或停止后续发送。";
        if (item_outcome_unknown) return L"上一件道具的结果未确认；为避免重复添加，请先核对游戏。";
        return {};
    }
    std::wstring ActionReason(int action, const ViewState& state) const {
        if (action == plan_save && !EnemyChoiceReady()) return L"小怪搜索结果尚未就绪；完成后才能保存当前选择。";
        if (action == plan_save) return SelectedLayout()
            ? L"另存 Boss、现有布局、最多 8 件道具和小怪选择；只保存草稿，不执行游戏操作，也不覆盖旧方案。"
            : L"请先选择一个现有 Boss 布局，再填写方案名称。";
        if (action == plan_load) {
            if (!plans_valid) return L"方案列表刷新未完成；请重新打开练习场后再载入。";
            if (running || waiting_stage || await_arrival || item_outcome_unknown || item_request_id != 0)
                return L"当前请求结果未确认；完成后才能载入另一份草稿。";
            return saved_plans.empty() ? L"还没有可用的保存方案；先为当前草稿填写名称并另存。"
                : L"仅恢复选择和配装清单；不会传送、添加道具或生成小怪。";
        }
        if (const auto reason = CommonActionReason(state); !reason.empty()) return reason;
        if (action == pedestal_button && !ItemChoiceReady()) return L"道具搜索结果尚未就绪；完成后再选择要生成的底座。";
        if (action == enemy_button && !EnemyChoiceReady()) return L"小怪搜索结果尚未就绪；完成后再选择要生成的怪物。";
        if (action == teleport_button) {
            if (await_arrival) return L"本次传送还在等待抵达确认；请先核对游戏画面。";
            if (!state.teleport_ready) return L"当前代理暂不具备房间传送能力；请查看主窗口的代理诊断。";
            if (!SelectedLayout()) return L"没有可用的离线布局；请使用包含房间目录的完整发布包。";
            return L"直接进入选中的战斗房；跨章节时会先切楼层。此操作会改变当前游戏流程。";
        }
        if (action == arrived_button) {
            if (!await_arrival) return L"先传送到选择的战斗房，再确认抵达。";
            const auto* destination = teleport::GetStage(pending_route);
            if (!SameSession(state) || !TeleportReady(state) || !teleport_accepted ||
                !destination || state.stage != destination->number || state.stage_type != destination->type ||
                state.room_type != pending_layout.type || state.sequence <= sent_sequence)
                return L"还没有取得本次传送成功结果及目标楼层、房型回读；请保持游戏运行。";
            return L"核对游戏画面中的 Boss 和布局后确认抵达；不要求代理已支持生成底座或小怪。";
        }
        if (await_arrival) return L"请先核对游戏画面，并点击“我已在游戏中确认抵达”。";
        if (action == add_button) {
            if (!queue_list_valid) return L"配装清单显示未完成；请重新打开后核对清单，再添加到角色。";
            if (!state.add_ready) return L"当前代理暂不能添加道具；请查看主窗口的代理诊断。";
            if (!config.read_item_count) return L"道具数量回读尚不可用；无法安全核对每件道具。";
            if (queue.empty()) return L"先从道具列表选择道具，加入配装清单。";
            return L"给当前角色逐件添加清单道具；每件取得结果和实际数量回读后才继续。";
        }
        if (!SameRoom(state)) return L"请先传送并确认抵达；底座和小怪只会生成在确认过的当前房间。";
        if (!state.spawn_ready) return L"已经可以传送和确认抵达，但当前代理暂不能生成实体；请查看主窗口的代理诊断。";
        if (action == pedestal_button && !SelectedItem()) return L"请从道具列表选一个道具。";
        if (action == enemy_button) {
            if (!SelectedEnemy()) return L"请从小怪列表选一个怪物。";
            int quantity = 0;
            if (!ReadQuantity(quantity)) return L"小怪数量必须为 1–16，请修正数量输入。";
        }
        return action == pedestal_button ? L"在确认过的当前战斗房生成一个所选道具底座，不直接加入背包。"
            : L"在确认过的当前战斗房生成所选小怪；小怪会立即行动。";
    }
    void Teleport() {
        const int index = BossIndex();
        const auto* layout = SelectedLayout();
        if (index < 0 || !layout || !config.read || !config.teleport || running ||
            waiting_stage || await_arrival || item_outcome_unknown) return;
        auto state = config.read();
        if (!TeleportReady(state) || state.busy) return;
        const Target boss = targets[index];
        const Layout destination = *layout;
        const auto* stage = teleport::GetStage(boss.route);
        if (!stage || teleport::LayoutCommand(destination.variant, destination.type,
            destination.file).empty()) return;
        const bool cross = state.stage != stage->number || state.stage_type != stage->type;
        std::wstring warning = std::wstring(L"即将在当前游戏中直接进入「") + boss.name +
            L"」的原生战斗布局 " + std::to_wstring(destination.variant) + L"。\r\n\r\n";
        if (cross) warning += std::wstring(L"会先切换至「") + stage->name +
            L"」，等楼层状态回读，再进入战斗房。切楼层无法撤销。\r\n\r\n";
        warning += L"这不是独立练习存档，可能跳过剧情、改变本局流程或触发结局。请先备份存档。仅用于单人普通局，不用于每日挑战或联机。";
        const auto boundary_generation = run_boundary_generation;
        if (MessageBoxW(window, warning.c_str(), L"确认直接传送", MB_YESNO |
            MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        const auto confirmed = config.read();
        if (boundary_generation != run_boundary_generation ||
            !TeleportReady(confirmed) || confirmed.busy || confirmed.session != state.session ||
            confirmed.stage != state.stage || confirmed.stage_type != state.stage_type ||
            confirmed.room != state.room) {
            message = L"确认期间游戏状态已变化；请重新尝试。"; Tick(); return;
        }
        arrived = false; await_arrival = false; session = confirmed.session;
        teleport_stop_requested = false;
        teleport_request_id = 0; teleport_accepted = false;
        std::wstring error;
        const bool sent = cross ? config.teleport(boss.route, teleport::stage, 0, 0, error,
            &teleport_request_id) :
            config.teleport(destination.variant, teleport::layout,
                destination.type, destination.file, error, &teleport_request_id);
        if (!sent || teleport_request_id == 0) {
            message = L"传送未开始：" + (error.empty() ? L"请求编号不可用，请重新连接代理。" : error);
            Tick(); return;
        }
        pending_route = boss.route; pending_layout = destination;
        waiting_stage = cross; await_arrival = !cross;
        started = GetTickCount64(); sent_sequence = confirmed.sequence;
        message = cross ? L"正在切换楼层；恢复游戏运行后会继续进入战斗布局。" :
            L"战斗房指令已发送；请在游戏中确认到达，再点击确认抵达。";
        Tick();
    }
    void ConfirmArrival() {
        if (!await_arrival || waiting_stage || !config.read) return;
        const auto state = config.read();
        const auto* destination_stage = teleport::GetStage(pending_route);
        if (!SameSession(state) || !TeleportReady(state) || state.busy ||
            !teleport_accepted || !destination_stage ||
            state.stage != destination_stage->number || state.stage_type != destination_stage->type ||
            state.room_type != pending_layout.type ||
            state.sequence <= sent_sequence) {
            message = L"抵达未确认：" + ActionReason(arrived_button, state); Tick(); return;
        }
        const auto boundary_generation = run_boundary_generation;
        // The explicitly named button is already the user's arrival confirmation.
        // Keep fresh room/session checks, not a second modal asking the same thing.
        const auto checked = config.read();
        if (boundary_generation != run_boundary_generation || !await_arrival ||
            !SameSession(checked) || !TeleportReady(checked) || checked.busy ||
            checked.stage != state.stage || checked.stage_type != state.stage_type ||
            checked.room != state.room || checked.room_type != state.room_type) {
            message = L"确认期间房间或模式已变化；抵达确认未生效。"; Tick(); return;
        }
        arrived = true; await_arrival = false;
        arrived_room = checked.room; arrived_stage = checked.stage;
        arrived_stage_type = checked.stage_type;
        message = checked.spawn_ready ? L"已由你确认抵达；底座和小怪只会在当前房间生成。" :
            L"已由你确认抵达；当前代理暂不支持生成实体，不影响本次传送确认。";
        Tick();
    }
    void ApplyQueue() {
        if (!queue_list_valid || queue.empty() || running || item_outcome_unknown || !config.read ||
            !config.item || !config.read_item_count) return;
        const auto state = config.read();
        if (!state.add_ready || state.busy) return;
        const bool resume = retry_available && queue == running_items;
        if (resume && (state.session != queue_session || state.player != queue_player)) {
            message = L"配装目标角色或本局连接已变化；不自动补发，请重新整理清单。";
            Tick(); return;
        }
        const std::size_t first = resume ? running_index : 0;
        std::wstring names;
        for (std::size_t i = first; i < queue.size(); ++i) names += L"· " + ItemName(queue[i]) +
            L" (#" + std::to_wstring(queue[i]) + L")\r\n";
        const std::wstring warning = (resume ? L"仅补充未完成的道具；已经完成的不会重复添加：\r\n" :
            L"将按顺序直接给当前选中角色添加这些道具：\r\n") +
            names + L"\r\n每件等待游戏回读后才继续；中途连接变化会停止。拾取效果可能改变本局。继续吗？";
        const auto boundary_generation = run_boundary_generation;
        if (MessageBoxW(window, warning.c_str(), L"确认添加配装", MB_YESNO |
            MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        const auto checked = config.read();
        if (boundary_generation != run_boundary_generation) {
            message = L"确认期间本局或连接已变化；配装未开始，清单仍保留为草稿。";
            Tick(false); return;
        }
        if (!checked.add_ready || checked.busy || checked.session != state.session ||
            checked.player != state.player) return;
        queue_session = checked.session;
        if (!resume) {
            running_items = queue; running_index = 0;
            running_sent.assign(running_items.size(), false);
        }
        queue_player = checked.player;
        running = true; retry_available = false; item_request_id = 0;
        queue_stop_requested = false;
        item_result.reset(); item_sent_sequence = 0; last_sent = 0;
        message = L"正在逐件添加并核对道具数量，请保持游戏运行。";
        Tick();
    }
    void StopFutureSends() {
        // An already-issued command cannot be recalled. Preserve its request
        // id and readback route, and suppress only work not yet sent.
        if (running && !queue_stop_requested) {
            queue_stop_requested = true;
            if (item_request_id != 0) {
                const auto unsent = running_items.size() - running_index - 1;
                message = L"已停止后续发送 · 当前道具指令仍在途，将继续核对结果；未发送 " +
                    std::to_wstring(unsent) + L" 项。已执行的道具不会撤销。";
                RefreshQueue(false);
            } else {
                StopQueue(L"由你停止，本项尚未发送", true, false);
            }
        }
        if (waiting_stage && !teleport_stop_requested) {
            teleport_stop_requested = true;
            message = L"已停止后续发送 · 切楼层指令仍在途，将继续回读；后续战斗房不会发送。切楼层不会撤销。";
        }
        Tick();
    }
    void SpawnPedestal() {
        if (!ItemChoiceReady()) { message = L"道具搜索结果尚未就绪，未发送底座生成指令。"; Tick(false); return; }
        const auto* item = SelectedItem();
        if (!item || !arrived || !config.read || !config.item) return;
        auto state = config.read();
        if (!state.spawn_ready || state.busy || !SameRoom(state)) return;
        const auto target_player = state.player;
        const int id = item->id;
        const std::wstring item_name = item->name;
        const auto boundary_generation = run_boundary_generation;
        state = config.read();
        if (boundary_generation != run_boundary_generation ||
            !state.spawn_ready || state.busy || !SameRoom(state) || state.player != target_player) {
            message = L"发送前房间或目标角色已变化；底座未生成。"; Tick(); return;
        }
        std::wstring error;
        message = config.item(id, true, error, nullptr) ?
            L"「" + item_name + L"」底座 · 已发送，等待游戏确认。" : L"底座生成未发送：" + error;
        Tick();
    }
    void SpawnEnemy() {
        if (!EnemyChoiceReady()) { message = L"小怪搜索结果尚未就绪，未发送生成指令。"; Tick(false); return; }
        const auto* enemy = SelectedEnemy();
        if (!enemy || !arrived || !config.read || !config.enemy) return;
        auto state = config.read();
        if (!state.spawn_ready || state.busy || !SameRoom(state)) return;
        const auto target_player = state.player;
        int quantity = 0;
        if (!ReadQuantity(quantity)) {
            message = L"小怪数量必须为 1–16。"; Tick(); return;
        }
        const Enemy picked = *enemy;
        const std::wstring warning = L"将在当前战斗房、玩家右侧生成「" + picked.name +
            L"」×" + std::to_wstring(quantity) + L"。小怪会立即行动，操作不可自动撤销。继续吗？";
        const auto boundary_generation = run_boundary_generation;
        if (MessageBoxW(window, warning.c_str(), L"确认生成小怪",
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        state = config.read();
        if (boundary_generation != run_boundary_generation ||
            !state.spawn_ready || state.busy || !SameRoom(state) || state.player != target_player) {
            message = L"确认期间房间或目标角色已变化；小怪未生成。"; Tick(); return;
        }
        std::wstring error;
        message = config.enemy(picked.type, picked.variant, picked.subtype,
            static_cast<int>(quantity), error) ?
            L"小怪生成指令已发送；请在游戏中确认。" : L"小怪生成未发送：" + error;
        Tick();
    }
    bool SameRoom(const ViewState& state) const {
        return arrived && SameSession(state) && HasRoomContext(state) &&
            state.active && state.advanced && !IsGreedMode(state) &&
            state.stage == arrived_stage &&
            state.stage_type == arrived_stage_type && state.room == arrived_room;
    }
    void OnRunBoundary() {
        // The mutation service can be idle between two private queue items.
        // A boundary must invalidate this workflow regardless of its busy flag.
        // The generation also prevents a modal confirmation from rearming it.
        ++run_boundary_generation;
        const bool had_work = running || retry_available || item_outcome_unknown ||
            item_request_id != 0 || !running_items.empty() || waiting_stage ||
            await_arrival || arrived || teleport_request_id != 0;
        const bool item_uncertain = item_outcome_unknown || item_request_id != 0;
        const bool teleport_uncertain = waiting_stage || await_arrival ||
            (teleport_request_id != 0 && !teleport_accepted);
        const auto completed = running_index;
        const auto total = running_items.size();
        running = false; retry_available = false; item_outcome_unknown = false;
        queue_stop_requested = false; teleport_stop_requested = false;
        waiting_stage = false; await_arrival = false; arrived = false;
        teleport_accepted = false;
        item_request_id = 0; teleport_request_id = 0; item_result.reset();
        queue_session = 0; queue_player = 0; session = 0;
        item_sent_sequence = 0; sent_sequence = 0; item_before_count = -1;
        started = 0; last_sent = 0;
        pending_route = 0; pending_layout = {};
        arrived_room = 0; arrived_stage = 0; arrived_stage_type = 0;
        running_items.clear(); running_sent.clear(); running_index = 0;
        if (had_work) {
            message = L"本局或连接已变化 · 旧配装队列、后续传送和抵达确认已停止。";
            if (total != 0) message += L"旧配装已确认 " + std::to_wstring(completed) +
                L"/" + std::to_wstring(total) + L" 项。";
            if (item_uncertain) message += L"最后一项道具结果未确认，不能用新局数据核对。";
            if (teleport_uncertain) message += L"已发送传送的实际抵达位置未确认。";
            message += L"已发送指令不能撤回，不会自动补发；清单与选择保留为草稿，请核对后重新应用。";
        }
        RefreshQueue(false);
        Tick(false);
    }
    void StopQueue(const std::wstring& reason, bool can_retry, bool uncertain,
                   const std::wstring& stopped_item = {}) {
        const bool was_sent = running_index < running_sent.size() && running_sent[running_index];
        running = false; retry_available = can_retry;
        item_outcome_unknown = uncertain;
        const auto name = !stopped_item.empty() ? stopped_item :
            running_index < running_items.size() ? ItemName(running_items[running_index]) : L"最后一项";
        const auto remaining = running_items.size() > running_index
            ? running_items.size() - running_index - (was_sent ? 1 : 0) : 0;
        message = L"配装已停止 · 已完成 " + std::to_wstring(running_index) + L"/" +
            std::to_wstring(running_items.size()) + L"；「" + name + L"」：" + reason +
            L"；未发送 " + std::to_wstring(remaining) + L" 项。";
        if (can_retry) message += L"可仅补未完成项，不会重复添加已完成道具。";
        if (uncertain) message += L"本项结果未确认，不会自动重发，请先核对游戏。";
        if (!uncertain) {
            item_request_id = 0; item_result.reset(); last_sent = 0;
        }
        RefreshQueue(false);
    }
    void CompleteQueueItem() {
        ++running_index; item_request_id = 0; item_result.reset(); last_sent = 0;
        item_outcome_unknown = false;
        RefreshQueue(false);
        if (running_index == running_items.size()) {
            running = false; retry_available = false;
            message = L"配装完成 · " + std::to_wstring(running_index) +
                L" 件均已收到成功结果并核对实际持有数量。";
        } else if (running) {
            if (queue_stop_requested) {
                running = false; retry_available = true;
                message = L"在途道具已确认 · 已完成 " + std::to_wstring(running_index) + L"/" +
                    std::to_wstring(running_items.size()) + L"；后续 " +
                    std::to_wstring(running_items.size() - running_index) +
                    L" 项未发送。可仅补未完成项，已执行的道具不会撤销。";
            } else {
                message = L"已确认 " + std::to_wstring(running_index) + L"/" +
                    std::to_wstring(running_items.size()) + L"；准备下一件。";
            }
        }
        if (!queue_list_valid) {
            if (running) StopQueue(L"清单显示未完成，下一件未发送；请重新打开后核对清单", true, false);
            else message += L"清单显示尚未恢复，请重新打开练习场查看。";
        }
    }
    void TickQueue(const ViewState& state) {
        if (queue_session != 0 && state.connected && state.session != 0 &&
            state.session != queue_session) {
            // The old pipe session can no longer provide this request's
            // result. Retire its wait state without replaying any commands.
            // Keep the visible checklist as an editable, explicitly applied
            // draft for the new session, not an automatic retry queue.
            const bool uncertain = item_outcome_unknown || item_request_id != 0;
            const auto completed = running_index;
            const auto total = running_items.size();
            running = false; retry_available = false; item_outcome_unknown = false;
            queue_stop_requested = false;
            item_request_id = 0; item_result.reset(); last_sent = 0;
            item_sent_sequence = 0; item_before_count = -1;
            queue_session = 0;
            running_items.clear(); running_sent.clear(); running_index = 0;
            message = L"连接已更换 · 旧配装已确认 " + std::to_wstring(completed) +
                L"/" + std::to_wstring(total) + L" 项。";
            if (uncertain) message += L"旧连接中最后一项结果未确认。";
            message += L"旧请求已停止等待，不会自动补发；清单已恢复为草稿，可编辑或移除后重新开始。";
            RefreshQueue(false);
            return;
        }
        if (!running && !item_outcome_unknown) return;
        if (state.session != queue_session || !state.connected || !state.active ||
            !state.advanced || state.player != queue_player) {
            // A result from a different run cannot establish the count in this
            // run. Never offer an automatic replay after losing the target.
            if (running) StopQueue(L"连接或目标角色变化", false, item_request_id != 0);
            return;
        }
        if (item_request_id != 0) {
            if (item_result && !state.busy && state.sequence > item_sent_sequence) {
                const auto& result = *item_result;
                int current = -1;
                const bool count_available = config.read_item_count &&
                    config.read_item_count(queue_session, queue_player,
                        running_items[running_index], current) && current >= 0;
                const bool success = result.status == ERROR_SUCCESS &&
                    result.before_count == item_before_count &&
                    result.after_count == item_before_count + 1;
                if (count_available && success && current >= result.after_count) {
                    const bool late = item_outcome_unknown;
                    CompleteQueueItem();
                    if (late && running_index < running_items.size()) {
                        retry_available = true;
                        message = L"延迟结果已确认 · 已完成 " + std::to_wstring(running_index) +
                            L"/" + std::to_wstring(running_items.size()) +
                            L"；后续未发送，可仅补剩余道具。";
                    }
                    return;
                }
                if (count_available && !success) {
                    const auto name = ItemName(running_items[running_index]);
                    const auto reason = result.status != ERROR_SUCCESS
                        ? L"失败，状态码 " + std::to_wstring(result.status)
                        : L"命令结果未通过道具数量验证";
                    if (current >= item_before_count + 1) {
                        // The game did change despite an error. Count that
                        // item only after a real snapshot, then stop; retries
                        // must not add the same item a second time.
                        CompleteQueueItem();
                        StopQueue(reason + L"，但实际数量已增加",
                            running_index < running_items.size(), false, name);
                    } else if (current == item_before_count) {
                        StopQueue(reason + L"，实际数量未增加", true, false, name);
                    } else {
                        StopQueue(reason + L"，持有数量同时发生其他变化", false, true, name);
                    }
                    return;
                }
            }
            if (running && last_sent != 0 && GetTickCount64() - last_sent > 12000)
                StopQueue(L"12 秒内未取得完整结果与数量回读", false, true);
            return;
        }
        if (!running || running_index >= running_items.size() || state.busy || !state.add_ready) return;
        if (!queue_list_valid) {
            StopQueue(L"配装清单显示未完成，本项未发送；请重新打开后核对清单", true, false);
            return;
        }
        if (queue_stop_requested) {
            StopQueue(L"由你停止，本项尚未发送", true, false);
            return;
        }
        const int id = running_items[running_index];
        int before = -1;
        if (!config.read_item_count || !config.read_item_count(queue_session, queue_player, id, before) ||
            before < 0) {
            StopQueue(L"该角色的道具数量尚未回读，本项未发送", true, false);
            return;
        }
        std::wstring error;
        std::uint64_t request = 0;
        if (!config.item(id, false, error, &request)) {
            StopQueue(error.empty() ? L"请求未发送" : error, true, false);
            return;
        }
        running_sent[running_index] = true;
        if (request == 0) {
            StopQueue(L"请求编号不可用，不能核对结果", false, true);
            return;
        }
        item_request_id = request; item_before_count = before;
        item_sent_sequence = state.sequence; item_result.reset(); last_sent = GetTickCount64();
        message = L"正在添加「" + ItemName(id) + L"」 · 已完成 " +
            std::to_wstring(running_index) + L"/" + std::to_wstring(running_items.size()) +
            L"；等待本次请求结果与道具数量回读。";
        RefreshQueue(false);
    }
    void OnCommandResult(const isaac_lens::CommandResultPacket& packet, bool payload_matches) {
        bool matched = false;
        if (packet.request_id != 0 && packet.request_id == item_request_id) {
            matched = true;
            if (!payload_matches || running_index >= running_items.size() ||
                packet.command != isaac_lens::CommandType::add_collectible ||
                packet.player_index != static_cast<std::int32_t>(queue_player) ||
                packet.item_id != running_items[running_index]) {
                item_result.reset();
                StopQueue(L"返回参数与请求不一致，无法确认本项结果", false, true);
            } else if (packet.status != ERROR_IO_PENDING) {
                item_result = packet;
            }
        }
        if (packet.request_id != 0 && packet.request_id == teleport_request_id) {
            matched = true;
            if (!payload_matches || packet.command != isaac_lens::CommandType::room_teleport) {
                teleport_accepted = false; arrived = false;
                waiting_stage = false; await_arrival = false; teleport_request_id = 0;
                message = L"传送返回参数与请求不一致，结果未确认；后续进入房间与追加实体已停止。";
            } else if (packet.status != ERROR_IO_PENDING) {
                teleport_accepted = packet.status == ERROR_SUCCESS;
                if (!teleport_accepted) {
                    waiting_stage = false; await_arrival = false; teleport_request_id = 0;
                    const std::wstring reason = packet.status == ERROR_INVALID_STATE
                        ? L"当前模式或楼层不适用此 Boss 布局，本步未执行"
                        : packet.status == ERROR_NOT_READY
                        ? L"当前模式或房间尚未确认，本步未执行" : L"传送失败";
                    message = reason + L" · 状态码 " + std::to_wstring(packet.status) +
                        L"；后续进入房间与追加实体不会继续。";
                }
            }
        }
        if (matched) Tick();
    }
    void Tick(bool advance_requests = true) {
        ProcessSearches();
        if (!config.read || !H(status)) return;
        const auto state = config.read();
        if (arrived && !SameRoom(state)) {
            arrived = false;
            message = L"游戏已离开确认过的房间；追加底座或小怪前请重新传送。";
        }
        if (waiting_stage && advance_requests) {
            const auto* stage = teleport::GetStage(pending_route);
            if (!SameSession(state) || !state.connected || !state.active || !state.advanced ||
                IsGreedMode(state)) {
                if (teleport_stop_requested && SameSession(state)) {
                    message = L"已停止后续发送 · 当前局内回读暂不可用；仍保留切楼层请求结果，不会发送战斗房。";
                } else {
                    waiting_stage = false; teleport_request_id = 0;
                    message = L"连接或游戏状态变化；已发送的切楼层结果未确认，后续传送已停止。";
                }
            } else if (stage && state.stage == stage->number && state.stage_type == stage->type &&
                TeleportReady(state) && teleport_accepted && !state.busy &&
                state.sequence > sent_sequence && GetTickCount64() - started > 1500) {
                waiting_stage = false;
                if (teleport_stop_requested) {
                    teleport_request_id = 0;
                    message = L"切楼层结果已确认 · 后续战斗房未发送；已执行的切楼层不会撤销。";
                } else {
                    std::wstring error;
                    teleport_accepted = false; teleport_request_id = 0;
                    if (config.teleport(pending_layout.variant, teleport::layout,
                        pending_layout.type, pending_layout.file, error, &teleport_request_id) &&
                        teleport_request_id != 0) {
                        await_arrival = true; sent_sequence = state.sequence;
                        started = GetTickCount64();
                        message = L"目标楼层已回读，正在进入战斗房；等待本次传送结果。";
                    } else message = L"已切楼层，但战斗房请求未建立：" +
                        (error.empty() ? L"请求编号不可用" : error);
                }
            } else if (GetTickCount64() - started > 30000) {
                if (teleport_stop_requested) {
                    message = L"已停止后续发送 · 30 秒内未确认切楼层结果，仍继续回读；战斗房未发送，不会自动重发。";
                } else {
                    waiting_stage = false; teleport_request_id = 0;
                    message = L"30 秒未取得本次结果与目标楼层回读；后续传送已停止。";
                }
            }
        }
        const auto* destination_stage = teleport::GetStage(pending_route);
        const bool arrival_readback = await_arrival && SameSession(state) &&
            TeleportReady(state) && teleport_accepted && !state.busy &&
            destination_stage && state.stage == destination_stage->number &&
            state.stage_type == destination_stage->type && state.room_type == pending_layout.type &&
            state.sequence > sent_sequence;
        if (await_arrival && advance_requests) {
            if (!SameSession(state) || !state.connected || !state.active || !state.advanced ||
                IsGreedMode(state)) {
                await_arrival = false; teleport_request_id = 0;
                message = L"连接或模式变化；抵达确认已取消。";
            } else if (arrival_readback) {
                // Room type and chapter can be verified from the current
                // protocol, but it does not expose the layout variant. Keep
                // the existing visual confirmation instead of claiming that
                // an arbitrary heartbeat proved arrival at this exact layout.
                message = L"目标楼层与房型已回读；请在游戏中核对 Boss 和布局，再确认抵达。";
            } else if (GetTickCount64() - started > 30000) {
                await_arrival = false; teleport_request_id = 0;
                message = L"30 秒未回读到目标楼层与房型；抵达未确认，请恢复游戏后重新尝试。";
            }
        }
        if (advance_requests) TickQueue(state);
        const bool idle = !state.busy && !running && !waiting_stage && !item_outcome_unknown;
        const bool action_idle = idle && !await_arrival;
        ui::SetControlEnabled(H(boss_list), !waiting_stage && !await_arrival);
        ui::SetControlEnabled(H(layout_list), layout_list_valid && !waiting_stage && !await_arrival);
        ui::SetControlEnabled(H(teleport_button), action_idle && TeleportReady(state) && SelectedLayout());
        ui::SetControlEnabled(H(arrived_button), idle && await_arrival &&
            arrival_readback);
        const auto uncompleted = queue == running_items ? queue.size() - running_index : queue.size();
        ui::SetControlEnabled(H(queue_button), !running && !item_outcome_unknown &&
            queue_list_valid && ItemChoiceReady() && SelectedItem() && uncompleted < 8);
        ui::SetControlEnabled(H(remove_button), queue_list_valid && !running && !item_outcome_unknown && !queue.empty());
        ui::SetControlEnabled(H(stop_button), (running && !queue_stop_requested) ||
            (waiting_stage && !teleport_stop_requested));
        ui::SetControlEnabled(H(add_button), queue_list_valid && action_idle && state.add_ready && config.read_item_count &&
            !queue.empty() && (!retry_available || uncompleted > 0));
        ui::SetText(H(add_button), retry_available ? L"仅补未完成道具" :
            queue == running_items && running_index == queue.size() && !queue.empty()
                ? L"再次添加整份清单" : L"依次添加到角色");
        ui::SetControlEnabled(H(pedestal_button), action_idle && state.spawn_ready &&
            SameRoom(state) && ItemChoiceReady() && SelectedItem());
        int quantity = 0;
        ui::SetControlEnabled(H(enemy_button), action_idle && state.spawn_ready &&
            SameRoom(state) && EnemyChoiceReady() && SelectedEnemy() && ReadQuantity(quantity));
        ui::SetControlEnabled(H(plan_save), EnemyChoiceReady() && SelectedLayout() != nullptr);
        ui::SetControlEnabled(H(plan_load), !running && !waiting_stage && !await_arrival &&
            !item_outcome_unknown && item_request_id == 0 && plans_valid && !saved_plans.empty());
        const std::wstring prefix = !state.connected ? L"未连接代理 · " :
            !state.active ? L"请先进入游戏 · " :
            !state.advanced ? L"写入命令已停止 · " :
            !HasRoomContext(state) ? L"楼层尚未回读 · " :
            IsGreedMode(state) ? L"贪婪模式不适用此页 Boss 布局 · " :
            !HasModeContext(state) ? L"模式尚未回读 · 传送前会确认是否适用普通布局 · " : L"游戏已连接 · ";
        ui::SetText(H(status), prefix + message);
    }
    void Draw(const DRAWITEMSTRUCT& item) {
        if (item.CtlID == preview) {
            FillRect(item.hDC, &item.rcItem, field);
            const auto* layout = SelectedLayout();
            SetBkMode(item.hDC, TRANSPARENT); SetTextColor(item.hDC, muted);
            SelectObject(item.hDC, font);
            RECT caption = item.rcItem; caption.left += Scale(9); caption.top += Scale(4);
            DrawTextW(item.hDC, L"离线布局示意 · 红：敌人  金：掉落  灰：其他", -1,
                &caption, DT_SINGLELINE | DT_TOP | DT_END_ELLIPSIS);
            if (!layout || layout->points.empty()) return;
            const double cell = std::min(double(item.rcItem.right - item.rcItem.left - Scale(26)) / layout->width,
                double(item.rcItem.bottom - item.rcItem.top - Scale(35)) / layout->height);
            const int ox = item.rcItem.left + static_cast<int>((item.rcItem.right - item.rcItem.left - layout->width * cell) / 2);
            const int oy = item.rcItem.top + Scale(29);
            RECT border{ox, oy, ox + static_cast<int>(layout->width * cell),
                oy + static_cast<int>(layout->height * cell)};
            HBRUSH dc_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
            SetDCBrushColor(item.hDC, muted);
            FrameRect(item.hDC, &border, dc_brush);
            COLORREF last_color = CLR_INVALID;
            for (const auto& point : layout->points) {
                const int x = point.x, y = point.y, kind = point.type;
                RECT dot{ox + static_cast<int>(x * cell), oy + static_cast<int>(y * cell),
                    ox + static_cast<int>((x + 0.65) * cell) + 1,
                    oy + static_cast<int>((y + 0.65) * cell) + 1};
                const COLORREF dot_color = kind >= 10 && kind < 1000 ? red :
                    kind == 5 ? RGB(225, 180, 90) : RGB(119, 103, 89);
                if (dot_color != last_color) {
                    SetDCBrushColor(item.hDC, dot_color);
                    last_color = dot_color;
                }
                FillRect(item.hDC, &dot, dc_brush);
            }
            return;
        }
        const bool list = item.CtlID == boss_list || item.CtlID == layout_list ||
            item.CtlID == item_list || item.CtlID == queue_list || item.CtlID == enemy_list;
        if (!list) {
            const auto role = item.CtlID == teleport_button || item.CtlID == add_button
                ? ui::controls::ButtonRole::primary
                : item.CtlID == remove_button || item.CtlID == stop_button
                ? ui::controls::ButtonRole::danger : ui::controls::ButtonRole::neutral;
            ui::controls::DrawControlButton(item, font, role);
            return;
        }
        const bool disabled = (item.itemState & ODS_DISABLED) != 0;
        SetDCBrushColor(item.hDC, (item.itemState & ODS_SELECTED) ? selected : surface);
        FillRect(item.hDC, &item.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        if (list && item.itemID == static_cast<UINT>(-1)) return;
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, disabled ? muted : ink);
        SelectObject(item.hDC, font);
        RECT rect = item.rcItem;
        rect.left += list ? Scale(9) : 0;
        rect.right -= list ? Scale(7) : 0;
        wchar_t label_buf[128]{};
        const wchar_t* label_ptr = nullptr;
        int label_len = -1;
        std::wstring label;
        if (item.CtlID == boss_list && item.itemID < std::size(targets)) {
            label_ptr = targets[item.itemID].name;
        } else if (item.CtlID == layout_list && layout_list_valid && item.itemID < layouts.size()) {
            const auto& layout = layouts[item.itemID];
            label_len = std::swprintf(label_buf, std::size(label_buf), L"布局 %d · %d×%d",
                layout.variant, layout.width, layout.height);
            label_ptr = label_buf;
        } else if (item.CtlID == item_list) {
            if (const auto* entry = ItemAt(item.itemID)) {
                label = entry->name + L"  #" + std::to_wstring(entry->id);
                label_ptr = label.c_str();
                label_len = static_cast<int>(label.size());
            }
        } else if (item.CtlID == queue_list && queue_list_valid && item.itemID < queue.size()) {
            label = QueueLabel(item.itemID);
            label_ptr = label.c_str();
            label_len = static_cast<int>(label.size());
        } else if (item.CtlID == enemy_list) {
            if (const auto* entry = EnemyAt(item.itemID)) {
                label = entry->name + L"  " + std::to_wstring(entry->type) + L"." +
                    std::to_wstring(entry->variant) + L"." + std::to_wstring(entry->subtype);
                label_ptr = label.c_str();
                label_len = static_cast<int>(label.size());
            }
        }
        if (label_ptr != nullptr) {
            DrawTextW(item.hDC, label_ptr, label_len, &rect, DT_SINGLELINE | DT_VCENTER |
                DT_END_ELLIPSIS | DT_NOPREFIX | (list ? 0 : DT_CENTER));
        }
        if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT))
            DrawFocusRect(item.hDC, &item.rcItem);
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
    case WM_SIZE: panel->LayoutControls(); return 0;
    case WM_DPICHANGED: {
        const RECT* rect = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left,
            rect->bottom - rect->top, SWP_NOZORDER | SWP_NOACTIVATE);
        panel->Fonts(); panel->LayoutControls(); return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lp);
        info->ptMinTrackSize = POINT{panel->Scale(930), panel->Scale(690)};
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{}; HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, panel->bg);
        EndPaint(window, &paint); return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        HDC dc = reinterpret_cast<HDC>(wp);
        const HWND control = reinterpret_cast<HWND>(lp);
        const bool field = control == panel->H(item_search) || control == panel->H(enemy_search) ||
            control == panel->H(enemy_count) || control == panel->H(boss_list) ||
            control == panel->H(layout_list) || control == panel->H(item_list) ||
            control == panel->H(queue_list) || control == panel->H(enemy_list) ||
            control == panel->H(plan_name) || control == panel->H(plan_list);
        SetBkColor(dc, field ? surface : background);
        SetTextColor(dc, control == panel->H(intro) || control == panel->H(status) ? muted : ink);
        return reinterpret_cast<LRESULT>(field ? panel->field : panel->bg);
    }
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (item.CtlType == ODT_MENU) item_library_controls::DrawDarkPopupMenuItem(item);
        else panel->Draw(item);
        return TRUE;
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (item->CtlType == ODT_MENU) { item_library_controls::MeasureDarkPopupMenuItem(*item); return TRUE; }
        item->itemHeight = panel->Scale(item->CtlID == boss_list ? 30 :
            item->CtlID == layout_list ? 36 : 26);
        return TRUE;
    }
    case WM_TIMER:
        if (wp == 1) panel->Tick();
        else if (wp == 2 || wp == 3) panel->Tick(false);
        return 0;
    case WM_NOTIFY: {
        auto* notification = reinterpret_cast<NMHDR*>(lp);
        if (notification->hwndFrom == panel->tooltip && notification->code == TTN_GETDISPINFOW) {
            auto* info = reinterpret_cast<NMTTDISPINFOW*>(lp);
            const auto state = config.read ? config.read() : ViewState{};
            panel->tooltip_text = panel->ActionReason(static_cast<int>(notification->idFrom), state);
            info->lpszText = panel->tooltip_text.data();
            return 0;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
    case WM_COMMAND: {
        const int id = LOWORD(wp), event = HIWORD(wp);
        if (id == boss_list && event == LBN_SELCHANGE) panel->SelectBoss();
        else if (id == layout_list && event == LBN_SELCHANGE) panel->SelectLayout();
        else if (id == item_search && event == EN_CHANGE) panel->ScheduleSearch(false);
        else if (id == enemy_search && event == EN_CHANGE) panel->ScheduleSearch(true);
        else if (id == enemy_count && event == EN_CHANGE) panel->Tick();
        else if ((id == item_list || id == enemy_list) && event == LBN_SELCHANGE) panel->Tick();
        else if (event == BN_CLICKED) {
            switch (id) {
            case teleport_button: panel->Teleport(); break;
            case arrived_button: panel->ConfirmArrival(); break;
            case queue_button: panel->AddToQueue(); break;
            case remove_button: panel->RemoveFromQueue(); break;
            case add_button: panel->ApplyQueue(); break;
            case stop_button: panel->StopFutureSends(); break;
            case pedestal_button: panel->SpawnPedestal(); break;
            case enemy_button: panel->SpawnEnemy(); break;
            case plan_save: panel->SavePlan(); break;
            case plan_load: panel->LoadPlan(); break;
            default: break;
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (panel->running || panel->waiting_stage || panel->item_request_id != 0) {
            // Closing the presentation must not discard the in-flight result
            // route. Stop unsent work, retain the checklist, and hide until the
            // user opens the practice panel again.
            panel->StopFutureSends();
            ShowWindow(window, SW_HIDE);
            if (panel->owner && IsWindow(panel->owner)) SetForegroundWindow(panel->owner);
        } else DestroyWindow(window);
        return 0;
    case WM_NCDESTROY:
        open_window = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        delete panel;
        return DefWindowProcW(window, message, wp, lp);
    default: return DefWindowProcW(window, message, wp, lp);
    }
}
} // namespace

void Configure(const std::filesystem::path& room_catalog, ReadState read,
               SendTeleport teleport, SendItem item, SendEnemy enemy,
               std::vector<Item> items, std::vector<Enemy> enemies,
               ReadItemCount read_item_count) {
    config.catalog = room_catalog;
    config.read = std::move(read); config.teleport = std::move(teleport);
    config.item = std::move(item); config.enemy = std::move(enemy);
    config.read_item_count = std::move(read_item_count);
    UpdateCatalog(std::move(items), std::move(enemies));
}
void UpdateCatalog(std::vector<Item> items, std::vector<Enemy> enemies) {
    auto* panel = open_window && IsWindow(open_window)
        ? reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA)) : nullptr;
    const int previous_item = panel && panel->SelectedItem() ? panel->SelectedItem()->id :
        panel && panel->deferred_item ? *panel->deferred_item : 0;
    const Enemy previous_enemy = panel && panel->SelectedEnemy() ? *panel->SelectedEnemy() :
        panel && panel->deferred_enemy ? *panel->deferred_enemy : Enemy{};
    const auto* item_top = panel ? panel->ItemAt(SendMessageW(panel->H(item_list), LB_GETTOPINDEX, 0, 0)) : nullptr;
    const auto* enemy_top = panel ? panel->EnemyAt(SendMessageW(panel->H(enemy_list), LB_GETTOPINDEX, 0, 0)) : nullptr;
    const int previous_top_item = item_top ? item_top->id :
        panel && panel->deferred_item_top ? *panel->deferred_item_top : 0;
    const Enemy previous_top_enemy = enemy_top ? *enemy_top :
        panel && panel->deferred_enemy_top ? *panel->deferred_enemy_top : Enemy{};
    const auto previous_message = panel ? panel->message : std::wstring{};
    items.erase(std::remove_if(items.begin(), items.end(),
        [](const Item& item) { return item.id <= 0; }), items.end());
    enemies.erase(std::remove_if(enemies.begin(), enemies.end(),
        [](const Enemy& enemy) { return enemy.type <= 0 || enemy.variant < 0 || enemy.subtype < 0; }), enemies.end());
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.id < b.id;
    });
    items.erase(std::unique(items.begin(), items.end(),
        [](const Item& a, const Item& b) { return a.id == b.id; }), items.end());
    std::sort(enemies.begin(), enemies.end(), [](const Enemy& a, const Enemy& b) {
        return std::tie(a.type, a.variant, a.subtype) < std::tie(b.type, b.variant, b.subtype);
    });
    enemies.erase(std::unique(enemies.begin(), enemies.end(),
        [](const Enemy& a, const Enemy& b) {
            return a.type == b.type && a.variant == b.variant && a.subtype == b.subtype;
        }), enemies.end());
    const bool items_changed = config.items.size() != items.size() ||
        !std::equal(config.items.begin(), config.items.end(), items.begin(), items.end(),
            [](const Item& a, const Item& b) { return a.id == b.id && a.name == b.name; });
    const bool enemies_changed = config.enemies.size() != enemies.size() ||
        !std::equal(config.enemies.begin(), config.enemies.end(), enemies.begin(), enemies.end(),
            [](const Enemy& a, const Enemy& b) {
                return std::tie(a.type, a.variant, a.subtype, a.name) ==
                    std::tie(b.type, b.variant, b.subtype, b.name);
            });
    if (items_changed) config.items.swap(items);
    if (enemies_changed) config.enemies.swap(enemies);
    if (panel) {
        // List positions from the old catalog must not be dereferenced after
        // replacement. Preserve selections by their stable game identifiers.
        if (items_changed || !panel->item_list_valid) {
            panel->item_filter.clear(); panel->item_list_valid = false;
            panel->deferred_item = previous_item; panel->deferred_item_top = previous_top_item;
            if (ui::IsImeComposing(panel->H(item_search))) panel->ScheduleSearch(false);
            else panel->FilterItems(previous_item, false, previous_top_item, true);
        }
        if (enemies_changed || !panel->enemy_list_valid) {
            panel->enemy_filter.clear(); panel->enemy_list_valid = false;
            panel->deferred_enemy = previous_enemy; panel->deferred_enemy_top = previous_top_enemy;
            if (ui::IsImeComposing(panel->H(enemy_search))) panel->ScheduleSearch(true);
            else panel->FilterEnemies(previous_enemy, false, previous_top_enemy, true);
        }
        if (items_changed) panel->RefreshQueue(false);
        const bool plans_ok = panel->RefreshPlans({}, false);
        if (panel->item_list_valid && panel->enemy_list_valid && panel->queue_list_valid && plans_ok &&
            panel->message == previous_message)
            panel->message = previous_message == L"离线道具与怪物资料正在后台读取；Boss 和布局仍可浏览。"
                ? L"离线资料已读取；可以搜索道具、小怪或载入已保存的练习草稿。" : previous_message;
        panel->Tick(false);
    }
}
void HandleCommandResult(const isaac_lens::CommandResultPacket& packet, bool payload_matches) {
    if (!open_window || !IsWindow(open_window)) return;
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
    if (panel) panel->OnCommandResult(packet, payload_matches);
}
void NotifyRunBoundary() {
    if (!open_window || !IsWindow(open_window)) return;
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
    if (panel) panel->OnRunBoundary();
}
void Show(HWND owner) {
    if (open_window && IsWindow(open_window)) {
        if (auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA))) {
            if (!panel->plan_layouts_loaded || !panel->plans_valid || panel->plans_refresh_pending)
                panel->RefreshPlans({}, false);
            if (!panel->queue_list_valid) panel->RefreshQueue(false);
            if (!panel->item_list_valid) panel->FilterItems(-1, false);
            if (!panel->enemy_list_valid) panel->FilterEnemies(std::nullopt, false);
            if (!panel->layout_list_valid) panel->SelectBoss();
            panel->Tick(false);
        }
        ShowWindow(open_window, SW_RESTORE);
        SetForegroundWindow(open_window);
        return;
    }
    static HBRUSH class_bg = CreateSolidBrush(background);
    WNDCLASSW cls{}; cls.lpfnWndProc = Procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"IsaacLens.BossPracticeLive";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = class_bg;
    RegisterClassW(&cls);
    auto* panel = new Panel(); panel->owner = owner;
    MONITORINFO monitor{sizeof(monitor)};
    const bool has_monitor = GetMonitorInfoW(MonitorFromWindow(owner,
        MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;
    const int dpi = static_cast<int>(GetDpiForWindow(owner));
    const int available_width = has_monitor
        ? monitor.rcWork.right - monitor.rcWork.left - MulDiv(24, dpi, 96)
        : MulDiv(1100, dpi, 96);
    const int available_height = has_monitor
        ? monitor.rcWork.bottom - monitor.rcWork.top - MulDiv(24, dpi, 96)
        : MulDiv(820, dpi, 96);
    const int width = std::min(MulDiv(1100, dpi, 96), available_width);
    const int height = std::min(MulDiv(820, dpi, 96), available_height);
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName,
        L"Isaac Lens · Boss 练习场", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height, owner, nullptr, cls.hInstance, panel);
    if (!window) { delete panel; return; }
    open_window = window;
    ui::dark::ShowWindowZeroFlash(window, SW_SHOW);
}
bool HandleMessage(MSG& message) {
    if (!open_window || !IsWindow(open_window) ||
        (message.hwnd != open_window && !IsChild(open_window, message.hwnd))) return false;
    if (message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST) {
        auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
        if (panel && panel->tooltip) {
            MSG relay = message;
            relay.hwnd = open_window;
            POINT point = message.pt; ScreenToClient(open_window, &point);
            relay.lParam = MAKELPARAM(point.x, point.y);
            SendMessageW(panel->tooltip, TTM_RELAYEVENT, 0, reinterpret_cast<LPARAM>(&relay));
        }
    }
    auto* panel = reinterpret_cast<Panel*>(GetWindowLongPtrW(open_window, GWLP_USERDATA));
    const HWND focus = GetFocus();
    // Candidate confirmation/cancellation belongs to the input method, never
    // to closing this window or activating a game-operation button.
    if (message.message == WM_KEYDOWN && (message.wParam == VK_PROCESSKEY || ui::IsImeComposing(focus))) return false;
    if (panel && message.message == WM_KEYDOWN && message.wParam == L'F' &&
        (GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
        const bool enemy = focus == panel->H(enemy_search) || focus == panel->H(enemy_list) ||
            focus == panel->H(enemy_count) || focus == panel->H(enemy_button);
        const HWND search = panel->H(enemy ? enemy_search : item_search);
        SetFocus(search); SendMessageW(search, EM_SETSEL, 0, -1); return true;
    }
    if (panel && message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE &&
        (focus == panel->H(item_search) || focus == panel->H(enemy_search)) && GetWindowTextLengthW(focus) > 0) {
        ui::SetText(focus, L"");
        if (focus == panel->H(item_search)) panel->FilterItems(); else panel->FilterEnemies();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        SendMessageW(open_window, WM_CLOSE, 0, 0);
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        if (panel && (focus == panel->H(item_search) || focus == panel->H(enemy_search))) {
            if (focus == panel->H(item_search)) {
                panel->FilterItems(); if (panel->item_list_valid) SetFocus(panel->H(item_list));
            } else {
                panel->FilterEnemies(); if (panel->enemy_list_valid) SetFocus(panel->H(enemy_list));
            }
            return true;
        }
        wchar_t cls[32]{};
        GetClassNameW(focus, cls, static_cast<int>(std::size(cls)));
        if (_wcsicmp(cls, L"Button") == 0) {
            SendMessageW(focus, BM_CLICK, 0, 0);
            return true;
        }
    }
    return IsDialogMessageW(open_window, &message) != FALSE;
}
} // namespace isaac_lens::controller::boss_practice_live_panel
