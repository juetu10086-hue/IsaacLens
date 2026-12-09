#include "ui_creation.h"

#include <Richedit.h>
#include <Uxtheme.h>

#include <array>
#include <cstddef>

#include "enemy_operations.h"
#include "game_event_tracker.h"
#include "item_library_controls.h"
#include "room_operations.h"
#include "teleport_panel.h"
#include "trinket_library_panel.h"

namespace isaac_lens::controller::ui {
namespace {

struct ModifierRowDefinition {
    const wchar_t* label;
    const wchar_t* icon;
    int category;
};

constexpr std::array<ModifierRowDefinition, kModifierRowCount> kModifierRowDefinitions{{
    {L"红心上限", L"heart_capacity", 0}, {L"普通红心", L"heart_red", 0},
    {L"魂心", L"heart_soul", 0}, {L"黑心", L"heart_black", 0},
    {L"骨心", L"heart_bone", 0}, {L"腐心", L"heart_rotten", 0},
    {L"破碎心", L"heart_broken", 0}, {L"永恒之心", L"heart_eternal", 0},
    {L"金心", L"heart_golden", 0},
    {L"硬币", L"coin", 1}, {L"炸弹", L"bomb", 1},
    {L"钥匙", L"key", 1}, {L"金炸弹", L"bomb_golden", 1},
    {L"金钥匙", L"key_golden", 1},
    {L"伤害", L"heart", 2}, {L"射速", L"battery", 2},
    {L"射程", L"battery", 2}, {L"弹速", L"battery", 2},
    {L"移速", L"battery", 2}, {L"幸运", L"coin", 2},
    {L"主动充能", L"battery", 2}, {L"额外生命", L"heart", 2},
    {L"临时无敌", L"heart", 2},
    {L"主动道具槽 1", L"battery", 3}, {L"主动道具槽 2", L"battery", 3},
    {L"主动道具槽 3", L"battery", 3}, {L"饰品槽 1", L"card", 3},
    {L"饰品槽 2", L"card", 3}, {L"卡牌槽 1", L"card", 3},
    {L"卡牌槽 2", L"card", 3}, {L"胶囊槽 1", L"pill", 3},
    {L"胶囊槽 2", L"pill", 3},
}};

} // namespace

void CreateControllerControls(AppState& app, HWND window, UINT dpi,
                              HMODULE* rich_edit_module,
                              const UiCreationHooks& hooks) {
        app.process_text = CreateWindowExW(0, L"STATIC", L"游戏 · 正在找...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_process), nullptr, nullptr);
        app.build_text = CreateWindowExW(0, L"STATIC", L"版本 · 正在检查...", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_build), nullptr, nullptr);
        app.agent_text = CreateWindowExW(0, L"STATIC", L"连接 · 未连接", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_agent), nullptr, nullptr);
        app.role_text = CreateWindowExW(0, L"STATIC", L"角色 · 玩家 1（待识别）", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                          0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_role), nullptr, nullptr);
        app.data_text = CreateWindowExW(0, L"STATIC", L"资料 · 未载入", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                          0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_data_status), nullptr, nullptr);
        app.state_text = CreateWindowExW(0, L"STATIC", L"这一局 · 还没有读到状态", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_state), nullptr, nullptr);
        app.player_selector = CreateWindowExW(0, L"COMBOBOX", L"空闲",
                                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_player_selector), nullptr, nullptr);
        SendMessageW(app.player_selector, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"空闲"));
        SendMessageW(app.player_selector, CB_SETCURSEL, 0, 0);
        EnableWindow(app.player_selector, FALSE);
        ShowWindow(app.player_selector, SW_HIDE);
        item_library_controls::InstallDarkPopupCombo(app.player_selector, 25);
        CreateWindowExW(0, L"BUTTON", L"刷新游戏", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_refresh), nullptr, nullptr);
        app.inject_button = CreateWindowExW(0, L"BUTTON", L"连接代理", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_inject), nullptr, nullptr);
        app.unload_button = CreateWindowExW(0, L"BUTTON", L"安全卸载", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_unload), nullptr, nullptr);
        app.emergency_stop = CreateWindowExW(0, L"BUTTON", L"停止并断开",
                                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_emergency_stop), nullptr, nullptr);
        app.global_search_button = CreateWindowExW(
            0, L"BUTTON", L"全局搜索", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_global_search), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"ISAAC LENS", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_nav_group), nullptr, nullptr);
        // 按玩家高频工作流分为三组：【局内操控】(0..3)、【全量图鉴】(4..8)、【工具设置】(9..11)
        constexpr std::array<const wchar_t*, 12> nav_labels{
            L"局内概览", L"修改控制", L"房间传送", L"配装管理",
            L"道具仓库", L"饰品仓库", L"口袋图鉴", L"怪物图鉴", L"搭配分析",
            L"历史记录", L"数据中心", L"设置",
        };
        constexpr std::array<int, 12> nav_ids{
            id_nav_overview, id_nav_modifier, id_nav_teleport, id_nav_loadouts,
            id_nav_library, id_nav_trinkets, id_nav_pocket, id_nav_enemies, id_nav_recommendations,
            id_nav_history, id_nav_data, id_nav_settings,
        };
        for (std::size_t index = 0; index < nav_labels.size(); ++index) {
            const DWORD style = WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP |
                (index == 0 ? WS_GROUP : 0);
            app.nav_buttons[index] = CreateWindowExW(0, L"BUTTON", nav_labels[index], style,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(nav_ids[index]), nullptr, nullptr);
        }
        app.portrait_nav = CreateWindowExW(
            0, L"COMBOBOX", L"", WS_CHILD | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_portrait_nav), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 13> portrait_labels{
            L"快捷操作",
            L"局内概览", L"修改控制", L"房间传送", L"配装管理",
            L"道具仓库", L"饰品仓库", L"口袋图鉴", L"怪物图鉴", L"搭配分析",
            L"历史记录", L"数据中心", L"设置",
        };
        constexpr std::array<int, 13> portrait_pages{
            -1,
            static_cast<int>(PageId::overview), static_cast<int>(PageId::modifier),
            static_cast<int>(PageId::teleport), static_cast<int>(PageId::loadouts),
            static_cast<int>(PageId::library), static_cast<int>(PageId::trinkets),
            static_cast<int>(PageId::pocket), static_cast<int>(PageId::enemies),
            static_cast<int>(PageId::recommendations),
            static_cast<int>(PageId::history), static_cast<int>(PageId::data),
            static_cast<int>(PageId::settings),
        };
        for (std::size_t index = 0; index < portrait_labels.size(); ++index) {
            const LRESULT row = SendMessageW(app.portrait_nav, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(portrait_labels[index]));
            if (row != CB_ERR && row != CB_ERRSPACE)
                SendMessageW(app.portrait_nav, CB_SETITEMDATA, row,
                    static_cast<LPARAM>(portrait_pages[index]));
        }
        SendMessageW(app.portrait_nav, CB_SETCURSEL, 0, 0);
        item_library_controls::InstallDarkPopupCombo(app.portrait_nav, 31);
        constexpr std::array<const wchar_t*, 4> quick_tab_labels{
            L"常用", L"资源", L"属性", L"房间",
        };
        for (std::size_t index = 0; index < app.quick_tabs.size(); ++index) {
            app.quick_tabs[index] = CreateWindowExW(
                0, L"BUTTON", quick_tab_labels[index],
                WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(id_quick_tab_common + static_cast<int>(index)),
                nullptr, nullptr);
        }
        app.quick_hint = CreateWindowExW(
            0, L"STATIC", L"操作反馈 · 等待操作",
            WS_CHILD | SS_OWNERDRAW | SS_NOPREFIX,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_quick_hint), nullptr, nullptr);
        app.teleport_panel = teleport_panel::Create(window);
        app.page_title = CreateWindowExW(0, L"STATIC", L"局内概览", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
                                            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_page_title), nullptr, nullptr);
        app.page_message = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_OWNERDRAW,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_page_message), nullptr, nullptr);
        app.loadout_save = CreateWindowExW(0, L"BUTTON", L"保存当前快照",
                                              WS_CHILD | BS_OWNERDRAW,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_save), nullptr, nullptr);
        app.loadout_refresh = CreateWindowExW(0, L"BUTTON", L"刷新快照列表",
                                                 WS_CHILD | BS_OWNERDRAW,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_loadout_refresh), nullptr, nullptr);
        app.loadout_list = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
                                              WS_CHILD | WS_VSCROLL | LBS_NOINTEGRALHEIGHT | LBS_HASSTRINGS,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_list), nullptr, nullptr);
        app.loadout_status = CreateWindowExW(0, L"STATIC", L"",
                                               WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_loadout_status), nullptr, nullptr);
        constexpr const wchar_t* loadout_field_names[] = {
            L"快照名称", L"备注说明", L"适用角色", L"分类标签"};
        for (std::size_t index = 0; index < std::size(loadout_field_names); ++index) {
            app.loadout_field_labels[index] = CreateWindowExW(
                0, L"STATIC", loadout_field_names[index],
                WS_CHILD | SS_LEFT | SS_NOPREFIX,
                0, 0, 0, 0, window, nullptr, nullptr, nullptr);
        }
        app.loadout_name = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_name), nullptr, nullptr);
        SendMessageW(app.loadout_name, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"快照名称，例如：玻璃大炮开局"));
        app.loadout_note = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_note), nullptr, nullptr);
        SendMessageW(app.loadout_note, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"备注：打法、目标或测试说明"));
        app.loadout_role = CreateWindowExW(0, L"COMBOBOX", L"",
                                             WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_role), nullptr, nullptr);
        SendMessageW(app.loadout_role, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"未指定角色"));
        SendMessageW(app.loadout_role, CB_SETCURSEL, 0, 0);
        item_library_controls::InstallDarkPopupCombo(app.loadout_role, 32);
        app.loadout_tags = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_loadout_tags), nullptr, nullptr);
        SendMessageW(app.loadout_tags, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"标签：爆炸流, 幸运, 测试"));
        CreateWindowExW(0, L"BUTTON", L"删除选中快照", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_loadout_delete), nullptr, nullptr);
        app.loadout_diff = CreateWindowExW(0, L"BUTTON", L"预览差异", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_loadout_diff), nullptr, nullptr);
        app.loadout_apply = CreateWindowExW(0, L"BUTTON", L"应用道具差异", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_loadout_apply), nullptr, nullptr);
        app.loadout_apply_resources = CreateWindowExW(
            0, L"BUTTON", L"应用快照资源", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_resources), nullptr, nullptr);
        app.loadout_apply_health = CreateWindowExW(
            0, L"BUTTON", L"应用快照心状态", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_health), nullptr, nullptr);
        app.loadout_apply_charge = CreateWindowExW(
            0, L"BUTTON", L"应用快照充能", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_charge), nullptr, nullptr);
        app.loadout_apply_trinkets = CreateWindowExW(
            0, L"BUTTON", L"应用快照饰品", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_trinkets), nullptr, nullptr);
        app.loadout_apply_cards = CreateWindowExW(
            0, L"BUTTON", L"应用快照卡牌", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_cards), nullptr, nullptr);
        app.loadout_apply_pills = CreateWindowExW(
            0, L"BUTTON", L"应用快照胶囊", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_pills), nullptr, nullptr);
        app.loadout_apply_values = CreateWindowExW(
            0, L"BUTTON", L"应用快照数值与槽位", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_loadout_apply_values), nullptr, nullptr);
        app.checkpoint_create = CreateWindowExW(
            0, L"BUTTON", L"创建临时恢复点", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_checkpoint_create), nullptr, nullptr);
        app.checkpoint_restore = CreateWindowExW(
            0, L"BUTTON", L"恢复测试前状态", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_checkpoint_restore), nullptr, nullptr);
        app.checkpoint_auto = CreateWindowExW(
            0, L"BUTTON", L"自动保护：开", WS_CHILD | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_checkpoint_auto), nullptr, nullptr);
        app.checkpoint_status = CreateWindowExW(
            0, L"STATIC", L"本次连接暂无恢复点",
            WS_CHILD | SS_LEFT,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_checkpoint_status), nullptr, nullptr);
        app.portrait_toggle = CreateWindowExW(0, L"BUTTON", L"打开快捷面板",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_portrait_toggle), nullptr, nullptr);
        app.pin_toggle = CreateWindowExW(0, L"BUTTON", L"窗口置顶",
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pin_toggle), nullptr, nullptr);
        app.hotkey_toggle = CreateWindowExW(0, L"BUTTON", L"启用查看快捷键",
                                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_hotkey_toggle), nullptr, nullptr);
        app.hotkey_settings = CreateWindowExW(0, L"BUTTON", L"快捷键设置",
                                                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_hotkey_settings), nullptr, nullptr);
        app.settings_status = CreateWindowExW(0, L"STATIC", L"快捷键默认关闭；可在快捷键设置中录制按键。",
                                                 WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
                                                 0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_settings_status), nullptr, nullptr);
        app.diag_export = CreateWindowExW(0, L"BUTTON", L"导出诊断报告",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_diag_export), nullptr, nullptr);
        app.modify_label = CreateWindowExW(0, L"STATIC", L"收藏品 ID", WS_CHILD | SS_LEFT,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_modify_label), nullptr, nullptr);
        app.connection_diagnostics = CreateWindowExW(0, L"BUTTON", L"连接自检 / 选择游戏",
            WS_CHILD | BS_OWNERDRAW | WS_TABSTOP, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_connection_diagnostics), nullptr, nullptr);
        app.library_tools = CreateWindowExW(0, L"BUTTON", L"能力筛选 / 道具比较",
            WS_CHILD | BS_OWNERDRAW | WS_TABSTOP, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_library_tools), nullptr, nullptr);
        app.item_id_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_NUMBER,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_id), nullptr, nullptr);
        app.quantity_label = CreateWindowExW(0, L"STATIC", L"数量", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_quantity_label), nullptr, nullptr);
        app.quantity_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"1",
                                               WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_item_quantity), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"添加道具", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_add_item), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"移除道具", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_remove_item), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"生成底座", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_spawn_item), nullptr, nullptr);
        app.batch_label = CreateWindowExW(0, L"STATIC", L"批量 ID", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_batch_label), nullptr, nullptr);
        app.batch_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_batch_ids), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"批量添加", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_batch_add), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"批量移除", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_batch_remove), nullptr, nullptr);
        SendMessageW(app.batch_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"例如：1, 118, 182（最多 64 项）"));
        app.resource_label = CreateWindowExW(0, L"STATIC", L"资源口袋",
                                                WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_resource_label), nullptr, nullptr);
        app.resource_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                               WS_CHILD | ES_AUTOHSCROLL,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_resource_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"写入资源", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_resource_apply), nullptr, nullptr);
        app.health_label = CreateWindowExW(0, L"STATIC", L"红心 / 魂心 / 黑心 / 骨心 / 腐心",
                                              WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_health_label), nullptr, nullptr);
        app.health_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_health_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"写入心状态", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_health_apply), nullptr, nullptr);
        app.life_label = CreateWindowExW(0, L"STATIC", L"额外生命",
                                            WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_life_label), nullptr, nullptr);
        app.life_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                           WS_CHILD | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_life_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置生命", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_life_apply), nullptr, nullptr);
        app.charge_label = CreateWindowExW(0, L"STATIC", L"主动充能",
                                              WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_charge_label), nullptr, nullptr);
        app.charge_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                             WS_CHILD | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_charge_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置充能", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_charge_apply), nullptr, nullptr);
        app.trinket_label = CreateWindowExW(0, L"STATIC", L"饰品双槽",
                                               WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                               0, 0, 0, 0, window,
                                               reinterpret_cast<HMENU>(id_trinket_label), nullptr, nullptr);
        app.trinket_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                              WS_CHILD | ES_AUTOHSCROLL,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_trinket_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置饰品", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_trinket_apply), nullptr, nullptr);
        app.card_label = CreateWindowExW(0, L"STATIC", L"卡牌槽",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_card_label), nullptr, nullptr);
        app.card_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
                                          reinterpret_cast<HMENU>(id_card_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置卡牌", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_card_apply), nullptr, nullptr);
        app.pill_label = CreateWindowExW(0, L"STATIC", L"胶囊槽",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_pill_label), nullptr, nullptr);
        app.pill_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
                                          reinterpret_cast<HMENU>(id_pill_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"设置胶囊", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_pill_apply), nullptr, nullptr);
        app.speed_label = CreateWindowExW(0, L"STATIC", L"临时速度",
                                            WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                            0, 0, 0, 0, window,
                                            reinterpret_cast<HMENU>(id_speed_label), nullptr, nullptr);
        app.speed_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                           WS_CHILD | ES_AUTOHSCROLL,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_speed_edit), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"应用速度", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_speed_apply), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"恢复速度", WS_CHILD | BS_OWNERDRAW,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_speed_restore), nullptr, nullptr);
        app.god_label = CreateWindowExW(0, L"STATIC", L"临时无敌",
                                           WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_god_label), nullptr, nullptr);
        app.god_toggle = CreateWindowExW(0, L"BUTTON", L"开启无敌",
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
        for (std::size_t index = 0; index < app.modifier_tabs.size(); ++index) {
            app.modifier_tabs[index] = CreateWindowExW(
                0, L"BUTTON", modifier_tab_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(modifier_tab_ids[index]), nullptr, nullptr);
        }
        constexpr std::array<const wchar_t*, 3> quick_resource_labels{L"硬币", L"炸弹", L"钥匙"};
        constexpr std::array<int, 3> quick_resource_ids{id_quick_coin, id_quick_bomb, id_quick_key};
        constexpr std::array<int, 3> quick_resource_label_ids{
            id_quick_coin_label, id_quick_bomb_label, id_quick_key_label};
        for (std::size_t index = 0; index < app.quick_resource_edits.size(); ++index) {
            app.quick_resource_labels[index] = CreateWindowExW(
                0, L"STATIC", quick_resource_labels[index],
                WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(quick_resource_label_ids[index]), nullptr, nullptr);
            app.quick_resource_edits[index] = CreateWindowExW(
                WS_EX_CLIENTEDGE, L"EDIT", L"0",
                WS_CHILD | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(quick_resource_ids[index]), nullptr, nullptr);
            SendMessageW(app.quick_resource_edits[index], EM_SETCUEBANNER, TRUE,
                         reinterpret_cast<LPARAM>(quick_resource_labels[index]));
        }
        constexpr std::array<const wchar_t*, 6> quick_button_labels{L"−", L"+", L"−", L"+", L"−", L"+"};
        constexpr std::array<int, 6> quick_button_ids{
            id_quick_coin_minus, id_quick_coin_plus, id_quick_bomb_minus,
            id_quick_bomb_plus, id_quick_key_minus, id_quick_key_plus,
        };
        for (std::size_t index = 0; index < app.quick_resource_buttons.size(); ++index) {
            app.quick_resource_buttons[index] = CreateWindowExW(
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
            auto& row = app.modifier_rows[index];
            const bool generated_resource =
                hooks.modifier_row_is_generated_resource != nullptr &&
                hooks.modifier_row_is_generated_resource(static_cast<ModifierRow>(index));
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
            SetWindowSubclass(row.edit, hooks.modifier_row_edit_proc, 1,
                              static_cast<DWORD_PTR>(index));
        }
        app.modifier_tooltip = CreateWindowExW(
            WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (app.modifier_tooltip != nullptr) {
            SetWindowTheme(app.modifier_tooltip, L"", nullptr);
            SendMessageW(app.modifier_tooltip, TTM_SETTIPBKCOLOR, RGB(39, 30, 27), 0);
            SendMessageW(app.modifier_tooltip, TTM_SETTIPTEXTCOLOR, RGB(246, 235, 214), 0);
            SetWindowPos(app.modifier_tooltip, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            SendMessageW(app.modifier_tooltip, TTM_SETMAXTIPWIDTH, 0,
                         MulDiv(430, static_cast<int>(dpi), 96));
            SendMessageW(app.modifier_tooltip, TTM_SETDELAYTIME, TTDT_INITIAL, 450);
            for (std::size_t index = 0; index < kModifierRowCount; ++index) {
                app.modifier_tooltip_text[index] =
                    std::wstring(kModifierRowDefinitions[index].label) +
                    L" · 等待当前局回读";
                for (HWND target : {app.modifier_rows[index].edit,
                                    app.modifier_rows[index].status}) {
                    if (target == nullptr) continue;
                    TOOLINFOW info{sizeof(info)};
                    info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                    info.hwnd = window;
                    info.uId = reinterpret_cast<UINT_PTR>(target);
                    info.lpszText = app.modifier_tooltip_text[index].data();
                    SendMessageW(app.modifier_tooltip, TTM_ADDTOOLW, 0,
                                 reinterpret_cast<LPARAM>(&info));
                }
            }
        }
        SendMessageW(app.resource_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"硬币, 炸弹, 钥匙，例如 15, 3, 2"));
        SendMessageW(app.health_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"红心半心,魂/黑半心,黑位图,骨位图,腐心整颗；支持 0x"));
        SendMessageW(app.life_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"额外生命数量"));
        SendMessageW(app.charge_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 当前充能，例如 0, 6"));
        SendMessageW(app.trinket_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽0, 槽1；0=删除，金123=黄金饰品"));
        SendMessageW(app.card_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 卡牌 ID，例如 0, 1；0=清空"));
        SendMessageW(app.pill_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"槽位, 胶囊颜色，例如 0, 14；2048=巨型标志"));
        SendMessageW(app.speed_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"0.10-5.00，例如 1.88"));
        // The collectible warehouse owns add/remove/spawn. Retain hidden
        // command parameter controls for hotkeys; do not create a second panel.
        app.modifier_items_group = nullptr;
        app.modifier_values_group = CreateWindowExW(
            0, L"BUTTON", L"玩家状态 · 当前值 / 即时修改 / 能力状态", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_modifier_values_group), nullptr, nullptr);
        app.room_group = CreateWindowExW(
            0, L"BUTTON", L"基础掉落", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_group), nullptr, nullptr);
        app.pickup_category = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_category), nullptr, nullptr);
        app.pickup_search = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_search), nullptr, nullptr);
        SendMessageW(app.pickup_search, EM_SETLIMITTEXT, 80, 0);
        SendMessageW(app.pickup_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"搜索名称或编号"));
        app.pickup_item = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_item), nullptr, nullptr);
        app.pickup_method = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_method), nullptr, nullptr);
        app.pickup_count = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"1",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_CENTER | ES_AUTOHSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_count), nullptr, nullptr);
        SendMessageW(app.pickup_count, EM_SETLIMITTEXT, 2, 0);
        SendMessageW(app.pickup_count, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"数量 1-16"));
        app.pickup_preview = CreateWindowExW(
            0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_preview), nullptr, nullptr);
        app.pickup_status = CreateWindowExW(
            0, L"STATIC", L"正在载入完整中文掉落目录…",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pickup_status), nullptr, nullptr);
        item_library_controls::InstallDarkPopupCombo(app.pickup_category, 27);
        item_library_controls::InstallDarkPopupCombo(app.pickup_item, 28);
        item_library_controls::InstallDarkPopupCombo(app.pickup_method, 29);
        app.room_status = CreateWindowExW(
            0, L"STATIC", L"房间状态：等待游戏状态", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_status), nullptr, nullptr);
        app.room_capability = CreateWindowExW(
            0, L"STATIC", L"能力门禁：等待代理和游戏状态", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_capability), nullptr, nullptr);
        app.room_reference = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT",
            L"房间传送说明\r\n\r\n"
            L"这里的编号是当前楼层的地图索引，不是固定房型编号。\r\n"
            L"0～168：普通地图索引；-20～-1：特殊索引。\r\n"
            L"同一个编号在不同楼层可能对应不同位置，请以游戏状态和地图为准。\r\n\r\n"
            L"想按名字选择目的地？\r\n"
            L"点击左侧「房间传送」（修改控制下方）。\r\n"
            L"可查看精神错乱、腐妈、死寂、祸兽等常用目的地的中文说明和传送编码。\r\n"
            L"也可按楼层、房型搜索下载的离线布局，或寻找本层已有的宝箱房、商店等。\r\n\r\n"
            L"注意：地图索引与布局编码不是一回事；跨层传送会重建楼层，请先备份存档。",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                ES_NOHIDESEL | WS_VSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_reference), nullptr, nullptr);
        SendMessageW(app.room_reference, EM_SETLIMITTEXT, 4096, 0);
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
        CreateWindowExW(0, L"BUTTON", L"房间实体", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_entities), nullptr, nullptr);
        app.room_preset_combo = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_room_preset_combo), nullptr, nullptr);
        SendMessageW(app.room_preset_combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"快速选择房间编号（-20～168）"));
        SendMessageW(app.room_preset_combo, CB_SETITEMDATA, 0, static_cast<LPARAM>(-1000000));
        for (const auto& preset : room::TeleportRoomPresets()) {
            const LRESULT index = SendMessageW(app.room_preset_combo, CB_ADDSTRING, 0,
                                               reinterpret_cast<LPARAM>(preset.label.c_str()));
            if (index != CB_ERR && index != CB_ERRSPACE) {
                SendMessageW(app.room_preset_combo, CB_SETITEMDATA,
                             static_cast<WPARAM>(index), static_cast<LPARAM>(preset.code));
            }
        }
        SendMessageW(app.room_preset_combo, CB_SETCURSEL, 0, 0);
        SendMessageW(app.room_preset_combo, CB_SETDROPPEDWIDTH, MulDiv(260, static_cast<int>(dpi), 96), 0);
        item_library_controls::InstallDarkPopupCombo(app.room_preset_combo, 30);
        app.room_target_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_room_target_edit), nullptr, nullptr);
        SendMessageW(app.room_target_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"自定义房间编号（-20～168）"));
        CreateWindowExW(0, L"BUTTON", L"传送到房间", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_teleport), nullptr, nullptr);
        app.room_enemy_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"敌人 类型,变体,子型,数量",
                                                WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                                0, 0, 0, 0, window,
                                                reinterpret_cast<HMENU>(id_room_enemy_edit), nullptr, nullptr);
        SendMessageW(app.room_enemy_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"敌人 类型,变体,子型,数量"));
        CreateWindowExW(0, L"BUTTON", L"生成敌人", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_spawn_enemy), nullptr, nullptr);
        app.room_pickup_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                                 0, 0, 0, 0, window,
                                                 reinterpret_cast<HMENU>(id_room_pickup_edit), nullptr, nullptr);
        SendMessageW(app.room_pickup_edit, EM_SETCUEBANNER, TRUE,
                                                 reinterpret_cast<LPARAM>(L"手动参数：变体,子类型,数量（可选）"));
        SetWindowSubclass(app.room_target_edit, hooks.room_edit_proc, 1, 0);
        SetWindowSubclass(app.room_enemy_edit, hooks.room_edit_proc, 1, 0);
        SetWindowSubclass(app.room_pickup_edit, hooks.room_edit_proc, 1, 0);
        CreateWindowExW(0, L"BUTTON", L"生成掉落", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_room_spawn_pickup), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"道具搜索", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search_group), nullptr, nullptr);
        app.search_edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search), nullptr, nullptr);
        app.library_filter_toggle = CreateWindowExW(
            0, L"BUTTON", L"筛选 ▾", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_library_filter_toggle), nullptr, nullptr);
        app.library_splitter = CreateWindowExW(
            0, L"BUTTON", L"", WS_CHILD | BS_OWNERDRAW,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_library_splitter), nullptr, nullptr);
        if (app.library_splitter != nullptr && hooks.library_splitter_proc != nullptr) {
            SetWindowSubclass(app.library_splitter, hooks.library_splitter_proc, 1, 0);
        }
        app.search_results = CreateWindowExW(0, L"LISTBOX", nullptr,
                                                WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                                LBS_OWNERDRAWFIXED | LBS_NODATA,
                                                0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_search_results), nullptr, nullptr);
        // The filter controls are independent child windows.  Creating only
        // their layout/event helpers leaves the search area blank, so create
        // the six filters, reset action, result counter and sort control with
        // the library list itself.
        if (hooks.initialize_search_filters != nullptr) hooks.initialize_search_filters(window);
        CreateWindowExW(0, L"BUTTON", L"★ 收藏(0)",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | WS_TABSTOP,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_quick_fav_filter), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"🛒 清单(0)",
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | WS_TABSTOP,
                        0, 0, 0, 0, window,
                        reinterpret_cast<HMENU>(id_quick_basket_filter), nullptr, nullptr);
        SendMessageW(app.search_edit, EM_SETCUEBANNER, TRUE,
                      reinterpret_cast<LPARAM>(L"中文 / 拼音 / 英文 / 别名 / ID · Ctrl+F"));
        SendMessageW(app.item_id_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"收藏品 ID"));
        SendMessageW(app.quantity_edit, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"1-64"));
        CreateWindowExW(0, L"BUTTON", L"当前持有 · 道具 / 饰品", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_owned_group), nullptr, nullptr);
        app.owned_items = CreateWindowExW(0, L"LISTBOX", nullptr,
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                                             LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_owned_items), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"资料详情", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_info_group), nullptr, nullptr);
        app.item_header = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY,
                                             0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_header), nullptr, nullptr);
        item_library_controls::InstallItemHeaderActions(app.item_header, &app);
        constexpr std::array<const wchar_t*, 4> detail_labels{
            L"效果", L"注意", L"协同", L"来源",
        };
        constexpr std::array<int, 4> detail_ids{
            id_detail_effects, id_detail_notes, id_detail_synergies, id_detail_source,
        };
        for (std::size_t index = 0; index < app.detail_tabs.size(); ++index) {
            app.detail_tabs[index] = CreateWindowExW(0, L"BUTTON", detail_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(detail_ids[index]), nullptr, nullptr);
        }
        app.detail_search = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_search), nullptr, nullptr);
        app.detail_back = CreateWindowExW(0, L"BUTTON", L"返回",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_back), nullptr, nullptr);
        EnableWindow(app.detail_back, FALSE);
        app.detail_more = CreateWindowExW(0, L"BUTTON", L"更多",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_more), nullptr, nullptr);
        app.detail_clear = CreateWindowExW(0, L"BUTTON", L"清除",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_clear), nullptr, nullptr);
        app.source_copy = CreateWindowExW(0, L"BUTTON", L"暂无地址",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_source_copy), nullptr, nullptr);
        app.detail_filter_status = CreateWindowExW(0, L"STATIC", L"等待选择",
            WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_filter_status), nullptr, nullptr);
        app.detail_compact_toggle = CreateWindowExW(
            0, L"BUTTON", L"紧凑资料头", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_detail_compact_toggle), nullptr, nullptr);
        SendMessageW(app.detail_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"在当前页搜索中文名、外文名或道具 ID…"));
        EnableWindow(app.detail_clear, FALSE);
        if (rich_edit_module != nullptr && *rich_edit_module == nullptr)
            *rich_edit_module = LoadLibraryW(L"Msftedit.dll");
        const wchar_t* detail_class =
            rich_edit_module != nullptr && *rich_edit_module != nullptr ? MSFTEDIT_CLASS : L"EDIT";
        app.item_details = CreateWindowExW(0, detail_class, L"选择一个道具查看说明。",
                                              WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                              ES_AUTOVSCROLL | ES_NOHIDESEL,
                                              0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_item_details), nullptr, nullptr);
        SendMessageW(app.item_details, EM_SETBKGNDCOLOR, 0, RGB(27, 23, 22));
        SendMessageW(app.item_details, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(12, static_cast<int>(dpi), 96),
                                MulDiv(12, static_cast<int>(dpi), 96)));
        CreateWindowExW(0, L"BUTTON", L"搭配建议", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_rec_group), nullptr, nullptr);
        app.recommendations = CreateWindowExW(0, L"LISTBOX", nullptr,
                                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY |
                                                 LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                                 0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_recommendations), nullptr, nullptr);
        app.enemy_group = CreateWindowExW(
            0, L"BUTTON", L"怪物图鉴（普通怪物 / 小头目 / 头目）", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_group), nullptr, nullptr);
        app.enemy_search = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_search), nullptr, nullptr);
        SendMessageW(app.enemy_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"搜索中文名、英文名、分类或实体 ID，例如 10.0.0"));
        app.enemy_list = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_list), nullptr, nullptr);
        app.enemy_detail = CreateWindowExW(
            0, L"STATIC", L"选择一个怪物开始查看", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_detail), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 4> enemy_detail_labels{
            L"简介", L"行动模式", L"实体数据", L"资料来源",
        };
        constexpr std::array<int, 4> enemy_detail_ids{
            id_enemy_tab_summary, id_enemy_tab_behavior, id_enemy_tab_data, id_enemy_tab_source,
        };
        for (std::size_t index = 0; index < app.enemy_detail_tabs.size(); ++index) {
            app.enemy_detail_tabs[index] = CreateWindowExW(
                0, L"BUTTON", enemy_detail_labels[index], WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(enemy_detail_ids[index]), nullptr, nullptr);
        }
        app.enemy_detail_body = CreateWindowExW(
            0, detail_class, L"选择一个怪物查看中文说明。",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                ES_AUTOVSCROLL | ES_NOHIDESEL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_detail_body), nullptr, nullptr);
        SendMessageW(app.enemy_detail_body, EM_SETBKGNDCOLOR, 0, RGB(27, 23, 22));
        SendMessageW(app.enemy_detail_body, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(14, static_cast<int>(dpi), 96),
                                MulDiv(14, static_cast<int>(dpi), 96)));
        app.enemy_variant = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"全部类别",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_variant), nullptr, nullptr);
        SendMessageW(app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"全部类别"));
        SendMessageW(app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"普通怪物"));
        SendMessageW(app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"小头目"));
        SendMessageW(app.enemy_variant, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"头目"));
        SendMessageW(app.enemy_variant, CB_SETCURSEL, 0, 0);
        SendMessageW(app.enemy_variant, CB_SETDROPPEDWIDTH, MulDiv(180, static_cast<int>(dpi), 96), 0);
        SendMessageW(app.enemy_variant, CB_SETMINVISIBLE, 4, 0);
        const auto combat_filters = enemies::CombatFilterLabels();
        app.enemy_combat = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"全部方式",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_combat), nullptr, nullptr);
        for (const std::wstring& label : combat_filters)
            SendMessageW(app.enemy_combat, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
        SendMessageW(app.enemy_combat, CB_SETCURSEL, 0, 0);
        SendMessageW(app.enemy_combat, CB_SETDROPPEDWIDTH, MulDiv(150, static_cast<int>(dpi), 96), 0);
        SendMessageW(app.enemy_combat, CB_SETMINVISIBLE, 8, 0);
        const auto family_filters = enemies::FamilyFilterLabels();
        app.enemy_family = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"全部家族",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_family), nullptr, nullptr);
        for (const std::wstring& label : family_filters)
            SendMessageW(app.enemy_family, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
        SendMessageW(app.enemy_family, CB_SETCURSEL, 0, 0);
        SendMessageW(app.enemy_family, CB_SETDROPPEDWIDTH, MulDiv(150, static_cast<int>(dpi), 96), 0);
        SendMessageW(app.enemy_family, CB_SETMINVISIBLE, 8, 0);
        const auto area_filters = enemies::AreaFilterLabels();
        app.enemy_area = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"全部区域",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_area), nullptr, nullptr);
        for (const std::wstring& label : area_filters)
            SendMessageW(app.enemy_area, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
        SendMessageW(app.enemy_area, CB_SETCURSEL, 0, 0);
        SendMessageW(app.enemy_area, CB_SETDROPPEDWIDTH, MulDiv(160, static_cast<int>(dpi), 96), 0);
        SendMessageW(app.enemy_area, CB_SETMINVISIBLE, 8, 0);
        item_library_controls::InstallDarkPopupCombo(app.enemy_variant, 20);
        item_library_controls::InstallDarkPopupCombo(app.enemy_combat, 21);
        item_library_controls::InstallDarkPopupCombo(app.enemy_family, 22);
        item_library_controls::InstallDarkPopupCombo(app.enemy_area, 26);
        app.enemy_quantity = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_quantity), nullptr, nullptr);
        SendMessageW(app.enemy_quantity, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"数量 1-16"));
        app.enemy_generate = CreateWindowExW(
            0, L"BUTTON", L"生成选中怪物", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_generate), nullptr, nullptr);
        app.enemy_open_wiki = CreateWindowExW(
            0, L"BUTTON", L"打开维基条目", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_open_wiki), nullptr, nullptr);
        CreateWindowExW(
            0, L"BUTTON", L"🤝 召唤友军", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_spawn_friendly), nullptr, nullptr);
        CreateWindowExW(
            0, L"BUTTON", L"🎲 随机刷怪", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_spawn_random), nullptr, nullptr);
        app.enemy_status = CreateWindowExW(
            0, L"STATIC", L"离线图鉴 · 正在载入", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_enemy_status), nullptr, nullptr);
        app.pocket_group = CreateWindowExW(
            0, L"BUTTON", L"口袋图鉴（卡牌 / 符文 / 魂石 / 胶囊）",
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_group), nullptr, nullptr);
        app.pocket_search = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_search), nullptr, nullptr);
        SendMessageW(app.pocket_search, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(L"搜索中文名、英文名、ID 或效果关键词"));
        app.pocket_list = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"LISTBOX", nullptr,
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
                LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_list), nullptr, nullptr);
        app.pocket_detail = CreateWindowExW(
            WS_EX_CLIENTEDGE, detail_class, L"选择一条口袋物查看说明。",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                ES_AUTOVSCROLL | ES_NOHIDESEL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_detail), nullptr, nullptr);
        SendMessageW(app.pocket_detail, EM_SETBKGNDCOLOR, 0, RGB(27, 23, 22));
        SendMessageW(app.pocket_detail, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(MulDiv(14, static_cast<int>(dpi), 96),
                                MulDiv(14, static_cast<int>(dpi), 96)));
        app.pocket_type = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"卡牌",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_type), nullptr, nullptr);
        for (const wchar_t* label : {L"卡牌", L"符文", L"魂石", L"胶囊"})
            SendMessageW(app.pocket_type, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(app.pocket_type, CB_SETCURSEL, 0, 0);
        SendMessageW(app.pocket_type, CB_SETDROPPEDWIDTH, MulDiv(160, static_cast<int>(dpi), 96), 0);
        SendMessageW(app.pocket_type, CB_SETMINVISIBLE, 4, 0);
        item_library_controls::InstallDarkPopupCombo(app.pocket_type, 23);
        app.pocket_slot = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"口袋槽 1",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_slot), nullptr, nullptr);
        SendMessageW(app.pocket_slot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"口袋槽 1"));
        SendMessageW(app.pocket_slot, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"口袋槽 2"));
        SendMessageW(app.pocket_slot, CB_SETCURSEL, 0, 0);
        item_library_controls::InstallDarkPopupCombo(app.pocket_slot, 24);
        app.pocket_assign = CreateWindowExW(
            0, L"BUTTON", L"放入口袋槽", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_assign), nullptr, nullptr);
        app.pocket_spawn = CreateWindowExW(
            0, L"BUTTON", L"房间中心生成", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_spawn), nullptr, nullptr);
        constexpr std::array<const wchar_t*, 4> pocket_tab_labels{L"卡牌", L"符文", L"魂石", L"胶囊"};
        constexpr std::array<int, 4> pocket_tab_ids{id_pocket_tab_card, id_pocket_tab_rune,
                                                     id_pocket_tab_soul, id_pocket_tab_pill};
        for (std::size_t index = 0; index < app.pocket_tabs.size(); ++index) {
            app.pocket_tabs[index] = CreateWindowExW(
                0, L"BUTTON", pocket_tab_labels[index],
                WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(pocket_tab_ids[index]), nullptr, nullptr);
        }
        app.pocket_status = CreateWindowExW(
            0, L"STATIC", L"离线口袋资料 · 正在载入", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_pocket_status), nullptr, nullptr);
        CreateWindowExW(0, L"BUTTON", L"本局事件、修改历史与运行日志", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                        0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_log_group), nullptr, nullptr);
        app.game_event_filter = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_game_event_filter), nullptr, nullptr);
        for (int value = 0;
             value < static_cast<int>(game_events::Filter::count); ++value) {
            SendMessageW(app.game_event_filter, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(game_events::FilterLabel(
                    static_cast<game_events::Filter>(value))));
        }
        SendMessageW(app.game_event_filter, CB_SETCURSEL, 0, 0);
        item_library_controls::InstallDarkPopupCombo(app.game_event_filter, 30);
        app.game_event_clear = CreateWindowExW(
            0, L"BUTTON", L"清空本局事件",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_game_event_clear), nullptr, nullptr);
        app.game_event_status = CreateWindowExW(
            0, L"STATIC", L"等待游戏连接后记录真实状态变化",
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX,
            0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(id_game_event_status), nullptr, nullptr);
        app.history_undo = CreateWindowExW(0, L"BUTTON", L"撤销（需回读）",
                                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                              0, 0, 0, 0, window,
                                              reinterpret_cast<HMENU>(id_history_undo), nullptr, nullptr);
        app.log_export = CreateWindowExW(0, L"BUTTON", L"导出全部记录",
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 0, 0, window,
                                           reinterpret_cast<HMENU>(id_log_export), nullptr, nullptr);
        app.game_event_label = CreateWindowExW(
            0, L"STATIC", L"局内实时事件", WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 0, 0, window, nullptr, nullptr, nullptr);
        app.mutation_history_label = CreateWindowExW(
            0, L"STATIC", L"修改与撤销", WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 0, 0, window, nullptr, nullptr, nullptr);
        app.runtime_log_label = CreateWindowExW(
            0, L"STATIC", L"连接与运行日志", WS_CHILD | WS_VISIBLE | SS_LEFT,
            0, 0, 0, 0, window, nullptr, nullptr, nullptr);
        app.game_event_list = CreateWindowExW(0, L"LISTBOX", nullptr,
                                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY |
                                             LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_game_event_list), nullptr, nullptr);
        app.history_list = CreateWindowExW(0, L"LISTBOX", nullptr,
                                             WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                                             LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                             0, 0, 0, 0, window,
                                             reinterpret_cast<HMENU>(id_history_list), nullptr, nullptr);
        app.log_list = CreateWindowExW(0, L"LISTBOX", nullptr,
                                         WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOINTEGRALHEIGHT |
                                         LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                                         0, 0, 0, 0, window, reinterpret_cast<HMENU>(id_log), nullptr, nullptr);
        // Create after the common RichEdit runtime has been loaded above.
        app.trinket_panel = trinket_panel::Create(window);
        // Z order also defines Win32 dialog tab order. Keep the catalog path
        // contiguous, ahead of the category-specific player/room controls.
        HWND previous = app.room_group;
        for (HWND control : {app.pickup_category, app.pickup_search, app.pickup_item,
                              app.pickup_method, app.pickup_count, app.room_pickup_edit,
                              GetDlgItem(window, id_room_spawn_pickup)}) {
            if (control && previous) SetWindowPos(control, previous, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
            previous = control;
        }
}

} // namespace isaac_lens::controller::ui
