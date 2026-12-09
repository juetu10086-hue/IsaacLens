#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>

#pragma comment(lib, "msimg32.lib")

namespace isaac_lens::controller::ui {
namespace alpha_blit_detail {

struct Key {
    const Gdiplus::Image* image = nullptr;
    int sx = 0;
    int sy = 0;
    int sw = 0;
    int sh = 0;
    int dw = 0;
    int dh = 0;
    bool nearest = true;

    bool operator==(const Key&) const noexcept = default;
};

struct KeyHash {
    std::size_t operator()(const Key& k) const noexcept {
        std::size_t h = reinterpret_cast<std::uintptr_t>(k.image);
        auto mix = [&](std::size_t v) noexcept {
            h ^= v + 0x9e3779b9u + (h << 6) + (h >> 2);
        };
        mix(static_cast<std::size_t>(k.sx));
        mix(static_cast<std::size_t>(k.sy));
        mix(static_cast<std::size_t>(k.sw));
        mix(static_cast<std::size_t>(k.sh));
        mix(static_cast<std::size_t>(k.dw));
        mix(static_cast<std::size_t>(k.dh));
        mix(k.nearest ? 1u : 0u);
        return h;
    }
};

struct Entry {
    HBITMAP bitmap = nullptr;
    Entry() noexcept = default;
    explicit Entry(HBITMAP bmp) noexcept : bitmap(bmp) {}
    Entry(const Entry&) = delete;
    Entry& operator=(const Entry&) = delete;
    Entry(Entry&& other) noexcept : bitmap(other.bitmap) { other.bitmap = nullptr; }
    Entry& operator=(Entry&& other) noexcept {
        if (this != &other) {
            if (bitmap != nullptr) DeleteObject(bitmap);
            bitmap = other.bitmap;
            other.bitmap = nullptr;
        }
        return *this;
    }
    ~Entry() {
        if (bitmap != nullptr) DeleteObject(bitmap);
    }
};

struct Cache {
    static constexpr std::size_t kMaxEntries = 1024;
    HDC scratch_dc = nullptr;
    std::unordered_map<Key, Entry, KeyHash> entries;

    ~Cache() {
        entries.clear();
        if (scratch_dc != nullptr) DeleteDC(scratch_dc);
    }

    HDC EnsureDc(HDC target) noexcept {
        if (scratch_dc == nullptr) scratch_dc = CreateCompatibleDC(target);
        return scratch_dc;
    }

