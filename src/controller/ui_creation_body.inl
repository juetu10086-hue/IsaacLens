        g_app.process_text = CreateWindowExW(0, L"STATIC", L"游戏 · 正在找...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_process), nullptr, nullptr);
        g_app.build_text = CreateWindowExW(0, L"STATIC", L"版本 · 正在检查...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_build), nullptr, nullptr);
        g_app.agent_text = CreateWindowExW(0, L"STATIC", L"连接 · 未连接", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_agent), nullptr, nullptr);
        g_app.role_text = CreateWindowExW(0, L"STATIC", L"角色 · 玩家 1（待识别）", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                          0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_role), nullptr, nullptr);
        g_app.data_text = CreateWindowExW(0, L"STATIC", L"资料 · 未载入", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                          0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_data_status), nullptr, nullptr);
        g_app.state_text = CreateWindowExW(0, L"STATIC", L"这一局 · 还没有读到状态", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_state), nullptr, nullptr);
        g_app.player_selector = CreateWindowExW(0, L"COMBOBOX", L"空闲",
                                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_player_selector), nullptr, nullptr);
        SendMessageW(g_app.player_selector, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"空闲"));
        SendMessageW(g_app.player_selector, CB_SETCURSEL, 0, 0);
        EnableWindow(g_app.player_selector, FALSE);
        ShowWindow(g_app.player_selector, SW_HIDE);
        CreateWindowExW(0, L"BUTTON", L"刷新游戏", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_refresh), nullptr, nullptr);
        g_app.inject_button = CreateWindowExW(0, L"BUTTON", L"连接代理", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_inject), nullptr, nullptr);
        g_app.unload_button = CreateWindowExW(0, L"BUTTON", L"安全卸载", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_unload), nullptr, nullptr);
        g_app.emergency_stop = CreateWindowExW(0, L"BUTTON", L"停止并断开",
                                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_emergency_stop), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"ISAAC LENS", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_nav_group), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 10> nav_labels{
            L"局内概览", L"道具仓库", L"搭配分析", L"修改控制",
            L"配装管理", L"历史记录", L"数据中心", L"设置", L"怪物图鉴", L"口袋图鉴",
        };
        constexpr std::array<int, 10> nav_ids{
            id_nav_overview, id_nav_library, id_nav_recommendations, id_nav_modifier,
            id_nav_loadouts, id_nav_history, id_nav_data, id_nav_settings, id_nav_enemies, id_nav_pocket,
        };
        for (std::size_t index = 0; index < nav_labels.size(); ++index) {
            const DWORD style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP |
                (index == 0 ? WS_GROUP : 0);
            g_app.nav_buttons[index] = CreateWindowExW(0, L"BUTTON", nav_labels[index], style,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(nav_ids[index]), nullptr, nullptr);
        }
        g_app.page_title = CreateWindowExW(0, L"STATIC", L"局内概览", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_page_title), nullptr, nullptr);
        g_app.page_message = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_page_message), nullptr, nullptr);
        g_app.loadout_save = CreateWindowExW(0, L"BUTTON", L"保存当前快照",
                                              WS_CHILD | BS_OWNERDRAW,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_save), nullptr, nullptr);
        g_app.loadout_refresh = CreateWindowExW(0, L"BUTTON", L"刷新快照列表",
                                                 WS_CHILD | BS_OWNERDRAW,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_loadout_refresh), nullptr, nullptr);
        g_app.loadout_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                                              WS_CHILD | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_list), nullptr, nullptr);
        g_app.loadout_status = CreateWindowExW(0, L"STATIC", L"",
                                               WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_loadout_status), nullptr, nullptr);
        g_app.loadout_name = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_name), nullptr, nullptr);
        SendMessageW(g_app.loadout_name, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"快照名称，例如：玻璃大炮开局"));
        g_app.loadout_note = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_note), nullptr, nullptr);
        SendMessageW(g_app.loadout_note, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"备注：打法、目标或测试说明"));
        g_app.loadout_role = CreateWindowExW(WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
                                             WS_CHILD | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_role), nullptr, nullptr);
        SendMessageW(g_app.loadout_role, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"未指定角色"));
        SendMessageW(g_app.loadout_role, CB_SETCURSEL, 0, 0);
        g_app.loadout_tags = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_tags), nullptr, nullptr);
        SendMessageW(g_app.loadout_tags, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"标签：爆炸流, 幸运, 测试"));
        CreateWindowExW(0, L"BUTTON", L"删除选中快照", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_loadout_delete), nullptr, nullptr);
        g_app.loadout_diff = CreateWindowExW(0, L"BUTTON", L"预览差异", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_diff), nullptr, nullptr);
        g_app.loadout_apply = CreateWindowExW(0, L"BUTTON", L"应用道具差异", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_loadout_apply), nullptr, nullptr);
        g_app.loadout_apply_resources = CreateWindowExW(
            0, L"BUTTON", L"应用快照资源", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_resources), nullptr, nullptr);
        g_app.loadout_apply_health = CreateWindowExW(
            0, L"BUTTON", L"应用快照心状态", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_health), nullptr, nullptr);
        g_app.loadout_apply_charge = CreateWindowExW(
            0, L"BUTTON", L"应用快照充能", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_charge), nullptr, nullptr);
        g_app.loadout_apply_trinkets = CreateWindowExW(
            0, L"BUTTON", L"应用快照饰品", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_trinkets), nullptr, nullptr);
        g_app.loadout_apply_cards = CreateWindowExW(
            0, L"BUTTON", L"应用快照卡牌", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_cards), nullptr, nullptr);
        g_app.loadout_apply_pills = CreateWindowExW(
            0, L"BUTTON", L"应用快照胶囊", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_pills), nullptr, nullptr);
        g_app.loadout_apply_values = CreateWindowExW(
            0, L"BUTTON", L"应用快照数值与槽位", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_values), nullptr, nullptr);
        g_app.portrait_toggle = CreateWindowExW(0, L"BUTTON", L"切换竖版布局",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_portrait_toggle), nullptr, nullptr);
        g_app.pin_toggle = CreateWindowExW(0, L"BUTTON", L"窗口置顶",
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pin_toggle), nullptr, nullptr);
        g_app.hotkey_toggle = CreateWindowExW(0, L"BUTTON", L"启用查看快捷键",
                                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_hotkey_toggle), nullptr, nullptr);
        g_app.settings_status = CreateWindowExW(0, L"STATIC", L"快捷键默认关闭；可在快捷键设置中录制按键。",
                                                 WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
                                                 0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_settings_status), nullptr, nullptr);
        g_app.diag_export = CreateWindowExW(0, L"BUTTON", L"导出诊断报告",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_diag_export), nullptr, nullptr);
        g_app.modify_label = CreateWindowExW(0, L"STATIC", L"收藏品 ID", WS_CHILD | SS_LEFT,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_modify_label), nullptr, nullptr);
        g_app.item_id_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_NUMBER,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_id), nullptr, nullptr);
        g_app.quantity_label = CreateWindowExW(0, L"STATIC", L"数量", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_quantity_label), nullptr, nullptr);
        g_app.quantity_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1",
                                               WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_item_quantity), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"添加道具", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_add_item), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"移除道具", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_remove_item), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"生成底座", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_spawn_item), nullptr, nullptr);
        g_app.batch_label = CreateWindowExW(0, L"STATIC", L"批量 ID", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_batch_label), nullptr, nullptr);
        g_app.batch_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_batch_ids), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"批量添加", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_batch_add), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"批量移除", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_batch_remove), nullptr, nullptr);
        SendMessageW(g_app.batch_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"例如：1, 118, 182（最多 64 项）"));
        g_app.resource_label = CreateWindowExW(0, L"STATIC", L"资源口袋",
                                                WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_resource_label), nullptr, nullptr);
        g_app.resource_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                               WS_CHILD | ES_AUTOHSCROLL,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_resource_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"写入资源", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_resource_apply), nullptr, nullptr);
        g_app.health_label = CreateWindowExW(0, L"STATIC", L"红心 / 魂心 / 黑心 / 骨心 / 腐心",
                                              WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_health_label), nullptr, nullptr);
        g_app.health_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_health_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"写入心状态", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_health_apply), nullptr, nullptr);
        g_app.life_label = CreateWindowExW(0, L"STATIC", L"额外生命",
                                            WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_life_label), nullptr, nullptr);
        g_app.life_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                           WS_CHILD | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_life_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置生命", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_life_apply), nullptr, nullptr);
        g_app.charge_label = CreateWindowExW(0, L"STATIC", L"主动充能",
                                              WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_charge_label), nullptr, nullptr);
        g_app.charge_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_charge_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置充能", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_charge_apply), nullptr, nullptr);
        g_app.trinket_label = CreateWindowExW(0, L"STATIC", L"饰品双槽",
                                               WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_trinket_label), nullptr, nullptr);
        g_app.trinket_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                              WS_CHILD | ES_AUTOHSCROLL,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_trinket_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置饰品", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_trinket_apply), nullptr, nullptr);
        g_app.card_label = CreateWindowExW(0, L"STATIC", L"卡牌槽",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_card_label), nullptr, nullptr);
        g_app.card_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
                                          reinterpret_cast<HMENU>(id_card_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置卡牌", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_card_apply), nullptr, nullptr);
        g_app.pill_label = CreateWindowExW(0, L"STATIC", L"胶囊槽",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_pill_label), nullptr, nullptr);
        g_app.pill_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
                                          reinterpret_cast<HMENU>(id_pill_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置胶囊", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_pill_apply), nullptr, nullptr);
        g_app.speed_label = CreateWindowExW(0, L"STATIC", L"临时速度",
                                            WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_speed_label), nullptr, nullptr);
        g_app.speed_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                           WS_CHILD | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_speed_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"应用速度", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_speed_apply), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"恢复速度", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_speed_restore), nullptr, nullptr);
        g_app.god_label = CreateWindowExW(0, L"STATIC", L"临时无敌",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_god_label), nullptr, nullptr);
        g_app.god_toggle = CreateWindowExW(0, L"BUTTON", L"开启无敌",
                                            WS_CHILD | BS_OWNERDRAW,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_god_toggle), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 5> modifier_tab_labels{
            L"生命", L"资源", L"属性", L"装备", L"房间",
        };
        constexpr std::array<int, 5> modifier_tab_ids{
            id_modifier_tab_life, id_modifier_tab_resource, id_modifier_tab_stats,
            id_modifier_tab_equipment, id_modifier_tab_room,
        };
        for (std::size_t index = 0; index < g_app.modifier_tabs.size(); ++index) {
            g_app.modifier_tabs[index] = CreateWindowExW(
                0, L"BUTTON", modifier_tab_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(modifier_tab_ids[index]), nullptr, nullptr);
        }
        constexpr std::array<const wchar_t*, 3> quick_resource_labels{L"硬币", L"炸弹", L"钥匙"};
        constexpr std::array<int, 3> quick_resource_ids{id_quick_coin, id_quick_bomb, id_quick_key};
        constexpr std::array<int, 3> quick_resource_label_ids{
            id_quick_coin_label, id_quick_bomb_label, id_quick_key_label};
        for (std::size_t index = 0; index < g_app.quick_resource_edits.size(); ++index) {
            g_app.quick_resource_labels[index] = CreateWindowExW(
                0, L"STATIC", quick_resource_labels[index],
                WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(quick_resource_label_ids[index]), nullptr, nullptr);
            g_app.quick_resource_edits[index] = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"0",
                WS_CHILD | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(quick_resource_ids[index]), nullptr, nullptr);
            SendMessageW(g_app.quick_resource_edits[index], EM_SETCUEBANNER, TRUE,
                         reinterpret_cast<LPARAM>(quick_resource_labels[index]));
        }
        constexpr std::array<const wchar_t*, 6> quick_button_labels{L"−", L"+", L"−", L"+", L"−", L"+"};
        constexpr std::array<int, 6> quick_button_ids{
            id_quick_coin_minus, id_quick_coin_plus, id_quick_bomb_minus,
            id_quick_bomb_plus, id_quick_key_minus, id_quick_key_plus,
        };
        for (std::size_t index = 0; index < g_app.quick_resource_buttons.size(); ++index) {
            g_app.quick_resource_buttons[index] = CreateWindowExW(
                0, L"BUTTON", quick_button_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(quick_button_ids[index]), nullptr, nullptr);
        }
        // The visible workbench is deliberately one value per row.  The older
        // composite edits below remain private adapters for the verified
        // transaction protocol; the player never needs to read their syntax.
        for (std::size_t index = 0; index < kModifierRowCount; ++index) {
            const auto& definition = kModifierRowDefinitions[index];
            auto& row = g_app.modifier_rows[index];
            const bool generated_resource = ModifierRowIsGeneratedResource(
                static_cast<ModifierRow>(index));
            row.label = CreateWindowExW(0, L"STATIC", definition.label,
                                        WS_CHILD | SS_OWNERDRAW,
                                        0, 0, 0, 0, window,
                                        reinterpret_cast<HMENU>(id_modifier_row_label_base + static_cast<int>(index)),
                                        nullptr, nullptr);
            row.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT",
                                       L"",
                                       WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                       0, 0, 0, 0, window,
                                       reinterpret_cast<HMENU>(id_modifier_row_edit_base + static_cast<int>(index)),
                                       nullptr, nullptr);
            row.minus = CreateWindowExW(0, L"BUTTON", L"−",
                                        WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                        0, 0, 0, 0, window,
                                        reinterpret_cast<HMENU>(id_modifier_row_minus_base + static_cast<int>(index)),
                                        nullptr, nullptr);
            row.plus = CreateWindowExW(0, L"BUTTON", L"+",
                                       WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                       0, 0, 0, 0, window,
                                       reinterpret_cast<HMENU>(id_modifier_row_plus_base + static_cast<int>(index)),
                                       nullptr, nullptr);
            row.pin = CreateWindowExW(0, L"BUTTON", L"固定",
                                      WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                      0, 0, 0, 0, window,
                                      reinterpret_cast<HMENU>(id_modifier_row_pin_base + static_cast<int>(index)),
                                      nullptr, nullptr);
            row.status = CreateWindowExW(0, L"STATIC", L"等待 · 连接代理并读取当前局",
                                         WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                         0, 0, 0, 0, window,
                                         reinterpret_cast<HMENU>(id_modifier_row_status_base + static_cast<int>(index)),
                                         nullptr, nullptr);
            if (!generated_resource) {
                SendMessageW(row.edit, EM_SETCUEBANNER, TRUE,
                             reinterpret_cast<LPARAM>(L"输入数值后按 Enter"));
            }
            SetWindowSubclass(row.edit, ModifierRowEditProc, 1,
                              static_cast<DWORD_PTR>(index));
        }
        SendMessageW(g_app.resource_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"硬币, 炸弹, 钥匙，例如 15, 3, 2"));
        SendMessageW(g_app.health_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"红心半心,魂/黑半心,黑位图,骨位图,腐心整颗；支持 0x"));
        SendMessageW(g_app.life_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"额外生命数量"));
        SendMessageW(g_app.charge_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 当前充能，例如 0, 6"));
        SendMessageW(g_app.trinket_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽0, 槽1；0=删除，金123=黄金饰品"));
        SendMessageW(g_app.card_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 卡牌 ID，例如 0, 1；0=清空"));
        SendMessageW(g_app.pill_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 胶囊颜色，例如 0, 14；2048=巨型标志"));
        SendMessageW(g_app.speed_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"0.10-5.00，例如 1.88"));
        g_app.modifier_items_group = CreateWindowExW(
            0, L"BUTTON", L"道具操作 · ID / 数量 / 快速增删", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_modifier_items_group), nullptr, nullptr);
        g_app.modifier_values_group = CreateWindowExW(
            0, L"BUTTON", L"玩家状态 · 当前值 / 即时修改 / 能力状态", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_modifier_values_group), nullptr, nullptr);
        g_app.room_group = CreateWindowExW(
            0, L"BUTTON", L"房间控制（高级）", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_group), nullptr, nullptr);
        g_app.room_status = CreateWindowExW(
            0, L"STATIC", L"房间状态：等待游戏状态", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_status), nullptr, nullptr);
        g_app.room_capability = CreateWindowExW(
            0, L"STATIC", L"能力门禁：等待代理和游戏状态", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_capability), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"清理敌人", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_clear), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"上一房", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_previous), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"打开房门", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_open_doors), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"重掷本层", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_reroll), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"重置房间", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_reset), nullptr, nullptr);
        g_app.room_target_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"目标房间号",
                                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_room_target_edit), nullptr, nullptr);
        SendMessageW(g_app.room_target_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"目标房间号"));
        CreateWindowExW(0, L"BUTTON", L"传送到房间", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_teleport), nullptr, nullptr);
        g_app.room_enemy_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"敌人 类型,变体,子型,数量",
                                                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_room_enemy_edit), nullptr, nullptr);
        SendMessageW(g_app.room_enemy_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"敌人 类型,变体,子型,数量"));
        CreateWindowExW(0, L"BUTTON", L"生成敌人", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_spawn_enemy), nullptr, nullptr);
        g_app.room_pickup_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"掉落 变体,子型,数量",
                                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_room_pickup_edit), nullptr, nullptr);
        SendMessageW(g_app.room_pickup_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"掉落 变体,子型,数量（如 20,1,3）"));
        SetWindowSubclass(g_app.room_target_edit, RoomEditProc, 1, 0);
        SetWindowSubclass(g_app.room_enemy_edit, RoomEditProc, 1, 0);
        SetWindowSubclass(g_app.room_pickup_edit, RoomEditProc, 1, 0);
        CreateWindowExW(0, L"BUTTON", L"生成掉落", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_spawn_pickup), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"道具搜索", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search_group), nullptr, nullptr);
        g_app.search_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search), nullptr, nullptr);
        g_app.search_results = CreateWindowExW(0, L"LISTBOX", nullptr,
                                                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                                LBS_OWNERDRAWFIXED | LBS_NODATA,
                                                0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search_results), nullptr, nullptr);
        // The filter controls are independent child windows.  Creating only
        // their layout/event helpers leaves the search area blank, so create
        // the six filters, reset action, result counter and sort control with
        // the library list itself.
        InitializeSearchFilters(window);
        SendMessageW(g_app.search_edit, EM_SETCUEBANNER, TRUE,
                      reinterpret_cast<LPARAM>(L"中文 / 拼音 / 英文 / 别名 / ID · Ctrl+F"));
        SendMessageW(g_app.item_id_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"收藏品 ID"));
        SendMessageW(g_app.quantity_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"1-64"));
        CreateWindowExW(0, L"BUTTON", L"当前持有", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_owned_group), nullptr, nullptr);
        g_app.owned_items = CreateWindowExW(0, L"LISTBOX", nullptr,
                                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                             LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_owned_items), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"道具资料（完整离线）", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_info_group), nullptr, nullptr);
        g_app.item_header = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_header), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 4> detail_labels{
            L"效果", L"注意", L"协同", L"来源",
        };
        constexpr std::array<int, 4> detail_ids{
            id_detail_effects, id_detail_notes, id_detail_synergies, id_detail_source,
        };
        for (std::size_t index = 0; index < g_app.detail_tabs.size(); ++index) {
            g_app.detail_tabs[index] = CreateWindowExW(0, L"BUTTON", detail_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(detail_ids[index]), nullptr, nullptr);
        }
        g_app.detail_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_search), nullptr, nullptr);
        g_app.detail_clear = CreateWindowExW(0, L"BUTTON", L"清除",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_clear), nullptr, nullptr);
        g_app.source_copy = CreateWindowExW(0, L"BUTTON", L"暂无地址",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_source_copy), nullptr, nullptr);
        g_app.detail_filter_status = CreateWindowExW(0, L"STATIC", L"等待选择",
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_filter_status), nullptr, nullptr);
        SendMessageW(g_app.detail_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"在当前页搜索中文名、外文名或道具 ID…"));
        EnableWindow(g_app.detail_clear, FALSE);
        if (g_rich_edit_module == nullptr) g_rich_edit_module = LoadLibraryW(L"Msftedit.dll");
        const wchar_t* detail_class = g_rich_edit_module != nullptr ? MSFTEDIT_CLASS : L"EDIT";
        g_app.item_details = CreateWindowExW(0, detail_class, L"选择一个道具查看说明。",
                                              WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                              ES_AUTOVSCROLL | ES_NOHIDESEL,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_details), nullptr, nullptr);
        SendMessageW(g_app.item_details, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(12, static_cast<int>(g_dpi), 96),
                                MulDiv(12, static_cast<int>(g_dpi), 96)));
        CreateWindowExW(0, L"BUTTON", L"搭配建议", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_rec_group), nullptr, nullptr);
        g_app.recommendations = CreateWindowExW(0, L"LISTBOX", nullptr,
                                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY |
                                                 LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                                 0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_recommendations), nullptr, nullptr);
        g_app.enemy_group = CreateWindowExW(
            0, L"BUTTON", L"怪物图鉴（普通怪物 / 小头目 / 头目）", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_group), nullptr, nullptr);
        g_app.enemy_search = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_search), nullptr, nullptr);
        SendMessageW(g_app.enemy_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"搜索中文名、英文名、分类或实体 ID，例如 10.0.0"));
        g_app.enemy_list = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_list), nullptr, nullptr);
        g_app.enemy_detail = CreateWindowExW(
            0, L"STATIC", L"选择一个怪物开始查看", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_detail), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 4> enemy_detail_labels{
            L"简介", L"行动模式", L"实体数据", L"资料来源",
        };
        constexpr std::array<int, 4> enemy_detail_ids{
            id_enemy_tab_summary, id_enemy_tab_behavior, id_enemy_tab_data, id_enemy_tab_source,
        };
        for (std::size_t index = 0; index < g_app.enemy_detail_tabs.size(); ++index) {
            g_app.enemy_detail_tabs[index] = CreateWindowExW(
                0, L"BUTTON", enemy_detail_labels[index], WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(enemy_detail_ids[index]), nullptr, nullptr);
        }
        g_app.enemy_detail_body = CreateWindowExW(
            0, detail_class, L"选择一个怪物查看中文说明。",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                ES_AUTOVSCROLL | ES_NOHIDESEL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_detail_body), nullptr, nullptr);
        SendMessageW(g_app.enemy_detail_body, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(14, static_cast<int>(g_dpi), 96),
                                MulDiv(14, static_cast<int>(g_dpi), 96)));
        g_app.enemy_variant = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"全部类别",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_variant), nullptr, nullptr);
        SendMessageW(g_app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"全部类别"));
        SendMessageW(g_app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"普通怪物"));
        SendMessageW(g_app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"小头目"));
        SendMessageW(g_app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"头目"));
        SendMessageW(g_app.enemy_variant, CB_SETCURSEL, 0, 0);
        SendMessageW(g_app.enemy_variant, CB_SETDROPPEDWIDTH, 180, 0);
        SendMessageW(g_app.enemy_variant, CB_SETMINVISIBLE, 4, 0);
        g_app.enemy_quantity = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_quantity), nullptr, nullptr);
        SendMessageW(g_app.enemy_quantity, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"数量 1-16"));
        g_app.enemy_generate = CreateWindowExW(
            0, L"BUTTON", L"生成选中怪物", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_generate), nullptr, nullptr);
        g_app.enemy_open_wiki = CreateWindowExW(
            0, L"BUTTON", L"打开维基条目", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_open_wiki), nullptr, nullptr);
        g_app.enemy_status = CreateWindowExW(
            0, L"STATIC", L"离线图鉴 · 正在载入", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_status), nullptr, nullptr);
        g_app.pocket_group = CreateWindowExW(
            0, L"BUTTON", L"口袋图鉴（卡牌 / 符文 / 魂石 / 胶囊）",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_group), nullptr, nullptr);
        g_app.pocket_search = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_search), nullptr, nullptr);
        SendMessageW(g_app.pocket_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"搜索中文名、英文名、ID 或效果关键词"));
        g_app.pocket_list = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_list), nullptr, nullptr);
        g_app.pocket_detail = CreateWindowExW(
            WS_EX_CLIENTEDGE, detail_class, L"选择一条口袋物查看说明。",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                ES_AUTOVSCROLL | ES_NOHIDESEL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_detail), nullptr, nullptr);
        SendMessageW(g_app.pocket_detail, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(14, static_cast<int>(g_dpi), 96),
                                MulDiv(14, static_cast<int>(g_dpi), 96)));
        g_app.pocket_type = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"卡牌",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_type), nullptr, nullptr);
        for (const wchar_t* label : {L"卡牌", L"符文", L"魂石", L"胶囊"})
            SendMessageW(g_app.pocket_type, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(g_app.pocket_type, CB_SETCURSEL, 0, 0);
        SendMessageW(g_app.pocket_type, CB_SETDROPPEDWIDTH, 160, 0);
        SendMessageW(g_app.pocket_type, CB_SETMINVISIBLE, 4, 0);
        g_app.pocket_slot = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"口袋槽 1",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_slot), nullptr, nullptr);
        SendMessageW(g_app.pocket_slot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"口袋槽 1"));
        SendMessageW(g_app.pocket_slot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"口袋槽 2"));
        SendMessageW(g_app.pocket_slot, CB_SETCURSEL, 0, 0);
        g_app.pocket_assign = CreateWindowExW(
            0, L"BUTTON", L"放入口袋槽", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_assign), nullptr, nullptr);
        g_app.pocket_spawn = CreateWindowExW(
            0, L"BUTTON", L"房间中心生成", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_spawn), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 4> pocket_tab_labels{L"卡牌", L"符文", L"魂石", L"胶囊"};
        constexpr std::array<int, 4> pocket_tab_ids{id_pocket_tab_card, id_pocket_tab_rune,
                                                     id_pocket_tab_soul, id_pocket_tab_pill};
        for (std::size_t index = 0; index < g_app.pocket_tabs.size(); ++index) {
            g_app.pocket_tabs[index] = CreateWindowExW(
                0, L"BUTTON", pocket_tab_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(pocket_tab_ids[index]), nullptr, nullptr);
        }
        g_app.pocket_status = CreateWindowExW(
            0, L"STATIC", L"离线口袋资料 · 正在载入", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_status), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"操作历史与运行日志", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_log_group), nullptr, nullptr);
        g_app.history_undo = CreateWindowExW(0, L"BUTTON", L"撤销（需回读）",
                                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_history_undo), nullptr, nullptr);
        g_app.log_export = CreateWindowExW(0, L"BUTTON", L"导出运行日志",
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_log_export), nullptr, nullptr);
        g_app.history_list = CreateWindowExW(0, L"LISTBOX", nullptr,
                                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                                             LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_history_list), nullptr, nullptr);
        g_app.log_list = CreateWindowExW(0, L"LISTBOX", nullptr,
                                         WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                                         LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                         0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_log), nullptr, nullptr);
