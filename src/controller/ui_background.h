#pragma once

#include <Windows.h>
#include <gdiplus.h>

namespace isaac_lens::controller::ui {

struct BackgroundState {
    Gdiplus::Image* image = nullptr;
    HBRUSH brush = nullptr;
    HBITMAP cache = nullptr;
    SIZE cache_size{};
};

void DrawPaperBackground(HDC context, const RECT& area, const BackgroundState& state);
void RebuildPaperBackgroundCache(HWND window, BackgroundState& state);
void BlitPaperBackground(HWND window, HDC target, BackgroundState& state);

} // namespace isaac_lens::controller::ui
