#include "page_transition_regressions.h"

#include <Windows.h>
#include <CommCtrl.h>

#include <array>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "ui_page_controller.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct Messages { unsigned redraw = 0; unsigned checks = 0; unsigned combo_selection = 0; };
LRESULT CALLBACK CountMessages(HWND window, UINT message, WPARAM wp, LPARAM lp,
                              UINT_PTR id, DWORD_PTR data) {
    auto& counts = *reinterpret_cast<Messages*>(data);
    if (message == WM_SETREDRAW) ++counts.redraw;
    if (message == BM_SETCHECK) ++counts.checks;
    if (message == CB_SETCURSEL) ++counts.combo_selection;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, CountMessages, id);
    return DefSubclassProc(window, message, wp, lp);
}

constexpr std::array<int, 12> navigation_ids{
    id_nav_overview, id_nav_library, id_nav_trinkets, id_nav_recommendations,
    id_nav_modifier, id_nav_teleport, id_nav_loadouts, id_nav_history,
    id_nav_data, id_nav_enemies, id_nav_pocket, id_nav_settings};

struct Fixture {
    AppState app;
    Messages host_messages, nav_messages, combo_messages;
    bool initialized = true;
    bool batch = false;
    static constexpr UINT_PTR focus_timer = 719;
    explicit Fixture(bool visible = false) {
        app.window = CreateWindowExW(0, L"STATIC", L"page fixture",
            WS_POPUP | (visible ? WS_VISIBLE : 0), -30000, -30000, 800, 600,
            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create page fixture");
        Require(SetWindowSubclass(app.window, CountMessages, 1,
            reinterpret_cast<DWORD_PTR>(&host_messages)) != FALSE, "cannot count host messages");
        for (std::size_t i = 0; i < navigation_ids.size(); ++i) {
            app.nav_buttons[i] = CreateWindowExW(0, L"BUTTON", L"navigation",
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 5, 10 + static_cast<int>(i) * 30, 150, 28,
                app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(navigation_ids[i])),
                nullptr, nullptr);
            Require(app.nav_buttons[i] != nullptr && SetWindowSubclass(
                app.nav_buttons[i], CountMessages, 1, reinterpret_cast<DWORD_PTR>(&nav_messages)),
                "cannot create navigation fixture");
        }
        app.page_title = CreateWindowExW(0, L"STATIC", L"old title", WS_CHILD | WS_VISIBLE,
            200, 100, 580, 48, app.window, nullptr, nullptr, nullptr);
        app.search_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE,
            200, 160, 200, 30, app.window, nullptr, nullptr, nullptr);
        app.portrait_nav = CreateWindowExW(0, L"COMBOBOX", L"",
            WS_CHILD | CBS_DROPDOWNLIST, 200, 10, 200, 200,
            app.window, nullptr, nullptr, nullptr);
        Require(app.page_title && app.search_edit && app.portrait_nav, "cannot create page controls");
        Require(SetWindowSubclass(app.portrait_nav, CountMessages, 1,
            reinterpret_cast<DWORD_PTR>(&combo_messages)), "cannot count combo messages");
        for (int page = 0; page < 12; ++page) {
            const LRESULT row = SendMessageW(app.portrait_nav, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(L"page"));
            SendMessageW(app.portrait_nav, CB_SETITEMDATA, row, page);
        }
        Clear();
    }
    ~Fixture() {
        KillTimer(app.window, focus_timer);
        DestroyWindow(app.window);
    }
    void Clear() {
        ValidateRect(app.window, nullptr);
        for (HWND nav : app.nav_buttons) ValidateRect(nav, nullptr);
        host_messages = {}; nav_messages = {}; combo_messages = {};
    }
    unsigned DirtyNavigation() const {
        unsigned count = 0;
        for (HWND nav : app.nav_buttons) if (GetUpdateRect(nav, nullptr, FALSE)) ++count;
        return count;
    }
    void Activate(PageId page, const ui_page::Hooks& hooks = {}) {
        ui_page::Activate(app, app.window, page, initialized, batch, focus_timer, hooks);
    }
};