    void Clear() noexcept {
        entries.clear();
    }
};

inline Cache& ThreadCache() noexcept {
    thread_local Cache cache;
    return cache;
}

inline HBITMAP BuildPremultipliedDib(HDC target, Gdiplus::Bitmap& bitmap,
                                     const Gdiplus::Rect& src, int dw, int dh,
                                     bool nearest) noexcept {
    if (dw <= 0 || dh <= 0 || src.Width <= 0 || src.Height <= 0) return nullptr;
    Gdiplus::Rect lock_rect = src;
    Gdiplus::BitmapData data{};
    if (bitmap.LockBits(&lock_rect, Gdiplus::ImageLockModeRead,
                        PixelFormat32bppARGB, &data) != Gdiplus::Ok) {
        return nullptr;
    }
    struct UnlockGuard {
        Gdiplus::Bitmap& bmp;
        Gdiplus::BitmapData& d;
        ~UnlockGuard() { bmp.UnlockBits(&d); }
    } unlock{bitmap, data};

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dw;
    bmi.bmiHeader.biHeight = -dh; // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* dst_bits = nullptr;
    HBITMAP dib = CreateDIBSection(target, &bmi, DIB_RGB_COLORS, &dst_bits, nullptr, 0);
    if (dib == nullptr || dst_bits == nullptr) {
        if (dib != nullptr) DeleteObject(dib);
        return nullptr;
    }

    const auto* src_base = static_cast<const std::uint8_t*>(data.Scan0);
    auto* dst_base = static_cast<std::uint8_t*>(dst_bits);
    const std::ptrdiff_t src_stride = data.Stride;
    const int sw = src.Width;
    const int sh = src.Height;

    if (nearest || (sw == dw && sh == dh)) {
        for (int y = 0; y < dh; ++y) {
            const int sy = (sh == dh) ? y : (y * sh) / dh;
            const auto* src_row = src_base + static_cast<std::ptrdiff_t>(sy) * src_stride;
            auto* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(dw) * 4;
            for (int x = 0; x < dw; ++x) {
                const int sx = (sw == dw) ? x : (x * sw) / dw;
                const auto* p = src_row + static_cast<std::size_t>(sx) * 4;
                const unsigned a = p[3];
                auto* out = dst_row + static_cast<std::size_t>(x) * 4;
                if (a == 255u) {
                    out[0] = p[0];
                    out[1] = p[1];
                    out[2] = p[2];
                    out[3] = 255u;
                } else if (a == 0u) {
                    out[0] = 0;
                    out[1] = 0;
                    out[2] = 0;
                    out[3] = 0;
                } else {
                    out[0] = static_cast<std::uint8_t>((static_cast<unsigned>(p[0]) * a + 127u) / 255u);
                    out[1] = static_cast<std::uint8_t>((static_cast<unsigned>(p[1]) * a + 127u) / 255u);
                    out[2] = static_cast<std::uint8_t>((static_cast<unsigned>(p[2]) * a + 127u) / 255u);
                    out[3] = static_cast<std::uint8_t>(a);
                }
            }
        }
    } else {
        // Bilinear sampling with premultiplied alpha output for smooth icons.
        for (int y = 0; y < dh; ++y) {
            const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(sh) / static_cast<float>(dh) - 0.5f;
            const int y0 = std::clamp(static_cast<int>(fy < 0.0f ? 0 : fy), 0, sh - 1);
            const int y1 = std::min(y0 + 1, sh - 1);
            const float wy = std::clamp(fy - static_cast<float>(y0), 0.0f, 1.0f);
            const auto* row0 = src_base + static_cast<std::ptrdiff_t>(y0) * src_stride;
            const auto* row1 = src_base + static_cast<std::ptrdiff_t>(y1) * src_stride;
            auto* dst_row = dst_base + static_cast<std::size_t>(y) * static_cast<std::size_t>(dw) * 4;
            for (int x = 0; x < dw; ++x) {
                const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(sw) / static_cast<float>(dw) - 0.5f;
                const int x0 = std::clamp(static_cast<int>(fx < 0.0f ? 0 : fx), 0, sw - 1);
                const int x1 = std::min(x0 + 1, sw - 1);
                const float wx = std::clamp(fx - static_cast<float>(x0), 0.0f, 1.0f);
                const auto* c00 = row0 + static_cast<std::size_t>(x0) * 4;
                const auto* c10 = row0 + static_cast<std::size_t>(x1) * 4;
                const auto* c01 = row1 + static_cast<std::size_t>(x0) * 4;
                const auto* c11 = row1 + static_cast<std::size_t>(x1) * 4;
                const float w00 = (1.0f - wx) * (1.0f - wy);
                const float w10 = wx * (1.0f - wy);
                const float w01 = (1.0f - wx) * wy;
                const float w11 = wx * wy;
                const float a00 = static_cast<float>(c00[3]);
                const float a10 = static_cast<float>(c10[3]);
                const float a01 = static_cast<float>(c01[3]);
                const float a11 = static_cast<float>(c11[3]);
                const float a = w00 * a00 + w10 * a10 + w01 * a01 + w11 * a11;
                auto* out = dst_row + static_cast<std::size_t>(x) * 4;
                if (a < 0.5f) {
                    out[0] = out[1] = out[2] = out[3] = 0;
                } else {
                    const float inv255 = 1.0f / 255.0f;
                    const float b = (w00 * c00[0] * a00 + w10 * c10[0] * a10 + w01 * c01[0] * a01 + w11 * c11[0] * a11) * inv255;
                    const float g = (w00 * c00[1] * a00 + w10 * c10[1] * a10 + w01 * c01[1] * a01 + w11 * c11[1] * a11) * inv255;
                    const float r = (w00 * c00[2] * a00 + w10 * c10[2] * a10 + w01 * c01[2] * a01 + w11 * c11[2] * a11) * inv255;
                    const unsigned a_u = static_cast<unsigned>(std::clamp(a + 0.5f, 0.0f, 255.0f));
                    out[0] = static_cast<std::uint8_t>(std::clamp(b + 0.5f, 0.0f, static_cast<float>(a_u)));
                    out[1] = static_cast<std::uint8_t>(std::clamp(g + 0.5f, 0.0f, static_cast<float>(a_u)));
                    out[2] = static_cast<std::uint8_t>(std::clamp(r + 0.5f, 0.0f, static_cast<float>(a_u)));
                    out[3] = static_cast<std::uint8_t>(a_u);
                }
            }
        }
    }
    return dib;
}

} // namespace alpha_blit_detail

inline void InvalidateAlphaBlitCache() noexcept {
    alpha_blit_detail::ThreadCache().Clear();
}

inline bool DrawImageAlpha(HDC target, Gdiplus::Image* image,
                           const RECT& dest,
                           const Gdiplus::Rect* source = nullptr,
                           bool nearest_neighbor = true) noexcept {
    if (target == nullptr || image == nullptr || image->GetLastStatus() != Gdiplus::Ok) return false;
    const int dw = static_cast<int>(dest.right - dest.left);
    const int dh = static_cast<int>(dest.bottom - dest.top);
    if (dw <= 0 || dh <= 0) return false;

    const int img_w = static_cast<int>(image->GetWidth());
    const int img_h = static_cast<int>(image->GetHeight());
    if (img_w <= 0 || img_h <= 0) return false;

    Gdiplus::Rect src = source != nullptr ? *source : Gdiplus::Rect(0, 0, img_w, img_h);
    if (src.X < 0 || src.Y < 0 || src.Width <= 0 || src.Height <= 0 ||
        src.X + src.Width > img_w || src.Y + src.Height > img_h) {
        return false;
    }

    if (dw <= 192 && dh <= 192 && image->GetType() == Gdiplus::ImageTypeBitmap) {
        auto& cache = alpha_blit_detail::ThreadCache();
        HDC scratch = cache.EnsureDc(target);
        if (scratch != nullptr) {
            const alpha_blit_detail::Key key{
                image, src.X, src.Y, src.Width, src.Height, dw, dh, nearest_neighbor};
            auto it = cache.entries.find(key);
            if (it == cache.entries.end()) {
                if (cache.entries.size() >= alpha_blit_detail::Cache::kMaxEntries) {
                    cache.entries.clear();
                }
                HBITMAP dib = alpha_blit_detail::BuildPremultipliedDib(
                    target, *static_cast<Gdiplus::Bitmap*>(image), src, dw, dh, nearest_neighbor);
                if (dib != nullptr) {
                    it = cache.entries.emplace(key, alpha_blit_detail::Entry(dib)).first;
                }
            }
            if (it != cache.entries.end() && it->second.bitmap != nullptr) {
                const HGDIOBJ old_bmp = SelectObject(scratch, it->second.bitmap);
                if (old_bmp != nullptr && old_bmp != HGDI_ERROR) {
                    BLENDFUNCTION blend{};
                    blend.BlendOp = AC_SRC_OVER;
                    blend.SourceConstantAlpha = 255;
                    blend.AlphaFormat = AC_SRC_ALPHA;
                    const BOOL ok = AlphaBlend(target, dest.left, dest.top, dw, dh,
                                               scratch, 0, 0, dw, dh, blend);
                    SelectObject(scratch, old_bmp);
                    if (ok != FALSE) return true;
                }
            }
        }
    }

    Gdiplus::Graphics graphics(target);
    graphics.SetInterpolationMode(nearest_neighbor
        ? Gdiplus::InterpolationModeNearestNeighbor
        : Gdiplus::InterpolationModeHighQualityBicubic);
    if (nearest_neighbor) graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    if (source != nullptr) {
        graphics.DrawImage(image, Gdiplus::Rect(dest.left, dest.top, dw, dh),
                           src.X, src.Y, src.Width, src.Height, Gdiplus::UnitPixel);
    } else {
        graphics.DrawImage(image, Gdiplus::Rect(dest.left, dest.top, dw, dh));
    }
    return true;
}

inline bool DrawImageAlphaFit(HDC target, Gdiplus::Image* image,
                              const RECT& bounds,
                              bool nearest_neighbor = true) noexcept {
    if (target == nullptr || image == nullptr || image->GetLastStatus() != Gdiplus::Ok) return false;
    const UINT img_w = image->GetWidth();
    const UINT img_h = image->GetHeight();
    const int avail_w = static_cast<int>(bounds.right - bounds.left);
    const int avail_h = static_cast<int>(bounds.bottom - bounds.top);
    if (img_w == 0 || img_h == 0 || avail_w <= 0 || avail_h <= 0) return false;
    const double ratio = std::min(static_cast<double>(avail_w) / img_w,
                                  static_cast<double>(avail_h) / img_h);
    const int draw_w = std::max(1, static_cast<int>(std::round(img_w * ratio)));
    const int draw_h = std::max(1, static_cast<int>(std::round(img_h * ratio)));
    const int left = (bounds.left + bounds.right - draw_w) / 2;
    const int top = (bounds.top + bounds.bottom - draw_h) / 2;
    const RECT dest{left, top, left + draw_w, top + draw_h};
    return DrawImageAlpha(target, image, dest, nullptr, nearest_neighbor);
}

} // namespace isaac_lens::controller::ui
