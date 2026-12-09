#include "ui_interaction_regressions.h"

#include <Windows.h>

#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "ui_draw_router.h"
#include "ui_paint_buffer.h"

#include "hotkey_manager.h"
#include "win32_utils.h"
#include "ui_quick_panel.h"
#include "catalog_interaction_rules.h"

namespace isaac_lens::controller::tests {
namespace {

void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

HotkeyBindingInfo Binding(const HotkeyManager& manager, HotkeyAction action) {
    for (std::size_t index = 0; index < manager.BindingCount(); ++index) {
        auto binding = manager.BindingAt(index);
        if (binding.action == action) return binding;
    }
    throw std::runtime_error("Missing hotkey action");
}

struct TemporaryConfig {
    std::filesystem::path path;
    TemporaryConfig() {
        // Generated test files stay next to the test executable in its build
        // directory, not in the user's settings or game installation.
        std::array<wchar_t, 32768> executable{};
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
                                                static_cast<DWORD>(executable.size()));
        Require(length != 0 && length < executable.size(), "Cannot locate test executable");
        std::array<wchar_t, MAX_PATH> filename{};
        const auto directory = std::filesystem::path(executable.data()).parent_path();
        Require(GetTempFileNameW(directory.c_str(), L"ilu", 0, filename.data()) != 0,
                "Cannot create isolated configuration fixture");
        path = filename.data();
    }
    // Preserve generated fixtures with this build's artifacts for inspection.
    ~TemporaryConfig() = default;
};

} // namespace

namespace {

// Off-screen GDI regression fixture: no application window, game or Steam.
struct PaintCanvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old_bitmap = nullptr;
    HBRUSH background = nullptr;
    HBRUSH ink = nullptr;
    PaintCanvas() {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = 96;
        info.bmiHeader.biHeight = -80;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* pixels = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (dc && bitmap) old_bitmap = SelectObject(dc, bitmap);
        background = CreateSolidBrush(RGB(27, 23, 22));
        ink = CreateSolidBrush(RGB(190, 69, 50));
    }
    ~PaintCanvas() {
        if (old_bitmap && old_bitmap != HGDI_ERROR) SelectObject(dc, old_bitmap);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
        if (background) DeleteObject(background);
        if (ink) DeleteObject(ink);
    }
};

void CheckReusablePaintBuffer() {
    using isaac_lens::controller::ui::paint::Buffer;
    PaintCanvas target;
    HDC reused = nullptr;
    HGDIOBJ bitmap = nullptr;
    COLORREF original_text = 0;
    {
        Buffer outer(target.dc, 128, 96);
        reused = outer.Get();
        Require(reused != nullptr, "Cannot lease cached paint buffer");
        bitmap = GetCurrentObject(reused, OBJ_BITMAP);
        original_text = GetTextColor(reused);
        SetPixelV(reused, 5, 5, RGB(12, 34, 56));
        {
            Buffer inner(target.dc, 64, 40);
            Require(inner.Get() && inner.Get() != reused, "Reentrant paint overwrote its outer canvas");
            SetPixelV(inner.Get(), 5, 5, RGB(99, 88, 77));
        }
        Require(GetPixel(reused, 5, 5) == RGB(12, 34, 56), "Nested painter corrupted outer pixels");
        SetTextColor(reused, RGB(77, 66, 55));
        SetViewportOrgEx(reused, 24, 18, nullptr);
        IntersectClipRect(reused, 0, 0, 1, 1);
    }
    for (int repeat = 0; repeat < 100; ++repeat) {
        Buffer next(target.dc, 96, 80);
        Require(next.Get() == reused && GetCurrentObject(next.Get(), OBJ_BITMAP) == bitmap,
                "Same-size or smaller paints allocated a different cached canvas");
        Require(GetTextColor(next.Get()) == original_text, "Cached canvas leaked prior painter state");
        POINT origin{}; GetViewportOrgEx(next.Get(), &origin);
        Require(origin.x == 0 && origin.y == 0, "Cached canvas retained old viewport");
        RECT clip{};
        Require(GetClipBox(next.Get(), &clip) != ERROR && clip.right >= 96 && clip.bottom >= 80,
                "Cached canvas retained old clip");
    }
    HGDIOBJ resize_bitmap = nullptr;
    {
        Buffer growing(target.dc, 129, 81);
        Require(growing.Get() != nullptr, "Cannot grow paint cache");
        resize_bitmap = GetCurrentObject(growing.Get(), OBJ_BITMAP);
    }
    {
        Buffer adjacent(target.dc, 130, 82);
        Require(adjacent.Get() && GetCurrentObject(adjacent.Get(), OBJ_BITMAP) == resize_bitmap,
                "One-pixel live resize discarded reserved bitmap capacity");
    }
    for (const auto size : {SIZE{0, 80}, SIZE{96, 0}, SIZE{-1, 80},
                            SIZE{16385, 2}, SIZE{16384, 16384}}) {
        Buffer invalid(target.dc, size.cx, size.cy);
        Require(!invalid.Get(), "Unbounded or invalid paint allocation accepted");
    }
    Buffer missing(nullptr, 96, 80);
    Require(!missing.Get(), "Missing target created a paint canvas");
}

