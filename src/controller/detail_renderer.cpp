#include "detail_renderer.h"

#include <algorithm>
#include <array>
#include <cwchar>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <RichOle.h>
#include <tom.h>

#include "ui_helpers.h"

namespace isaac_lens::controller::detail {
namespace {

struct HeadingStyle {
    const wchar_t* text;
    COLORREF color;
    LONG height;
};

struct KeywordStyle {
    const wchar_t* text;
    COLORREF color;
    bool bold;
    bool positive_semantic = false;
};

enum class RenderKind : unsigned char {
    item,
    enemy,
    pocket,
};

struct RenderState {
    RenderKind kind = RenderKind::item;
    DetailTab tab = DetailTab::effects;
    HMODULE rich_edit_module = nullptr;
    COLORREF field_color = 0;
    COLORREF text_color = 0;
    std::wstring text;
    std::vector<ItemLink> links;
    struct LinkRange { CHARRANGE range{}; int item_id = 0; std::wstring label; };
    std::vector<LinkRange> link_ranges;
};

std::unordered_map<HWND, RenderState> g_render_states;

bool RenderIsCurrent(HWND edit, RenderKind kind, DetailTab tab,
                     HMODULE rich_edit_module, COLORREF field_color,
                     COLORREF text_color, const std::wstring& text,
                     const std::vector<ItemLink>& links = {}) {
    const auto found = g_render_states.find(edit);
    if (found == g_render_states.end()) return false;
    const RenderState& state = found->second;
    return state.kind == kind && state.tab == tab &&
        state.rich_edit_module == rich_edit_module &&
        state.field_color == field_color && state.text_color == text_color &&
        state.text == text && state.links == links;
}

void RememberRender(HWND edit, RenderKind kind, DetailTab tab,
                    HMODULE rich_edit_module, COLORREF field_color,
                    COLORREF text_color, const std::wstring& text,
                    const std::vector<ItemLink>& links = {}) {
    g_render_states[edit] = {
        kind, tab, rich_edit_module, field_color, text_color, text, links};
}

std::optional<std::wstring> ReadDisplayedText(HWND edit) {
    // All formatting and links must use RichEdit's own UTF-16 coordinates.
    // WM_SETTEXT normalizes CRLF/LF paragraph separators to a single CR.
    GETTEXTLENGTHEX length{GTL_NUMCHARS | GTL_PRECISE, 1200};
    const LRESULT chars = SendMessageW(edit, EM_GETTEXTLENGTHEX,
                                       reinterpret_cast<WPARAM>(&length), 0);
    if (chars < 0 || chars > 8 * 1024 * 1024) return {};
    std::wstring displayed(static_cast<std::size_t>(chars) + 1, L'\0');
    GETTEXTEX read{};
    read.cb = static_cast<DWORD>(displayed.size() * sizeof(wchar_t));
    read.flags = GT_DEFAULT;
    read.codepage = 1200;
    const LRESULT copied = SendMessageW(edit, EM_GETTEXTEX,
        reinterpret_cast<WPARAM>(&read), reinterpret_cast<LPARAM>(displayed.data()));
    if (copied != chars) return {};
    displayed.resize(static_cast<std::size_t>(copied));
    return displayed;
}

std::vector<RenderState::LinkRange> ApplyItemLinks(
    HWND edit, const std::wstring& displayed, const std::vector<ItemLink>& links) {
    std::vector<RenderState::LinkRange> ranges;
    for (const auto& link : links) {
        if (link.item_id <= 0 || link.label.empty() || link.label.size() > 1024 ||
            link.label.find_first_of(L"\r\n") != std::wstring::npos ||
            displayed.find(link.label) == std::wstring::npos) continue;
        std::size_t position = 0;
        while ((position = displayed.find(link.label, position)) != std::wstring::npos) {
            // Only the generated partner-heading line is interactive. An
            // incidental same name in effect prose does not become a link.
            const std::size_t line = displayed.find_last_of(L"\r\n", position);
            const std::size_t begin = line == std::wstring::npos ? 0 : line + 1;
            if (position == begin + 2 && displayed.compare(begin, 2, L"• ") == 0) {
                CHARRANGE range{static_cast<LONG>(position),
                    static_cast<LONG>(position + link.label.size())};
                CHARFORMAT2W style{};
                style.cbSize = sizeof(style);
                style.dwMask = CFM_LINK | CFM_COLOR | CFM_UNDERLINE;
                style.dwEffects = CFE_LINK | CFE_UNDERLINE;
                style.crTextColor = RGB(205, 145, 222);
                SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
                SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                             reinterpret_cast<LPARAM>(&style));
                ranges.push_back({range, link.item_id, link.label});
            }
            position += link.label.size();
        }
    }
    const LRESULT mask = SendMessageW(edit, EM_GETEVENTMASK, 0, 0);
    SendMessageW(edit, EM_SETEVENTMASK, 0, mask | ENM_LINK);
    return ranges;
}

void ApplyBodyStyle(HWND edit, COLORREF field_color, COLORREF text_color) {
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, field_color);
    SendMessageW(edit, EM_SETSEL, 0, -1);
    CHARFORMAT2W body{};
    body.cbSize = sizeof(body);
    body.dwMask = CFM_COLOR | CFM_BOLD | CFM_FACE | CFM_SIZE | CFM_LINK | CFM_UNDERLINE;
    body.dwEffects = 0;
    body.crTextColor = text_color;
    body.yHeight = 220;
    wcscpy_s(body.szFaceName, L"Microsoft YaHei UI");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                 reinterpret_cast<LPARAM>(&body));
}

