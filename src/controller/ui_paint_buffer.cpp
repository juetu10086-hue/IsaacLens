#include "ui_paint_buffer.h"

#include <algorithm>
#include <cstdint>

namespace isaac_lens::controller::ui::paint {
namespace {
constexpr std::uint64_t kCanvasBudget = 8 * 1024 * 1024;

bool Fits(int width, int height, int bits, int planes) noexcept {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
        bits <= 0 || bits > 128 || planes <= 0 || planes > 4) return false;
    const auto bytes = static_cast<std::uint64_t>(width) * height *
        std::max(4, (bits * planes + 7) / 8);
    return bytes <= kCanvasBudget;
}

struct Canvas {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ previous = nullptr;
    int width = 0, height = 0, bits = 0, planes = 0;
    bool busy = false;

    ~Canvas() {
        if (previous) SelectObject(dc, previous);
        if (bitmap) DeleteObject(bitmap);
        if (dc) DeleteDC(dc);
    }

    bool Ensure(HDC target, int requested_width, int requested_height,
                int target_bits, int target_planes) noexcept {
        const bool same_format = bits == target_bits && planes == target_planes;
        if (bitmap && same_format && width >= requested_width && height >= requested_height)
            return true;
        // Reserve small blocks, not one new bitmap for every single pixel of
        // a live resize. Retention is still subject to the same byte ceiling.
        const int reserved_width = (requested_width + 63) / 64 * 64;
        const int reserved_height = (requested_height + 31) / 32 * 32;
        int next_width = same_format ? std::max(width, reserved_width) : reserved_width;
        int next_height = same_format ? std::max(height, reserved_height) : reserved_height;
        if (!Fits(next_width, next_height, target_bits, target_planes)) {
            next_width = requested_width; next_height = requested_height;
        }
        if (!dc) dc = CreateCompatibleDC(target);
        if (!dc) return false;
        const HBITMAP next = CreateCompatibleBitmap(target, next_width, next_height);
        if (!next) return false; // Keep the previous working canvas on failure.
        const HGDIOBJ old = SelectObject(dc, next);
        if (!old || old == HGDI_ERROR) { DeleteObject(next); return false; }
        if (!previous) previous = old;
        if (bitmap) DeleteObject(bitmap);
        bitmap = next; width = next_width; height = next_height;
        bits = target_bits; planes = target_planes;
        return true;
    }
};

thread_local Canvas canvas;
} // namespace

Buffer::Buffer(HDC target, int width, int height) noexcept {
    if (!target) return;
    int bits = GetDeviceCaps(target, BITSPIXEL), planes = GetDeviceCaps(target, PLANES);
    if (GetObjectType(target) == OBJ_MEMDC) {
        BITMAP format{};
        if (GetObjectW(GetCurrentObject(target, OBJ_BITMAP), sizeof(format), &format)) {
            bits = format.bmBitsPixel; planes = format.bmPlanes;
        }
    }
    if (!Fits(width, height, bits, planes)) return;
    if (!canvas.busy) {
        if (!canvas.Ensure(target, width, height, bits, planes)) return;
        canvas.busy = true; shared_ = true; dc_ = canvas.dc;
    } else {
        dc_ = CreateCompatibleDC(target);
        if (!dc_) return;
        bitmap_ = CreateCompatibleBitmap(target, width, height);
        if (!bitmap_) return;
        previous_bitmap_ = SelectObject(dc_, bitmap_);
        if (!previous_bitmap_ || previous_bitmap_ == HGDI_ERROR) {
            previous_bitmap_ = nullptr; return;
        }
    }
    saved_ = SaveDC(dc_);
}

Buffer::~Buffer() {
    if (saved_ != 0) RestoreDC(dc_, saved_);
    if (shared_) canvas.busy = false;
    else {
        if (previous_bitmap_) SelectObject(dc_, previous_bitmap_);
        if (bitmap_) DeleteObject(bitmap_);
        if (dc_) DeleteDC(dc_);
    }
}
} // namespace isaac_lens::controller::ui::paint