void CheckBufferedDrawing() {
    using namespace isaac_lens::controller;
    PaintCanvas canvas;
    Require(canvas.dc && canvas.bitmap && canvas.old_bitmap &&
            canvas.old_bitmap != HGDI_ERROR && canvas.background && canvas.ink,
            "Cannot create off-screen drawing fixture");
    const RECT whole{0, 0, 96, 80};
    FillRect(canvas.dc, &whole, canvas.ink);
    const COLORREF original = GetPixel(canvas.dc, 1, 1);
    const HGDIOBJ font = GetCurrentObject(canvas.dc, OBJ_FONT);
    const COLORREF text_color = RGB(11, 22, 33);
    SetTextColor(canvas.dc, text_color);
    SetDCBrushColor(canvas.dc, RGB(23, 45, 67));
    SetDCPenColor(canvas.dc, RGB(76, 54, 32));
    int draws = 0;
    ui_draw::Context context;
    context.prepare_background = [&](const DRAWITEMSTRUCT&) { return canvas.background; };
    const auto painter = [&](const DRAWITEMSTRUCT& item) {
        ++draws;
        Require(GetCurrentObject(item.hDC, OBJ_FONT) == font,
                "Buffer lost the caller's font");
        Require(GetDCBrushColor(item.hDC) == RGB(23, 45, 67) &&
                GetDCPenColor(item.hDC) == RGB(76, 54, 32), "Buffer lost caller stock-object colors");
        const RECT mark{item.rcItem.left + 4, item.rcItem.top + 4,
                        item.rcItem.left + 8, item.rcItem.top + 8};
        FillRect(item.hDC, &mark, canvas.ink);
        // Painters may change DC state; this must not alter the final copy or
        // leak into the next native WM_DRAWITEM dispatch.
        SetTextColor(item.hDC, RGB(99, 88, 77));
        SetViewportOrgEx(item.hDC, 30, 30, nullptr);
        IntersectClipRect(item.hDC, 0, 0, 1, 1);
    };
    context.draw_button = painter;
    context.draw_themed_list_item = painter;
    for (UINT type : {static_cast<UINT>(ODT_BUTTON), static_cast<UINT>(ODT_LISTBOX)}) {
        DRAWITEMSTRUCT item{};
        item.CtlType = type;
        item.CtlID = type == ODT_BUTTON ? id_room_previous : id_owned_items;
        item.itemAction = ODA_DRAWENTIRE;
        item.hDC = canvas.dc;
        item.rcItem = {12, 23, 62, 43};
        Require(ui_draw::Handle(reinterpret_cast<LPARAM>(&item), context),
                "Known owner-draw item was not routed");
        Require(GetPixel(canvas.dc, 12, 23) == RGB(27, 23, 22),
                "Buffered rectangle retained stale background");
        Require(GetPixel(canvas.dc, 17, 28) == RGB(190, 69, 50),
                "Nonzero list rectangle was copied at the wrong origin");
        Require(GetPixel(canvas.dc, 1, 1) == original,
                "Drawing escaped its own item rectangle");
        Require(GetTextColor(canvas.dc) == text_color,
                "Drawing leaked text state into the caller");
        POINT origin{};
        GetViewportOrgEx(canvas.dc, &origin);
        Require(origin.x == 0 && origin.y == 0,
                "Drawing leaked its viewport into the caller");
    }
    Require(draws == 2, "Owner drawing ran more than once");
    // Reentrant drawing must preserve the outer frame and initialize every
    // reused region instead of leaking pixels from a different control.
    context.draw_button = [&](const DRAWITEMSTRUCT& outer) {
        const RECT mark{outer.rcItem.left + 3, outer.rcItem.top + 3,
            outer.rcItem.left + 8, outer.rcItem.top + 8};
        FillRect(outer.hDC, &mark, canvas.ink);
        auto nested = outer; nested.CtlType = ODT_LISTBOX; nested.CtlID = id_owned_items;
        nested.rcItem = {20, 28, 50, 40};
        Require(ui_draw::Handle(reinterpret_cast<LPARAM>(&nested), context), "Nested drawing not routed");
        Require(GetPixel(outer.hDC, mark.left, mark.top) == RGB(190, 69, 50),
                "Nested drawing replaced outer mark");
    };
    DRAWITEMSTRUCT nested{};
    nested.CtlType = ODT_BUTTON; nested.CtlID = id_room_previous;
    nested.hDC = canvas.dc; nested.rcItem = {12, 23, 62, 43};
    Require(ui_draw::Handle(reinterpret_cast<LPARAM>(&nested), context), "Reentrant frame not routed");
    Require(GetPixel(canvas.dc, 15, 26) == RGB(190, 69, 50), "Outer frame failed to commit");
    context.draw_button = [](const DRAWITEMSTRUCT&) {};
    Require(ui_draw::Handle(reinterpret_cast<LPARAM>(&nested), context), "Empty frame not routed");
    Require(GetPixel(canvas.dc, 15, 26) == RGB(27, 23, 22), "Reuse leaked a prior frame");
}

} // namespace