void ApplyHeadingStyles(HWND edit, const std::wstring& text,
                        const auto& headings) {
    for (const auto& heading : headings) {
        std::size_t position = 0;
        while ((position = text.find(heading.text, position)) != std::wstring::npos) {
            const LONG begin = static_cast<LONG>(position);
            const LONG end = begin + static_cast<LONG>(wcslen(heading.text));
            SendMessageW(edit, EM_SETSEL, begin, end);
            CHARFORMAT2W style{};
            style.cbSize = sizeof(style);
            style.dwMask = CFM_COLOR | CFM_BOLD | CFM_SIZE;
            style.dwEffects = CFE_BOLD;
            style.crTextColor = heading.color;
            style.yHeight = heading.height;
            SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                         reinterpret_cast<LPARAM>(&style));
            PARAFORMAT2 paragraph{};
            paragraph.cbSize = sizeof(paragraph);
            paragraph.dwMask = PFM_SPACEBEFORE | PFM_SPACEAFTER;
            paragraph.dySpaceBefore = 80;
            paragraph.dySpaceAfter = 20;
            SendMessageW(edit, EM_SETPARAFORMAT, 0,
                         reinterpret_cast<LPARAM>(&paragraph));
            position += wcslen(heading.text);
        }
    }
}

void ApplyKeywordStyles(HWND edit, const std::wstring& text,
                        const auto& keywords) {
    constexpr std::array<const wchar_t*, 10> negative_cues{
        L"不会", L"不能", L"无法", L"未能", L"不再",
        L"减少", L"降低", L"失去", L"消耗", L"移除",
    };
    const auto positive_is_safe = [&](std::size_t position) {
        const std::size_t clause_begin_found = text.find_last_of(L"，。；;\r\n", position);
        const std::size_t clause_begin = clause_begin_found == std::wstring::npos
            ? 0 : clause_begin_found + 1;
        const std::size_t clause_end_found = text.find_first_of(L"，。；;\r\n", position);
        const std::size_t clause_end = clause_end_found == std::wstring::npos
            ? text.size() : clause_end_found;
        const std::wstring_view clause(text.data() + clause_begin,
                                       clause_end - clause_begin);
        return std::none_of(negative_cues.begin(), negative_cues.end(),
            [&](const wchar_t* cue) { return clause.find(cue) != std::wstring_view::npos; });
    };
    for (const auto& keyword : keywords) {
        const std::size_t length = wcslen(keyword.text);
        if (length == 0) continue;
        std::size_t position = 0;
        while ((position = text.find(keyword.text, position)) != std::wstring::npos) {
            if (keyword.positive_semantic && !positive_is_safe(position)) {
                position += length;
                continue;
            }
            CHARFORMAT2W style{};
            style.cbSize = sizeof(style);
            style.dwMask = CFM_COLOR | CFM_BOLD;
            style.dwEffects = keyword.bold ? CFE_BOLD : 0;
            style.crTextColor = keyword.color;
            SendMessageW(edit, EM_SETSEL, static_cast<WPARAM>(position),
                         static_cast<LPARAM>(position + length));
            SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                         reinterpret_cast<LPARAM>(&style));
            position += length;
        }
    }
}

