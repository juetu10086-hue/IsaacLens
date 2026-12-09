#include "ui_declutter_regressions.h"
#include <Windows.h>
#include <CommCtrl.h>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include "item_library_controls.h"
#include "ui_visibility.h"
#include "ui_control_style.h"
#include "ui_command_router.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct DetailFixture {
    AppState app;
    DetailFixture() {
        app.detail_has_selection = true;
        app.window = CreateWindowExW(0, L"STATIC", L"isolated detail actions", WS_POPUP,
            -30000, -30000, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create detail fixture");
        app.detail_back = Make(id_detail_back);
        app.detail_more = Make(id_detail_more);
        app.detail_clear = Make(id_detail_clear);
        app.source_copy = Make(id_source_copy);
        app.detail_compact_toggle = Make(id_detail_compact_toggle);
        app.detail_search = Make(id_detail_search);
        app.detail_filter_status = Make(id_detail_filter_status);
        app.item_header = Make(id_item_header);
        app.item_details = Make(id_item_details);
        app.owned_items = Make(id_owned_items);
        app.recommendations = Make(id_recommendations);
        Make(id_rec_group);
        for (std::size_t i = 0; i < app.detail_tabs.size(); ++i)
            app.detail_tabs[i] = Make(id_detail_effects + static_cast<int>(i));
    }
    ~DetailFixture() { DestroyWindow(app.window); }
    HWND Make(int id) const {
        auto control = CreateWindowExW(0, L"BUTTON", L"fixture", WS_CHILD | WS_VISIBLE,
            0, 0, 50, 30, app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        Require(control != nullptr, "cannot create detail action");
        return control;
    }
};
LRESULT CALLBACK ShowCounter(HWND control, UINT message, WPARAM wp, LPARAM lp,
    UINT_PTR id, DWORD_PTR data) {
    if (message == WM_SHOWWINDOW) ++*reinterpret_cast<unsigned*>(data);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(control, ShowCounter, id);
    return DefSubclassProc(control, message, wp, lp);
}
}

void RunDetailOverflowRegressions() {
    DetailFixture fixture;
    for (unsigned bits = 0; bits < 16; ++bits) {
        EnableWindow(fixture.app.detail_back, (bits & 1) != 0);
        EnableWindow(fixture.app.detail_clear, (bits & 2) != 0);
        EnableWindow(fixture.app.source_copy, (bits & 4) != 0);
        fixture.app.detail_header_compact = (bits & 8) != 0;
        const auto actions = item_library_controls::DetailPopupActions(fixture.app);
        HMENU menu = item_library_controls::CreateDarkActionMenu(actions);
        Require(menu != nullptr, "cannot create production detail menu");
        struct Cleanup { HMENU menu; ~Cleanup() { DestroyMenu(menu); } } cleanup{menu};
        Require(GetMenuItemCount(menu) == 4, "detail action was lost during consolidation");
        for (std::size_t i = 0; i < actions.size(); ++i) {
            MENUITEMINFOW item{sizeof(item)};
            item.fMask = MIIM_ID | MIIM_STATE | MIIM_FTYPE | MIIM_DATA;
            Require(GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &item) != FALSE,
                "cannot inspect detail menu item");
            Require(item.wID == actions[i].command && item.fType == MFT_OWNERDRAW,
                "detail menu changed native command or dark drawing");
            const bool enabled = i == 3 || (bits & (1u << i)) != 0;
            Require(((item.fState & MFS_DISABLED) == 0) == enabled && actions[i].enabled == enabled,
                "detail menu ignored incumbent availability");
            Require(((item.fState & MFS_CHECKED) != 0) == (i == 3 && fixture.app.detail_header_compact),
                "compact menu check does not reflect current mode");
            wchar_t label[80]{};
            Require(GetMenuStringW(menu, static_cast<UINT>(i), label, 80, MF_BYPOSITION) > 0 &&
                std::wstring(label) == actions[i].label, "owner-draw menu lost its accessible Chinese label");
        }
    }
    // Utility commands still route to the existing callbacks exactly once.
    ui_commands::Context context;
    context.app = &fixture.app;
    std::array<unsigned, 3> calls{};
    context.presentation.clear_detail_search = [&] { ++calls[0]; };
    context.presentation.copy_source = [&] { ++calls[1]; };
    context.presentation.toggle_detail_compact = [&] { ++calls[2]; };
    for (int id : {id_detail_clear, id_source_copy, id_detail_compact_toggle})
        Require(ui_commands::Handle(MAKEWPARAM(id, BN_CLICKED), 0, context), "utility route lost");
    Require(calls == std::array<unsigned, 3>{1, 1, 1}, "detail utility command duplicated");
    std::cout << "  detail_menu_state_cases=16 actions_preserved=4 routes_once=3\n";
}

