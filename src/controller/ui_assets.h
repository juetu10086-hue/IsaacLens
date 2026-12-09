#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

#include "controller_types.h"
#include "pickup_catalog.h"

namespace isaac_lens::controller::ui {

class ImagePipeline;
struct ImageCacheState {
    std::unordered_map<int, std::unique_ptr<Gdiplus::Image>>& item_icons;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>>& enemy_icons;
    std::unordered_map<int, std::unique_ptr<Gdiplus::Image>>& player_portraits;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>>& ui_icons;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>>& pickup_images;
    ImagePipeline* pipeline = nullptr;
    bool background = false;
};

Gdiplus::Image* ItemIcon(ImageCacheState& state, const std::filesystem::path& root, int item_id);
Gdiplus::Image* EnemyIcon(ImageCacheState& state, const std::filesystem::path& root,
                          const EnemyEntry& entry);
Gdiplus::Image* PlayerPortrait(ImageCacheState& state, const std::filesystem::path& root,
                               int player_type);
Gdiplus::Image* UiIcon(ImageCacheState& state, const std::filesystem::path& root,
                       const std::wstring& name);
Gdiplus::Image* PickupImage(ImageCacheState& state,
                            const std::filesystem::path& root,
                            const std::wstring& relative_path);
Gdiplus::Image* PickupSprite(ImageCacheState& state, const std::filesystem::path& root,
                             const pickups::Entry& entry);

struct PocketCardSpriteState {
    std::unique_ptr<Gdiplus::Image>& sheet;
    std::unique_ptr<Gdiplus::Image>& pill_sheet;
    std::unordered_map<int, Gdiplus::Rect>& sprite_rects;
    std::unordered_map<std::wstring, std::unique_ptr<Gdiplus::Image>>& special_sprites;
    bool& loaded;
    ImagePipeline* pipeline = nullptr;
};

void LoadPocketCardSprites(PocketCardSpriteState& state, const std::filesystem::path& root);
bool DrawPocketCardSprite(HDC context, PocketKind kind, int id, const RECT& destination,
                          PocketCardSpriteState& state, const std::filesystem::path& root);

} // namespace isaac_lens::controller::ui
