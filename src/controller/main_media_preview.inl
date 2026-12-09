Gdiplus::Image* ItemIcon(int item_id) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache, g_controller_context.ui_runtime.enemy_icon_cache, g_controller_context.ui_runtime.player_portrait_cache, g_controller_context.ui_runtime.ui_icon_cache, g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::ItemIcon(state, ExecutableDirectory(), item_id);
}

Gdiplus::Image* EnemyIcon(const EnemyEntry& entry) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache, g_controller_context.ui_runtime.enemy_icon_cache, g_controller_context.ui_runtime.player_portrait_cache, g_controller_context.ui_runtime.ui_icon_cache, g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::EnemyIcon(state, ExecutableDirectory(), entry);
}

Gdiplus::Image* PlayerPortrait(int player_type) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache, g_controller_context.ui_runtime.enemy_icon_cache, g_controller_context.ui_runtime.player_portrait_cache, g_controller_context.ui_runtime.ui_icon_cache, g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::PlayerPortrait(state, ExecutableDirectory(), player_type);
}

Gdiplus::Image* UiIcon(const std::wstring& name) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache, g_controller_context.ui_runtime.enemy_icon_cache, g_controller_context.ui_runtime.player_portrait_cache, g_controller_context.ui_runtime.ui_icon_cache, g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::UiIcon(state, ExecutableDirectory(), name);
}

Gdiplus::Image* PickupImage(const std::wstring& relative_path) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache,
        g_controller_context.ui_runtime.enemy_icon_cache,
        g_controller_context.ui_runtime.player_portrait_cache,
        g_controller_context.ui_runtime.ui_icon_cache,
        g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::PickupImage(
        state, ExecutableDirectory(), relative_path);
}

Gdiplus::Image* PickupSprite(const pickups::Entry& entry) {
    isaac_lens::controller::ui::ImageCacheState state{
        g_controller_context.ui_runtime.item_icon_cache, g_controller_context.ui_runtime.enemy_icon_cache,
        g_controller_context.ui_runtime.player_portrait_cache, g_controller_context.ui_runtime.ui_icon_cache,
        g_controller_context.ui_runtime.pickup_image_cache,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::PickupSprite(state, ExecutableDirectory(), entry);
}

void WarmPickupPreviewAssets() {
    const pickups::Entry* entry = pickup_catalog_ui::SelectedEntry(
        g_controller_context.app, g_controller_context.pickup_catalog);
    if (entry == nullptr) return;
    if (!entry->image_relative_path.empty()) {
        static_cast<void>(PickupSprite(*entry));
    } else if (entry->category == pickups::Category::cards ||
               entry->category == pickups::Category::runes ||
               entry->category == pickups::Category::souls ||
               entry->category == pickups::Category::pills) {
        LoadPocketCardSprites();
    } else if (!entry->icon_key.empty()) {
        static_cast<void>(UiIcon(entry->icon_key));
    }
}

void DrawPickupPreview(const DRAWITEMSTRUCT& item) {
    RECT area = item.rcItem;
    SetDCBrushColor(item.hDC, kColorField);
    FillRect(item.hDC, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    const HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(DC_PEN));
    SetDCPenColor(item.hDC, kColorBorder);
    const HGDIOBJ old_brush = SelectObject(item.hDC, GetStockObject(NULL_BRUSH));
    Rectangle(item.hDC, area.left, area.top, area.right, area.bottom);
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);

    const pickups::Entry* entry = pickup_catalog_ui::SelectedEntry(
        g_controller_context.app, g_controller_context.pickup_catalog);
    if (entry == nullptr) return;
    const int inset = MulDiv(8, static_cast<int>(g_controller_context.dpi), 96);
    RECT target{area.left + inset, area.top + inset,
                area.right - inset, area.bottom - inset};
    bool drawn = false;
    Gdiplus::Image* image = !entry->image_relative_path.empty()
        ? PickupSprite(*entry) : nullptr;
    if (image == nullptr &&
        (entry->category == pickups::Category::cards ||
        entry->category == pickups::Category::runes ||
        entry->category == pickups::Category::souls)) {
        const int available_height = target.bottom - target.top;
        const int width = std::max(1, available_height * 2 / 3);
        target.left = (area.left + area.right - width) / 2;
        target.right = target.left + width;
        const PocketKind kind = entry->category == pickups::Category::runes
            ? PocketKind::rune
            : entry->category == pickups::Category::souls
            ? PocketKind::soul : PocketKind::card;
        drawn = DrawPocketCardSprite(item.hDC, kind, entry->subtype, target);
    } else if (image == nullptr && entry->category == pickups::Category::pills) {
        const int normalized = entry->subtype >= 2049 && entry->subtype <= 2062
            ? 14 + entry->subtype - 2049
            : entry->subtype >= 1 && entry->subtype <= 14
            ? entry->subtype - 1 : 0;
        drawn = DrawPocketCardSprite(
            item.hDC, PocketKind::pill, normalized, target);
    }

    if (!drawn && image == nullptr && !entry->icon_key.empty()) image = UiIcon(entry->icon_key);
    if (!drawn && image == nullptr) {
        const auto font = SelectObject(item.hDC, g_controller_context.ui_runtime.small_font);
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, kColorMuted);
        DrawTextW(item.hDC, ui::ImagePaintScope::Pending() ? L"贴图载入中…" : L"暂无贴图",
                  -1, &target, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(item.hDC, font);
    }
    if (!drawn && image != nullptr && image->GetLastStatus() == Gdiplus::Ok &&
        image->GetWidth() > 0 && image->GetHeight() > 0) {
        isaac_lens::controller::ui::DrawImageAlphaFit(item.hDC, image, target, true);
    }
}