void RunDeclutterVisibilityRegressions() {
    DetailFixture fixture;
    unsigned changes = 0;
    for (HWND control : {fixture.app.detail_search, fixture.app.detail_filter_status,
        fixture.app.detail_more, fixture.app.detail_back, fixture.app.detail_clear,
        fixture.app.source_copy, fixture.app.detail_compact_toggle})
        SetWindowSubclass(control, ShowCounter, 1, reinterpret_cast<DWORD_PTR>(&changes));
    unsigned cases = 0;
    for (bool portrait : {false, true}) {
        for (PageId page : {PageId::overview, PageId::library, PageId::recommendations}) {
            fixture.app.active_page = page;
            ui_visibility::Apply(fixture.app, fixture.app.window, portrait, 0, {});
            const auto shown = [](HWND control) { return (GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0; };
            Require(shown(fixture.app.detail_more) && shown(fixture.app.detail_search) &&
                shown(fixture.app.detail_filter_status), "primary detail tools missing");
            Require(shown(fixture.app.recommendations) == (page == PageId::recommendations) &&
                shown(GetDlgItem(fixture.app.window, id_rec_group)) == (page == PageId::recommendations),
                "recommendations are duplicated in overview or missing from their dedicated page");
            Require(shown(fixture.app.owned_items) == (page == PageId::overview),
                "overview lost its owned inventory");
            for (HWND hidden : {fixture.app.detail_back, fixture.app.detail_clear,
                fixture.app.source_copy, fixture.app.detail_compact_toggle})
                Require(!shown(hidden), "secondary action is duplicated outside More menu");
            changes = 0;
            for (int repeat = 0; repeat < 100; ++repeat)
                ui_visibility::Apply(fixture.app, fixture.app.window, portrait, 0, {});
            Require(changes == 0, "identical page refresh hides/shows detail controls");
            ++cases;
        }
    }
    std::cout << "  declutter_visibility_cases=" << cases << " identical_refresh_show_messages=0\n";
}

void RunNavigationSurfaceRegressions() {
    using namespace ui::controls;
    HDC dc = CreateCompatibleDC(nullptr);
    Require(dc != nullptr, "cannot create navigation drawing context");
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 400; info.bmiHeader.biHeight = -120;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    Require(bitmap != nullptr, "cannot create navigation canvas");
    const auto previous = SelectObject(dc, bitmap);
    struct Cleanup {
        HDC dc; HBITMAP bitmap; HGDIOBJ previous;
        ~Cleanup() { SelectObject(dc, previous); DeleteObject(bitmap); DeleteDC(dc); }
    } cleanup{dc, bitmap, previous};
    unsigned cases = 0;
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        const RECT area{0, 0, s(180), s(34)};
        for (COLORREF backdrop : {background, surface}) {
            for (auto kind : {ButtonSurface::navigation, ButtonSurface::tab}) {
                for (unsigned bits = 0; bits < 32; ++bits) {
                    const ButtonState state{(bits & 1) != 0, (bits & 2) != 0,
                        (bits & 4) != 0, (bits & 8) != 0, (bits & 16) != 0};
                    DrawNavigationSurface(dc, area, state, dpi, kind, backdrop);
                    const auto palette = ResolveNavigationPalette(state, backdrop);
                    Require(GetPixel(dc, area.right / 2, area.bottom / 2) == palette.fill,
                        "navigation surface does not match interaction state");
                    Require(GetPixel(dc, 0, 0) == backdrop, "navigation leaves a stale outer pixel");
                    if (bits == 0)
                        Require(GetPixel(dc, area.right / 2, s(1)) == backdrop,
                            "idle navigation still has an outline");
                    if (state.focused && !state.disabled)
                        Require(GetPixel(dc, area.right / 2, s(1)) == focus,
                            "flat navigation lost keyboard focus visibility");
                    if (state.selected) {
                        const int x = kind == ButtonSurface::navigation ? s(1) + s(3) : area.right / 2;
                        const int y = kind == ButtonSurface::navigation ? area.bottom / 2 : area.bottom - s(3);
                        Require(GetPixel(dc, x, y) == (state.disabled ? muted :
                            kind == ButtonSurface::navigation ? ink : accent_edge), "selected navigation lost its marker");
                    }
                    ++cases;
                }
            }
        }
    }
    std::cout << "  flat_navigation_paint_cases=" << cases << '\n';
}
}
