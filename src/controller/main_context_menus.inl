void ShowModifierRowQuickMenu(HWND owner, ModifierRow row, POINT screen_point) {
    if (owner == nullptr || ModifierRowIndex(row) >= kModifierRowCount) return;
    auto& custom = g_controller_context.app.custom_quick_rows;
    const auto current_common = ui_quick_panel::Rows(g_controller_context.app, 0);
    const auto found = std::find(current_common.begin(), current_common.end(), row);
    const bool in_common = found != current_common.end();
    const std::size_t pos = in_common
        ? static_cast<std::size_t>(std::distance(current_common.begin(), found)) : 0;

    constexpr UINT kCmdToggleStar = 1;
    constexpr UINT kCmdMoveUp = 2;
    constexpr UINT kCmdMoveDown = 3;
    constexpr UINT kCmdResetDefault = 4;
    constexpr UINT kCmdPresetResources99 = 11;
    constexpr UINT kCmdPresetFullHearts = 12;
    constexpr UINT kCmdPresetFullCharge = 13;

    const bool writable = IsUiWritablePipeSession() && g_controller_context.game_state.active;
    const std::wstring toggle_label = in_common
        ? L"取消快捷面板「常用」置顶"
        : L"★ 固定到快捷面板「常用」";
    std::vector<item_library_controls::PopupAction> actions{
        {kCmdPresetFullHearts, L"⚡ 一键补满生命（红心补满 / 魂心 +6）", writable, false},
        {kCmdPresetResources99, L"💰 一键基础资源 99（硬币 / 炸弹 / 钥匙）", writable, false},
        {kCmdPresetFullCharge, L"🔋 一键主动道具满充能", writable, false},
        {kCmdToggleStar, toggle_label.c_str(),
         !in_common || current_common.size() > 1, in_common},
        {kCmdMoveUp, L"↑ 在「常用」中上移", in_common && pos > 0, false},
        {kCmdMoveDown, L"↓ 在「常用」中下移",
         in_common && pos + 1 < current_common.size(), false},
        {kCmdResetDefault, L"↺ 恢复默认「常用」列表", !custom.empty(), false},
    };
    HMENU menu = item_library_controls::CreateDarkActionMenu(actions);
    if (menu == nullptr) return;
    const int command = TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
        screen_point.x, screen_point.y, 0, owner, nullptr);
    DestroyMenu(menu);
    if (command == 0) return;
    if (command == kCmdPresetResources99) {
        SetText(g_controller_context.app.resource_edit, L"99, 99, 99");
        RequestResourceTargets();
        return;
    }
    if (command == kCmdPresetFullHearts) {
        if (g_controller_context.selected_player_index < g_controller_context.game_state.player_count) {
            const auto& p = g_controller_context.game_state.player_states[g_controller_context.selected_player_index];
            const int red_missing = std::max(0, p.max_hearts - p.hearts);
            if (red_missing > 0) {
                RequestModifierRowAction(ModifierRow::red_hearts, red_missing, false);
            }
        }
        RequestModifierRowAction(ModifierRow::soul_hearts, 12, false);
        return;
    }
    if (command == kCmdPresetFullCharge) {
        RequestEquipmentAction(ModifierRow::active_slot_one, kEquipmentMenuFullCharge, 0, nullptr);
        return;
    }

    const auto cfg_path = std::filesystem::path(ExecutableDirectory()) /
        L"user_data" / L"quick_panel_rows.cfg";
    if (command == kCmdResetDefault) {
        custom.clear();
        static_cast<void>(ui_quick_panel::SaveCustomRows(cfg_path, custom));
        PostLog(L"快捷面板「常用」已恢复默认布局。");
    } else {
        std::vector<ModifierRow> edited(current_common.begin(), current_common.end());
        if (command == kCmdToggleStar) {
            if (in_common) {
                if (edited.size() <= 1) return;
                edited.erase(edited.begin() + static_cast<std::ptrdiff_t>(pos));
                PostLog(L"已将「" + std::wstring(ModifierRowInfo(row).label) +
                        L"」移出快捷面板常用项。");
            } else {
                edited.push_back(row);
                PostLog(L"已将「" + std::wstring(ModifierRowInfo(row).label) +
                        L"」加入快捷面板常用项。");
            }
        } else if (command == kCmdMoveUp && in_common && pos > 0) {
            std::swap(edited[pos], edited[pos - 1]);
        } else if (command == kCmdMoveDown && in_common && pos + 1 < edited.size()) {
            std::swap(edited[pos], edited[pos + 1]);
        }
        custom = ui_quick_panel::SanitizeCustomRows(edited);
        static_cast<void>(ui_quick_panel::SaveCustomRows(cfg_path, custom));
    }
    ApplyPageVisibility(owner);
    LayoutControls(owner);
    RedrawWindow(owner, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN);
}

