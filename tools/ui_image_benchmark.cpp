#include <Windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>
#include <unordered_map>
#include <vector>
#include "ui_assets.h"
#include "ui_image_pipeline.h"

namespace ui = isaac_lens::controller::ui;
using Clock = std::chrono::steady_clock;
double Milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
void Summary(const char* name, std::vector<double> times) {
    std::sort(times.begin(), times.end());
    double sum = 0;
    for (double value : times) sum += value;
    std::cout << "\"" << name << "\":{\"count\":" << times.size()
        << ",\"total_ms\":" << sum << ",\"p95_ms\":" << times[times.size() * 95 / 100]
        << ",\"max_ms\":" << times.back() << "}";
}
int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || argc > 3) return 2;
    const bool asynchronous = argc == 3 && std::wstring(argv[2]) == L"async";
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 3;
    {
        std::unordered_map<int, std::unique_ptr<Gdiplus::Image>> items, players;
        std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> enemies, icons, pickups;
        const HWND recipient = CreateWindowExW(0, L"STATIC", L"", WS_POPUP,
            0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ui::ImagePipeline pipeline;
        if (asynchronous && !pipeline.Start(recipient, WM_APP + 368)) return 4;
        ui::ImageCacheState state{items, enemies, players, icons, pickups, asynchronous ? &pipeline : nullptr};
        Gdiplus::Bitmap target(64, 64, PixelFormat32bppARGB);
        Gdiplus::Graphics graphics(&target);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        std::vector<double> first, cached;
        const auto begin = Clock::now();
        double until_ready_ms = 0;
        for (int pass = 0; pass != 2; ++pass) {
            for (int id = 1; id <= 732; ++id) {
                const auto start = Clock::now();
                if (auto* image = ui::ItemIcon(state, std::filesystem::path(argv[1]), id))
                    graphics.DrawImage(image, Gdiplus::Rect(0, 0, 48, 48));
                (pass == 0 ? first : cached).push_back(Milliseconds(start));
            }
            if (pass == 0 && asynchronous) {
                const auto deadline = Clock::now() + std::chrono::seconds(15);
                while (!pipeline.Idle()) {
                    MSG message{};
                    while (PeekMessageW(&message, recipient, WM_APP + 368, WM_APP + 368, PM_REMOVE))
                        pipeline.Dispatch(message.wParam);
                    if (Clock::now() > deadline) return 5;
                    MsgWaitForMultipleObjects(0, nullptr, FALSE, 1, QS_POSTMESSAGE);
                }
                until_ready_ms = Milliseconds(begin);
            }
        }
        std::cout << "{";
        Summary("first_decode_and_draw", first);
        std::cout << ",";
        Summary("cached_draw", cached);
        if (asynchronous) {
            const auto stats = pipeline.Stats();
            std::cout << ",\"worker_decode_ms\":" << stats.decode_ms
                << ",\"until_all_ready_ms\":" << until_ready_ms
                << ",\"decoded_bytes\":" << stats.bytes
                << ",\"notifications\":" << stats.notifications;
        }
        std::cout << "}\n";
        pipeline.Stop();
        DestroyWindow(recipient);
    }
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
