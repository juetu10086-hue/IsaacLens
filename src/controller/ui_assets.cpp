#include "ui_assets.h"

#include "ui_alpha_blit.h"
#include "item_icon_rules.h"
#include "ui_image_pipeline.h"

#include <array>
#include <cwchar>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace isaac_lens::controller::ui {
namespace {

Gdiplus::Image* PipelineImage(ImagePipeline& pipeline, const ImageRequest& request,
                             bool background = false) {
    const auto* result = pipeline.Request(request, background);
    return result ? result->image.get() : nullptr;
}

Gdiplus::Image* LoadImage(std::unique_ptr<Gdiplus::Image>& slot,
                          const std::filesystem::path& path) {
    if (std::filesystem::exists(path)) {
        slot = std::make_unique<Gdiplus::Image>(path.c_str());
        if (slot->GetLastStatus() != Gdiplus::Ok) slot.reset();
    }
    return slot.get();
}

bool DefaultCardSpriteRect(int id, Gdiplus::Rect& destination) {
    switch (id) {
    case 1: destination = {0, 0, 16, 24}; break;
    case 2: destination = {24, 0, 16, 24}; break;
    case 3: destination = {48, 0, 16, 24}; break;
    case 4: destination = {72, 0, 16, 24}; break;
    case 5: destination = {96, 0, 16, 24}; break;
    case 6: destination = {120, 0, 16, 24}; break;
    case 7: destination = {0, 32, 16, 24}; break;
    case 8: destination = {24, 32, 16, 24}; break;
    case 9: destination = {48, 32, 16, 24}; break;
    case 10: destination = {72, 32, 16, 24}; break;
    case 11: destination = {96, 32, 16, 24}; break;
    case 12: destination = {0, 16, 16, 24}; break;
    case 13: destination = {24, 16, 16, 24}; break;
    case 14: destination = {48, 16, 16, 24}; break;
    case 15: destination = {120, 16, 16, 24}; break;
    case 16: destination = {96, 16, 16, 24}; break;
    case 17: destination = {72, 16, 16, 24}; break;
    case 18: destination = {0, 48, 16, 24}; break;
    case 19: destination = {24, 48, 16, 24}; break;
    case 20: destination = {48, 48, 16, 24}; break;
    case 21: destination = {72, 48, 16, 24}; break;
    case 22: destination = {96, 48, 16, 24}; break;
    case 23: destination = {48, 64, 16, 24}; break;
    case 24: destination = {72, 64, 16, 24}; break;
    case 25: destination = {24, 64, 16, 24}; break;
    case 26: destination = {0, 64, 16, 24}; break;
    case 27: destination = {48, 96, 16, 24}; break;
    case 28: destination = {72, 96, 16, 24}; break;
    case 29: destination = {24, 96, 16, 24}; break;
    case 30: destination = {0, 96, 16, 24}; break;
    case 31: destination = {96, 64, 16, 24}; break;
    case 42: destination = {24, 80, 16, 24}; break;
    case 43: destination = {48, 80, 16, 24}; break;
    case 44: destination = {72, 80, 16, 24}; break;
    case 45: destination = {96, 80, 16, 24}; break;
    case 46: destination = {0, 80, 16, 24}; break;
    case 47: destination = {120, 64, 16, 24}; break;
    case 48: destination = {120, 80, 16, 24}; break;
    case 49: destination = {120, 32, 16, 24}; break;
    case 50: destination = {120, 48, 16, 24}; break;
    case 51: destination = {96, 96, 16, 24}; break;
    case 52: destination = {0, 112, 16, 24}; break;
    case 53: destination = {24, 112, 16, 24}; break;
    case 54: destination = {120, 112, 16, 24}; break;
    default:
        if (id >= 56 && id <= 77) {
            // Repentance card fronts are packed in the right-hand extension
            // of the official atlas, in the same order as card IDs 56-77.
            static const Gdiplus::Rect kRepentanceCards[] = {
                {176, 120, 16, 24}, {176, 96, 16, 24}, {176, 72, 16, 24},
                {176, 48, 16, 24}, {176, 24, 16, 24}, {176, 0, 16, 24},
                {144, 120, 16, 24}, {144, 96, 16, 24}, {144, 72, 16, 24},
                {144, 48, 16, 24}, {144, 24, 16, 24}, {160, 120, 16, 24},
                {160, 96, 16, 24}, {160, 72, 16, 24}, {160, 0, 16, 24},
                {160, 24, 16, 24}, {160, 48, 16, 24}, {128, 120, 16, 24},
                {128, 96, 16, 24}, {128, 72, 16, 24}, {128, 48, 16, 24},
                {128, 24, 16, 24}
            };
            destination = kRepentanceCards[id - 56];
            return true;
        }
        if (id == 79) {
            destination = {112, 48, 16, 24};
            return true;
        }
        if (id == 80) {
            destination = {112, 72, 16, 24};
            return true;
        }
        return false;
    }
    return true;
}

Gdiplus::Image* LoadSpecialSprite(PocketCardSpriteState& state,
                                  const std::filesystem::path& root,
                                  const std::wstring& filename) {
    if (state.pipeline) return PipelineImage(*state.pipeline,
        {root.parent_path() / L"media" / L"other" / filename});
    const auto cached = state.special_sprites.find(filename);
    if (cached != state.special_sprites.end()) return cached->second.get();
    std::unique_ptr<Gdiplus::Image> sprite;
    const std::filesystem::path media_path = root.parent_path() / L"media" / L"other" / filename;
    LoadImage(sprite, media_path);
    Gdiplus::Image* result = sprite.get();
    state.special_sprites.emplace(filename, std::move(sprite));
    return result;
}

Gdiplus::Image* PocketCategorySprite(PocketCardSpriteState& state,
                                     const std::filesystem::path& root,
                                     PocketKind kind, int id) {
    if (kind == PocketKind::rune) {
        if (id == 41) return LoadSpecialSprite(state, root, L"Black Rune Icon.png");
        return LoadSpecialSprite(state, root, (id & 1) != 0 ? L"Rune1.png" : L"Rune2.png");
    }
    if (kind == PocketKind::soul) {
        return LoadSpecialSprite(state, root, L"The Soul Icon.png");
    }
    return nullptr;
}

} // namespace

