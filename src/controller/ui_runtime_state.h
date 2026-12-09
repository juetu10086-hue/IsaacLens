#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include "ui_image_pipeline.h"

namespace isaac_lens::controller {

// Owns process-local Win32/GDI presentation resources and transient custom
// control state. Business controllers never depend on this type.
struct UiRuntimeState {
    HBRUSH background_brush = nullptr;
    HBRUSH panel_brush = nullptr;
    HBRUSH field_brush = nullptr;
    HFONT body_font = nullptr;
    HFONT heading_font = nullptr;
    HFONT title_font = nullptr;
    HFONT small_font = nullptr;
    HFONT mono_font = nullptr;
    ULONG_PTR gdiplus_token = 0;
    ui::ImagePipeline images;

    std::unique_ptr<Gdiplus::Image> background_image;
    std::filesystem::path private_display_font_path;
    bool private_display_font_loaded = false;
    std::unordered_map<int, std::unique_ptr<Gdiplus::Image>> item_icon_cache;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> enemy_icon_cache;
    std::unordered_map<int, std::unique_ptr<Gdiplus::Image>> player_portrait_cache;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> ui_icon_cache;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> pickup_image_cache;
    std::unique_ptr<Gdiplus::Image> pocket_card_sheet;
    std::unique_ptr<Gdiplus::Image> pocket_pill_sheet;
    std::unordered_map<int, Gdiplus::Rect> pocket_card_sprite_rects;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>> pocket_special_sprite_cache;
    bool pocket_card_sprites_loaded = false;
    std::size_t icon_warmup_cursor = 0;

    HBITMAP background_cache = nullptr;
    SIZE background_cache_size{};
    int search_grid_selected_index = -1;
    int search_grid_hover_index = -1;
    int search_grid_scroll_y = 0;
    int search_grid_wheel_remainder = 0;
    bool search_grid_tracking_mouse = false;
    int modifier_category = 0;

    // Release all Win32/GDI and GDI+ presentation resources owned by this
    // state object. Call this while GDI+ is still running; the caller is
    // responsible for unloading the private font and shutting GDI+ down.
    void ReleaseResources() noexcept {
        // Join first: no worker may outlive GDI+ or the immutable images that
        // nested panels borrow. Pending jobs never carry controls/callbacks.
        images.Stop();
        if (background_cache != nullptr) {
            DeleteObject(background_cache);
            background_cache = nullptr;
        }
        background_cache_size = {};

        for (HBRUSH* brush : {&background_brush, &panel_brush, &field_brush}) {
            if (*brush != nullptr) {
                DeleteObject(*brush);
                *brush = nullptr;
            }
        }
        for (HFONT* font : {&body_font, &heading_font, &title_font, &small_font, &mono_font}) {
            if (*font != nullptr) {
                DeleteObject(*font);
                *font = nullptr;
            }
        }

        // Image destructors call GDI+ and therefore must run before the
        // process calls GdiplusShutdown.
        background_image.reset();
        pocket_card_sheet.reset();
        pocket_pill_sheet.reset();
        item_icon_cache.clear();
        enemy_icon_cache.clear();
        player_portrait_cache.clear();
        ui_icon_cache.clear();
        pickup_image_cache.clear();
        pocket_card_sprite_rects.clear();
        pocket_special_sprite_cache.clear();
        pocket_card_sprites_loaded = false;
        icon_warmup_cursor = 0;
    }
};

} // namespace isaac_lens::controller
