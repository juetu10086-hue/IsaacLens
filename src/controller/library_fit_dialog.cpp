#include "library_fit_dialog.h"

#include <CommCtrl.h>
#include <Uxtheme.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include "item_library_controls.h"
#include "text_utils.h"
#include "ui_dark_theme.h"
#include "ui_helpers.h"
#include "ui_control_style.h"

#pragma comment(lib, "Dwmapi.lib")

// THESIS: choose documented abilities, then inspect any two real candidates.
// OWN-WORLD: inherited warm dark fields, cream text, native keyboard controls.
// STORY: filter offline; inspect current-run evidence without changing the game.
// FIRST VIEWPORT: ability lists above two searchable candidates; scrollable
// evidence below, with explicit missing-snapshot and incomplete-data states.
// FORM: direct extension of the established Windows item-library interface.

namespace isaac_lens::controller {
namespace {

constexpr wchar_t kWindowClass[] = L"IsaacLens.LibraryFit";
constexpr COLORREF kBackground = RGB(24, 19, 18);
constexpr COLORREF kField = RGB(27, 23, 22);
constexpr COLORREF kText = RGB(246, 235, 214);
constexpr COLORREF kMuted = RGB(190, 161, 126);
enum : int {
    id_match = 12100, id_include, id_exclude, id_apply, id_clear,
    id_search_a, id_search_b, id_list_a, id_list_b, id_open_a, id_open_b,
    id_fit_refresh, id_report, id_close,
};

HBRUSH Brush(COLORREF color) {
    static HBRUSH background = CreateSolidBrush(kBackground);
    static HBRUSH field = CreateSolidBrush(kField);
    return color == kBackground ? background : field;
}

std::wstring ControlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    if (length <= 0 || length > 512) return {};
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

void AppendLines(std::wstring& text, const wchar_t* heading,
                 const std::vector<std::wstring>& lines) {
    if (lines.empty()) return;
    text += std::wstring(heading) + L"\r\n";
    for (const auto& line : lines) text += L"  · " + line + L"\r\n";
    text += L"\r\n";
}

LRESULT CALLBACK ContentSubclassProc(HWND child, UINT message, WPARAM w_param, LPARAM l_param,
                                      UINT_PTR subclass_id, DWORD_PTR data) {
    const HWND parent = reinterpret_cast<HWND>(data);
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(child, &paint);
        FillRect(dc, &paint.rcPaint, Brush(kBackground));
        EndPaint(child, &paint);
        return 0;
    }
    case WM_COMMAND: case WM_NOTIFY: case WM_DRAWITEM: case WM_MEASUREITEM:
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: case WM_VSCROLL: case WM_MOUSEWHEEL:
        return SendMessageW(parent, message, w_param, l_param);
    case WM_NCDESTROY:
        RemoveWindowSubclass(child, ContentSubclassProc, subclass_id);
        break;
    }
    return DefSubclassProc(child, message, w_param, l_param);
}

} // namespace

struct LibraryFitDialog::State {
    HWND window = nullptr;
    HWND content = nullptr;
    HWND owner = nullptr;
    ItemLibraryController* library = nullptr;
    std::function<ItemLibraryViewContext()> context_reader;
    std::function<void()> refresh_search;
    std::function<void(int)> open_item;
    UINT dpi = 96;
    UINT font_source_dpi = 96;
    LOGFONTW body_logfont{};
    LOGFONTW small_logfont{};
    HFONT body_font = nullptr;
    HFONT small_font = nullptr;
    HFONT fallback_body = nullptr;
    HFONT fallback_small = nullptr;
    HWND introduction = nullptr;
    HWND include_label = nullptr;
    HWND exclude_label = nullptr;
    HWND match = nullptr;
    HWND includes = nullptr;
    HWND excludes = nullptr;
    HWND filter_status = nullptr;
    HWND apply = nullptr;
    HWND clear = nullptr;
    std::array<HWND, 2> candidate_labels{};
    std::array<HWND, 2> searches{};
    std::array<HWND, 2> lists{};
    std::array<HWND, 2> open_buttons{};
    std::array<int, 2> candidates{};
    HWND refresh = nullptr;
    HWND report = nullptr;
    HWND close = nullptr;
    bool initializing = false;
    int scroll_y = 0;
    int scroll_max = 0;
    int viewport_height = 0;
    std::array<int, 2> report_candidates{};