struct RenderScope {
    HWND edit;
    bool redraw_suspended;
    bool rich;
    LRESULT event_mask = 0;
    ITextDocument* document = nullptr;
    bool frozen = false;
    explicit RenderScope(HWND control, bool rich_edit) noexcept
        : edit(control), redraw_suspended(ui::SuspendRedrawIfVisible(control)), rich(rich_edit) {
        if (!rich) return;
        event_mask = SendMessageW(edit, EM_GETEVENTMASK, 0, 0);
        SendMessageW(edit, EM_SETEVENTMASK, 0, 0);
        IRichEditOle* ole = nullptr;
        if (SendMessageW(edit, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(&ole)) && ole) {
            const HRESULT queried = ole->QueryInterface(__uuidof(ITextDocument),
                reinterpret_cast<void**>(&document));
            ole->Release();
            if (FAILED(queried)) document = nullptr;
        }
        if (document) {
            // WM_SETREDRAW alone still lets hundreds of selection/format
            // changes update RichEdit's internal view. TOM batches those
            // updates too; its reference count preserves an outer freeze.
            LONG count = 0;
            frozen = SUCCEEDED(document->Freeze(&count)) && count > 0;
        }
    }
    ~RenderScope() {
        if (document) {
            if (frozen) { LONG count = 0; document->Unfreeze(&count); }
            document->Release();
        }
        if (rich) {
            // Item-link formatting may have enabled ENM_LINK for the first
            // time. Retain it without losing the caller's other event bits.
            const LRESULT added = SendMessageW(edit, EM_GETEVENTMASK, 0, 0) & ENM_LINK;
            SendMessageW(edit, EM_SETEVENTMASK, 0, event_mask | added);
        }
        ui::ResumeRedrawIfSuspended(edit, redraw_suspended);
    }
    RenderScope(const RenderScope&) = delete;
    RenderScope& operator=(const RenderScope&) = delete;
};

void FinishRender(HWND edit) {
    SendMessageW(edit, EM_SETSEL, 0, 0);
    SendMessageW(edit, EM_SCROLLCARET, 0, 0);
}

} // namespace

void InvalidateRender(HWND edit) {
    g_render_states.erase(edit);
}