Gdiplus::Image* ItemIcon(ImageCacheState& state, const std::filesystem::path& root,
                         int item_id) {
    if (item_id <= 0) return nullptr;
    const auto cached = state.item_icons.find(item_id);
    if (cached != state.item_icons.end()) return cached->second.get();
    const auto format_png = [](int id) {
        wchar_t buf[16]{};
        std::swprintf(buf, std::size(buf), L"%03d.png", id);
        return std::wstring(buf);
    };
    if (state.pipeline) {
        struct RequestCache {
            std::filesystem::path root;
            std::array<ImageRequest, 1024> entries{};
            std::array<bool, 1024> populated{};
        };
        thread_local RequestCache s_req_cache;
        if (item_id < static_cast<int>(s_req_cache.entries.size())) {
            if (s_req_cache.root != root) {
                s_req_cache.root = root;
                s_req_cache.populated.fill(false);
            }
            const auto idx = static_cast<std::size_t>(item_id);
            if (!s_req_cache.populated[idx]) {
                ImageRequest req{root / L"item_icons" / format_png(item_id)};
                if (const int fallback = FallbackItemIconId(item_id); fallback > 0) {
                    req.fallback = root / L"item_icons" / format_png(fallback);
                }
                s_req_cache.entries[idx] = std::move(req);
                s_req_cache.populated[idx] = true;
            }
            return PipelineImage(*state.pipeline, s_req_cache.entries[idx], state.background);
        }
        ImageRequest request{root / L"item_icons" / format_png(item_id)};
        if (const int fallback = FallbackItemIconId(item_id); fallback > 0) {
            request.fallback = root / L"item_icons" / format_png(fallback);
        }
        return PipelineImage(*state.pipeline, request, state.background);
    }
    std::unique_ptr<Gdiplus::Image> icon;
    LoadImage(icon, root / L"item_icons" / format_png(item_id));
    if (!icon) {
        if (const int fallback = FallbackItemIconId(item_id); fallback > 0) {
            LoadImage(icon, root / L"item_icons" / format_png(fallback));
        }
    }
    Gdiplus::Image* result = icon.get();
    state.item_icons.emplace(item_id, std::move(icon));
    return result;
}