    int Scale(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }
    HWND Add(const wchar_t* class_name, const wchar_t* label, DWORD style, int id = 0,
             bool footer = false) {
        const HWND control = CreateWindowExW(0, class_name, label,
            WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, footer ? window : content,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (control != nullptr) {
            SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
            SendMessageW(control, WM_SETFONT,
                reinterpret_cast<WPARAM>(body_font != nullptr ? body_font : fallback_body), TRUE);
        }
        return control;
    }

    void RecreateFonts() {
        if (body_font != nullptr) DeleteObject(body_font);
        if (small_font != nullptr) DeleteObject(small_font);
        LOGFONTW body = body_logfont;
        LOGFONTW small_definition = small_logfont;
        body.lfHeight = MulDiv(body.lfHeight, dpi, font_source_dpi);
        small_definition.lfHeight = MulDiv(small_definition.lfHeight, dpi, font_source_dpi);
        body_font = CreateFontIndirectW(&body);
        small_font = CreateFontIndirectW(&small_definition);
        if (window != nullptr) {
            EnumChildWindows(window, [](HWND child, LPARAM data) -> BOOL {
                const auto& state = *reinterpret_cast<State*>(data);
                const bool compact = child == state.introduction || child == state.filter_status ||
                    child == state.report || child == state.include_label || child == state.exclude_label;
                const HFONT font = compact ? (state.small_font != nullptr ? state.small_font : state.fallback_small)
                    : (state.body_font != nullptr ? state.body_font : state.fallback_body);
                SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
                return TRUE;
            }, reinterpret_cast<LPARAM>(this));
        }
    }

    void FillAbilityList(HWND list, const std::vector<std::wstring>& selected) {
        ListView_SetBkColor(list, kField);
        ListView_SetTextBkColor(list, kField);
        ListView_SetTextColor(list, kText);
        ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW column{};
        column.mask = LVCF_WIDTH;
        column.cx = Scale(260);
        ListView_InsertColumn(list, 0, &column);
        int index = 0;
        for (const auto& option : search::AbilityOptions()) {
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = index;
            item.pszText = const_cast<wchar_t*>(option.label);
            ListView_InsertItem(list, &item);
            ListView_SetCheckState(list, index,
                std::find(selected.begin(), selected.end(), option.token) != selected.end());
            ++index;
        }
    }

    search::AbilityFilter ReadAbilities() const {
        search::AbilityFilter filter;
        filter.match_all = SendMessageW(match, CB_GETCURSEL, 0, 0) != 1;
        const auto& options = search::AbilityOptions();
        for (std::size_t index = 0; index < options.size(); ++index) {
            if (ListView_GetCheckState(includes, static_cast<int>(index))) filter.include.emplace_back(options[index].token);
            if (ListView_GetCheckState(excludes, static_cast<int>(index))) filter.exclude.emplace_back(options[index].token);
        }
        return filter;
    }

    void PreviewAbilities() {
        if (initializing || library == nullptr) return;
        const auto filter = ReadAbilities();
        std::size_t matches = 0;
        for (const auto& entry : library->SearchIndex()) {
            if (search::MatchesAbilityFilter(entry.id, filter, library->ItemEffects())) ++matches;
        }
        const std::wstring text = search::AbilityFilterSummary(filter) + L" · 能力预览 " +
            std::to_wstring(matches) + L" / " + std::to_wstring(library->SearchIndex().size()) +
            L"（应用后还会与主图鉴其他条件取交集）";
        ui::SetText(filter_status, text);
    }

    int ListItemId(int side) const {
        const LRESULT selected = SendMessageW(lists[side], LB_GETCURSEL, 0, 0);
        if (selected == LB_ERR) return 0;
        const LRESULT value = SendMessageW(lists[side], LB_GETITEMDATA, selected, 0);
        return value == LB_ERR ? 0 : static_cast<int>(value);
    }

    void FillCandidates(int side, int preferred = 0) {
        if (library == nullptr) return;
        const auto query = text::Lowercase(ControlText(searches[side]));
        const auto compact = text::CompactSearchKey(query);
        const int old = preferred > 0 ? preferred : candidates[side];
        std::vector<ui::StableListRow> rows;
        for (const auto& entry : library->SearchIndex()) {
            if (!search::MatchesSearchEntry(entry, query, compact)) continue;
            rows.push_back({entry.display, entry.id});
        }
        if (ui::ApplyStableListRowsChecked(lists[side], rows) == ui::StableListUpdate::failed) {
            candidates[side] = 0;
            ui::SetControlEnabled(open_buttons[side], false);
            ui::SetText(report, L"候选列表未更新，请重新输入关键词。");
            return;
        }
        LRESULT wanted_row = ui::FindStableListRow(lists[side], old);
        const LRESULT count = SendMessageW(lists[side], LB_GETCOUNT, 0, 0);
        if (wanted_row == LB_ERR && count > 0 && !query.empty()) wanted_row = 0;
        SendMessageW(lists[side], LB_SETCURSEL,
            wanted_row == LB_ERR ? static_cast<WPARAM>(-1) : static_cast<WPARAM>(wanted_row), 0);
        candidates[side] = ListItemId(side);
        ui::SetControlEnabled(open_buttons[side], candidates[side] > 0);
        if (!initializing) RefreshReport();
    }

    std::wstring CandidateReport(int side, const recommendation::CandidateEvaluation& evaluation) const {
        const int id = candidates[side];
        std::wstring result = side == 0 ? L"候选 A · " : L"候选 B · ";
        result += library->DisplayName(id) + L" [" + std::to_wstring(id) + L"]\r\n";
        const int quality = library->Quality(id);
        result += L"品质：" + (quality >= 0 ? std::to_wstring(quality) : L"未标注") + L"\r\n";
        const auto profile = library->ItemEffects().find(id);
        if (profile != library->ItemEffects().end()) {
            std::vector<std::wstring> abilities;
            for (const auto& token : profile->second.effects) abilities.push_back(search::AbilityLabel(token));
            std::sort(abilities.begin(), abilities.end());
            result += L"已标注能力：";
            for (std::size_t index = 0; index < abilities.size(); ++index) {
                if (index != 0) result += L"、";
                result += abilities[index];
            }
            result += L"\r\n";
        } else result += L"能力资料：未覆盖；请查看道具资料，不能当作无风险。\r\n";
        if (evaluation.context_available) {
            const auto& entry = evaluation.entry;
            result += L"同规则参考分：" + std::to_wstring(entry.score) + L" / 100（非胜率）\r\n";
            const auto& score = entry.breakdown;
            result += L"分项：品质 " + std::to_wstring(score.base) + L" · 协同 " + std::to_wstring(score.synergy) +
                L" · 角色/槽位 " + std::to_wstring(score.character) + L" · 属性 " + std::to_wstring(score.attribute) +
                L" · 阶段 " + std::to_wstring(score.stage) + L" · 资源 " + std::to_wstring(score.resource) +
                L" · 风险 " + std::to_wstring(score.risk) + L"\r\n";
            result += entry.risk_level == recommendation::RiskLevel::none
                ? L"风险：现有规则未命中，不代表无风险。\r\n"
                : L"风险：" + std::wstring(recommendation::RiskLevelLabel(entry.risk_level)) + L"\r\n";
        }
        result += L"推荐状态：" + evaluation.not_recommended_reason + L"\r\n\r\n";
        AppendLines(result, L"当前局收益 / 适配理由", evaluation.entry.reasons);
        AppendLines(result, L"覆盖与收益递减", evaluation.coverage);
        AppendLines(result, L"资料与协同证据", evaluation.evidence);
        AppendLines(result, L"尚不能确定", evaluation.limitations);
        return result;
    }

    void RefreshReport() {
        if (initializing || library == nullptr) return;
        ItemLibraryViewContext context = context_reader ? context_reader() : ItemLibraryViewContext{};
        // Hold A and B against the same copied snapshot during the comparison.
        std::vector<isaac_lens::CollectibleStack> owned = context.collectibles != nullptr
            ? *context.collectibles : std::vector<isaac_lens::CollectibleStack>{};
        isaac_lens::PlayerState player{};
        if (context.player != nullptr) { player = *context.player; context.player = &player; }
        context.collectibles = &owned;
        std::array<recommendation::CandidateEvaluation, 2> evaluation{};
        std::wstring result = L"当前局评估以本次刷新读到的玩家快照为准；切换玩家 / 换局后请刷新。\r\n"
            L"两个候选分别与当前持有物比较，不假定同时拾取，不模拟拾取后的精确属性。\r\n\r\n";
        for (int side = 0; side < 2; ++side) {
            if (candidates[side] > 0) evaluation[side] = library->EvaluateCandidate(candidates[side], context);
        }
        if (candidates[0] > 0 && candidates[1] > 0) {
            if (candidates[0] == candidates[1]) result += L"比较：A 与 B 是同一道具；请选择另一候选查看差异。\r\n\r\n";
            else if (!evaluation[0].context_available || !evaluation[1].context_available)
                result += L"比较：等待读取当前局。离线可比较已标注能力和资料，局内优先级尚不能判断。\r\n\r\n";
            else if (evaluation[0].entry.risk_level == recommendation::RiskLevel::fatal ||
                     evaluation[1].entry.risk_level == recommendation::RiskLevel::fatal)
                result += L"比较：至少一件命中致命风险；先核对资料与复活条件，不以参考分给出优先拾取建议。\r\n\r\n";
            else if (evaluation[0].already_owned || evaluation[1].already_owned)
                result += L"比较：至少一件已持有，不将重复拾取的未知叠加收益与新道具分数直接排序。\r\n\r\n";
            else {
                const int delta = evaluation[0].entry.score - evaluation[1].entry.score;
                result += delta == 0 ? L"比较：现有规则评分相同；优先核对风险与具体协同。\r\n"
                    : L"比较：" + std::wstring(delta > 0 ? L"A" : L"B") + L" 的现有规则参考分高 " +
                        std::to_wstring(delta > 0 ? delta : -delta) + L"；不是必选结论。\r\n";
                result += L"风险并列查看：A " + std::wstring(evaluation[0].entry.risk_level == recommendation::RiskLevel::none
                    ? L"未命中" : recommendation::RiskLevelLabel(evaluation[0].entry.risk_level)) +
                    L" / B " + std::wstring(evaluation[1].entry.risk_level == recommendation::RiskLevel::none
                    ? L"未命中" : recommendation::RiskLevelLabel(evaluation[1].entry.risk_level)) + L"（未命中不等于无风险）。\r\n\r\n";
            }
        }
        for (int side = 0; side < 2; ++side) {
            if (candidates[side] > 0) result += CandidateReport(side, evaluation[side]);
            else result += std::wstring(side == 0 ? L"候选 A" : L"候选 B") +
                L"：输入正式名、别名或 ID，选择一件道具。\r\n\r\n";
        }
        const LRESULT first_line = SendMessageW(report, EM_GETFIRSTVISIBLELINE, 0, 0);
        DWORD start = 0, end = 0;
        SendMessageW(report, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
        ui::SetText(report, result);
        if (report_candidates != candidates) {
            SendMessageW(report, EM_SETSEL, 0, 0);
            SendMessageW(report, EM_SCROLLCARET, 0, 0);
        } else {
            SendMessageW(report, EM_SETSEL, std::min<std::size_t>(start, result.size()),
                         std::min<std::size_t>(end, result.size()));
            const LRESULT now = SendMessageW(report, EM_GETFIRSTVISIBLELINE, 0, 0);
            SendMessageW(report, EM_LINESCROLL, 0, first_line - now);
        }
        report_candidates = candidates;
    }

    void CreateControls(int selected_item_id) {
        initializing = true;
        scroll_y = 0;
        content = CreateWindowExW(WS_EX_CONTROLPARENT, L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | WS_VSCROLL,
            0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
        ui::dark::AllowDarkWindow(content);
        SetWindowSubclass(content, ContentSubclassProc, 42, reinterpret_cast<DWORD_PTR>(window));
        introduction = Add(L"STATIC", L"能力来自离线结构化效果表，仅覆盖部分道具。未知项不参与能力筛选；排除自伤不等于保证安全。", SS_LEFT);
        include_label = Add(L"STATIC", L"需要的能力（可多选）", SS_LEFT);
        exclude_label = Add(L"STATIC", L"排除已标注的能力（可多选）", SS_LEFT);
        match = Add(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST, id_match);
        item_library_controls::FillAbilityMatchCombo(match, library->AbilityFilter().match_all, dpi,
            body_font != nullptr ? body_font : fallback_body);
        includes = Add(WC_LISTVIEWW, L"", WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, id_include);
        excludes = Add(WC_LISTVIEWW, L"", WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SHOWSELALWAYS, id_exclude);
        FillAbilityList(includes, library->AbilityFilter().include);
        FillAbilityList(excludes, library->AbilityFilter().exclude);
        filter_status = Add(L"STATIC", L"", SS_LEFT);
        apply = Add(L"BUTTON", L"应用到图鉴", WS_TABSTOP | BS_OWNERDRAW, id_apply);
        clear = Add(L"BUTTON", L"清除能力条件", WS_TABSTOP | BS_OWNERDRAW, id_clear);
        for (int side = 0; side < 2; ++side) {
            candidate_labels[side] = Add(L"STATIC", side == 0 ? L"候选 A" : L"候选 B", SS_LEFT);
            searches[side] = Add(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, side == 0 ? id_search_a : id_search_b);
            SendMessageW(searches[side], EM_SETCUEBANNER, TRUE,
                reinterpret_cast<LPARAM>(L"搜索正式名、别名或 ID"));
            SendMessageW(searches[side], EM_SETLIMITTEXT, 160, 0);
            lists[side] = Add(L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                side == 0 ? id_list_a : id_list_b);
            open_buttons[side] = Add(L"BUTTON", side == 0 ? L"查看 A 资料" : L"查看 B 资料",
                WS_TABSTOP | BS_OWNERDRAW, side == 0 ? id_open_a : id_open_b);
            EnableWindow(open_buttons[side], FALSE);
        }
        refresh = Add(L"BUTTON", L"刷新当前局评估", WS_TABSTOP | BS_OWNERDRAW, id_fit_refresh, true);
        report = Add(L"EDIT", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY, id_report);
        SendMessageW(report, EM_SETLIMITTEXT, 8 * 1024 * 1024, 0);
        close = Add(L"BUTTON", L"关闭", WS_TABSTOP | BS_OWNERDRAW, id_close, true);
        ui::controls::InstallControlFeedbackTree(window);
        if (selected_item_id > 0) SetWindowTextW(searches[0], std::to_wstring(selected_item_id).c_str());
        FillCandidates(0, selected_item_id);
        FillCandidates(1);
        initializing = false;
        RecreateFonts();
        PreviewAbilities();
        RefreshReport();
    }

    void Layout() {
        RECT client{};
        GetClientRect(window, &client);
        const int pad = Scale(16);
        const int gap = Scale(12);
        const int outer_width = (std::max)(Scale(240), static_cast<int>(client.right) - pad * 2);
        const int row = Scale(28);
        viewport_height = (std::max)(Scale(80), static_cast<int>(client.bottom) - pad * 2 - row - gap);
        const int content_height = (std::max)(viewport_height, Scale(540));
        scroll_max = (std::max)(0, content_height - viewport_height);
        scroll_y = std::clamp(scroll_y, 0, scroll_max);
        ui::MoveWindowIfChanged(content, pad, pad, outer_width, viewport_height, TRUE);
        SCROLLINFO scroll{sizeof(scroll)};
        scroll.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
        scroll.nMin = 0;
        scroll.nMax = content_height - 1;
        scroll.nPage = static_cast<UINT>(viewport_height);
        scroll.nPos = scroll_y;
        ui::SetScrollInfoIfChanged(content, SB_VERT, scroll);
        RECT content_rect{};
        GetClientRect(content, &content_rect);
        const int width = (std::max)(Scale(240), static_cast<int>(content_rect.right));
        const int half = (width - gap) / 2;
        const int label = Scale(22);
        // Condense lists before sacrificing the independently scrollable report.
        const int ability_height = std::clamp(content_height / 5, Scale(72), Scale(142));
        const int candidate_height = std::clamp(content_height / 7, Scale(54), Scale(94));
        const auto move = [&](HWND control, int x, int y, int w, int h) {
            ui::MoveWindowIfChanged(control, x, y - scroll_y, w, h, TRUE);
        };
        int y = 0;
        move(introduction, 0, y, width, Scale(34)); y += Scale(40);
        // Keep the full label readable even when monitor bounds constrain DPI.
        move(include_label, 0, y, half, label);
        move(match, 0, y + label, (std::min)(half, Scale(200)), Scale(140));
        move(exclude_label, half + gap, y, half, label); y += row * 2;
        move(includes, 0, y, half, ability_height);
        move(excludes, half + gap, y, half, ability_height);
        for (HWND list : {includes, excludes}) {
            const int column_width = (std::max)(1, half - Scale(24));
            if (ListView_GetColumnWidth(list, 0) != column_width)
                ListView_SetColumnWidth(list, 0, column_width);
        }
        y += ability_height + Scale(8);
        move(filter_status, 0, y, width, Scale(40)); y += Scale(42);
        move(apply, 0, y, Scale(120), row);
        move(clear, Scale(132), y, Scale(132), row); y += Scale(40);
        for (int side = 0; side < 2; ++side) {
            const int x = side * (half + gap);
            move(candidate_labels[side], x, y, half - Scale(126), label);
            move(open_buttons[side], x + half - Scale(126), y - Scale(3), Scale(126), row);
            move(searches[side], x, y + row, half, row);
            move(lists[side], x, y + row * 2 + Scale(6), half, candidate_height);
        }
        y += row * 2 + candidate_height + Scale(18);
        // Virtual content is clipped by its own viewport. Footer actions never
        // move or overlap the report, including tiny high-DPI work areas.
        const int report_height = (std::max)(Scale(64), content_height - y - Scale(10));
        move(report, 0, y, width, report_height);
        const int bottom = (std::max)(0, static_cast<int>(client.bottom) - pad - row);
        ui::MoveWindowIfChanged(refresh, pad, bottom, Scale(180), row, TRUE);
        ui::MoveWindowIfChanged(close, pad + outer_width - Scale(100), bottom, Scale(100), row, TRUE);
        InvalidateRect(content, nullptr, FALSE);
        InvalidateRect(window, nullptr, FALSE);
    }

    void ScrollContent(int position) {
        const int next = std::clamp(position, 0, scroll_max);
        if (next == scroll_y) return;
        scroll_y = next;
        Layout();
    }

    void RevealFocusedControl() {
        const HWND focus = GetFocus();
        if (focus == nullptr || !IsChild(content, focus)) return;
        RECT rect{};
        GetWindowRect(focus, &rect);
        MapWindowPoints(nullptr, content, reinterpret_cast<POINT*>(&rect), 2);
        if (rect.top < 0) ScrollContent(scroll_y + rect.top - Scale(4));
        else if (rect.bottom > viewport_height)
            ScrollContent(scroll_y + rect.bottom - viewport_height + Scale(4));
    }

    void DrawButton(const DRAWITEMSTRUCT& item) const {
        const HFONT font = body_font != nullptr ? body_font : fallback_body;
        ui::controls::DrawControlButton(item, font, item.CtlID == id_apply
            ? ui::controls::ButtonRole::primary : ui::controls::ButtonRole::neutral, false, dpi);
    }
};

LibraryFitDialog::LibraryFitDialog() : state_(std::make_unique<State>()) {}
LibraryFitDialog::~LibraryFitDialog() {
    Close();
    if (state_->body_font != nullptr) DeleteObject(state_->body_font);
    if (state_->small_font != nullptr) DeleteObject(state_->small_font);
}

bool LibraryFitDialog::Show(HWND owner, ItemLibraryController* library,
    std::function<ItemLibraryViewContext()> context_reader, int selected_item_id,
    HFONT body_font, HFONT small_font, UINT dpi, std::function<void()> refresh_search,
    std::function<void(int)> open_item) {
    if (owner == nullptr || library == nullptr) return false;
    State& state = *state_;
    state.library = library;
    state.context_reader = std::move(context_reader);
    state.refresh_search = std::move(refresh_search);
    state.open_item = std::move(open_item);
    if (state.window != nullptr && IsWindow(state.window)) {
        if (selected_item_id > 0) {
            SetWindowTextW(state.searches[0], std::to_wstring(selected_item_id).c_str());
            state.FillCandidates(0, selected_item_id);
        }
        state.RefreshReport();
        ShowWindow(state.window, SW_SHOWNORMAL);
        SetForegroundWindow(state.window);
        return true;
    }
    state.owner = owner;
    state.dpi = dpi != 0 ? dpi : 96;
    state.font_source_dpi = state.dpi;
    state.fallback_body = body_font;
    state.fallback_small = small_font != nullptr ? small_font : body_font;
    GetObjectW(state.fallback_body, sizeof(LOGFONTW), &state.body_logfont);
    GetObjectW(state.fallback_small, sizeof(LOGFONTW), &state.small_logfont);
    if (state.body_logfont.lfHeight == 0) {
        state.body_logfont.lfHeight = -state.Scale(15);
        wcscpy_s(state.body_logfont.lfFaceName, L"Microsoft YaHei UI");
    }
    if (state.small_logfont.lfHeight == 0) state.small_logfont = state.body_logfont;
    state.RecreateFonts();
    WNDCLASSEXW window_class{sizeof(window_class)};
    window_class.hInstance = GetModuleHandleW(nullptr);
    if (!GetClassInfoExW(window_class.hInstance, kWindowClass, &window_class)) {
        window_class.lpfnWndProc = WindowProc;
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = Brush(kBackground);
        window_class.lpszClassName = kWindowClass;
        if (!RegisterClassExW(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    }
    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT work = monitor.rcWork;
    const int width = (std::min)(state.Scale(960), static_cast<int>(work.right - work.left) - state.Scale(12));
    const int height = (std::min)(state.Scale(820), static_cast<int>(work.bottom - work.top) - state.Scale(12));
    const int x = std::clamp(static_cast<int>(owner_rect.left + (owner_rect.right - owner_rect.left - width) / 2),
        static_cast<int>(work.left), static_cast<int>(work.right) - width);
    const int y = std::clamp(static_cast<int>(owner_rect.top + (owner_rect.bottom - owner_rect.top - height) / 2),
        static_cast<int>(work.top), static_cast<int>(work.bottom) - height);
    state.candidates = {selected_item_id, 0};
    state.window = CreateWindowExW(WS_EX_CONTROLPARENT, kWindowClass, L"能力筛选与当前局比较",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x, y, width, height, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (state.window == nullptr) return false;
    ui::dark::ShowWindowZeroFlash(state.window, SW_SHOW);
    SetFocus(state.searches[0]);
    return true;
}

bool LibraryFitDialog::HandleDialogMessage(MSG& message) noexcept {
    const HWND window = state_->window;
    if (window == nullptr || (message.hwnd != window && !IsChild(window, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
        if (ui::IsImeComposing(GetFocus())) return false;
        Close();
        return true;
    }
    if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
        const HWND focus = GetFocus();
        if (ui::IsImeComposing(focus)) return false;
        wchar_t class_name[32]{};
        GetClassNameW(focus, class_name, static_cast<int>(std::size(class_name)));
        if (_wcsicmp(class_name, L"Button") == 0) SendMessageW(focus, BM_CLICK, 0, 0);
        else if (focus != state_->match) state_->RefreshReport();
        else return false;
        return true;
    }
    if (IsDialogMessageW(window, &message)) {
        state_->RevealFocusedControl();
        return true;
    }
    // Keep the owner's page shortcuts from interpreting keystrokes in this tool.
    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN ||
        message.message == WM_KEYUP || message.message == WM_SYSKEYUP ||
        message.message == WM_CHAR || message.message == WM_SYSCHAR) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
        return true;
    }
    return false;
}

void LibraryFitDialog::Close() noexcept {
    if (state_->window != nullptr && IsWindow(state_->window)) DestroyWindow(state_->window);
    state_->window = nullptr;
}

LRESULT CALLBACK LibraryFitDialog::WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    auto* self = reinterpret_cast<LibraryFitDialog*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(l_param);
        self = reinterpret_cast<LibraryFitDialog*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->state_->window = window;
    }
    if (self == nullptr) return DefWindowProcW(window, message, w_param, l_param);
    State& state = *self->state_;
    switch (message) {
    case WM_CREATE:
        state.CreateControls(state.candidates[0]);
        state.Layout();
        return 0;
    case WM_SIZE: state.Layout(); return 0;
    case WM_VSCROLL: {
        SCROLLINFO info{sizeof(info)};
        info.fMask = SIF_TRACKPOS;
        GetScrollInfo(state.content, SB_VERT, &info);
        int next = state.scroll_y;
        switch (LOWORD(w_param)) {
        case SB_LINEUP: next -= state.Scale(28); break;
        case SB_LINEDOWN: next += state.Scale(28); break;
        case SB_PAGEUP: next -= state.viewport_height; break;
        case SB_PAGEDOWN: next += state.viewport_height; break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: next = info.nTrackPos; break;
        case SB_TOP: next = 0; break;
        case SB_BOTTOM: next = state.scroll_max; break;
        default: break;
        }
        state.ScrollContent(next);
        return 0;
    }
    case WM_MOUSEWHEEL:
        state.ScrollContent(state.scroll_y - GET_WHEEL_DELTA_WPARAM(w_param) * state.Scale(72) / WHEEL_DELTA);
        return 0;
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(l_param);
        MONITORINFO monitor{sizeof(monitor)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        info->ptMinTrackSize.x = (std::min)(state.Scale(760), static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
        info->ptMinTrackSize.y = (std::min)(state.Scale(630), static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
        return 0;
    }
    case WM_DPICHANGED: {
        state.dpi = HIWORD(w_param);
        state.RecreateFonts();
        const auto* suggested = reinterpret_cast<const RECT*>(l_param);
        SetWindowPos(window, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        state.Layout();
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(w_param);
        const int notification = HIWORD(w_param);
        if ((id == id_search_a || id == id_search_b) && notification == EN_CHANGE) {
            if (!state.initializing) state.FillCandidates(id == id_search_a ? 0 : 1);
            return 0;
        }
        if ((id == id_list_a || id == id_list_b) && (notification == LBN_SELCHANGE || notification == LBN_DBLCLK)) {
            const int side = id == id_list_a ? 0 : 1;
            state.candidates[side] = state.ListItemId(side);
            EnableWindow(state.open_buttons[side], state.candidates[side] > 0);
            state.RefreshReport();
            if (notification == LBN_DBLCLK && state.candidates[side] > 0 && state.open_item) state.open_item(state.candidates[side]);
            return 0;
        }
        if (id == id_match && notification == CBN_SELCHANGE) { state.PreviewAbilities(); return 0; }
        if (notification != BN_CLICKED) break;
        if (id == id_apply) {
            state.library->SetAbilityFilter(state.ReadAbilities());
            if (state.refresh_search) state.refresh_search();
            state.PreviewAbilities();
            return 0;
        }
        if (id == id_clear) {
            state.initializing = true;
            for (int index = 0; index < static_cast<int>(search::AbilityOptions().size()); ++index) {
                ListView_SetCheckState(state.includes, index, FALSE);
                ListView_SetCheckState(state.excludes, index, FALSE);
            }
            SendMessageW(state.match, CB_SETCURSEL, 0, 0);
            state.initializing = false;
            state.library->SetAbilityFilter({});
            if (state.refresh_search) state.refresh_search();
            state.PreviewAbilities();
            return 0;
        }
        if (id == id_fit_refresh) { state.RefreshReport(); return 0; }
        if (id == id_open_a || id == id_open_b) {
            const int item = state.candidates[id == id_open_a ? 0 : 1];
            if (item > 0 && state.open_item) state.open_item(item);
            return 0;
        }
        if (id == id_close) { self->Close(); return 0; }
        break;
    }
    case WM_NOTIFY: {
        const auto* notification = reinterpret_cast<const NMHDR*>(l_param);
        if (notification != nullptr && (notification->idFrom == id_include || notification->idFrom == id_exclude) &&
            notification->code == LVN_ITEMCHANGED) state.PreviewAbilities();
        break;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor(reinterpret_cast<HDC>(w_param), kText);
        SetBkColor(reinterpret_cast<HDC>(w_param), kField);
        return reinterpret_cast<LRESULT>(Brush(kField));
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
        FillRect(dc, &paint.rcPaint, Brush(kBackground));
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CTLCOLORSTATIC:
        SetBkMode(reinterpret_cast<HDC>(w_param), OPAQUE);
        SetTextColor(reinterpret_cast<HDC>(w_param), reinterpret_cast<HWND>(l_param) == state.report ? kText : kMuted);
        SetBkColor(reinterpret_cast<HDC>(w_param), reinterpret_cast<HWND>(l_param) == state.report ? kField : kBackground);
        return reinterpret_cast<LRESULT>(Brush(reinterpret_cast<HWND>(l_param) == state.report ? kField : kBackground));
    case WM_CTLCOLORBTN:
        SetTextColor(reinterpret_cast<HDC>(w_param), kText);
        SetBkColor(reinterpret_cast<HDC>(w_param), kBackground);
        return reinterpret_cast<LRESULT>(Brush(kBackground));
    case WM_MEASUREITEM:
        item_library_controls::MeasureDarkPopupMenuItem(*reinterpret_cast<MEASUREITEMSTRUCT*>(l_param));
        return TRUE;
    case WM_DRAWITEM: {
        const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
        if (item->CtlType == ODT_MENU) item_library_controls::DrawDarkPopupMenuItem(*item);
        else if (item->CtlType == ODT_BUTTON) state.DrawButton(*item);
        return TRUE;
    }
    case WM_CLOSE: self->Close(); return 0;
    case WM_DESTROY: state.window = nullptr; return 0;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

} // namespace isaac_lens::controller