void RenderItem(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                DetailTab tab, COLORREF field_color, COLORREF text_color,
                const std::vector<ItemLink>& links) {
    if (edit == nullptr) return;
    if (RenderIsCurrent(edit, RenderKind::item, tab, rich_edit_module,
                        field_color, text_color, text, links)) return;
    InvalidateRender(edit);
    RenderScope render(edit, rich_edit_module != nullptr);
    ui::SetText(edit, text);
    std::vector<RenderState::LinkRange> link_ranges;
    if (rich_edit_module != nullptr) {
        const auto displayed = ReadDisplayedText(edit);
        if (!displayed) return; // Never cache a partially formatted document.
        const auto& formatted = *displayed;
        ApplyBodyStyle(edit, field_color, text_color);
        constexpr std::array<HeadingStyle, 13> headings{{
            {L"✦ 核心效果", RGB(100, 190, 151), 260},
            {L"◆ 游戏属性", RGB(125, 193, 157), 250},
            {L"◇ 道具池权重（忏悔+）", RGB(112, 174, 224), 250},
            {L"⚠ 注意 · 覆盖 / 不叠加", RGB(231, 164, 78), 260},
            {L"◈ 协同组合", RGB(190, 125, 211), 260},
            {L"↗ 资料来源", RGB(105, 164, 218), 260},
            {L"◆ 完整数据库资料", RGB(196, 184, 158), 250},
            {L"◇ 说明差异", RGB(196, 184, 158), 245},
            {L"◇ 技术字段", RGB(157, 152, 145), 245},
            {L"◆ 数据审核", RGB(231, 164, 78), 250},
            {L"◆ 数据来源文档", RGB(112, 153, 188), 250},
            {L"◆ 其他来源记录", RGB(112, 153, 188), 250},
            {L"◆ 媒体关联", RGB(190, 125, 211), 250},
        }};
        constexpr std::array<KeywordStyle, 23> keywords{{
            {L"拾取后", RGB(108, 199, 158), true, true},
            {L"获得", RGB(108, 199, 158), true, true},
            {L"增加", RGB(108, 199, 158), true, true},
            {L"提升", RGB(108, 199, 158), true, true},
            {L"强化", RGB(108, 199, 158), true, true},
            {L"生成", RGB(108, 199, 158), true, true},
            {L"减少", RGB(235, 176, 95), true},
            {L"降低", RGB(235, 176, 95), true},
            {L"消耗", RGB(235, 176, 95), true},
            {L"警告", RGB(235, 176, 95), true},
            {L"注意", RGB(235, 176, 95), true},
            {L"不叠加", RGB(235, 176, 95), true},
            {L"待复核", RGB(235, 176, 95), true},
            {L"图标", RGB(112, 174, 224), true},
            {L"来源", RGB(112, 174, 224), true},
            {L"道具池", RGB(112, 174, 224), true},
            {L"版本", RGB(112, 174, 224), false},
            {L"修订", RGB(112, 174, 224), false},
            {L"关联道具", RGB(198, 139, 220), true},
            {L"协同", RGB(198, 139, 220), true},
            {L"变身", RGB(198, 139, 220), true},
            {L"组合", RGB(198, 139, 220), true},
            {L"可信度", RGB(198, 139, 220), false},
        }};
        ApplyKeywordStyles(edit, formatted, keywords);
        ApplyHeadingStyles(edit, formatted, headings);

        std::size_t line_begin = 0;
        const COLORREF bullet_color = tab == DetailTab::notes ? RGB(231, 164, 78) :
            tab == DetailTab::synergies ? RGB(190, 125, 211) :
            tab == DetailTab::source ? RGB(112, 174, 224) : RGB(100, 190, 151);
        while (line_begin < formatted.size()) {
            const std::size_t line_end = formatted.find_first_of(L"\r\n", line_begin);
            const std::size_t logical_end = line_end == std::wstring::npos
                ? formatted.size() : line_end;
            std::size_t content = line_begin;
            while (content < logical_end &&
                   (formatted[content] == L' ' || formatted[content] == L'\r')) ++content;
            if (content < logical_end && formatted[content] == L'•') {
                PARAFORMAT2 paragraph{};
                paragraph.cbSize = sizeof(paragraph);
                paragraph.dwMask = PFM_STARTINDENT | PFM_SPACEAFTER;
                paragraph.dxStartIndent = 140;
                paragraph.dySpaceAfter = 70;
                SendMessageW(edit, EM_SETSEL, static_cast<WPARAM>(content),
                             static_cast<LPARAM>(logical_end));
                SendMessageW(edit, EM_SETPARAFORMAT, 0,
                             reinterpret_cast<LPARAM>(&paragraph));
                CHARFORMAT2W bullet{};
                bullet.cbSize = sizeof(bullet);
                bullet.dwMask = CFM_COLOR | CFM_BOLD;
                bullet.dwEffects = CFE_BOLD;
                bullet.crTextColor = bullet_color;
                SendMessageW(edit, EM_SETSEL, static_cast<WPARAM>(content),
                             static_cast<LPARAM>(content + 1));
                SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                             reinterpret_cast<LPARAM>(&bullet));
                if (tab == DetailTab::synergies) {
                    const std::size_t colon = formatted.find_first_of(L"：:", content + 1);
                    if (colon != std::wstring::npos && colon < logical_end) {
                        CHARFORMAT2W name{};
                        name.cbSize = sizeof(name);
                        name.dwMask = CFM_COLOR | CFM_BOLD;
                        name.dwEffects = CFE_BOLD;
                        name.crTextColor = RGB(205, 145, 222);
                        SendMessageW(edit, EM_SETSEL,
                                     static_cast<WPARAM>(content + 1),
                                     static_cast<LPARAM>(colon + 1));
                        SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION,
                                     reinterpret_cast<LPARAM>(&name));
                    }
                }
            }
            if (line_end == std::wstring::npos) break;
            line_begin = line_end + 1;
        }
        link_ranges = ApplyItemLinks(edit, formatted, links);
    }
    FinishRender(edit);
    RememberRender(edit, RenderKind::item, tab, rich_edit_module,
                   field_color, text_color, text, links);
    g_render_states[edit].link_ranges = std::move(link_ranges);
}

