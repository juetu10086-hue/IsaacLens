#include "ui_drawing_coordinator.h"

#include <algorithm>

#include "enemy_operations.h"
#include "pocket_operations.h"
#include "ui_basic_drawing.h"
#include "ui_button_drawing.h"
#include "ui_control_routing.h"
#include "ui_dashboard_drawing.h"
#include "ui_enemy_detail.h"
#include "ui_encyclopedia_lists.h"
#include "ui_group_box.h"
#include "ui_item_drawing.h"
#include "ui_page_drawing.h"
#include "ui_page_metadata.h"

namespace isaac_lens::controller::ui_drawing {
namespace {

std::wstring ItemTypeLabel(const ItemMetadata* metadata) {
    if (metadata == nullptr) return L"未标注";
    if (metadata->type == L"passive") return L"被动";
    if (metadata->type == L"active") return L"主动";
    if (metadata->type == L"familiar") return L"跟班";
    return L"其他";
}

ui::StatusDrawingState MakeStatusState(Context& context) {
    ControllerContext& controller = *context.controller;
    GameStateStore& game = controller.game_state;
    ui::StatusDrawingState state;
    state.app = &controller.app;
    state.connection_status = controller.app.agent_status;
    state.dpi = context.dpi;
    state.small_font = context.small_font;
    state.heading_font = context.heading_font;
    state.inventory_active = game.active;
    state.selected_player_index = controller.selected_player_index;
    state.context_flags = game.context_flags;
    state.stage = game.stage;
    state.room_index = game.room_index;
    state.previous_room_index = game.previous_room_index;
    state.alive_enemies = game.alive_enemies;
    state.room_type = game.room_type;
    state.difficulty = game.difficulty;
    state.god_mode_player = controller.god_mode_player.load();
    state.god_mode_active = controller.god_mode_active.load();
    state.players = &game.player_states;
    state.enemy_database = &controller.encyclopedia.Enemies();
    state.is_status_control = ui::IsStatusControl;
    state.draw_dashboard = [&context](const DRAWITEMSTRUCT& item) {
        DrawGameStateDashboard(item, context);
    };
    state.modifier_row_icon = context.modifier_row_icon;
    state.draw_modifier_row_sprite = context.draw_modifier_row_sprite;
    state.modifier_row_info = context.modifier_row_info;
    state.ui_icon = context.ui_icon;
    state.adjust_color = ui::AdjustColor;
    state.modifier_row_count = kModifierRowCount;
    return state;
}

ui::PageDrawingState MakePageState(Context& context) {
    ControllerContext& controller = *context.controller;
    GameStateStore& game = controller.game_state;
    const auto& enemies = controller.encyclopedia.Enemies();
    ui::PageDrawingState state;
    state.app = &controller.app;
    state.dpi = context.dpi;
    state.body_font = context.body_font;
    state.heading_font = context.heading_font;
    state.small_font = context.small_font;
    state.title_font = context.title_font;
    state.active_page = controller.app.active_page;
    state.selected_player_index = game.selected_player;
    state.inventory_active = game.active;
    state.modifier_category = context.modifier_category;
    state.pocket_kind = controller.encyclopedia.SelectedPocketKind();
    if (controller.app.pocket_type != nullptr) {
        const LRESULT selected = SendMessageW(controller.app.pocket_type, CB_GETCURSEL, 0, 0);
        if (selected >= 0 && selected <= 3)
            state.pocket_kind = static_cast<PocketKind>(selected);
    }
    state.selected_enemy_index = controller.encyclopedia.SelectedEnemyIndex();
    state.enemy_database = &enemies;
    state.players = &game.player_states;
    state.page_subtitle = ui::PageSubtitle;
    state.page_illustration = [&context, &controller, &game, &enemies](PageId page) {
        switch (page) {
        case PageId::overview: {
            const std::uint32_t index = game.selected_player < isaac_lens::kMaxPlayers
                ? game.selected_player : 0;
            const auto& player = game.player_states[index];
            const int player_type = game.active &&
                (player.flags & isaac_lens::player_state_type) != 0
                ? player.player_type : 0;
            return context.player_portrait ? context.player_portrait(player_type) : nullptr;
        }
        case PageId::library: return context.item_icon ? context.item_icon(1) : nullptr;
        case PageId::trinkets: return context.ui_icon ? context.ui_icon(L"card") : nullptr;
        case PageId::recommendations: return context.item_icon ? context.item_icon(182) : nullptr;
        case PageId::modifier: return context.item_icon ? context.item_icon(105) : nullptr;
        case PageId::loadouts: return context.item_icon ? context.item_icon(534) : nullptr;
        case PageId::history: return context.item_icon ? context.item_icon(287) : nullptr;
        case PageId::data: return context.item_icon ? context.item_icon(21) : nullptr;
        case PageId::settings: return context.item_icon ? context.item_icon(63) : nullptr;
        case PageId::enemies: {
            const std::size_t selected = controller.encyclopedia.SelectedEnemyIndex();
            if (context.enemy_icon && selected < enemies.size())
                return context.enemy_icon(enemies[selected]);
            if (context.enemy_icon && !enemies.empty())
                return context.enemy_icon(enemies.front());
            return static_cast<Gdiplus::Image*>(nullptr);
        }
        case PageId::pocket:
            return context.ui_icon ? context.ui_icon(
                controller.encyclopedia.SelectedPocketKind() == PocketKind::pill
                    ? L"pill" : L"card") : nullptr;
        default: return static_cast<Gdiplus::Image*>(nullptr);
        }
    };
    state.item_icon = context.item_icon;
    state.enemy_icon = context.enemy_icon;
    state.player_portrait = context.player_portrait;
    state.ui_icon = context.ui_icon;
    state.adjust_color = ui::AdjustColor;
    return state;
}

ui::ButtonDrawingState MakeButtonState(Context& context) {
    ControllerContext& controller = *context.controller;
    ui::ButtonDrawingState state;
    state.app = &controller.app;
    state.dpi = context.dpi;
    state.body_font = context.body_font;
    state.heading_font = context.heading_font;
    state.small_font = context.small_font;
    state.detail_tab = controller.detail_tab;
    state.enemy_detail_tab = controller.enemy_detail_tab;
    state.modifier_category = context.modifier_category;
    state.pocket_kind = controller.encyclopedia.SelectedPocketKind();
    if (controller.app.pocket_type != nullptr) {
        const LRESULT selected = SendMessageW(controller.app.pocket_type, CB_GETCURSEL, 0, 0);
        if (selected >= 0 && selected <= 3)
            state.pocket_kind = static_cast<PocketKind>(selected);
    }
    state.selected_item_id = controller.selected_item_id;
    state.selected_enemy_index = controller.encyclopedia.SelectedEnemyIndex();
    state.selected_player_index = controller.selected_player_index;
    state.enemy_database = &controller.encyclopedia.Enemies();
    state.modifier_row_pin_for_control = context.modifier_row_pin_for_control;
    state.modifier_row_pinned = [&context, &controller](ModifierRow row) {
        return context.modifier_row_pinned &&
            context.modifier_row_pinned(row, controller.selected_player_index);
    };
    state.item_icon = context.item_icon;
    state.enemy_icon = context.enemy_icon;
    state.ui_icon = context.ui_icon;
    state.draw_group_box = [&context](const DRAWITEMSTRUCT& item) {
        DrawGroupBox(item, context);
    };
    state.adjust_color = ui::AdjustColor;
    return state;
}

ui::ItemDrawingState MakeItemState(Context& context) {
    ControllerContext& controller = *context.controller;
    ItemLibraryController& library = controller.item_library;
    ui::ItemDrawingState state;
    state.app = &controller.app;
    state.dpi = context.dpi;
    state.heading_font = context.heading_font;
    state.body_font = context.body_font;
    state.small_font = context.small_font;
    state.surface_color = context.surface_color;
    state.border_color = context.border_color;
    state.field_color = context.field_color;
    state.text_color = context.text_color;
    state.muted_color = context.muted_color;
    state.selected_item_id = controller.selected_item_id;
    state.search_result_ids = &library.SearchResultIds();
    state.search_display_by_id = &library.SearchDisplayById();
    state.wiki_items = &library.WikiItems();
    state.item_icon = context.item_icon;
    state.trinket_icon = context.trinket_icon;
    state.trinket_name = [&controller](int id) {
        const auto* entry = controller.trinket_catalog.Find(id);
        return entry ? entry->name : L"饰品 T" + std::to_wstring(id);
    };
    state.item_quality = [&library](int item_id) { return library.Quality(item_id); };
    state.item_display_name = [&library](int item_id) {
        return library.SortName(item_id);
    };
    state.find_metadata = [&library](int item_id) {
        return library.FindMetadata(item_id);
    };
    state.item_type_label = ItemTypeLabel;
    state.item_pool_label = [&library](int item_id) {
        return library.PoolLabel(item_id);
    };
    state.active_family = library.ActiveGameFamily();
    state.can_give_item = context.can_give_item;
    state.owned_count = [&controller](int item_id) -> int {
        if (!controller.game_state.active || item_id <= 0) return 0;
        for (const auto& stack : controller.game_state.collectibles) {
            if (stack.item_id == item_id) return stack.count;
        }
        return 0;
    };
    state.in_batch_basket = [&controller](int item_id) -> bool {
        const auto& basket = controller.app.batch_basket_items;
        return std::find(basket.begin(), basket.end(), item_id) != basket.end();
    };
    state.is_favorite = context.is_item_favorite;
    state.item_charge_badge = [&library](int item_id) -> std::wstring {
        const auto* meta = library.FindMetadata(item_id);
        if (!meta || meta->type != L"active") return {};
        if (const auto* rich = library.RichData(item_id)) {
            const std::wstring& raw = !rich->charge_repp.empty() &&
                library.ActiveGameFamily() == game_build::Family::repentance_plus
                ? rich->charge_repp
                : (!rich->charge.empty() ? rich->charge : rich->api_charge);
            if (!raw.empty() && raw.size() <= 8) {
                bool digits_only = true;
                for (wchar_t ch : raw) {
                    if (ch < L'0' || ch > L'9') { digits_only = false; break; }
                }
                if (digits_only) return L"⚡" + raw;
                if (raw.find(L's') != std::wstring::npos || raw.find(L"秒") != std::wstring::npos) {
                    return L"⚡" + raw;
                }
            }
        }
        return L"主动";
    };
    return state;
}

} // namespace

void DrawGroupBox(const DRAWITEMSTRUCT& item, Context& context) {
    ControllerContext& controller = *context.controller;
    const ui::GroupBoxState state{
        context.dpi, context.heading_font, controller.selected_item_id,
        controller.encyclopedia.SelectedEnemyIndex(),
        &controller.encyclopedia.Enemies(), context.item_icon, context.enemy_icon,
        context.player_portrait, context.ui_icon};
    ui::DrawGroupBox(item, state);
}

void DrawGameStateDashboard(const DRAWITEMSTRUCT& item, Context& context) {
    ControllerContext& controller = *context.controller;
    GameStateStore& game = controller.game_state;
    const ui::DashboardDrawingState state{
        context.dpi, context.heading_font, context.small_font, context.title_font,
        game.active, controller.agent.PipeConnected(), game.selected_player,
        game.context_flags, game.stage, game.room_index, game.room_type,
        game.difficulty, game.frame_count, &game.player_states,
        context.player_type_label, context.room_type_label,
        context.difficulty_label, context.run_time_label,
        [&controller](int item_id) {
            return controller.item_library.DisplayName(item_id);
        },
        context.player_portrait, context.item_icon, context.ui_icon,
        ui::AdjustColor};
    ui::DrawGameStateDashboard(item, state);
}

void DrawStatusCard(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawStatusCard(item, MakeStatusState(context));
}

void DrawModifierRowLabel(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawModifierRowLabel(item, MakeStatusState(context));
}

void DrawPageTitle(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawPageTitle(item, MakePageState(context));
}

void DrawPageMessage(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawPageMessage(item, MakePageState(context));
}

void DrawLogItem(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawLogItem(item, ui::BasicDrawingState{context.dpi, context.small_font});
}

void DrawEnemyPlaceholder(HDC target, const RECT& area, bool boss,
                          Context& context) {
    ui::DrawEnemyPlaceholder(
        target, area, boss, ui::BasicDrawingState{context.dpi, context.small_font});
}

void DrawEnemyListItem(const DRAWITEMSTRUCT& item, Context& context) {
    ControllerContext& controller = *context.controller;
    const ui::EncyclopediaListDrawingState state{
        context.dpi, context.heading_font, context.small_font,
        &controller.encyclopedia.Enemies(), &controller.encyclopedia.Pockets(),
        context.enemy_icon, context.ui_icon, context.draw_pocket_sprite,
        [&context](HDC target, const RECT& area, bool boss) {
            DrawEnemyPlaceholder(target, area, boss, context);
        },
        enemies::FormatHp, pockets::KindLabel};
    ui::DrawEnemyListItem(item, state);
}

void DrawPocketListItem(const DRAWITEMSTRUCT& item, Context& context) {
    ControllerContext& controller = *context.controller;
    const ui::EncyclopediaListDrawingState state{
        context.dpi, context.heading_font, context.small_font,
        &controller.encyclopedia.Enemies(), &controller.encyclopedia.Pockets(),
        context.enemy_icon, context.ui_icon, context.draw_pocket_sprite,
        [&context](HDC target, const RECT& area, bool boss) {
            DrawEnemyPlaceholder(target, area, boss, context);
        },
        enemies::FormatHp, pockets::KindLabel};
    ui::DrawPocketListItem(item, state);
}

void DrawEnemyDetail(const DRAWITEMSTRUCT& item, Context& context) {
    ControllerContext& controller = *context.controller;
    const ui::EnemyDetailDrawingState state{
        context.dpi, context.title_font, context.body_font,
        controller.encyclopedia.SelectedEnemyIndex(),
        &controller.encyclopedia.Enemies(), context.enemy_icon,
        [&context](HDC target, const RECT& area, bool boss) {
            DrawEnemyPlaceholder(target, area, boss, context);
        }};
    ui::DrawEnemyDetail(item, state);
}

void DrawThemedButton(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawThemedButton(item, MakeButtonState(context));
}

void DrawItemDetailHeader(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawItemDetailHeader(item, MakeItemState(context));
}

void DrawThemedListItem(const DRAWITEMSTRUCT& item, Context& context) {
    ui::DrawThemedListItem(item, MakeItemState(context));
}

} // namespace isaac_lens::controller::ui_drawing
