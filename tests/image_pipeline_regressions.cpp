#include <Windows.h>
#include <CommCtrl.h>
#include <gdiplus.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
#include "ui_image_pipeline.h"
#include "ui_assets.h"
#include "trinket_library_panel.h"
#include "ui_draw_router.h"
#include "ui_types.h"

namespace isaac_lens::controller::tests {
namespace {
using namespace std::chrono_literals;
namespace ui = isaac_lens::controller::ui;
constexpr UINT kReady = WM_APP + 368;
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Gdi {
    ULONG_PTR token = 0;
    Gdi() { Gdiplus::GdiplusStartupInput input;
        Require(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok, "GDI+ unavailable"); }
    ~Gdi() { Gdiplus::GdiplusShutdown(token); }
};
struct Window {
    HWND handle = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
        -32000, -32000, 120, 90, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    Window() { Require(handle != nullptr, "Cannot create test-owned image target"); }
    ~Window() { if (handle) DestroyWindow(handle); }
    void Visible() { ShowWindow(handle, SW_SHOWNOACTIVATE); ValidateRect(handle, nullptr); }
};
void Pump(ui::ImagePipeline& pipeline, HWND window) {
    MSG message{};
    while (PeekMessageW(&message, window, kReady, kReady, PM_REMOVE)) pipeline.Dispatch(message.wParam);
}
void Finish(ui::ImagePipeline& pipeline, HWND window) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    do {
        Pump(pipeline, window);
        if (pipeline.Idle()) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_POSTMESSAGE);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Image pipeline did not finish");
}
ui::DecodedImage Pixel() {
    ui::DecodedImage result;
    result.image = std::make_unique<Gdiplus::Bitmap>(2, 2, PixelFormat32bppARGB);
    return result;
}
struct Gate {
    std::mutex mutex;
    std::condition_variable wake;
    bool entered = false, released = false;
    std::vector<std::wstring> order;
    std::vector<DWORD> threads;
    ui::DecodedImage Decode(const ui::ImageRequest& request) {
        {
            std::unique_lock lock(mutex);
            order.push_back(request.path.native()); threads.push_back(GetCurrentThreadId());
            if (request.path == L"blocked") {
                entered = true; wake.notify_all();
                wake.wait(lock, [&] { return released; });
            }
        }
        if (request.path == L"missing") return {};
        if (request.path == L"throws") throw std::runtime_error("Deliberate decoder failure");
        return Pixel();
    }
    void WaitEntered() {
        std::unique_lock lock(mutex);
        Require(wake.wait_for(lock, 5s, [&] { return entered; }), "Decoder never started");
    }
    void Release() { std::lock_guard lock(mutex); released = true; wake.notify_all(); }
    ~Gate() { Release(); }
};
void TestQueueAndPaintTargets() {
    Window recipient, target, unrelated;
    target.Visible(); unrelated.Visible();
    Gate gate;
    ui::ImagePipeline pipeline([&](const auto& request) { return gate.Decode(request); });
    Require(pipeline.Start(recipient.handle, kReady), "Cannot start pipeline");
    // A guard releases the test decoder before the pipeline is joined, even
    // if an assertion throws. It does not operate any external app.
    struct Release { Gate& gate; ~Release() { gate.Release(); } } release{gate};
    pipeline.Request({L"blocked"}, true);
    gate.WaitEntered();
    for (int i = 0; i < 12; ++i) pipeline.Request({L"prefetch" + std::to_wstring(i)}, true);
    const RECT row{4, 7, 50, 27};
    {
        ui::ImagePaintScope scope(target.handle, &row);
        for (int i = 0; i < 100; ++i) Require(!pipeline.Request({L"prefetch11"}), "Blocked worker unexpectedly completed");
        Require(ui::ImagePaintScope::Pending(), "Pending paint state lost");
    }
    Require(!ui::ImagePaintScope::Pending(), "Paint scope leaked to another control");
    Require(pipeline.Stats().requests == 13 && pipeline.Stats().promoted == 1, "Requests not deduplicated/promoted");
    Require(SetWindowTextW(unrelated.handle, L"UI remains responsive"), "UI blocked behind decoder");
    ValidateRect(unrelated.handle, nullptr); // exclude our intentional text change
    gate.Release(); Finish(pipeline, recipient.handle);
    Require(gate.order.size() == 13 && gate.order[1] == L"prefetch11", "Visible icon waited behind background queue");
    for (DWORD thread : gate.threads) Require(thread != GetCurrentThreadId(), "File decoding ran on UI thread");
    RECT update{};
    Require(GetUpdateRect(target.handle, &update, FALSE) && EqualRect(&update, &row), "Completion did not invalidate only subscribed row");
    Require(!GetUpdateRect(unrelated.handle, &update, FALSE), "Unrelated surface was repainted");
    const auto* stable = pipeline.Request({L"prefetch11"});
    Require(stable && stable->image, "Decoded image unavailable");
    for (int i = 0; i < 180; ++i) pipeline.Request({L"more" + std::to_wstring(i)});
    Finish(pipeline, recipient.handle);
    Require(pipeline.Request({L"prefetch11"}) == stable, "Cache growth invalidated borrowed image address");
    pipeline.Request({L"missing"}); pipeline.Request({L"throws"});
    Finish(pipeline, recipient.handle);
    const auto before = pipeline.Stats();
    for (int i = 0; i < 100; ++i) {
        Require(!pipeline.Request({L"missing"})->image, "Missing image became success");
        Require(!pipeline.Request({L"throws"})->image, "Exception became success");
    }
    Require(pipeline.Stats().requests == before.requests && before.failed == 2, "Negative result retried disk access");
    std::cout << "Priority, deduplication, worker ownership, local repaint, stable pointers and negative cache passed\n";
}
void TestBoundedDeliveryAndLifetime() {
    Window recipient, target;
    target.Visible();
    ui::ImagePipeline pipeline([](const auto&) { return Pixel(); });
    Require(pipeline.Start(recipient.handle, kReady), "Cannot start pipeline");
    const auto generation = pipeline.Generation();
    for (int i = 0; i < 140; ++i) {
        ui::ImagePaintScope scope(target.handle);
        pipeline.Request({L"image" + std::to_wstring(i)});
    }
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while ((pipeline.Stats().decoded != 140 || pipeline.Stats().notifications == 0) &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(1ms);
    Require(pipeline.Stats().decoded == 140 && pipeline.Stats().notifications == 1, "Completion wakeups not coalesced");
    pipeline.Dispatch(generation, false);
    int ready = 0;
    for (int i = 0; i < 140; ++i) if (pipeline.Request({L"image" + std::to_wstring(i)})) ++ready;
    Require(ready == 64, "Completion batch starves input or drops results");
    Require(pipeline.Stats().invalidations == 0, "Animated/collapsed UI was invalidated");
    pipeline.FlushInvalidations();
    Require(pipeline.Stats().invalidations == 1, "Deferred surface refresh was lost/not merged");
    Finish(pipeline, recipient.handle);
    ValidateRect(target.handle, nullptr);
    {
        ui::ImagePaintScope scope(target.handle);
        pipeline.Request({L"destroyed-subscriber"});
    }
    DestroyWindow(target.handle); target.handle = nullptr;
    Finish(pipeline, recipient.handle); // no access to a dead control
    pipeline.Stop();
    Require(pipeline.Start(recipient.handle, kReady), "Cannot restart pipeline");
    pipeline.Request({L"new-generation"});
    pipeline.Dispatch(generation);
    Require(!pipeline.Request({L"new-generation"}), "Stale generation consumed new result");
    Finish(pipeline, recipient.handle);
    Require(pipeline.Request({L"new-generation"})->image != nullptr, "New generation completion lost");
    std::cout << "Bounded delivery, notification coalescing, deferred repaint, destroyed HWND and stale generation passed\n";

    Gate gate;
    ui::ImagePipeline cancelling([&](const auto& request) { return gate.Decode(request); });
    Require(cancelling.Start(recipient.handle, kReady), "Cannot start cancelling pipeline");
    cancelling.Request({L"blocked"}); gate.WaitEntered();
    for (int i = 0; i < 90; ++i) cancelling.Request({L"cancel" + std::to_wstring(i)}, true);
    std::thread release([&] { std::this_thread::sleep_for(20ms); gate.Release(); });
    cancelling.Stop(); release.join();
    Require(gate.order.size() == 1 && cancelling.Idle(), "Shutdown decoded cancelled jobs or left results alive");
    std::cout << "Shutdown joins active decoder and cancels remaining queue before GDI+ teardown\n";
}
std::filesystem::path Fixture() {
    wchar_t module[MAX_PATH]{}; GetModuleFileNameW(nullptr, module, MAX_PATH);
    const auto directory = std::filesystem::path(module).parent_path() /
        (L"image_fixtures_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64()));
    Require(std::filesystem::create_directory(directory), "Fixture directory collision");
    UINT bytes = 0, count = 0;
    Gdiplus::GetImageEncodersSize(&count, &bytes);
    std::vector<BYTE> encoders(bytes);
    auto* codec = reinterpret_cast<Gdiplus::ImageCodecInfo*>(encoders.data());
    Require(Gdiplus::GetImageEncoders(count, bytes, codec) == Gdiplus::Ok, "No image encoders");
    CLSID png{}; bool found = false;
    for (UINT i = 0; i < count; ++i) if (wcscmp(codec[i].MimeType, L"image/png") == 0) { png = codec[i].Clsid; found = true; }
    Require(found, "No PNG encoder");
    Gdiplus::Bitmap image(6, 4, PixelFormat32bppARGB);
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 6; ++x)
        image.SetPixel(x, y, Gdiplus::Color(static_cast<BYTE>(x * 40), static_cast<BYTE>(x * 30),
            static_cast<BYTE>(y * 50), static_cast<BYTE>((x + y) * 20)));
    const auto path = directory / L"source.png";
    Require(image.Save(path.c_str(), &png) == Gdiplus::Ok, "Cannot save test-owned fixture");
    std::ofstream map(directory / L"sprites.tsv"); map << "# test atlas\n1\t1\t1\t2\t2\ninvalid\n2\t-1\t0\t2\t2\n";
    std::ofstream corrupt(directory / L"corrupt.png"); corrupt << "not an image";
    return path;
}
void TestPixelsAndRealAssetEntrypoints() {
    const auto path = Fixture();
    auto decoded = ui::ImagePipeline::Decode({path, {}, Gdiplus::Rect(0, 1, 3, 2), path.parent_path() / L"sprites.tsv"});
    Require(decoded.image && decoded.image->GetWidth() == 3 && decoded.image->GetHeight() == 2, "Atlas crop dimensions wrong");
    Require(decoded.sprites.size() == 1 && decoded.sprites.contains(1), "Atlas mapping parse/validation regressed");
    {
        Gdiplus::Bitmap original(path.c_str());
        auto* bitmap = static_cast<Gdiplus::Bitmap*>(decoded.image.get());
        for (int y = 0; y < 2; ++y) for (int x = 0; x < 3; ++x) {
            Gdiplus::Color a, b;
            original.GetPixel(x, y + 1, &a); bitmap->GetPixel(x, y, &b);
            Require(a.GetValue() == b.GetValue(), "Detached pixels/alpha differ from source");
        }
    }
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    Require(file != INVALID_HANDLE_VALUE, "Decoded image still holds source file open"); CloseHandle(file);
    Require(!ui::ImagePipeline::Decode({path, {}, Gdiplus::Rect(INT_MAX, 0, 2, 2)}).image, "Overflow crop accepted");
    Require(!ui::ImagePipeline::Decode({path.parent_path() / L"corrupt.png"}).image, "Corrupt image accepted");
    Require(ui::ImagePipeline::Decode({path.parent_path() / L"absent.png", path}).image != nullptr, "Fallback image not decoded");

    Window recipient, target;
    ui::ImagePipeline pipeline;
    Require(pipeline.Start(recipient.handle, kReady), "Cannot start real asset pipeline");
    std::unordered_map<int, std::unique_ptr<Gdiplus::Image>> items, players;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> enemies, icons, pickups;
    ui::ImageCacheState state{items, enemies, players, icons, pickups, &pipeline};
    auto root = std::filesystem::current_path() / L"Release_Portable";
    constexpr wchar_t package_variable[] = L"ISAAC_LENS_TEST_PACKAGE";
    if (const DWORD capacity = GetEnvironmentVariableW(package_variable, nullptr, 0); capacity != 0) {
        std::wstring value(capacity, L'\0');
        const DWORD length = GetEnvironmentVariableW(package_variable, value.data(), capacity);
        Require(length != 0 && length < capacity, "Cannot read ISAAC_LENS_TEST_PACKAGE");
        value.resize(length);
        root = value;
    }
    Require(std::filesystem::exists(root / L"item_icons/001.png"),
            "Package fixtures missing: set ISAAC_LENS_TEST_PACKAGE to a complete release");
    {
        ui::ImagePaintScope scope(target.handle);
        Require(!ui::ItemIcon(state, root, 1), "First request did synchronous decoding");
        ui::ItemIcon(state, root, 59); ui::ItemIcon(state, root, 656);
        ui::PlayerPortrait(state, root, 0); ui::UiIcon(state, root, L"pocket_cardfronts");
        EnemyEntry enemy; enemy.type = 10;
        ui::EnemyIcon(state, root, enemy);
        ui::PickupImage(state, root, L"item_icons/002.png");
        const auto requests = pipeline.Stats().requests;
        Require(!ui::PickupImage(state, root, L"../forbidden.png") &&
            !ui::PickupImage(state, root, L"C:\\forbidden.png"), "Unsafe relative image path accepted");
        Require(pipeline.Stats().requests == requests, "Unsafe path reached decoder");
    }
    Finish(pipeline, recipient.handle);
    Require(ui::ItemIcon(state, root, 1) && ui::ItemIcon(state, root, 59) && ui::ItemIcon(state, root, 656), "Real item/fallback icons disappeared");
    Require(ui::PickupImage(state, root, L"item_icons/002.png"), "Real pickup loader missed ready result");
    EnemyEntry enemy; enemy.type = 10;
    Require(ui::EnemyIcon(state, root, enemy) && ui::PlayerPortrait(state, root, 0), "Real monster/portrait image disappeared");
    pickups::Entry frame;
    frame.image_relative_path = L"item_icons/001.png";
    frame.image_frame = {0, 0, 16, 16};
    Require(!ui::PickupSprite(state, root, frame), "Pickup crop did synchronous work");
    Finish(pipeline, recipient.handle);
    auto* cropped = ui::PickupSprite(state, root, frame);
    Require(cropped && cropped->GetWidth() == 16 && cropped->GetHeight() == 16, "Real pickup crop failed");
    Require(items.empty() && players.empty() && icons.empty() && pickups.empty(), "Async UI silently used legacy owning caches");
    std::unique_ptr<Gdiplus::Image> cards, pills;
    std::unordered_map<int, Gdiplus::Rect> sprites;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> special;
    bool loaded = false;
    ui::PocketCardSpriteState pocket{cards, pills, sprites, special, loaded, &pipeline};
    ui::LoadPocketCardSprites(pocket, root / L"ui_icons");
    Finish(pipeline, recipient.handle);
    Gdiplus::Bitmap drawing(96, 96, PixelFormat32bppARGB);
    Gdiplus::Graphics graphics(&drawing);
    const HDC dc = graphics.GetHDC();
    const RECT destination{0, 0, 32, 48};
    Require(ui::DrawPocketCardSprite(dc, PocketKind::card, 1, destination, pocket, root / L"ui_icons"), "Ready card atlas did not draw");
    Require(ui::DrawPocketCardSprite(dc, PocketKind::pill, 0, destination, pocket, root / L"ui_icons"), "Ready pill atlas did not draw");
    ui::DrawPocketCardSprite(dc, PocketKind::rune, 41, destination, pocket, root / L"ui_icons");
    ui::DrawPocketCardSprite(dc, PocketKind::soul, 81, destination, pocket, root / L"ui_icons");
    graphics.ReleaseHDC(dc);
    Finish(pipeline, recipient.handle);
    Require(!loaded && !cards && !pills && sprites.empty() && special.empty(), "Pocket drawing performed synchronous atlas/metadata reads");
    const auto rune = pipeline.Request({root / L"media/other/Black Rune Icon.png"});
    const auto soul = pipeline.Request({root / L"media/other/The Soul Icon.png"});
    Require(rune && rune->image && soul && soul->image, "Rune/soul fallback sprites disappeared");
    std::cout << "Exact pixels/alpha, detached files, crop bounds, atlas metadata, real item aliases and safe asset paths passed\n";
}
void TestRealPanelAndDrawingRouter() {
    // Exercise the shipped native panel, not a replacement test-only cache.
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_WIN95_CLASSES};
    Require(InitCommonControlsEx(&common) != FALSE, "Cannot initialize native panel controls");
    Window owner;
    const HWND panel = trinket_panel::Create(owner.handle);
    Require(panel != nullptr, "Cannot create actual trinket panel");
    MoveWindow(panel, 0, 0, 900, 650, FALSE);
    trinkets::Catalog catalog;
    trinkets::Entry entry; entry.id = 1; entry.name = L"测试用饰品"; entry.effect = L"仅用于原生绘制回归";
    catalog.Adopt({entry}, pickups::Catalog{});
    auto image = Pixel();
    bool ready = false;
    int calls = 0;
    trinket_panel::Callbacks callbacks;
    callbacks.image = [&](const auto&) { ++calls; return ready ? image.image.get() : nullptr; };
    trinket_panel::Configure(panel, &catalog, std::move(callbacks));
    const HWND header = GetDlgItem(panel, 6);
    Require(header != nullptr, "Trinket header not created");
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateBitmap(600, 84, 1, 32, nullptr);
    Require(dc && bitmap, "Cannot create native render fixture");
    const auto old = SelectObject(dc, bitmap);
    DRAWITEMSTRUCT item{};
    item.CtlType = ODT_STATIC; item.CtlID = 6; item.hwndItem = header;
    item.hDC = dc; item.rcItem = {0, 0, 600, 84};
    SendMessageW(panel, WM_DRAWITEM, item.CtlID, reinterpret_cast<LPARAM>(&item));
    const int pending_calls = calls;
    ready = true;
    SendMessageW(panel, WM_DRAWITEM, item.CtlID, reinterpret_cast<LPARAM>(&item));
    Require(calls > pending_calls, "Actual trinket panel permanently cached pending nullptr");
    const int ready_calls = calls;
    SendMessageW(panel, WM_DRAWITEM, item.CtlID, reinterpret_cast<LPARAM>(&item));
    Require(calls == ready_calls, "Actual trinket panel failed to reuse ready image");

    Window recipient, target;
    target.Visible();
    ui::ImagePipeline pipeline([](const auto&) { return Pixel(); });
    Require(pipeline.Start(recipient.handle, kReady), "Cannot start router image test");
    ui_draw::Context drawing;
    drawing.draw_item_detail_header = [&](const DRAWITEMSTRUCT&) { pipeline.Request({L"router-icon"}); };
    item.CtlID = id_item_header; item.hwndItem = target.handle;
    item.rcItem = {3, 5, 103, 55};
    Require(ui_draw::Handle(reinterpret_cast<LPARAM>(&item), drawing), "Actual drawing router rejected header");
    Finish(pipeline, recipient.handle);
    RECT update{};
    Require(GetUpdateRect(target.handle, &update, FALSE) && EqualRect(&update, &item.rcItem),
        "Shipped double-buffered drawing router lost original native image target/rectangle");
    SelectObject(dc, old); DeleteObject(bitmap); DeleteDC(dc);
    // Destroy before borrowed catalog/callback image goes out of scope.
    DestroyWindow(panel);
    std::cout << "Shipped trinket pending-to-ready cache and buffered owner-draw subscriber integration passed\n";
}
} // namespace
void RunImagePipelineRegressions() {
    Gdi gdi;
    TestQueueAndPaintTargets();
    TestBoundedDeliveryAndLifetime();
    TestPixelsAndRealAssetEntrypoints();
    TestRealPanelAndDrawingRouter();
}
} // namespace isaac_lens::controller::tests
