#include <Windows.h>
#include <CommCtrl.h>
#include <Richedit.h>
#include <RichOle.h>
#include <tom.h>

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "detail_renderer.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct RichText {
    HMODULE module = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HWND window = module ? CreateWindowExW(0, MSFTEDIT_CLASS, L"",
        WS_POPUP | ES_MULTILINE | ES_READONLY | WS_VSCROLL,
        -30000, -30000, 320, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr) : nullptr;
    RichText() { Require(window != nullptr, "cannot create isolated RichEdit"); }
    ~RichText() {
        detail::InvalidateRender(window);
        if (window) DestroyWindow(window);
        if (module) FreeLibrary(module);
    }
    std::wstring Text() const {
        GETTEXTLENGTHEX length{GTL_NUMCHARS | GTL_PRECISE, 1200};
        const auto count = SendMessageW(window, EM_GETTEXTLENGTHEX,
            reinterpret_cast<WPARAM>(&length), 0);
        Require(count >= 0, "cannot read RichEdit length");
        std::wstring result(static_cast<std::size_t>(count) + 1, L'\0');
        GETTEXTEX read{};
        read.cb = static_cast<DWORD>(result.size() * sizeof(wchar_t));
        read.codepage = 1200;
        const auto copied = SendMessageW(window, EM_GETTEXTEX,
            reinterpret_cast<WPARAM>(&read), reinterpret_cast<LPARAM>(result.data()));
        Require(copied >= 0, "cannot read RichEdit text");
        result.resize(static_cast<std::size_t>(copied));
        return result;
    }
    LONG Position(const std::wstring& token) const {
        const auto pos = Text().find(token);
        Require(pos != std::wstring::npos, "expected token absent");
        return static_cast<LONG>(pos);
    }
    void Select(LONG begin, LONG end) const {
        CHARRANGE range{begin, end};
        SendMessageW(window, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
    }
    COLORREF Color(const std::wstring& token) const {
        const LONG pos = Position(token);
        Select(pos, pos + 1);
        CHARFORMAT2W style{}; style.cbSize = sizeof(style);
        SendMessageW(window, EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&style));
        return style.crTextColor;
    }
    PARAFORMAT2 Paragraph(const std::wstring& token) const {
        const LONG pos = Position(token);
        Select(pos, pos + 1);
        PARAFORMAT2 style{}; style.cbSize = sizeof(style);
        SendMessageW(window, EM_GETPARAFORMAT, 0, reinterpret_cast<LPARAM>(&style));
        return style;
    }
};
constexpr COLORREF field = RGB(27, 23, 22), ink = RGB(246, 235, 214);
void Item(RichText& edit, const std::wstring& text, DetailTab tab = DetailTab::effects,
          const std::vector<detail::ItemLink>& links = {}) {
    detail::RenderItem(edit.window, edit.module, text, tab, field, ink, links);
}
LRESULT CALLBACK CountRenderMessages(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR data) {
    auto& count = *reinterpret_cast<unsigned*>(data);
    if (message == WM_SETTEXT || message == EM_SETCHARFORMAT ||
        message == WM_SETREDRAW || message == EM_SETSEL || message == EM_EXSETSEL ||
        message == EM_SCROLLCARET) ++count;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, CountRenderMessages, id);
    return DefSubclassProc(window, message, wp, lp);
}
struct Document {
    ITextDocument* value = nullptr;
    explicit Document(HWND edit) {
        IRichEditOle* ole = nullptr;
        Require(SendMessageW(edit, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(&ole)) && ole,
            "cannot get isolated RichEdit OLE interface");
        const HRESULT result = ole->QueryInterface(__uuidof(ITextDocument),
            reinterpret_cast<void**>(&value));
        ole->Release();
        Require(SUCCEEDED(result) && value, "cannot get isolated TOM document");
    }
    ~Document() { if (value) value->Release(); }
    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;
};
LRESULT CALLBACK DenyDocument(HWND window, UINT message, WPARAM wp, LPARAM lp,
                              UINT_PTR id, DWORD_PTR) {
    if (message == EM_GETOLEINTERFACE) return 0;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, DenyDocument, id);
    return DefSubclassProc(window, message, wp, lp);
}
LRESULT CALLBACK CountNotifications(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                    UINT_PTR id, DWORD_PTR data) {
    auto& count = *reinterpret_cast<unsigned*>(data);
    if (message == WM_COMMAND && (HIWORD(wp) == EN_CHANGE || HIWORD(wp) == EN_UPDATE)) ++count;
    if (message == WM_NOTIFY && reinterpret_cast<NMHDR*>(lp)->code == EN_SELCHANGE) ++count;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, CountNotifications, id);
    return DefSubclassProc(window, message, wp, lp);
}
} // namespace

