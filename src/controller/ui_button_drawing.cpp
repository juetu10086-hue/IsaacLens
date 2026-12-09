#include "ui_button_drawing.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <cmath>

#include "ui_control_routing.h"
#include "modifier_ui.h"
#include "ui_control_style.h"

namespace isaac_lens::controller::ui {

constexpr COLORREF kColorMuted = RGB(190, 161, 126);

enum class ButtonTone {
    neutral,
    primary,
    danger,
    warning,
    utility,
};

enum class ButtonIcon {
    none,
    home,
    library,
    pedestal,
    trinket,
    cards,
    portal,
    clock,
    gear,
    search,
    analysis,
    controls,
    loadout,
    history,
    data,
    settings,
    enemy,
    refresh,
    link,
    shield,
    stop,
    add,
    remove,
    close,
    target,
    check,
    external,
    save,
    preview,
    back,
    document,
};

ButtonTone ButtonToneForControl(UINT control_id, const ButtonDrawingState& state) {
    ModifierRow pin_row{};
    if (state.modifier_row_pin_for_control &&
        state.modifier_row_pin_for_control(control_id, pin_row)) {
        return state.modifier_row_pinned(pin_row)
            ? ButtonTone::warning : ButtonTone::utility;
    }
    switch (control_id) {
    case id_inject:
    case id_add_item:
    case id_batch_add:
    case id_spawn_item:
    case id_resource_apply:
    case id_health_apply:
    case id_life_apply:
    case id_charge_apply:
    case id_trinket_apply:
    case id_card_apply:
    case id_pill_apply:
    case id_speed_apply:
    case id_god_toggle:
    case id_loadout_save:
    case id_loadout_apply:
    case id_loadout_apply_values:
    case id_checkpoint_create:
    case id_enemy_generate:
    case id_pocket_assign:
        return ButtonTone::primary;
    case id_enemy_spawn_friendly:
    case id_enemy_spawn_random:
        return ButtonTone::warning;
    case id_quick_fav_filter:
        if (state.app != nullptr &&
            ((state.app->search_filters[4] != nullptr &&
              SendMessageW(state.app->search_filters[4], CB_GETCURSEL, 0, 0) == 3) ||
             (state.app->search_filters[0] != nullptr &&
              SendMessageW(state.app->search_filters[0], CB_GETCURSEL, 0, 0) == 7))) {
            return ButtonTone::warning;
        }
        return ButtonTone::utility;
    case id_quick_basket_filter:
        if (state.app != nullptr &&
            ((state.app->search_filters[4] != nullptr &&
              SendMessageW(state.app->search_filters[4], CB_GETCURSEL, 0, 0) == 4) ||
             (state.app->search_filters[0] != nullptr &&
              SendMessageW(state.app->search_filters[0], CB_GETCURSEL, 0, 0) == 8))) {
            return ButtonTone::warning;
        }
        return ButtonTone::utility;
    case id_remove_item:
    case id_batch_remove:
    case id_loadout_delete:
    case id_emergency_stop:
        return ButtonTone::danger;
    case id_unload:
    case id_room_clear:
    case id_room_previous:
    case id_room_open_doors:
    case id_room_reroll:
    case id_room_reset:
    case id_room_teleport:
    case id_room_spawn_enemy:
    case id_room_spawn_pickup:
    case id_checkpoint_restore:
    case id_pocket_spawn:
        return ButtonTone::warning;
    case id_refresh:
    case id_detail_clear:
    case id_filter_reset:
    case id_source_copy:
    case id_history_undo:
    case id_game_event_clear:
    case id_speed_restore:
    case id_loadout_refresh:
    case id_loadout_diff:
    case id_loadout_apply_resources:
    case id_loadout_apply_health:
    case id_loadout_apply_charge:
    case id_loadout_apply_trinkets:
    case id_loadout_apply_cards:
    case id_loadout_apply_pills:
    case id_log_export:
    case id_diag_export:
    case id_enemy_open_wiki:
    case id_pocket_status:
    case id_portrait_toggle:
    case id_pin_toggle:
    case id_hotkey_toggle:
    case id_hotkey_settings:
    case id_checkpoint_auto:
    case id_room_entities:
        return ButtonTone::utility;
    default:
        return ButtonTone::neutral;
    }
}

const wchar_t* ButtonSubtitleForControl(UINT control_id) {
    switch (control_id) {
    case id_add_item: return L"加入当前玩家";
    case id_remove_item: return L"从玩家移除";
    case id_spawn_item: return L"角色前生成底座";
    case id_room_clear: return L"消灭活跃敌人";
    case id_room_previous: return L"退回上一房间";
    case id_room_open_doors: return L"解除房门锁定";
    case id_room_reroll: return L"重掷本层内容";
    case id_room_reset: return L"重载当前房间";
    case id_room_teleport: return L"前往指定房间编号";
    case id_room_spawn_enemy: return L"按实体三元 ID 生成";
    case id_room_spawn_pickup: return L"生成硬币、钥匙等掉落";
    case id_room_entities: return L"只读查看三元编号与中文资料";
    case id_loadout_save: return L"保存全部已回读状态";
    case id_loadout_refresh: return L"重新读取本地快照列表";
    case id_loadout_delete: return L"删除当前选中的快照";
    case id_loadout_diff: return L"只读比较当前局与快照";
    case id_loadout_apply: return L"按差异增删收藏品";
    case id_loadout_apply_values: return L"资源、心与槽位统一事务";
    case id_loadout_apply_resources: return L"硬币、炸弹与钥匙";
    case id_loadout_apply_health: return L"红心、魂心与黑心";
    case id_loadout_apply_charge: return L"主动道具充能状态";
    case id_loadout_apply_trinkets: return L"饰品槽位与金饰品";
    case id_loadout_apply_cards: return L"卡牌与符文槽位";
    case id_loadout_apply_pills: return L"胶囊槽位与颜色";
    case id_checkpoint_create: return L"当前连接内存";
    case id_checkpoint_restore: return L"道具、数值和槽位";
    case id_checkpoint_auto: return L"批量修改前保存";
    case id_portrait_toggle: return L"快捷面板与完整界面之间切换";
    case id_pin_toggle: return L"让控制器保持在游戏上方";
    case id_hotkey_toggle: return L"启用已配置的全局快捷键";
    case id_hotkey_settings: return L"录制并保存自定义按键";
    case id_diag_export: return L"导出脱敏环境与能力日志";
    case id_game_event_clear: return L"不影响游戏内状态";
    case id_log_export: return L"导出本局事件、修改与运行日志";
    case id_enemy_generate: return L"在当前房间生成所选实体";
    case id_pocket_assign: return L"替换当前选定口袋槽";
    case id_pocket_spawn: return L"在角色附近准备生成";
    default: return L"";
    }
}

ButtonIcon ButtonIconForControl(UINT control_id) {
    switch (control_id) {
    case id_nav_overview: return ButtonIcon::home;
    case id_nav_library: return ButtonIcon::pedestal;
    case id_nav_recommendations: return ButtonIcon::analysis;
    case id_nav_modifier: return ButtonIcon::controls;
    case id_nav_teleport: return ButtonIcon::portal;
    case id_nav_trinkets: return ButtonIcon::trinket;
    case id_nav_loadouts: return ButtonIcon::loadout;
    case id_nav_history: return ButtonIcon::clock;
    case id_nav_data: return ButtonIcon::data;
    case id_nav_settings: return ButtonIcon::gear;
    case id_nav_enemies: return ButtonIcon::enemy;
    case id_nav_pocket: return ButtonIcon::cards;
    case id_global_search: return ButtonIcon::search;
    case id_refresh:
    case id_room_reroll:
    case id_room_reset:
    case id_loadout_refresh: return ButtonIcon::refresh;
    case id_inject: return ButtonIcon::link;
    case id_unload:
    case id_god_toggle: return ButtonIcon::shield;
    case id_emergency_stop: return ButtonIcon::stop;
    case id_add_item:
    case id_batch_add: return ButtonIcon::add;
    case id_remove_item:
    case id_batch_remove: return ButtonIcon::remove;
    case id_loadout_delete:
    case id_detail_clear:
    case id_filter_reset:
    case id_game_event_clear:
    case id_room_clear: return ButtonIcon::close;
    case id_spawn_item:
    case id_room_spawn_enemy:
    case id_room_spawn_pickup:
    case id_enemy_generate: return ButtonIcon::target;
    case id_pocket_assign: return ButtonIcon::check;
    case id_pocket_spawn: return ButtonIcon::target;
    case id_resource_apply:
    case id_health_apply:
    case id_life_apply:
    case id_charge_apply:
    case id_trinket_apply:
    case id_card_apply:
    case id_pill_apply:
    case id_speed_apply:
    case id_loadout_apply:
    case id_loadout_apply_resources:
    case id_loadout_apply_health:
    case id_loadout_apply_charge:
    case id_loadout_apply_trinkets:
    case id_loadout_apply_cards:
    case id_loadout_apply_pills:
    case id_loadout_apply_values: return ButtonIcon::check;
    case id_source_copy:
    case id_room_open_doors:
    case id_room_teleport:
    case id_enemy_open_wiki: return ButtonIcon::external;
    case id_loadout_save: return ButtonIcon::save;
    case id_checkpoint_create: return ButtonIcon::save;
    case id_loadout_diff: return ButtonIcon::preview;
    case id_room_previous:
    case id_speed_restore:
    case id_history_undo: return ButtonIcon::back;
    case id_checkpoint_restore: return ButtonIcon::back;
    case id_log_export:
    case id_diag_export: return ButtonIcon::document;
    case id_portrait_toggle:
    case id_pin_toggle:
    case id_hotkey_toggle:
    case id_hotkey_settings: return ButtonIcon::settings;
    case id_checkpoint_auto: return ButtonIcon::shield;
    case id_room_entities: return ButtonIcon::preview;
    default: return ButtonIcon::none;
    }
}

Gdiplus::Image* ButtonImageForControl(UINT control_id, const ButtonDrawingState& state) {
    const int selected_item = state.selected_item_id > 0 ? state.selected_item_id : 1;
    switch (control_id) {
    case id_add_item:
    case id_remove_item:
    case id_spawn_item:
        return state.item_icon(selected_item);
    case id_room_clear:
    case id_room_spawn_enemy:
    case id_enemy_generate:
        if (state.selected_enemy_index < (*state.enemy_database).size())
            return state.enemy_icon((*state.enemy_database)[state.selected_enemy_index]);
        if (!(*state.enemy_database).empty()) return state.enemy_icon((*state.enemy_database).front());
        return nullptr;
    case id_room_open_doors:
    case id_room_previous:
    case id_room_teleport:
        return state.ui_icon(L"door");
    case id_room_reroll:
    case id_room_reset:
        return state.ui_icon(L"dice_room");
    case id_room_spawn_pickup:
    case id_resource_apply:
    case id_loadout_apply_resources:
        return state.ui_icon(L"coin");
    case id_health_apply:
    case id_life_apply:
    case id_god_toggle:
    case id_loadout_apply_health:
        return state.ui_icon(L"heart");
    case id_charge_apply:
    case id_loadout_apply_charge:
        return state.ui_icon(L"battery");
    case id_card_apply:
    case id_loadout_apply_cards:
        return state.ui_icon(L"card");
    case id_pill_apply:
    case id_loadout_apply_pills:
        return state.ui_icon(L"pill");
    case id_pocket_assign:
        return state.ui_icon(L"card");
    case id_pocket_spawn:
        return state.ui_icon(L"pill");
    case id_loadout_save:
    case id_loadout_refresh:
    case id_loadout_delete:
    case id_loadout_diff:
    case id_loadout_apply:
    case id_loadout_apply_values:
    case id_loadout_apply_trinkets:
    case id_checkpoint_create:
    case id_checkpoint_restore:
    case id_checkpoint_auto:
        return state.item_icon(534);
    default:
        return nullptr;
    }
}

void DrawButtonIcon(HDC context, ButtonIcon icon, const RECT& area, COLORREF color, const ButtonDrawingState& state) {
    if (icon == ButtonIcon::none) return;
    const int width = area.right - area.left;
    const int height = area.bottom - area.top;
    const int cx = (area.left + area.right) / 2;
    const int cy = (area.top + area.bottom) / 2;
    const int unit = std::max(2, std::min(width, height) / 5);
    const int pen_width = std::max(1, MulDiv(1, static_cast<int>(state.dpi), 96));
    HPEN custom_pen = pen_width > 1 ? CreatePen(PS_SOLID, pen_width, color) : nullptr;
    if (custom_pen == nullptr) SetDCPenColor(context, color);
    HGDIOBJ old_pen = SelectObject(context, custom_pen != nullptr ? custom_pen : GetStockObject(DC_PEN));
    HGDIOBJ old_brush = SelectObject(context, GetStockObject(NULL_BRUSH));
    const auto line = [&](int x1, int y1, int x2, int y2) {
        MoveToEx(context, x1, y1, nullptr);
        LineTo(context, x2, y2);
    };
    switch (icon) {
    case ButtonIcon::home:
        line(cx - unit * 2, cy, cx, cy - unit * 2);
        line(cx, cy - unit * 2, cx + unit * 2, cy);
        Rectangle(context, cx - unit * 3 / 2, cy, cx + unit * 3 / 2, cy + unit * 2);
        break;
    case ButtonIcon::library:
        for (int offset : {-unit * 2, 0, unit * 2})
            Rectangle(context, cx + offset - unit / 2, cy - unit * 2, cx + offset + unit / 2, cy + unit * 2);
        break;
    case ButtonIcon::pedestal: {
        // 道具底座 + 悬浮星徽
        POINT star[]{{cx, cy - unit * 3}, {cx + unit * 3 / 2, cy - unit},
                     {cx, cy + unit / 2}, {cx - unit * 3 / 2, cy - unit}};
        Polygon(context, star, static_cast<int>(std::size(star)));
        Rectangle(context, cx - unit * 2, cy + unit, cx + unit * 2, cy + unit * 2 + 1);
        line(cx - unit * 3, cy + unit * 2 + 1, cx + unit * 3, cy + unit * 2 + 1);
        break;
    }
    case ButtonIcon::trinket: {
        // 饰品挂环 + 六棱吊坠
        Ellipse(context, cx - unit, cy - unit * 3, cx + unit, cy - unit);
        POINT gem[]{{cx, cy - unit}, {cx + unit * 2, cy},
                    {cx + unit * 3 / 2, cy + unit * 2}, {cx, cy + unit * 3},
                    {cx - unit * 3 / 2, cy + unit * 2}, {cx - unit * 2, cy}};
        Polygon(context, gem, static_cast<int>(std::size(gem)));
        break;
    }
    case ButtonIcon::cards:
        // 塔罗牌 + 胶囊组合
        Rectangle(context, cx - unit * 2 - 1, cy - unit * 2, cx + unit / 2, cy + unit * 2);
        RoundRect(context, cx, cy - unit, cx + unit * 2 + 1, cy + unit * 2 + 1, unit * 2, unit * 2);
        line(cx, cy + unit / 2, cx + unit * 2, cy + unit / 2);
        break;
    case ButtonIcon::portal: {
        // 传送门菱形漩涡 + 四向坐标刻线
        POINT outer[]{{cx, cy - unit * 2 - 1}, {cx + unit * 2 + 1, cy},
                      {cx, cy + unit * 2 + 1}, {cx - unit * 2 - 1, cy}};
        Polygon(context, outer, static_cast<int>(std::size(outer)));
        Ellipse(context, cx - unit, cy - unit, cx + unit + 1, cy + unit + 1);
        break;
    }
    case ButtonIcon::clock:
        // 历史记录时钟（区别于刷新的开口圆弧）
        Ellipse(context, cx - unit * 2 - 1, cy - unit * 2 - 1, cx + unit * 2 + 1, cy + unit * 2 + 1);
        line(cx, cy - unit * 3 / 2, cx, cy);
        line(cx, cy, cx + unit * 3 / 2, cy + unit);
        break;
    case ButtonIcon::gear:
        // 设置齿轮（外齿圈 + 内轴孔，区别于修改控制的推子滑块）
        Ellipse(context, cx - unit * 2, cy - unit * 2, cx + unit * 2 + 1, cy + unit * 2 + 1);
        Ellipse(context, cx - unit + 1, cy - unit + 1, cx + unit, cy + unit);
        line(cx, cy - unit * 3, cx, cy - unit * 2);
        line(cx, cy + unit * 2, cx, cy + unit * 3);
        line(cx - unit * 3, cy, cx - unit * 2, cy);
        line(cx + unit * 2, cy, cx + unit * 3, cy);
        break;
    case ButtonIcon::search:
        // 全局搜索放大镜
        Ellipse(context, cx - unit * 2, cy - unit * 2, cx + unit, cy + unit);
        line(cx + unit / 2, cy + unit / 2, cx + unit * 2 + 1, cy + unit * 2 + 1);
        break;
    case ButtonIcon::analysis:
        line(cx - unit * 2, cy + unit, cx - unit, cy);
        line(cx - unit, cy, cx, cy + unit);
        line(cx, cy + unit, cx + unit * 2, cy - unit * 2);
        Ellipse(context, cx + unit, cy - unit * 3, cx + unit * 3, cy - unit);
        break;
    case ButtonIcon::controls:
    case ButtonIcon::settings:
        for (int row = -1; row <= 1; ++row) {
            const int y = cy + row * unit * 2;
            line(cx - unit * 2, y, cx + unit * 2, y);
            const int knob = cx + (row == 0 ? -unit : unit);
            Ellipse(context, knob - unit / 2, y - unit / 2, knob + unit / 2 + 1, y + unit / 2 + 1);
        }
        break;
    case ButtonIcon::loadout:
        Rectangle(context, cx - unit * 2, cy - unit, cx + unit * 2, cy + unit * 2);
        line(cx - unit * 2, cy - unit, cx - unit, cy - unit * 2);
        line(cx - unit, cy - unit * 2, cx + unit, cy - unit * 2);
        break;
    case ButtonIcon::history:
    case ButtonIcon::refresh:
        Arc(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit * 2,
            cx + unit * 2, cy, cx, cy - unit * 2);
        line(cx + unit * 2, cy, cx + unit, cy - unit);
        line(cx + unit * 2, cy, cx + unit, cy + unit);
        break;
    case ButtonIcon::data:
        Ellipse(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy - unit / 2);
        line(cx - unit * 2, cy - unit, cx - unit * 2, cy + unit * 2);
        line(cx + unit * 2, cy - unit, cx + unit * 2, cy + unit * 2);
        Arc(context, cx - unit * 2, cy + unit, cx + unit * 2, cy + unit * 3,
            cx - unit * 2, cy + unit * 2, cx + unit * 2, cy + unit * 2);
        break;
    case ButtonIcon::enemy:
        Ellipse(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit);
        Rectangle(context, cx - unit, cy, cx + unit, cy + unit * 2);
        Ellipse(context, cx - unit, cy - unit, cx, cy);
        Ellipse(context, cx + unit / 2, cy - unit, cx + unit * 3 / 2, cy);
        break;
    case ButtonIcon::link:
        Ellipse(context, cx - unit * 3, cy - unit, cx, cy + unit);
        Ellipse(context, cx, cy - unit, cx + unit * 3, cy + unit);
        line(cx - unit, cy, cx + unit, cy);
        break;
    case ButtonIcon::shield: {
        POINT points[]{{cx, cy - unit * 3}, {cx + unit * 2, cy - unit * 2},
                       {cx + unit * 2, cy}, {cx, cy + unit * 3},
                       {cx - unit * 2, cy}, {cx - unit * 2, cy - unit * 2}};
        Polygon(context, points, static_cast<int>(std::size(points)));
        break;
    }
    case ButtonIcon::stop:
        Rectangle(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit * 2);
        break;
    case ButtonIcon::add:
        line(cx - unit * 2, cy, cx + unit * 2, cy);
        line(cx, cy - unit * 2, cx, cy + unit * 2);
        break;
    case ButtonIcon::remove:
        line(cx - unit * 2, cy, cx + unit * 2, cy);
        break;
    case ButtonIcon::close:
        line(cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit * 2);
        line(cx + unit * 2, cy - unit * 2, cx - unit * 2, cy + unit * 2);
        break;
    case ButtonIcon::target:
        Ellipse(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit * 2);
        Ellipse(context, cx - unit / 2, cy - unit / 2, cx + unit / 2 + 1, cy + unit / 2 + 1);
        break;
    case ButtonIcon::check:
        line(cx - unit * 2, cy, cx - unit / 2, cy + unit * 2);
        line(cx - unit / 2, cy + unit * 2, cx + unit * 2, cy - unit * 2);
        break;
    case ButtonIcon::external:
        Rectangle(context, cx - unit * 2, cy - unit, cx + unit, cy + unit * 2);
        line(cx, cy - unit * 2, cx + unit * 2, cy - unit * 2);
        line(cx + unit * 2, cy - unit * 2, cx + unit * 2, cy);
        line(cx + unit * 2, cy - unit * 2, cx - unit / 2, cy + unit / 2);
        break;
    case ButtonIcon::save:
        Rectangle(context, cx - unit * 2, cy - unit * 2, cx + unit * 2, cy + unit * 2);
        Rectangle(context, cx - unit, cy - unit * 2, cx + unit, cy - unit / 2);
        Rectangle(context, cx - unit, cy + unit / 2, cx + unit, cy + unit * 2);
        break;
    case ButtonIcon::preview:
        Ellipse(context, cx - unit * 3, cy - unit * 2, cx + unit * 3, cy + unit * 2);
        Ellipse(context, cx - unit / 2, cy - unit / 2, cx + unit / 2 + 1, cy + unit / 2 + 1);
        break;
    case ButtonIcon::back:
        line(cx + unit * 2, cy - unit * 2, cx, cy);
        line(cx, cy, cx + unit * 2, cy + unit * 2);
        line(cx, cy, cx + unit * 3, cy);
        break;
    case ButtonIcon::document:
        Rectangle(context, cx - unit * 2, cy - unit * 3, cx + unit * 2, cy + unit * 3);
        line(cx - unit, cy - unit, cx + unit, cy - unit);
        line(cx - unit, cy + unit, cx + unit, cy + unit);
        break;
    default:
        break;
    }
    SelectObject(context, old_brush);
    SelectObject(context, old_pen);
    if (custom_pen != nullptr) DeleteObject(custom_pen);
}

void DrawThemedButton(const DRAWITEMSTRUCT& item, const ButtonDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    if (IsGroupControl(item.CtlID)) {
        state.draw_group_box(item);
        return;
    }
    wchar_t label[128]{};
    GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
    PageId nav_page{};
    const bool navigation = NavPageForControl(item.CtlID, nav_page);
    DetailTab detail_page{};
    const bool detail_tab = DetailTabForControl(item.CtlID, detail_page);
    EnemyDetailTab enemy_detail_page{};
    const bool enemy_detail_tab = EnemyDetailTabForControl(item.CtlID, enemy_detail_page);
    const bool modifier_tab = item.CtlID >= id_modifier_tab_life && item.CtlID <= id_modifier_tab_room;
    const bool quick_tab = item.CtlID >= id_quick_tab_common && item.CtlID <= id_quick_tab_room;
    const bool pocket_tab = item.CtlID >= id_pocket_tab_card && item.CtlID <= id_pocket_tab_pill;
    const bool selected_tab = (detail_tab && detail_page == state.detail_tab) ||
                              (enemy_detail_tab && enemy_detail_page == state.enemy_detail_tab) ||
                              (modifier_tab && static_cast<int>(item.CtlID) - id_modifier_tab_life == state.modifier_category) ||
                              (quick_tab && static_cast<int>(item.CtlID) - id_quick_tab_common == state.app->quick_tab) ||
                              (pocket_tab && static_cast<int>(item.CtlID) - id_pocket_tab_card ==
                                  static_cast<int>(state.pocket_kind));
    const ButtonTone tone = ButtonToneForControl(item.CtlID, state);
    const wchar_t* subtitle = ButtonSubtitleForControl(item.CtlID);
    const bool large_action = !navigation && !detail_tab && !enemy_detail_tab && !modifier_tab && !quick_tab && !pocket_tab &&
        subtitle[0] != L'\0' && item.rcItem.bottom - item.rcItem.top >= scale(46);
    controls::ButtonRole role = controls::ButtonRole::neutral;
    if (!navigation && !detail_tab && !enemy_detail_tab && !modifier_tab && !quick_tab && !pocket_tab) {
        switch (tone) {
        case ButtonTone::primary: role = controls::ButtonRole::primary; break;
        case ButtonTone::danger:
            // Emergency disconnection remains conspicuous; ordinary removal
            // is outlined so it does not visually compete with adding/saving.
            role = item.CtlID == id_emergency_stop ? controls::ButtonRole::primary : controls::ButtonRole::danger;
            break;
        case ButtonTone::warning: role = controls::ButtonRole::warning; break;
        case ButtonTone::utility: role = controls::ButtonRole::utility; break;
        default: break;
        }
    } else role = controls::ButtonRole::utility;
    const auto interaction = controls::ReadButtonState(item,
        selected_tab || (navigation && nav_page == state.app->active_page));
    const bool flat_navigation = navigation || detail_tab || enemy_detail_tab ||
        modifier_tab || quick_tab || pocket_tab;
    const COLORREF backdrop = quick_tab ? controls::background : controls::surface;
    const auto palette = flat_navigation ? controls::ResolveNavigationPalette(interaction, backdrop)
                                        : controls::ResolveButtonPalette(role, interaction);
    const bool disabled = interaction.disabled;
    const COLORREF text_color = palette.text;
    const COLORREF icon_color = flat_navigation ? palette.text :
        role == controls::ButtonRole::utility && !disabled ? kColorMuted : palette.text;
    RECT button_rect = item.rcItem;
    InflateRect(&button_rect, -scale(1), -scale(1));
    if (flat_navigation)
        controls::DrawNavigationSurface(item.hDC, item.rcItem, interaction, state.dpi,
            navigation ? controls::ButtonSurface::navigation : controls::ButtonSurface::tab, backdrop);
    else controls::DrawButtonSurface(item.hDC, button_rect, palette, state.dpi);
    ButtonIcon icon = (detail_tab || enemy_detail_tab || modifier_tab || quick_tab || pocket_tab) ? ButtonIcon::none : ButtonIconForControl(item.CtlID);
    if (button_rect.right - button_rect.left < scale(108)) {
        icon = ButtonIcon::none;
    }
    RECT text_rect = button_rect;
    if (icon != ButtonIcon::none) {
        const int icon_size = std::clamp(
            static_cast<int>(button_rect.bottom - button_rect.top) - scale(8),
            scale(16), scale(large_action ? 32 : 22));
        RECT icon_box{button_rect.left + scale(navigation ? 10 : 7),
                      (button_rect.top + button_rect.bottom - icon_size) / 2,
                      button_rect.left + scale(navigation ? 10 : 7) + icon_size,
                      (button_rect.top + button_rect.bottom + icon_size) / 2};
        RECT glyph_box = icon_box;
        InflateRect(&glyph_box, -scale(1), -scale(1));
        Gdiplus::Image* button_image = large_action ? ButtonImageForControl(item.CtlID, state) : nullptr;
        if (button_image != nullptr && button_image->GetLastStatus() == Gdiplus::Ok &&
            button_image->GetWidth() > 0 && button_image->GetHeight() > 0) {
            DrawImageAlphaFit(item.hDC, button_image, glyph_box, true);
        } else {
            DrawButtonIcon(item.hDC, icon, glyph_box, icon_color, state);
        }
        text_rect.left = icon_box.right + scale(7);
        text_rect.right -= scale(7);
    }
    SetBkMode(item.hDC, TRANSPARENT);
    if (large_action) {
        const HGDIOBJ old_font = SelectObject(item.hDC,
            state.heading_font != nullptr ? state.heading_font : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item.hDC, text_color);
        RECT title_rect{text_rect.left, button_rect.top + scale(5), text_rect.right,
                        button_rect.top + scale(27)};
        DrawTextW(item.hDC, label, -1, &title_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, state.small_font != nullptr ? state.small_font : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item.hDC, disabled ? text_color : state.adjust_color(text_color, -28));
        RECT subtitle_rect{text_rect.left, button_rect.top + scale(27), text_rect.right,
                           button_rect.bottom - scale(3)};
        DrawTextW(item.hDC, subtitle, -1, &subtitle_rect,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
    } else {
        const HGDIOBJ old_font = SelectObject(item.hDC,
            (navigation || detail_tab || enemy_detail_tab || modifier_tab || pocket_tab) && state.heading_font != nullptr ? state.heading_font :
            (state.body_font != nullptr ? state.body_font : GetStockObject(DEFAULT_GUI_FONT)));
        SetTextColor(item.hDC, text_color);
        DrawTextW(item.hDC, label, -1, &text_rect,
                  (icon != ButtonIcon::none || navigation ? DT_LEFT : DT_CENTER) |
                      DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
    }
    // Focus is the single outer edge; no second nested focus box or moving
    // silhouette on press. The native button still owns its input behavior.
}
}