Gdiplus::Image* EnemyIcon(ImageCacheState& state, const std::filesystem::path& root,
                          const EnemyEntry& entry) {
    if (state.pipeline) {
        struct Cache {
            std::filesystem::path root;
            std::unordered_map<std::uint64_t, ImageRequest> entries;
        };
        thread_local Cache s_cache;
        if (s_cache.root != root) {
            s_cache.root = root;
            s_cache.entries.clear();
        }
        const std::uint64_t id_key =
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.type)) << 40) |
            (static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.variant) & 0xFFFFFu) << 20) |
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(entry.subtype) & 0xFFFFFu);
        auto it = s_cache.entries.find(id_key);
        if (it == s_cache.entries.end()) {
            wchar_t buf[64]{};
            std::swprintf(buf, std::size(buf), L"%d.%d.%d.png",
                          entry.type, entry.variant, entry.subtype);
            it = s_cache.entries.emplace(id_key, ImageRequest{root / L"enemy_icons" / buf}).first;
        }
        return PipelineImage(*state.pipeline, it->second, state.background);
    }
    const std::wstring key = std::to_wstring(entry.type) + L"." +
        std::to_wstring(entry.variant) + L"." + std::to_wstring(entry.subtype);
    const auto cached = state.enemy_icons.find(key);
    if (cached != state.enemy_icons.end()) return cached->second.get();
    std::unique_ptr<Gdiplus::Image> icon;
    LoadImage(icon, root / L"enemy_icons" / (key + L".png"));
    Gdiplus::Image* result = icon.get();
    state.enemy_icons.emplace(key, std::move(icon));
    return result;
}

Gdiplus::Image* PlayerPortrait(ImageCacheState& state, const std::filesystem::path& root,
                               int player_type) {
    if (state.pipeline) {
        struct Cache {
            std::filesystem::path root;
            std::array<ImageRequest, 64> entries{};
            std::array<bool, 64> populated{};
        };
        thread_local Cache s_cache;
        if (player_type >= 0 && player_type < static_cast<int>(s_cache.entries.size())) {
            if (s_cache.root != root) {
                s_cache.root = root;
                s_cache.populated.fill(false);
            }
            const auto idx = static_cast<std::size_t>(player_type);
            if (!s_cache.populated[idx]) {
                wchar_t buf[32]{};
                std::swprintf(buf, std::size(buf), L"%d.png", player_type);
                s_cache.entries[idx] = ImageRequest{root / L"player_portraits" / buf};
                s_cache.populated[idx] = true;
            }
            return PipelineImage(*state.pipeline, s_cache.entries[idx], state.background);
        }
        return PipelineImage(*state.pipeline,
            {root / L"player_portraits" / (std::to_wstring(player_type) + L".png")}, state.background);
    }
    const auto cached = state.player_portraits.find(player_type);
    if (cached != state.player_portraits.end()) return cached->second.get();
    std::unique_ptr<Gdiplus::Image> portrait;
    LoadImage(portrait, root / L"player_portraits" / (std::to_wstring(player_type) + L".png"));
    Gdiplus::Image* result = portrait.get();
    state.player_portraits.emplace(player_type, std::move(portrait));
    return result;
}

Gdiplus::Image* UiIcon(ImageCacheState& state, const std::filesystem::path& root,
                       const std::wstring& name) {
    if (state.pipeline) {
        struct Cache {
            std::filesystem::path root;
            std::unordered_map<std::wstring, ImageRequest> entries;
        };
        thread_local Cache s_cache;
        if (s_cache.root != root) {
            s_cache.root = root;
            s_cache.entries.clear();
        }
        auto it = s_cache.entries.find(name);
        if (it == s_cache.entries.end()) {
            it = s_cache.entries.emplace(name, ImageRequest{root / L"ui_icons" / (name + L".png")}).first;
        }
        return PipelineImage(*state.pipeline, it->second, state.background);
    }
    const auto cached = state.ui_icons.find(name);
    if (cached != state.ui_icons.end()) return cached->second.get();
    std::unique_ptr<Gdiplus::Image> icon;
    LoadImage(icon, root / L"ui_icons" / (name + L".png"));
    Gdiplus::Image* result = icon.get();
    state.ui_icons.emplace(name, std::move(icon));
    return result;
}