void RunDetailRenderingRegressions() {
    const std::vector<std::pair<const char*, std::function<void()>>> cases{
        {"CRLF heading and keyword offsets", [] {
            RichText edit;
            const std::wstring source = L"普通说明\r\n第二行\r\n◆ 完整数据库资料\r\n• 获得伤害。";
            Item(edit, source);
            std::cout << "  UTF16 source=" << source.size() << " displayed=" << edit.Text().size() << '\n';
            Require(edit.Color(L"◆ 完整数据库资料") == RGB(196, 184, 158), "heading format is shifted after CRLF");
            Require(edit.Color(L"获得") == RGB(108, 199, 158), "keyword format is shifted after CRLF");
            Require(edit.Color(L"伤害") == ink, "keyword formatting spills onto unrelated prose");
        }},
        {"LF CR and emoji paragraph boundaries", [] {
            for (const std::wstring separator : {L"\r\n", L"\n", L"\r"}) {
                RichText edit;
                Item(edit, L"中文 \U0001F431" + separator + L"普通行" + separator + L"• 这里增加伤害。");
                Require(edit.Color(L"增加") == RGB(108, 199, 158), "mixed newline keyword offset");
                Require(edit.Paragraph(L"•").dxStartIndent == 140, "bullet paragraph is not indented");
                Require(edit.Paragraph(L"普通行").dxStartIndent == 0, "bullet style leaks to earlier paragraph");
            }
        }},
        {"paragraph reset between different records", [] {
            RichText edit;
            Item(edit, L"• 第一条资料的要点");
            Require(edit.Paragraph(L"•").dxStartIndent == 140, "initial bullet style absent");
            Item(edit, L"另一条资料的普通正文");
            const auto style = edit.Paragraph(L"普通正文");
            Require(style.dxStartIndent == 0 && style.dySpaceBefore == 0 && style.dySpaceAfter == 0,
                "previous record paragraph style survived replacement");
        }},
        {"negative semantics and original text", [] {
            RichText edit;
            Item(edit, L"普通说明\r\n不会增加伤害。\r\n增加射速。");
            Require(edit.Color(L"增加伤害") == ink, "negative clause incorrectly highlighted as benefit");
            Require(edit.Color(L"增加射速") == RGB(108, 199, 158), "positive clause missing highlight");
            Require(edit.Text() == L"普通说明\r不会增加伤害。\r增加射速。", "renderer rewrites database prose");
        }},
        {"enemy and pocket heading offsets", [] {
            RichText edit;
            detail::RenderEnemy(edit.window, edit.module, L"名称\r\n说明\r\n【行动模式】\r\n正文", field, ink);
            Require(edit.Color(L"【行动模式】") == RGB(231, 164, 78), "enemy heading is shifted");
            detail::RenderPocket(edit.window, edit.module, L"名称\r\n说明\r\n当前状态\r\n正文", field, ink);
            Require(edit.Color(L"当前状态") == RGB(105, 164, 218), "pocket heading is shifted");
        }},
        {"structured link range and incidental mentions", [] {
            RichText edit;
            Item(edit, L"名称\r\n正文里提到狗头\r\n• 狗头：组合说明", DetailTab::synergies, {{4, L"狗头"}});
            const LONG heading = static_cast<LONG>(edit.Text().rfind(L"狗头"));
            Require(detail::LinkItemId(edit.window, {heading, heading + 2}) == 4, "canonical link range broken");
            const LONG mention = edit.Position(L"狗头");
            Require(!detail::LinkItemId(edit.window, {mention, mention + 2}), "prose mention became a link");
        }},
        {"identical render preserves selection without repaint", [] {
            RichText edit;
            const std::wstring text = L"普通正文\r\n第二行";
            Item(edit, text);
            edit.Select(1, 3);
            unsigned count = 0;
            Require(SetWindowSubclass(edit.window, CountRenderMessages, 641,
                reinterpret_cast<DWORD_PTR>(&count)) != FALSE, "cannot install render probe");
            Item(edit, text);
            Require(RemoveWindowSubclass(edit.window, CountRenderMessages, 641) != FALSE, "cannot remove probe");
            CHARRANGE range{};
            SendMessageW(edit.window, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&range));
            Require(count == 0 && range.cpMin == 1 && range.cpMax == 3, "unchanged detail rerendered or stole selection");
            Require(IsWindowVisible(edit.window) == FALSE, "hidden detail became visible");
        }},
        {"event mask preserved and structured links enabled", [] {
            RichText edit;
            constexpr DWORD mask = ENM_CHANGE | ENM_SELCHANGE | ENM_SCROLL | ENM_PROTECTED;
            SendMessageW(edit.window, EM_SETEVENTMASK, 0, mask);
            Item(edit, L"• 狗头：完整说明", DetailTab::synergies, {{4, L"狗头"}});
            Require(SendMessageW(edit.window, EM_GETEVENTMASK, 0, 0) == (mask | ENM_LINK),
                "formatting lost caller event bits or item links");
            detail::RenderEnemy(edit.window, edit.module, L"怪物资料\r\n【攻击方式】", field, ink);
            Require(SendMessageW(edit.window, EM_GETEVENTMASK, 0, 0) == (mask | ENM_LINK),
                "enemy render lost existing event mask");
            detail::RenderPocket(edit.window, edit.module, L"口袋图鉴\r\n效果", field, ink);
            Require(SendMessageW(edit.window, EM_GETEVENTMASK, 0, 0) == (mask | ENM_LINK),
                "pocket render lost existing event mask");
        }},
        {"TOM freeze ownership balanced", [] {
            RichText edit;
            Document document(edit.window);
            Item(edit, L"第一条资料\r\n• 增加伤害。");
            LONG count = 0;
            Require(SUCCEEDED(document.value->Freeze(&count)) && count == 1,
                "renderer leaked its document freeze");
            Item(edit, L"第二条资料\r\n• 获得射速。");
            Require(SUCCEEDED(document.value->Freeze(&count)) && count == 2,
                "renderer resumed caller's outer freeze");
            Require(SUCCEEDED(document.value->Unfreeze(&count)) && count == 1,
                "cannot balance inspection freeze");
            Require(SUCCEEDED(document.value->Unfreeze(&count)) && count == 0,
                "cannot balance outer freeze");
            Require(IsWindowVisible(edit.window) == FALSE, "TOM transaction surfaced hidden details");
        }},
        {"no TOM interface degrades to existing formatting", [] {
            RichText edit;
            Require(SetWindowSubclass(edit.window, DenyDocument, 642, 0), "cannot install TOM fallback probe");
            Item(edit, L"◆ 完整数据库资料\r\n• 增加伤害。");
            Require(edit.Color(L"增加") == RGB(108, 199, 158), "TOM fallback lost keyword formatting");
            Require(edit.Paragraph(L"•").dxStartIndent == 140, "TOM fallback lost paragraph formatting");
            Require(RemoveWindowSubclass(edit.window, DenyDocument, 642), "cannot remove TOM fallback probe");
        }},
        {"plain EDIT fallback remains hidden and complete", [] {
            HWND window = CreateWindowExW(0, L"EDIT", L"", WS_POPUP | ES_MULTILINE | ES_READONLY,
                -30000, -30000, 320, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            Require(window != nullptr, "cannot create plain EDIT fallback");
            const std::wstring source = L"中文资料\r\n• 完整内容";
            detail::RenderItem(window, nullptr, source, DetailTab::effects, field, ink);
            std::wstring actual(source.size() + 1, L'\0');
            actual.resize(GetWindowTextW(window, actual.data(), static_cast<int>(actual.size())));
            const bool correct = actual == source && !IsWindowVisible(window);
            detail::InvalidateRender(window);
            DestroyWindow(window);
            Require(correct, "plain fallback rewrote text or became visible");
        }},
        {"visible render suppresses intermediate notifications and keeps focus", [] {
            RichText edit;
            const HWND host = CreateWindowExW(0, L"STATIC", L"isolated notification host",
                WS_POPUP | WS_VISIBLE, -30000, -30000, 400, 200, nullptr, nullptr,
                GetModuleHandleW(nullptr), nullptr);
            Require(host != nullptr, "cannot create notification host");
            SetParent(edit.window, host);
            SetWindowLongPtrW(edit.window, GWL_STYLE,
                (GetWindowLongPtrW(edit.window, GWL_STYLE) & ~WS_POPUP) | WS_CHILD | WS_VISIBLE);
            unsigned notifications = 0;
            Require(SetWindowSubclass(host, CountNotifications, 643,
                reinterpret_cast<DWORD_PTR>(&notifications)), "cannot install notification probe");
            SendMessageW(edit.window, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE | ENM_UPDATE);
            const HWND focus = GetFocus();
            std::wstring source = L"◆ 完整数据库资料\r\n";
            for (int index = 0; index != 100; ++index) source += L"• 增加伤害，消耗资源。\r\n";
            Item(edit, source);
            const bool correct = notifications == 0 && GetFocus() == focus && IsWindowVisible(edit.window);
            SetParent(edit.window, nullptr);
            RemoveWindowSubclass(host, CountNotifications, 643);
            DestroyWindow(host);
            Require(correct, "intermediate render notified parent, stole focus, or hid visible details");
        }},
    };
    std::size_t failures = 0;
    for (const auto& [name, run] : cases) {
        try { run(); std::cout << "  [PASS] " << name << '\n'; }
        catch (const std::exception& error) {
            ++failures;
            std::cerr << "  [FAIL] " << name << ": " << error.what() << '\n';
        }
    }
    if (failures) throw std::runtime_error(std::to_string(failures) + " detail rendering cases failed");
}
} // namespace isaac_lens::controller::tests