void LoadPocketCardSprites() {
    isaac_lens::controller::ui::PocketCardSpriteState state{
        g_controller_context.ui_runtime.pocket_card_sheet, g_controller_context.ui_runtime.pocket_pill_sheet,
        g_controller_context.ui_runtime.pocket_card_sprite_rects,
        g_controller_context.ui_runtime.pocket_special_sprite_cache,
        g_controller_context.ui_runtime.pocket_card_sprites_loaded,
        &g_controller_context.ui_runtime.images};
    isaac_lens::controller::ui::LoadPocketCardSprites(
        state, std::filesystem::path(ExecutableDirectory()) / L"ui_icons");
}

bool DrawPocketCardSprite(HDC context, PocketKind kind, int id, const RECT& destination) {
    isaac_lens::controller::ui::PocketCardSpriteState state{
        g_controller_context.ui_runtime.pocket_card_sheet, g_controller_context.ui_runtime.pocket_pill_sheet,
        g_controller_context.ui_runtime.pocket_card_sprite_rects,
        g_controller_context.ui_runtime.pocket_special_sprite_cache,
        g_controller_context.ui_runtime.pocket_card_sprites_loaded,
        &g_controller_context.ui_runtime.images};
    return isaac_lens::controller::ui::DrawPocketCardSprite(
        context, kind, id, destination, state,
        std::filesystem::path(ExecutableDirectory()) / L"ui_icons");
}

bool DrawModifierRowSprite(HDC context, ModifierRow row, const RECT& destination) {
    if (!g_controller_context.game_state.active ||
        g_controller_context.selected_player_index >= g_controller_context.game_state.player_count)
        return false;
    const auto& player = g_controller_context.game_state.player_states[
        g_controller_context.selected_player_index];
    if ((player.flags & isaac_lens::player_state_slots) == 0) return false;
    if (row == ModifierRow::trinket_slot_one || row == ModifierRow::trinket_slot_two) {
        const int slot = row == ModifierRow::trinket_slot_one ? 0 : 1;
        const int value = player.trinkets[slot];
        const auto* entry = g_controller_context.pickup_catalog.Find(
            350, value & isaac_lens::kTrinketIdMask);
        Gdiplus::Image* image = entry != nullptr ? PickupImage(entry->image_relative_path) : nullptr;
        if (image == nullptr || image->GetLastStatus() != Gdiplus::Ok) return false;
        return isaac_lens::controller::ui::DrawImageAlpha(context, image, destination, nullptr, true);
    }
    const bool card_row = row == ModifierRow::card_slot_one || row == ModifierRow::card_slot_two;
    const bool pill_row = row == ModifierRow::pill_slot_one || row == ModifierRow::pill_slot_two;
    if (!card_row && !pill_row) return false;
    const int slot = (row == ModifierRow::card_slot_two || row == ModifierRow::pill_slot_two) ? 1 : 0;
    if (pill_row) {
        const int value = player.pills[slot];
        const int color = value & isaac_lens::kPillColorMask;
        if (color <= 0) return false;
        const int appearance = color - 1 +
            (((value & isaac_lens::kPillGiantFlag) != 0) ? 14 : 0);
        return DrawPocketCardSprite(context, PocketKind::pill, appearance, destination);
    }
    const int value = player.cards[slot];
    if (value <= 0) return false;
    PocketKind kind = PocketKind::card;
    for (const auto& entry : g_controller_context.encyclopedia.Pockets()) {
        if (entry.kind != PocketKind::pill && entry.id == value) {
            kind = entry.kind;
            break;
        }
    }
    return DrawPocketCardSprite(context, kind, value, destination);
}

