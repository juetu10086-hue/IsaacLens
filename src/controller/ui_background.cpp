#include "ui_background.h"

#include <algorithm>

namespace isaac_lens::controller::ui {
namespace {

constexpr int kTileSize = 560;

// 将 2.4MB 背景原图与暗色遮罩预烘焙为单张 560x560 GDI 位图，启动与缩放时仅做微秒级 BitBlt 平铺
HBITMAP EnsureBakedTile(HDC reference_dc, Gdiplus::Image* image) {
    struct TileCache {
        const Gdiplus::Image* source = nullptr;
        HBITMAP bitmap = nullptr;
        ~TileCache() {
            if (bitmap != nullptr) DeleteObject(bitmap);
        }
    };
    static TileCache cache{};
    if (image == nullptr || reference_dc == nullptr) return nullptr;
    if (cache.bitmap != nullptr && cache.source == image) return cache.bitmap;

    HDC tile_dc = CreateCompatibleDC(reference_dc);
    if (tile_dc == nullptr) return nullptr;
    HBITMAP tile_bmp = CreateCompatibleBitmap(reference_dc, kTileSize, kTileSize);
    if (tile_bmp == nullptr) {
        DeleteDC(tile_dc);
        return nullptr;
    }
    const HGDIOBJ old_bmp = SelectObject(tile_dc, tile_bmp);
    {
        Gdiplus::Graphics graphics(tile_dc);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeBilinear);
        graphics.DrawImage(image,
                           Gdiplus::Rect(0, 0, kTileSize, kTileSize),
                           0, 0, image->GetWidth(), image->GetHeight(),
                           Gdiplus::UnitPixel);
        Gdiplus::SolidBrush shade(Gdiplus::Color(216, 12, 12, 14));
        graphics.FillRectangle(&shade, 0, 0, kTileSize, kTileSize);
    }
    SelectObject(tile_dc, old_bmp);
    DeleteDC(tile_dc);

    if (cache.bitmap != nullptr) DeleteObject(cache.bitmap);
    cache.source = image;
    cache.bitmap = tile_bmp;
    return cache.bitmap;
}

struct ScratchDcCache {
    HDC dc = nullptr;
    ~ScratchDcCache() {
        if (dc != nullptr) DeleteDC(dc);
    }
    HDC Acquire(HDC target) noexcept {
        if (dc == nullptr) dc = CreateCompatibleDC(target);
        return dc;
    }
};

HDC GetScratchDc(HDC target) noexcept {
    thread_local ScratchDcCache scratch;
    return scratch.Acquire(target);
}

bool TileBlitBackground(HDC target, const RECT& area, HBITMAP tile_bmp) {
    if (target == nullptr || tile_bmp == nullptr || IsRectEmpty(&area)) return false;
    HDC tile_dc = GetScratchDc(target);
    if (tile_dc == nullptr) return false;
    const HGDIOBJ old_bmp = SelectObject(tile_dc, tile_bmp);
    if (old_bmp == nullptr || old_bmp == HGDI_ERROR) return false;
    const int start_y = (area.top / kTileSize) * kTileSize;
    const int start_x = (area.left / kTileSize) * kTileSize;
    for (int y = start_y; y < area.bottom; y += kTileSize) {
        const int dst_y = (std::max)(static_cast<int>(area.top), y);
        const int copy_h = (std::min)(static_cast<int>(area.bottom), y + kTileSize) - dst_y;
        if (copy_h <= 0) continue;
        for (int x = start_x; x < area.right; x += kTileSize) {
            const int dst_x = (std::max)(static_cast<int>(area.left), x);
            const int copy_w = (std::min)(static_cast<int>(area.right), x + kTileSize) - dst_x;
            if (copy_w <= 0) continue;
            BitBlt(target, dst_x, dst_y, copy_w, copy_h,
                   tile_dc, dst_x - x, dst_y - y, SRCCOPY);
        }
    }
    SelectObject(tile_dc, old_bmp);
    return true;
}

} // namespace

void DrawPaperBackground(HDC context, const RECT& area, const BackgroundState& state) {
    if (state.image == nullptr || state.image->GetLastStatus() != Gdiplus::Ok) {
        FillRect(context, &area, state.brush);
        return;
    }
    if (HBITMAP tile = EnsureBakedTile(context, state.image);
        tile != nullptr && TileBlitBackground(context, area, tile)) {
        return;
    }
    FillRect(context, &area, state.brush);
}

void RebuildPaperBackgroundCache(HWND window, BackgroundState& state) {
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;
    if (state.cache != nullptr && state.cache_size.cx == width &&
        state.cache_size.cy == height) return;

    HDC window_dc = GetDC(window);
    if (window_dc == nullptr) return;
    HDC memory_dc = CreateCompatibleDC(window_dc);
    HBITMAP bitmap = CreateCompatibleBitmap(window_dc, width, height);
    if (memory_dc != nullptr && bitmap != nullptr) {
        const HGDIOBJ old_bitmap = SelectObject(memory_dc, bitmap);
        RECT cache_area{0, 0, width, height};
        DrawPaperBackground(memory_dc, cache_area, state);
        SelectObject(memory_dc, old_bitmap);
        if (state.cache != nullptr) DeleteObject(state.cache);
        state.cache = bitmap;
        state.cache_size = {width, height};
        bitmap = nullptr;
    }
    if (bitmap != nullptr) DeleteObject(bitmap);
    if (memory_dc != nullptr) DeleteDC(memory_dc);
    ReleaseDC(window, window_dc);
}

void BlitPaperBackground(HWND window, HDC target, BackgroundState& state) {
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    if (state.cache != nullptr &&
        width == state.cache_size.cx && height == state.cache_size.cy) {
        HDC memory_dc = GetScratchDc(target);
        if (memory_dc != nullptr) {
            const HGDIOBJ old_bitmap = SelectObject(memory_dc, state.cache);
            if (old_bitmap != nullptr && old_bitmap != HGDI_ERROR) {
                RECT clip{};
                if (GetClipBox(target, &clip) != ERROR && !IsRectEmpty(&clip)) {
                    IntersectRect(&clip, &clip, &client);
                    BitBlt(target, clip.left, clip.top,
                           clip.right - clip.left, clip.bottom - clip.top,
                           memory_dc, clip.left, clip.top, SRCCOPY);
                } else {
                    BitBlt(target, 0, 0, width, height, memory_dc, 0, 0, SRCCOPY);
                }
                SelectObject(memory_dc, old_bitmap);
                return;
            }
        }
    }

    // 实时拖拽缩放期间直接按裁剪区 1:1 平铺预烘焙瓦片，不触发全图重建，也不产生 StretchBlt 拉伸糊边
    RECT paint_area = client;
    RECT clip{};
    if (GetClipBox(target, &clip) != ERROR && !IsRectEmpty(&clip)) {
        IntersectRect(&paint_area, &client, &clip);
    }
    DrawPaperBackground(target, paint_area, state);
}

} // namespace isaac_lens::controller::ui
