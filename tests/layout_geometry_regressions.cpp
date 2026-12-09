#include "layout_geometry_regressions.h"
#include <Windows.h>

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

#include "ui_layout.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    AppState app;
    HFONT font = nullptr;
    explicit Fixture(int width, int height, UINT dpi) {
        app.detail_has_selection = true;
        app.window = CreateWindowExW(0, L"STATIC", L"layout fixture", WS_POPUP,
            -30000, -30000, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create layout fixture");
        font = CreateFontW(-MulDiv(16, static_cast<int>(dpi), 96), 0, 0, 0,
            FW_NORMAL, FALSE, FALSE, FALSE, GB2312_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        Require(font != nullptr, "cannot create production body font");
        Make(id_info_group, L"资料详情");
        Make(id_owned_group, L"持有道具与饰品");
        app.owned_items = Make(id_owned_items, L"持有列表");
        app.page_title = Make(id_page_title, L"局内概览");
        app.item_header = Make(id_item_header, L"道具");
        app.detail_search = Make(id_detail_search, L"");
        app.detail_clear = Make(id_detail_clear, L"清除");
        app.source_copy = Make(id_source_copy, L"复制地址");
        app.detail_compact_toggle = Make(id_detail_compact_toggle, L"紧凑资料头");
        app.detail_filter_status = Make(id_detail_filter_status, L"等待选择");
        app.detail_back = Make(id_detail_back, L"返回");
        app.detail_more = Make(id_detail_more, L"更多");
        app.item_details = Make(id_item_details, L"完整中文道具资料");
        for (std::size_t i = 0; i < app.detail_tabs.size(); ++i)
            app.detail_tabs[i] = Make(id_detail_effects + static_cast<int>(i), L"资料");
    }
    ~Fixture() { DestroyWindow(app.window); if (font) DeleteObject(font); }
    HWND Make(int id, const wchar_t* label) const {
        HWND control = CreateWindowExW(0, L"STATIC", label, WS_CHILD | WS_VISIBLE,
            0, 0, 1, 1, app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            nullptr, nullptr);
        Require(control != nullptr, "cannot create layout control");
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        return control;
    }
    RECT Bounds(HWND control) const {
        RECT bounds{};
        Require(GetWindowRect(control, &bounds) != FALSE, "cannot read child bounds");
        MapWindowPoints(HWND_DESKTOP, app.window, reinterpret_cast<POINT*>(&bounds), 2);
        return bounds;
    }
    int CaptionWidth(HWND control) const {
        wchar_t caption[128]{};
        const int count = GetWindowTextW(control, caption, static_cast<int>(std::size(caption)));
        HDC dc = GetDC(control);
        const auto old = SelectObject(dc, font);
        SIZE size{};
        const bool measured = GetTextExtentPoint32W(dc, caption, count, &size) != FALSE;
        SelectObject(dc, old);
        ReleaseDC(control, dc);
        Require(measured, "cannot measure real Chinese caption");
        return size.cx;
    }
};
}