void RunUiInteractionRegressions() {
    using namespace isaac_lens::controller::ui;
    Require(SearchTargetForPage(PageId::enemies, 0) == SearchTarget::enemies &&
            SearchTargetForPage(PageId::pocket, 0) == SearchTarget::pocket &&
            SearchTargetForPage(PageId::trinkets, 0) == SearchTarget::trinkets &&
            SearchTargetForPage(PageId::teleport, 0) == SearchTarget::teleport &&
            SearchTargetForPage(PageId::modifier, 4) == SearchTarget::pickups,
            "Ctrl+F changed a catalogue page instead of focusing its local search");
    for (PageId page : {PageId::overview, PageId::library, PageId::recommendations,
                       PageId::loadouts, PageId::history, PageId::data, PageId::settings})
        Require(SearchTargetForPage(page, 4) == SearchTarget::items,
                "Existing global item-search fallback changed");
    for (int category : {-1, 0, 1, 2, 3, 5, 100})
        Require(SearchTargetForPage(PageId::modifier, category) == SearchTarget::items,
                "Non-pickup modifier input was mistaken for a catalogue search");
    const std::vector<std::size_t> projection{20, 30, 10, 40};
    for (int row = 0; row < 4; ++row)
        Require(ProjectionSourceAt(projection, 41, row, true) == projection[static_cast<std::size_t>(row)],
                "Practice projection changed a stable source identity");
    Require(!ProjectionSourceAt(projection, 41, -1, true) &&
            !ProjectionSourceAt(projection, 41, 4, true) &&
            !ProjectionSourceAt(projection, 10, 2, true) &&
            !ProjectionSourceAt(projection, 41, 0, false) &&
            !ProjectionSourceAt({}, 41, 0, true),
            "Failed/resized/empty projection exposed an invalid item or enemy target");
    const auto retained = RestoreProjectionPosition(projection, 10, 30);
    Require(retained.selected == 2 && retained.top == 1,
            "Projection restored old row numbers instead of source identities");
    const auto missing = RestoreProjectionPosition(projection, 99, 88);
    Require(missing.selected == 0 && missing.top == 0,
            "Removed destination did not use a valid visible fallback");
    const auto empty = RestoreProjectionPosition({}, 10, 30);
    Require(empty.selected == -1 && empty.top == 0,
            "Empty projection retained an actionable destination");
    const auto unchanged = RestoreProjectionPosition({10, 20, 30}, 20, 30);
    Require(unchanged.selected == 1 && unchanged.top == 2,
            "Identical results reset selection or scrolling");
    for (bool pending : {false, true}) for (bool composing : {false, true}) {
        Require(CatalogueActionReady(false, pending, composing) == (!pending && !composing),
                "Pending/IME search exposed an old room destination to an action");
        Require(CatalogueActionReady(true, pending, composing),
                "Independent manual-index action was blocked by catalogue searching");
    }
    CheckReusablePaintBuffer();
    CheckBufferedDrawing();
    using namespace ui_quick_panel;
    Require(!ShouldDisplayStatus(L"可修改"), "Idle affordance should remain compact");
    Require(ShouldDisplayStatus(L"处理中 · 等待游戏回读"), "Pending result must remain visible");
    Require(ShouldDisplayStatus(L"失败 · 请等待当前事务结束"), "Failure containing waiting must remain visible");
    Require(ShouldDisplayStatus(L"当前不可修改"), "Negative status must not match positive affordance");
    Require(ShouldDisplayStatus(L"等待 · 游戏线程写入调度器未就绪"), "Blocked reason must remain visible");

    TemporaryConfig file;
    HotkeyManager original;
    Require(original.LoadConfig(file.path), "Cannot read empty fixture");
    Require(original.SetEnabled(HotkeyAction::focus_search, false), "Cannot disable search shortcut");
    std::wstring error;
    Require(original.SetBinding(HotkeyAction::toggle_portrait, L'F', 0x0001 | 0x0004, error),
            "Cannot reassign shortcut from disabled action");
    HotkeyPreset preset;
    preset.name = L"练习专用 · 巨型炸弹";
    preset.type = HotkeyPresetType::spawn_basic_pickup;
    preset.values = {40, 7, 2, 0};
    preset.option = static_cast<int>(HotkeyPresetOption::player);
    Require(original.SetPreset(0, preset, error), "Cannot set custom Chinese preset");
    Require(original.SaveConfig(), "Cannot persist configuration fixture");

    HotkeyManager loaded;
    Require(loaded.LoadConfig(file.path), "Cannot reload persisted configuration");
    const auto reassigned = Binding(loaded, HotkeyAction::toggle_portrait);
    Require(reassigned.virtual_key == L'F' && reassigned.enabled,
            "Reassigned shortcut reverted on reload");
    Require(!Binding(loaded, HotkeyAction::focus_search).enabled,
            "Disabled search shortcut unexpectedly re-enabled");
    Require(loaded.PresetAt(0).name == preset.name, "Chinese preset text changed on reload");
    Require(loaded.ConfigLoadWarnings().empty(), "Valid reassignment reported a conflict");

    // Swap the defaults through a temporary disabled binding; both final
    // combinations are legitimate and must be applied as one configuration.
    Require(loaded.SetBinding(HotkeyAction::focus_search, L'L', 0x0001 | 0x0004, error),
            "Cannot finish swapped key configuration");
    Require(loaded.SaveConfig(), "Cannot persist swapped configuration");
    HotkeyManager swapped;
    Require(swapped.LoadConfig(file.path), "Cannot reload swapped configuration");
    Require(Binding(swapped, HotkeyAction::toggle_portrait).virtual_key == L'F' &&
            Binding(swapped, HotkeyAction::focus_search).virtual_key == L'L',
            "Shortcut swap was compared against stale defaults");

    swapped.RestoreDefaults();
    Require(swapped.PresetAt(0).name == preset.name && swapped.PresetAt(0).values[1] == 7,
            "Restoring keys destroyed a custom preset");
    swapped.ClearPresets();
    Require(swapped.PresetAt(0).type == HotkeyPresetType::none,
            "Explicit preset clearing did not clear the action");
    Require(Binding(swapped, HotkeyAction::toggle_portrait).virtual_key == L'L',
            "Explicit preset clearing changed a built-in key");

    // A malformed file with genuinely duplicate enabled combinations should
    // not silently trigger an arbitrary action or overwrite the original file.
    Require(WritePrivateProfileStringW(L"hotkeys", L"focus_search", L"5,76,1", file.path.c_str()) != FALSE,
            "Cannot write conflict fixture");
    Require(WritePrivateProfileStringW(L"hotkeys", L"toggle_mini", L"5,76,1", file.path.c_str()) != FALSE,
            "Cannot write conflict fixture");
    HotkeyManager conflict;
    Require(conflict.LoadConfig(file.path), "Cannot read conflict fixture");
    Require(!Binding(conflict, HotkeyAction::toggle_portrait).enabled &&
            !Binding(conflict, HotkeyAction::focus_search).enabled,
            "Conflicting actions must both be paused");
    Require(!conflict.ConfigLoadWarnings().empty(), "Conflict should have a concrete diagnostic");

    TemporaryConfig relative_file;
    const auto relative_path = std::filesystem::relative(relative_file.path, std::filesystem::current_path());
    HotkeyManager relative_manager;
    Require(relative_manager.LoadConfig(relative_path) && relative_manager.SetPreset(0, preset, error) &&
            relative_manager.SaveConfig(), "Relative hotkey path did not round-trip to the actual file");
    HotkeyManager absolute_manager;
    Require(absolute_manager.LoadConfig(relative_file.path) && absolute_manager.PresetAt(0).name == preset.name,
            "Profile API wrote relative configuration to a different directory");
    Require(!relative_manager.LoadConfig(relative_file.path.parent_path()) && relative_manager.SaveConfig(),
            "Failed configuration reload replaced the previously valid save path");
    {
        win32::UniqueHandle locked(CreateFileW(relative_file.path.c_str(), GENERIC_READ,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        Require(locked.valid(), "Cannot lock isolated configuration fixture");
        auto replacement = preset;
        replacement.name = L"未成功写入的预设";
        Require(relative_manager.SetPreset(0, replacement, error) && !relative_manager.SaveConfig(),
                "Replacing a locked configuration should fail without overwriting it");
    }
    HotkeyManager after_failed_save;
    Require(after_failed_save.LoadConfig(relative_file.path) && after_failed_save.PresetAt(0).name == preset.name,
            "Failed atomic replacement changed the old saved configuration");
}

} // namespace isaac_lens::controller::tests
