#include <Windows.h>

#include <iostream>
#include <limits>
#include <stdexcept>

#include "ui_window_router.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

struct ScrollFixture {
    HWND window = CreateWindowExW(0, L"STATIC", L"scroll regression",
        WS_OVERLAPPED, 0, 0, 480, 720, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    AppState app;
    bool portrait = true;
    UINT dpi = 96;
    int layouts = 0;
    int dispatches = 0;
    UINT lines = 3;
    ui_window::Context context;
    ScrollFixture() {
        Require(window != nullptr, "Cannot create hidden scroll fixture");
        app.window = window;
        app.portrait_scroll = 500;
        app.portrait_scroll_max = 2000;
        context.app = &app;
        context.portrait_mode = &portrait;
        context.dpi = &dpi;
        context.layout = [this](HWND) { ++layouts; };
        context.wheel_scroll_lines = [this] { return lines; };
    }
    ~ScrollFixture() { DestroyWindow(window); }
    void Wheel(short delta, WORD keys = 0) {
        ui_window::Handle(window, WM_MOUSEWHEEL, MAKEWPARAM(keys, delta), 0, context);
    }
    void Drain() {
        MSG message{};
        while (PeekMessageW(&message, window, WM_APP, 0xBFFF, PM_REMOVE)) {
            ++dispatches;
            ui_window::Handle(window, message.message, message.wParam, message.lParam, context);
        }
    }
};
}

void RunPortraitFocusRoutingRegression() {
    // The controller consumes these before calling the window router.
    Require(ui_window::kMessageScrollPortrait != WM_APP + 26 &&
            ui_window::kMessageScrollPortrait != WM_APP + 27,
            "Focus scroll message collides with offline data loading");
    ScrollFixture fixture;
    const auto result = ui_window::Handle(fixture.window, ui_window::kMessageScrollPortrait,
        720, 0, fixture.context);
    Require(result.handled && fixture.app.portrait_scroll == 720 && fixture.layouts == 1,
            "Focus navigation did not scroll the document exactly once");
}

void RunPortraitWheelRegression() {
    {
        ScrollFixture f;
        for (int i = 0; i < WHEEL_DELTA; ++i) f.Wheel(-1);
        Require(f.layouts == 0 && f.app.portrait_scroll == 500,
                "Wheel input synchronously laid out the document");
        f.Drain();
        Require(f.app.portrait_scroll == 596, "High resolution wheel lost fractional movement");
        Require(f.layouts == 1 && f.dispatches == 1, "Wheel burst did not merge its layouts");
        for (int i = 0; i < WHEEL_DELTA; ++i) f.Wheel(1);
        f.Drain();
        Require(f.app.portrait_scroll == 500 && f.layouts == 2,
                "Reverse high resolution movement changed its distance");
        std::cout << "120 small wheel packets: 96 pixels, one deferred layout\n";
    }
    {
        ScrollFixture f;
        f.Wheel(-120); f.Drain();
        Require(f.app.portrait_scroll == 596, "Ordinary mouse default distance changed");
        f.dpi = 144;
        for (int i = 0; i < 120; ++i) f.Wheel(-1);
        f.Drain();
        Require(f.app.portrait_scroll == 740, "High DPI distance lost fractional movement");
        f.lines = 1; f.Wheel(-120); f.Drain();
        Require(f.app.portrait_scroll == 788, "Windows wheel line preference ignored");
        f.lines = 0; f.Wheel(-120); f.Drain();
        Require(f.app.portrait_scroll == 788 && f.layouts == 3,
                "Disabled Windows wheel scrolling still moved the page");
    }
    {
        ScrollFixture f;
        f.lines = WHEEL_PAGESCROLL;
        SCROLLINFO scroll{sizeof(scroll), SIF_RANGE | SIF_PAGE};
        scroll.nMax = 3000; scroll.nPage = 300;
        SetScrollInfo(f.window, SB_VERT, &scroll, FALSE);
        f.Wheel(-120); f.Drain();
        Require(f.app.portrait_scroll == 768, "Windows page-scroll preference ignored");
        f.lines = WHEEL_PAGESCROLL - 1;
        f.Wheel(-32768); f.Drain();
        Require(f.app.portrait_scroll == 2000, "Large scroll input overflowed its document bounds");
        f.Wheel(120); f.Drain();
        Require(f.app.portrait_scroll == 0, "Large reverse input overflowed its document bounds");
    }
    {
        ScrollFixture f;
        f.Wheel(-120);
        f.app.active_page = PageId::pocket;
        f.Drain();
        Require(f.app.portrait_scroll == 500 && f.layouts == 0,
                "Queued wheel scrolled a newly selected page");
        f.Wheel(-120);
        ui_window::Handle(f.window, ui_window::kMessageScrollPortrait, 720, 0, f.context);
        f.Drain();
        Require(f.app.portrait_scroll == 720 && f.layouts == 1,
                "Queued wheel overrode explicit focus scrolling");
        f.Wheel(-120);
        ui_window::Handle(f.window, WM_VSCROLL, SB_TOP, 0, f.context);
        f.Drain();
        Require(f.app.portrait_scroll == 0 && f.layouts == 2,
                "Queued wheel overrode a scrollbar action");
        f.Wheel(-120);
        f.portrait = false;
        f.Drain();
        Require(f.app.portrait_scroll == 0 && f.layouts == 2,
                "Queued portrait input affected horizontal mode");
    }
    {
        ScrollFixture f;
        f.Wheel(-120, MK_CONTROL); f.Drain();
        Require(f.layouts == 0, "Ctrl+wheel was consumed as document scrolling");
        f.app.portrait_scroll = 0;
        for (int i = 0; i < 120; ++i) f.Wheel(1);
        f.Drain();
        Require(f.layouts == 0 && f.dispatches == 0, "Wheel at document edge still triggered layout");
        f.Wheel(-2); f.Drain();
        Require(f.app.portrait_scroll == 1, "Edge input delayed reverse scrolling");
        f.Wheel(-120);
        f.dpi = 144;
        f.Drain();
        Require(f.app.portrait_scroll == 1 && f.layouts == 1,
                "Old DPI wheel request survived a DPI change");
    }
    {
        ui::WheelScroll wheel;
        for (int i = 0; i < 120; ++i) wheel.Queue(-1, 60, 500, 2000, 7);
        Require(wheel.Take(500, 2000, 7) == 560, "Quick panel default wheel distance changed");
        wheel.Queue(-1, 60, 560, 2000, 7);
        wheel.Queue(1, 60, 560, 2000, 7);
        wheel.Queue(1, 60, 560, 2000, 7);
        Require(wheel.Take(560, 2000, 7) == 559, "Direction reversal retained obsolete fraction");
        wheel.Queue(-120, 60, 559, 2000, 7);
        Require(!wheel.Take(559, 2000, 8), "Quick tab switch retained pending input");
        wheel.Queue(-120, 60, 559, 2000, 7);
        Require(!wheel.Take(600, 2000, 7), "Explicit position change retained pending input");
        wheel.Queue(-120, 60, 600, 2000, 7);
        Require(!wheel.Take(600, 1000, 7), "Viewport change retained pending input");
    }
    std::cout << "Mouse, touchpad, DPI, settings, bounds, focus and stale-target checks passed\n";
}
} // namespace isaac_lens::controller::tests