void ShowItemContextMenuForItem(HWND owner, int item_id, POINT screen_point) {
    if (owner == nullptr || item_id <= 0) return;
    const auto target_session = g_controller_context.agent.ActiveSessionId();
    const auto target_player = g_controller_context.selected_player_index;
    const auto target_process = g_controller_context.app.process_id;
    g_controller_context.context_item_id = item_id;

    constexpr UINT kCmdBasketToggle = 59001;
    constexpr UINT kCmdBasketBatchAdd = 59002;
    constexpr UINT kCmdBasketBatchRemove = 59003;
    constexpr UINT kCmdBasketClear = 59004;

    const auto& basket = g_controller_context.app.batch_basket_items;
    const bool in_basket = std::find(basket.begin(), basket.end(), item_id) != basket.end();
    const std::wstring basket_toggle_label = in_basket
        ? L"移出批量清单（当前 " + std::to_wstring(basket.size()) + L" 件）"
        : L"★ 加入批量清单（空格快捷键）";
    const std::wstring batch_add_label = L"批量添加清单全部道具（" +
        std::to_wstring(basket.size()) + L" 件）";
    const std::wstring batch_remove_label = L"批量移除清单全部道具（" +
        std::to_wstring(basket.size()) + L" 件）";

    std::vector<item_library_controls::PopupAction> actions{
        {id_context_add_item, L"添加到当前玩家", true, false},
        {id_context_remove_item, L"从当前玩家删除", true, false},
        {id_spawn_item, L"生成道具底座", true, false},
        {kCmdBasketToggle, basket_toggle_label.c_str(), true, in_basket},
    };
    if (!basket.empty()) {
        actions.push_back({kCmdBasketBatchAdd, batch_add_label.c_str(), true, false});
        actions.push_back({kCmdBasketBatchRemove, batch_remove_label.c_str(), true, false});
        actions.push_back({kCmdBasketClear, L"清空批量清单", true, false});
    }
    actions.push_back({id_context_details, L"查看道具详情", true, false});

    HMENU menu = item_library_controls::CreateDarkActionMenu(actions);
    if (menu == nullptr) return;
    const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                       screen_point.x, screen_point.y, 0, owner, nullptr);
    DestroyMenu(menu);
    if (command == kCmdBasketToggle) {
        ToggleBatchBasketItem(item_id);
        return;
    }
    if (command == kCmdBasketClear) {
        g_controller_context.app.batch_basket_items.clear();
        SyncBatchBasketToEdit();
        SetStateSurfaceText(L"已清空批量清单。");
        PostLog(L"已清空批量清单。");
        return;
    }
    if (command == kCmdBasketBatchAdd || command == kCmdBasketBatchRemove) {
        if (target_session != g_controller_context.agent.ActiveSessionId() ||
            target_player != g_controller_context.selected_player_index ||
            target_process != g_controller_context.app.process_id) {
            PostLog(L"菜单打开期间连接或目标玩家已变化，请重新右键执行批量清单。");
            return;
        }
        SyncBatchBasketToEdit();
        RequestBatchCollectibleCommand(
            command == kCmdBasketBatchAdd
                ? isaac_lens::CommandType::add_collectible
                : isaac_lens::CommandType::remove_collectible);
        return;
    }
    if (command == id_context_add_item || command == id_context_remove_item || command == id_spawn_item) {
        if (target_session != g_controller_context.agent.ActiveSessionId() ||
            target_player != g_controller_context.selected_player_index ||
            target_process != g_controller_context.app.process_id) {
            PostLog(L"菜单打开期间连接或目标玩家已变化，请重新右键选择道具。");
            return;
        }
        SetText(g_controller_context.app.item_id_edit, std::to_wstring(item_id));
        if (command == id_spawn_item) RequestSpawnCollectible(item_id, 1);
        else HandleMutationCommandRequest(
            command == id_context_add_item ? MutationCommandRequestKind::collectible_add
                                          : MutationCommandRequestKind::collectible_remove,
            item_id, 1, true);
    } else if (command == id_context_details) {
        ShowItemDetails(item_id);
    }
}

