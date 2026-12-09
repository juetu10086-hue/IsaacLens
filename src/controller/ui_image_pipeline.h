#pragma once
#include <Windows.h>
#include <gdiplus.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <unordered_map>

namespace isaac_lens::controller::ui {

// UI-thread scope. A pending image subscribes only this control/row, not the
// parent window. Nested painters restore their caller's subscription.
class ImagePaintScope {
public:
    explicit ImagePaintScope(HWND window, const RECT* bounds = nullptr) noexcept;
    ~ImagePaintScope();
    ImagePaintScope(const ImagePaintScope&) = delete;
    ImagePaintScope& operator=(const ImagePaintScope&) = delete;
    static bool Pending() noexcept;
private:
    struct Target { HWND window{}; HANDLE cookie{}; RECT bounds{}; bool entire = true, pending = false; };
    Target previous_;
    static thread_local Target current_;
    friend class ImagePipeline;
};

struct ImageRequest {
    std::filesystem::path path;
    std::filesystem::path fallback;
    Gdiplus::Rect frame{};
    // The small atlas mapping is read in the same worker, never during paint.
    std::filesystem::path sprite_map;
};
struct DecodedImage {
    std::unique_ptr<Gdiplus::Image> image;
    std::unordered_map<int, Gdiplus::Rect> sprites;
};

// One decoder, immutable ownership hand-off, stable image addresses until
// Stop(). Request/Dispatch/Flush/Stop are UI-thread-only. The worker never
// calls a control or touches either the presentation cache or its subscribers.
class ImagePipeline {
public:
    using Decoder = std::function<DecodedImage(const ImageRequest&)>;
    struct Statistics {
        std::uint64_t requests = 0, decoded = 0, failed = 0, promoted = 0;
        std::uint64_t notifications = 0, invalidations = 0, bytes = 0;
        double decode_ms = 0;
    };
    explicit ImagePipeline(Decoder decoder = {});
    ~ImagePipeline();
    ImagePipeline(const ImagePipeline&) = delete;
    ImagePipeline& operator=(const ImagePipeline&) = delete;
    bool Start(HWND recipient, UINT message) noexcept;
    const DecodedImage* Request(const ImageRequest& request, bool background = false);
    // Rejects a late completion from a previous attachment. A dispatch moves
    // at most 64 results, then yields back to input/paint handling.
    void Dispatch(WPARAM generation, bool repaint = true);
    void FlushInvalidations();
    void Stop() noexcept;
    [[nodiscard]] Statistics Stats() const;
    [[nodiscard]] bool Idle() const;
    [[nodiscard]] WPARAM Generation() const;
    static DecodedImage Decode(const ImageRequest& request);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace isaac_lens::controller::ui