std::optional<int> LinkItemId(HWND edit, const CHARRANGE& range) {
    if (edit == nullptr || range.cpMin < 0 || range.cpMax <= range.cpMin) return {};
    const auto found = g_render_states.find(edit);
    if (found == g_render_states.end() || found->second.kind != RenderKind::item) return {};
    for (const auto& link : found->second.link_ranges) {
        if (range.cpMin != link.range.cpMin || range.cpMax != link.range.cpMax) continue;
        std::wstring actual(link.label.size() + 1, L'\0');
        TEXTRANGEW text_range{range, actual.data()};
        const LRESULT copied = SendMessageW(edit, EM_GETTEXTRANGE, 0,
                                            reinterpret_cast<LPARAM>(&text_range));
        if (copied == static_cast<LRESULT>(link.label.size()) &&
            actual.compare(0, link.label.size(), link.label) == 0) return link.item_id;
    }
    return {};
}

void RenderEnemy(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                 COLORREF field_color, COLORREF text_color) {
    if (edit == nullptr) return;
    if (RenderIsCurrent(edit, RenderKind::enemy, DetailTab::effects,
                        rich_edit_module, field_color, text_color, text)) return;
    InvalidateRender(edit);
    RenderScope render(edit, rich_edit_module != nullptr);
    ui::SetText(edit, text);
    if (rich_edit_module != nullptr) {
        const auto displayed = ReadDisplayedText(edit);
        if (!displayed) return;
        ApplyBodyStyle(edit, field_color, text_color);
        constexpr std::array<HeadingStyle, 7> headings{{
            {L"◆ 中文维基简介", RGB(196, 184, 158), 260},
            {L"↯ 行动模式", RGB(231, 164, 78), 260},
            {L"◫ 实体数据", RGB(105, 164, 218), 260},
            {L"↗ 资料来源", RGB(190, 125, 211), 260},
            {L"【行动模式】", RGB(231, 164, 78), 260},
            {L"【攻击方式】", RGB(231, 164, 78), 260},
            {L"【阶段】", RGB(190, 125, 211), 260},
        }};
        ApplyHeadingStyles(edit, *displayed, headings);
    }
    FinishRender(edit);
    RememberRender(edit, RenderKind::enemy, DetailTab::effects,
                   rich_edit_module, field_color, text_color, text);
}

void RenderPocket(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                  COLORREF field_color, COLORREF text_color) {
    if (edit == nullptr) return;
    if (RenderIsCurrent(edit, RenderKind::pocket, DetailTab::effects,
                        rich_edit_module, field_color, text_color, text)) return;
    InvalidateRender(edit);
    RenderScope render(edit, rich_edit_module != nullptr);
    ui::SetText(edit, text);
    if (rich_edit_module != nullptr) {
        const auto displayed = ReadDisplayedText(edit);
        if (!displayed) return;
        ApplyBodyStyle(edit, field_color, text_color);
        constexpr std::array<HeadingStyle, 4> headings{{
            {L"效果", RGB(231, 164, 78), 250},
            {L"当前状态", RGB(105, 164, 218), 250},
            {L"来源", RGB(190, 125, 211), 250},
            {L"口袋图鉴", RGB(196, 184, 158), 250},
        }};
        ApplyHeadingStyles(edit, *displayed, headings);
    }
    FinishRender(edit);
    RememberRender(edit, RenderKind::pocket, DetailTab::effects,
                   rich_edit_module, field_color, text_color, text);
}

} // namespace isaac_lens::controller::detail