struct HookProbe {
    Fixture* fixture = nullptr;
    unsigned prepared = 0, visibility = 0, layout = 0;
    bool throw_layout = false;
};
thread_local HookProbe* current_probe = nullptr;
struct ProbeScope {
    HookProbe* previous = current_probe;
    explicit ProbeScope(HookProbe& probe) { current_probe = &probe; }
    ~ProbeScope() { current_probe = previous; }
};
void Prepared() { ++current_probe->prepared; }
void Visible(HWND) {
    auto& probe = *current_probe;
    Require(probe.fixture->batch, "visibility ran outside page transaction");
    ++probe.visibility;
}
void Layout(HWND) {
    auto& probe = *current_probe;
    Require(probe.visibility == 1 && probe.fixture->batch,
        "layout was not completed in the same transaction as visibility");
    ++probe.layout;
    if (probe.throw_layout) throw std::runtime_error("injected layout failure");
}
ui_page::Hooks Hooks() {
    ui_page::Hooks hooks;
    hooks.page_title = [](PageId) { return L"new title"; };
    hooks.settings_page = Prepared;
    hooks.apply_visibility = Visible;
    hooks.layout = Layout;
    return hooks;
}
}

void RunPageTransitionRegressions() {
    const std::vector<std::pair<const char*, std::function<void()>>> cases{
        {"hidden host stays hidden", [] {
            Fixture fixture;
            fixture.Activate(PageId::settings);
            std::cout << "    hidden_host_visible=" << (IsWindowVisible(fixture.app.window) != FALSE)
                << " redraw_messages=" << fixture.host_messages.redraw << '\n';
            Require(!IsWindowVisible(fixture.app.window), "switching a hidden page surfaces the host");
            Require(fixture.host_messages.redraw == 0, "hidden host was sent WM_SETREDRAW");
        }},
        {"only old and new navigation are dirtied", [] {
            Fixture fixture(true);
            fixture.Activate(PageId::settings);
            std::cout << "    dirty_navigation=" << fixture.DirtyNavigation()
                << " ownerdraw_check_messages=" << fixture.nav_messages.checks << '\n';
            Require(fixture.DirtyNavigation() == 2, "unchanged navigation is repainted on every switch");
            Require(fixture.nav_messages.checks == 0, "owner-draw navigation receives unused checkbox state");
            Require(IsWindowVisible(fixture.app.window) && !fixture.batch,
                "visible host did not restore its paint state");
        }},
        {"same page is a complete no-op", [] {
            Fixture fixture(true);
            fixture.Activate(PageId::overview);
            Require(fixture.host_messages.redraw == 0 && fixture.nav_messages.checks == 0 &&
                fixture.DirtyNavigation() == 0, "repeated page activation has side effects");
        }},
        {"outer transaction retains redraw ownership", [] {
            Fixture fixture(true);
            SendMessageW(fixture.app.window, WM_SETREDRAW, FALSE, 0);
            fixture.batch = true;
            fixture.Clear();
            fixture.Activate(PageId::settings);
            const bool retained = fixture.batch && fixture.host_messages.redraw == 0 &&
                !IsWindowVisible(fixture.app.window);
            SendMessageW(fixture.app.window, WM_SETREDRAW, TRUE, 0);
            fixture.batch = false;
            Require(retained, "page activation resumes an outer paint transaction early");
        }},
        {"failure restores paint and allows retry", [] {
            Fixture fixture(true);
            HookProbe probe{&fixture};
            ProbeScope scope(probe);
            probe.throw_layout = true;
            bool threw = false;
            try { fixture.Activate(PageId::settings, Hooks()); }
            catch (const std::runtime_error&) { threw = true; }
            const bool restored = !fixture.batch && IsWindowVisible(fixture.app.window) &&
                !fixture.initialized;
            // Baseline may leave redraw disabled; repair only this isolated fixture.
            if (!restored) { SendMessageW(fixture.app.window, WM_SETREDRAW, TRUE, 0); fixture.batch = false; }
            Require(threw && restored, "failed layout leaves painting suspended or suppresses retry");
            probe = {&fixture};
            fixture.Activate(PageId::settings, Hooks());
            Require(probe.prepared == 1 && probe.visibility == 1 && probe.layout == 1 && fixture.initialized,
                "page cannot recover from failed preparation");
        }},
        {"visibility and layout complete before redraw resumes", [] {
            Fixture fixture(true);
            HookProbe probe{&fixture};
            ProbeScope scope(probe);
            fixture.Activate(PageId::settings, Hooks());
            Require(probe.prepared == 1 && probe.visibility == 1 && probe.layout == 1 &&
                fixture.host_messages.redraw == 2 && !fixture.batch, "page transaction ordering changed");
            RECT dirty{};
            Require(GetUpdateRect(fixture.app.window, &dirty, FALSE) && dirty.left >= 200 && dirty.top >= 100,
                "page paint invalidates unrelated top or navigation surfaces");
        }},
        {"portrait selection unchanged is not resent", [] {
            Fixture fixture;
            SendMessageW(fixture.app.portrait_nav, CB_SETCURSEL, static_cast<WPARAM>(PageId::settings), 0);
            fixture.Clear();
            fixture.Activate(PageId::settings);
            Require(fixture.combo_messages.combo_selection == 0, "unchanged portrait selection was resent");
        }},
        {"first activation initializes all navigation", [] {
            Fixture fixture(true);
            fixture.initialized = false;
            fixture.Activate(PageId::overview);
            Require(fixture.initialized && fixture.DirtyNavigation() == navigation_ids.size(),
                "first activation leaves navigation uninitialized");
        }},
        {"all twelve page identities retain precise navigation", [] {
            Fixture fixture(true);
            constexpr std::array<PageId, 12> pages{
                PageId::library, PageId::trinkets, PageId::recommendations, PageId::modifier,
                PageId::teleport, PageId::loadouts, PageId::history, PageId::data,
                PageId::enemies, PageId::pocket, PageId::settings, PageId::overview};
            for (PageId page : pages) {
                fixture.Clear();
                fixture.Activate(page);
                Require(fixture.app.active_page == page && fixture.DirtyNavigation() == 2,
                    "navigation mapping fails on a noncontiguous control ID");
            }
        }},
        {"leaving library cancels delayed search focus", [] {
            Fixture fixture;
            fixture.Activate(PageId::library);
            fixture.Activate(PageId::settings);
            Sleep(120);
            MSG message{};
            Require(!PeekMessageW(&message, fixture.app.window, WM_TIMER, WM_TIMER, PM_REMOVE),
                "old library focus timer remains scheduled after leaving page");
        }},
        {"missing host is a no-op", [] {
            AppState app;
            bool initialized = false, batch = false;
            ui_page::Activate(app, nullptr, PageId::settings, initialized, batch,
                Fixture::focus_timer, {});
            Require(!initialized && !batch && app.active_page == PageId::overview,
                "missing host changed page state");
        }},
    };
    unsigned failed = 0;
    for (const auto& [name, run] : cases) {
        try { run(); std::cout << "  [PASS] " << name << '\n'; }
        catch (const std::exception& error) {
            ++failed;
            std::cerr << "  [FAIL] " << name << ": " << error.what() << '\n';
        }
    }
    if (failed) throw std::runtime_error(std::to_string(failed) + " page transition regressions");
}
}

#if defined(ISAAC_LENS_PAGE_PROBE)
int main() {
    try { isaac_lens::controller::tests::RunPageTransitionRegressions(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