Gdiplus::Image* PickupImage(ImageCacheState& state,
                            const std::filesystem::path& root,
                            const std::wstring& relative_path) {
    if (relative_path.empty()) return nullptr;
    const std::filesystem::path relative(relative_path);
    if (relative.is_absolute() || relative.has_root_name() ||
        relative.has_root_directory()) return nullptr;
    for (const auto& component : relative) {
        if (component == L"..") return nullptr;
    }
    const std::filesystem::path normalized = relative.lexically_normal();
    const std::wstring key = normalized.generic_wstring();
    if (state.pipeline) return PipelineImage(*state.pipeline, {root / normalized}, state.background);
    const auto cached = state.pickup_images.find(key);
    if (cached != state.pickup_images.end()) return cached->second.get();
    std::unique_ptr<Gdiplus::Image> image;
    LoadImage(image, root / normalized);
    Gdiplus::Image* result = image.get();
    state.pickup_images.emplace(key, std::move(image));
    return result;
}

Gdiplus::Image* PickupSprite(ImageCacheState& state, const std::filesystem::path& root,
                             const pickups::Entry& entry) {
    const auto& frame = entry.image_frame;
    if (frame[2] <= 0 || frame[3] <= 0) return PickupImage(state, root, entry.image_relative_path);
    if (state.pipeline) {
        const std::filesystem::path relative(entry.image_relative_path);
        if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) return nullptr;
        for (const auto& part : relative) if (part == L"..") return nullptr;
        return PipelineImage(*state.pipeline, {root / relative.lexically_normal(), {},
            Gdiplus::Rect(frame[0], frame[1], frame[2], frame[3])}, state.background);
    }
    const auto key = entry.image_relative_path + L"#frame:" + std::to_wstring(frame[0]) + L"," +
        std::to_wstring(frame[1]) + L"," + std::to_wstring(frame[2]) + L"," + std::to_wstring(frame[3]);
    if (const auto found = state.pickup_images.find(key); found != state.pickup_images.end()) return found->second.get();
    Gdiplus::Image* sheet = PickupImage(state, root, entry.image_relative_path);
    std::unique_ptr<Gdiplus::Image> icon;
    if (sheet && frame[0] >= 0 && frame[1] >= 0 &&
        frame[0] + frame[2] <= static_cast<int>(sheet->GetWidth()) &&
        frame[1] + frame[3] <= static_cast<int>(sheet->GetHeight())) {
        auto bitmap = std::make_unique<Gdiplus::Bitmap>(frame[2], frame[3], PixelFormat32bppARGB);
        Gdiplus::Graphics canvas(bitmap.get());
        canvas.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        canvas.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        if (canvas.DrawImage(sheet, Gdiplus::Rect(0, 0, frame[2], frame[3]), frame[0], frame[1],
                            frame[2], frame[3], Gdiplus::UnitPixel) == Gdiplus::Ok) icon = std::move(bitmap);
    }
    auto* result = icon.get();
    state.pickup_images.emplace(key, std::move(icon));
    return result;
}