Gdiplus::Image* ModifierRowDynamicIcon(ModifierRow row) {
    const std::size_t row_index = ModifierRowIndex(row);
    if (row_index >= kModifierRowCount) return nullptr;
    if (row >= ModifierRow::active_slot_one && row <= ModifierRow::active_slot_three) {
        if (g_controller_context.selected_player_index <
            g_controller_context.game_state.player_states.size()) {
            const auto& player = g_controller_context.game_state.player_states[
                g_controller_context.selected_player_index];
            if ((player.flags & isaac_lens::player_state_slots) != 0) {
                const int item_id = player.active_items[
                    static_cast<std::size_t>(row) -
                    static_cast<std::size_t>(ModifierRow::active_slot_one)];
                if (item_id > 0) return ItemIcon(item_id);
            }
        }
        return nullptr;
    }
    switch (row) {
    case ModifierRow::damage: return ItemIcon(51);      // 五芒星 Pentagram
    case ModifierRow::fire_rate: return ItemIcon(1);    // 悲伤洋葱 The Sad Onion
    case ModifierRow::range: return ItemIcon(48);       // 丘比特之箭 Cupid's Arrow
    case ModifierRow::shot_speed: return ItemIcon(143); // 速度球 Speed Ball
    case ModifierRow::move_speed: return ItemIcon(28);  // 腰带 The Belt
    case ModifierRow::luck: return ItemIcon(46);        // 幸运脚 Lucky Foot
    case ModifierRow::extra_lives: return ItemIcon(11); // 1UP!
    case ModifierRow::god_mode: return ItemIcon(313);   // 神圣斗篷 Holy Mantle
    case ModifierRow::trinket_slot_one:
    case ModifierRow::trinket_slot_two:
        return ItemIcon(439);                           // 妈妈的盒子 Mom's Box（空槽占位）
    default:
        return nullptr;
    }
}

void WarmItemIconCache() {
    // This timer only queues low-priority work; it never reads/decodes images.
    // Painting a newly visible row promotes its request ahead of prefetches.
    if (g_controller_context.floating_strip.VisualsDeferred() ||
        GetCapture() != nullptr || GetKeyState(VK_LBUTTON) < 0 ||
        GetKeyState(VK_RBUTTON) < 0 || GetKeyState(VK_MBUTTON) < 0) return;
    if (g_controller_context.item_library.SearchIndex().empty()) return;
    constexpr std::size_t kItemsPerTick = 32;
    std::size_t warmed = 0;
    while (g_controller_context.ui_runtime.icon_warmup_cursor < g_controller_context.item_library.SearchIndex().size() && warmed < kItemsPerTick) {
        const int item_id = g_controller_context.item_library.SearchIndex()[g_controller_context.ui_runtime.icon_warmup_cursor++].id;
        if (g_controller_context.ui_runtime.item_icon_cache.find(item_id) == g_controller_context.ui_runtime.item_icon_cache.end()) {
            ui::ImageCacheState state{
                g_controller_context.ui_runtime.item_icon_cache,
                g_controller_context.ui_runtime.enemy_icon_cache,
                g_controller_context.ui_runtime.player_portrait_cache,
                g_controller_context.ui_runtime.ui_icon_cache,
                g_controller_context.ui_runtime.pickup_image_cache,
                &g_controller_context.ui_runtime.images, true};
            static_cast<void>(ui::ItemIcon(state, ExecutableDirectory(), item_id));
            ++warmed;
        }
    }
    if (g_controller_context.ui_runtime.icon_warmup_cursor >= g_controller_context.item_library.SearchIndex().size() && g_controller_context.app.window != nullptr) {
        KillTimer(g_controller_context.app.window, kTimerIconWarmup);
    }
}