void RunDetailToolbarGeometryRegressions() {
    const auto previous_dpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct DpiRestore {
        DPI_AWARENESS_CONTEXT previous;
        ~DpiRestore() { if (previous) SetThreadDpiAwarenessContext(previous); }
    } restore{previous_dpi};
    unsigned cases = 0, failed = 0;
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        for (const SIZE outer : {SIZE{1000, 650}, SIZE{1180, 760}, SIZE{1600, 1000}}) {
            // Match the supported outer-window sizes, not an unrealistically
            // generous client area. Test parameterized layout/font geometry;
            // this is not a physical multi-monitor DPI transition test.
            RECT adjusted{0, 0, s(outer.cx), s(outer.cy)};
            Require(AdjustWindowRectExForDpi(&adjusted, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                FALSE, WS_EX_COMPOSITED, dpi) != FALSE, "cannot model native frame");
            const int width = s(outer.cx) * 2 - (adjusted.right - adjusted.left);
            const int height = s(outer.cy) * 2 - (adjusted.bottom - adjusted.top);
            for (PageId page : {PageId::overview, PageId::library, PageId::recommendations}) {
                for (bool compact : {false, true}) {
                    ++cases;
                    Fixture fixture(width, height, dpi);
                    fixture.app.active_page = page;
                    fixture.app.detail_header_compact = compact;
                    ui::LayoutControls(fixture.app, fixture.app.window, dpi, false, 0, {});
                    const RECT panel = fixture.Bounds(GetDlgItem(fixture.app.window, id_info_group));
                    if (page == PageId::overview) {
                        const RECT owned = fixture.Bounds(GetDlgItem(fixture.app.window, id_owned_group));
                        const int full_width = panel.right - owned.left;
                        Require(panel.right - panel.left >= full_width * 60 / 100,
                            "overview details still squeezed by a redundant third column");
                        Require(owned.right < panel.left && panel.bottom == owned.bottom,
                            "overview inventory and details do not align");
                    }
                    bool fits = true;
                    const std::array<HWND, 2> toolbar{fixture.app.detail_more, fixture.app.detail_filter_status};
                    for (HWND control : toolbar) {
                        const RECT bounds = fixture.Bounds(control);
                        const int required = fixture.CaptionWidth(control) + s(4);
                        fits = fits && bounds.right - bounds.left >= required &&
                            bounds.left >= panel.left && bounds.right <= panel.right;
                    }
                    const auto body = fixture.Bounds(fixture.app.item_details);
                    fits = fits && body.bottom <= panel.bottom && body.bottom <= height &&
                        body.bottom - body.top >= s(60);
                    if (!fits) {
                        ++failed;
                        std::cout << "  geometry_mismatch dpi=" << dpi << " outer=" << outer.cx << 'x' << outer.cy
                            << " page=" << static_cast<int>(page) << " compact=" << compact
                            << '\n';
                    }
                    const auto search = fixture.Bounds(fixture.app.detail_search);
                    Require(search.right - search.left >= s(100), "detail search became too narrow");
                    Require(body.top - search.bottom <= s(8), "secondary actions still reserve an extra toolbar row");
                    const auto last_tab = fixture.Bounds(fixture.app.detail_tabs.back());
                    Require(last_tab.right <= panel.right - s(8), "four detail tabs exceed the panel");
                    // Search/status/actions may share a row, but never overlap.
                    for (std::size_t i = 0; i < toolbar.size(); ++i) {
                        const auto first = fixture.Bounds(toolbar[i]);
                        RECT intersection{};
                        Require(!IntersectRect(&intersection, &first, &search), "toolbar overlaps search input");
                        for (std::size_t j = i + 1; j < toolbar.size(); ++j) {
                            const auto second = fixture.Bounds(toolbar[j]);
                            Require(!IntersectRect(&intersection, &first, &second), "toolbar controls overlap");
                        }
                    }
                    const RECT before = fixture.Bounds(fixture.app.item_details);
                    ui::LayoutControls(fixture.app, fixture.app.window, dpi, false, 0, {});
                    const RECT after = fixture.Bounds(fixture.app.item_details);
                    Require(EqualRect(&before, &after), "identical layout changed its geometry");
                }
            }
        }
    }
    // Full portrait pages are a scrolling document, not a clipped landscape
    // page. Their toolbar must fit within the information panel too.
    unsigned portrait_cases = 0;
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        for (int width : {420, 520, 640}) {
            for (PageId page : {PageId::overview, PageId::library, PageId::recommendations}) {
                for (bool compact : {false, true}) {
                    Fixture fixture(s(width), s(760), dpi);
                    fixture.app.active_page = page;
                    fixture.app.detail_header_compact = compact;
                    ui::LayoutControls(fixture.app, fixture.app.window, dpi, true, 0, {});
                    const auto panel = fixture.Bounds(GetDlgItem(fixture.app.window, id_info_group));
                    const std::array<HWND, 3> controls{fixture.app.detail_search,
                        fixture.app.detail_filter_status, fixture.app.detail_more};
                    for (std::size_t i = 0; i < controls.size(); ++i) {
                        const auto bounds = fixture.Bounds(controls[i]);
                        Require(bounds.left >= panel.left && bounds.right <= panel.right,
                            "portrait detail toolbar exceeds its panel");
                        Require(bounds.right - bounds.left >= fixture.CaptionWidth(controls[i]),
                            "portrait detail caption is clipped");
                        for (std::size_t j = i + 1; j < controls.size(); ++j) {
                            RECT overlap{};
                            const auto second = fixture.Bounds(controls[j]);
                            Require(!IntersectRect(&overlap, &bounds, &second), "portrait toolbar overlaps");
                        }
                    }
                    const auto search = fixture.Bounds(fixture.app.detail_search);
                    const auto body = fixture.Bounds(fixture.app.item_details);
                    Require(search.right - search.left >= s(180), "portrait search too narrow");
                    if (page == PageId::overview) {
                        RECT client{};
                        GetClientRect(fixture.app.window, &client);
                        Require(fixture.app.portrait_scroll_max + client.bottom - panel.bottom <= s(18),
                            "portrait overview retains an empty recommendation section below details");
                    }
                    Require(body.top - search.bottom <= s(8) && body.bottom <= panel.bottom,
                        "portrait details still lose space to a second utility row");
                    ++portrait_cases;
                }
            }
        }
    }
    std::cout << "  detail_toolbar_geometry_cases=" << cases << " mismatches=" << failed << '\n';
    std::cout << "  portrait_detail_toolbar_cases=" << portrait_cases << '\n';
    std::cout << "  overview_two_column_cases=24 portrait_no_duplicate_section_cases=24\n";
    Require(failed == 0, "supported window sizes clip Chinese detail actions or document");
}
}

#if defined(ISAAC_LENS_LAYOUT_PROBE)
int main() {
    try { isaac_lens::controller::tests::RunDetailToolbarGeometryRegressions(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