void ShowEnemyContextMenu(HWND owner, std::size_t index, POINT screen_pt) {
    if (index >= g_controller_context.encyclopedia.Enemies().size()) return;
    const auto& enemy = g_controller_context.encyclopedia.Enemies()[index];
    const library_collection::Key key{
        library_collection::Kind::enemy, enemy.type, enemy.variant, enemy.subtype};
    const bool is_fav = g_library_collection.IsFavorite(key);
    const bool can_spawn = g_controller_context.agent.PipeConnected() &&
                           g_controller_context.game_state.active;
    std::vector<item_library_controls::PopupAction> actions{
        {1, can_spawn ? L"⚡ 在当前房间生成此怪物" : L"⚡ 在当前房间生成此怪物（需连接并进局）", can_spawn, false},
        {4, can_spawn ? L"🤝 召唤为永久友军（帮打）" : L"🤝 召唤为永久友军（需连接并进局）", can_spawn, false},
        {5, can_spawn ? L"🎲 随机生成当前列表怪物" : L"🎲 随机生成当前列表怪物（需连接并进局）", can_spawn, false},
        {6, can_spawn ? L"🧹 一键清空当前房间敌怪" : L"🧹 一键清空当前房间敌怪（需连接并进局）", can_spawn, false},
        {2, is_fav ? L"★ 取消收藏此怪物" : L"★ 收藏此怪物", true, is_fav},
        {3, L"🌐 打开中文维基条目", !enemy.url.empty(), false},
    };
    HMENU menu = item_library_controls::CreateDarkActionMenu(actions);
    if (menu == nullptr) return;
    const UINT cmd = static_cast<UINT>(TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
        screen_pt.x, screen_pt.y, 0, owner, nullptr));
    DestroyMenu(menu);
    if (cmd == 1) {
        RequestSpawnSelectedEnemy();
    } else if (cmd == 4) {
        RequestSpawnSelectedEnemyFriendly();
    } else if (cmd == 5) {
        RequestSpawnRandomEnemy();
    } else if (cmd == 6) {
        RequestClearRoom();
    } else if (cmd == 2) {
        std::wstring error;
        if (!g_library_collection.ToggleFavorite(key, error) && !error.empty()) {
            PostLog(L"收藏状态保存失败：" + error);
        } else {
            PostLog(is_fav ? L"已取消收藏怪物：" + enemy.name : L"已收藏怪物：" + enemy.name);
        }
    } else if (cmd == 3) {
        OpenSelectedEnemyWiki();
    }
}

void ShowPocketContextMenu(HWND owner, std::size_t index, POINT screen_pt) {
    if (index >= g_controller_context.encyclopedia.Pockets().size()) return;
    const auto& pocket = g_controller_context.encyclopedia.Pockets()[index];
    const library_collection::Key key{
        library_collection::Kind::pocket, pocket.id, static_cast<int>(pocket.kind), 0};
    const bool is_fav = g_library_collection.IsFavorite(key);
    const bool can_act = g_controller_context.agent.PipeConnected() &&
                         g_controller_context.game_state.active;
    std::vector<item_library_controls::PopupAction> actions{
        {1, can_act ? L"✦ 写入当前口袋槽" : L"✦ 写入当前口袋槽（需连接并进局）", can_act, false},
        {2, can_act ? L"⚡ 在角色附近生成" : L"⚡ 在角色附近生成（需连接并进局）", can_act, false},
        {3, is_fav ? L"★ 取消收藏此条目" : L"★ 收藏此条目", true, is_fav},
    };
    HMENU menu = item_library_controls::CreateDarkActionMenu(actions);
    if (menu == nullptr) return;
    const UINT cmd = static_cast<UINT>(TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
        screen_pt.x, screen_pt.y, 0, owner, nullptr));
    DestroyMenu(menu);
    if (cmd == 1) {
        RequestPocketAssign(false);
    } else if (cmd == 2) {
        RequestPocketAssign(true);
    } else if (cmd == 3) {
        std::wstring error;
        if (!g_library_collection.ToggleFavorite(key, error) && !error.empty()) {
            PostLog(L"收藏状态保存失败：" + error);
        } else {
            PostLog(is_fav ? L"已取消收藏：" + pocket.name : L"已收藏：" + pocket.name);
        }
    }
}