void LoadPocketCardSprites(PocketCardSpriteState& state,
                           const std::filesystem::path& root) {
    if (state.pipeline) {
        state.pipeline->Request({root / L"pocket_cardfronts.png", {}, {}, root / L"pocket_card_sprites.tsv"});
        state.pipeline->Request({root / L"pocket_pillfronts.png"});
        return;
    }
    if (state.loaded) return;
    state.loaded = true;
    const std::filesystem::path sheet_path = root / L"pocket_cardfronts.png";
    if (std::filesystem::exists(sheet_path)) {
        state.sheet = std::make_unique<Gdiplus::Image>(sheet_path.c_str());
        if (state.sheet->GetLastStatus() != Gdiplus::Ok) state.sheet.reset();
    }
    const std::filesystem::path pill_sheet_path = root / L"pocket_pillfronts.png";
    if (std::filesystem::exists(pill_sheet_path)) {
        state.pill_sheet = std::make_unique<Gdiplus::Image>(pill_sheet_path.c_str());
        if (state.pill_sheet->GetLastStatus() != Gdiplus::Ok) state.pill_sheet.reset();
    }
    std::ifstream input(root / L"pocket_card_sprites.tsv", std::ios::binary);
    if (!input) return;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::array<int, 5> values{};
        std::size_t begin = 0;
        bool valid = true;
        for (std::size_t column = 0; column < values.size(); ++column) {
            const std::size_t end = line.find('	', begin);
            const std::string field = line.substr(begin, end == std::string::npos ? end : end - begin);
            try { values[column] = std::stoi(field); }
            catch (...) { valid = false; break; }
            if (end == std::string::npos) {
                if (column + 1 != values.size()) valid = false;
                break;
            }
            begin = end + 1;
        }
        if (valid && values[0] > 0 && values[3] > 0 && values[4] > 0) {
            state.sprite_rects.emplace(values[0],
                Gdiplus::Rect(values[1], values[2], values[3], values[4]));
        }
    }
}

bool DrawPocketCardSprite(HDC context, PocketKind kind, int id, const RECT& destination,
                           PocketCardSpriteState& state,
                           const std::filesystem::path& root) {
    // The legacy synchronous path remains for independent offline callers.
    // The application's state always supplies a pipeline, including fallbacks.
    if (!state.pipeline) LoadPocketCardSprites(state, root);
    Gdiplus::Image* sheet = nullptr;
    Gdiplus::Rect source;
    Gdiplus::Image* individual = PocketCategorySprite(state, root, kind, id);
    if (individual != nullptr && individual->GetLastStatus() == Gdiplus::Ok) {
        return DrawImageAlpha(context, individual, destination, nullptr, true);
    }
    if (kind == PocketKind::pill) {
        sheet = state.pipeline ? PipelineImage(*state.pipeline, {root / L"pocket_pillfronts.png"})
                               : state.pill_sheet.get();
        if (sheet == nullptr || id < 0) return false;
        constexpr int kPillTileSize = 32;
        // This atlas contains several pickup families. These are the cells
        // that contain actual pill fronts, selected deterministically by ID.
        constexpr int kPillCells[] = {
            0, 1, 2, 5, 16, 17, 18, 21, 32, 33, 34, 37, 53, 68,
            69, 70, 71, 84, 85, 86, 87, 100, 101, 102, 103, 116, 117, 119
        };
        const int index = kPillCells[id % (sizeof(kPillCells) / sizeof(kPillCells[0]))];
        constexpr int kPillColumns = 16;
        source = Gdiplus::Rect((index % kPillColumns) * kPillTileSize,
                               (index / kPillColumns) * kPillTileSize,
                               kPillTileSize, kPillTileSize);
    } else {
        const auto* atlas = state.pipeline ? state.pipeline->Request(
            {root / L"pocket_cardfronts.png", {}, {}, root / L"pocket_card_sprites.tsv"}) : nullptr;
        sheet = state.pipeline ? (atlas ? atlas->image.get() : nullptr) : state.sheet.get();
        if (sheet == nullptr || id <= 0) return false;
        const auto& rects = atlas ? atlas->sprites : state.sprite_rects;
        const auto sprite = rects.find(id);
        if (sprite != rects.end()) {
            source = sprite->second;
        } else {
            if (!DefaultCardSpriteRect(id, source)) return false;
        }
    }
    if (source.X < 0 || source.Y < 0 || source.Width <= 0 || source.Height <= 0 ||
        source.X > static_cast<int>(sheet->GetWidth()) ||
        source.Width > static_cast<int>(sheet->GetWidth()) - source.X ||
        source.Y > static_cast<int>(sheet->GetHeight()) ||
        source.Height > static_cast<int>(sheet->GetHeight()) - source.Y) return false;
    return DrawImageAlpha(context, sheet, destination, &source, true);
}

} // namespace isaac_lens::controller::ui
