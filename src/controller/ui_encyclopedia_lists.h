#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <string>
#include <functional>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::ui {

using EnemyIconProvider = std::function<Gdiplus::Image*(const EnemyEntry&)>;
using UiIconProvider = std::function<Gdiplus::Image*(const std::wstring&)>;
using PocketSpriteProvider = std::function<bool(HDC, PocketKind, int, const RECT&)>;
using EnemyPlaceholderProvider = std::function<void(HDC, const RECT&, bool)>;
using EnemyHpFormatter = std::function<std::wstring(double)>;
using PocketKindLabelProvider = std::function<const wchar_t*(PocketKind)>;

struct EncyclopediaListDrawingState {
    UINT dpi = 96;
    HFONT heading_font = nullptr;
    HFONT small_font = nullptr;
    const std::vector<EnemyEntry>* enemy_database = nullptr;
    const std::vector<PocketEntry>* pocket_database = nullptr;
    EnemyIconProvider enemy_icon = nullptr;
    UiIconProvider ui_icon = nullptr;
    PocketSpriteProvider pocket_sprite = nullptr;
    EnemyPlaceholderProvider enemy_placeholder = nullptr;
    EnemyHpFormatter format_enemy_hp = nullptr;
    PocketKindLabelProvider pocket_kind_label = nullptr;
};

void DrawEnemyListItem(const DRAWITEMSTRUCT& item,
                       const EncyclopediaListDrawingState& state);
void DrawPocketListItem(const DRAWITEMSTRUCT& item,
                        const EncyclopediaListDrawingState& state);

} // namespace isaac_lens::controller::ui
