#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "game_event_tracker.h"
#include "protocol.h"
#include "ui_context.h"

namespace isaac_lens::controller::ui_commands {

struct MutationActions {
    std::function<void(ModifierRow)> modifier_pin;
    std::function<void(ModifierRow, int)> modifier_action;
    std::function<void(isaac_lens::CommandType)> collectible_command;
    std::function<void(isaac_lens::CommandType, int)> context_collectible_command;
    std::function<void()> spawn_collectible;
    std::function<void()> apply_speed;
    std::function<void()> restore_speed;
    std::function<void()> toggle_god_mode;
    std::function<void()> batch_add;
    std::function<void()> batch_remove;
    std::function<void()> apply_resources;
    std::function<void()> apply_health;
    std::function<void()> apply_life;
    std::function<void()> apply_charge;
    std::function<void()> apply_trinket;
    std::function<void()> apply_card;
    std::function<void()> apply_pill;
    std::function<void(bool)> pocket_assign;
    std::function<void()> apply_modifier_category;
    std::function<void(std::size_t, int)> quick_resource_change;
    std::function<void()> quick_resource_targets;
};

struct RoomActions {
    std::function<void()> clear_room;
    std::function<void()> previous_room;
    std::function<void()> open_doors;
    std::function<void()> reroll_room;
    std::function<void()> reset_room;
    std::function<void()> teleport_room;
    std::function<void()> spawn_enemy;
    std::function<void()> spawn_selected_enemy;
    std::function<void()> spawn_selected_enemy_friendly;
    std::function<void()> spawn_random_enemy;
    std::function<void()> spawn_basic_pickup;
    std::function<void()> inspect_entities;
};

struct LoadoutActions {
    std::function<void()> save;
    std::function<void()> refresh;
    std::function<void()> remove;
    std::function<void()> preview_diff;
    std::function<void()> apply_items;
    std::function<void()> apply_resources;
    std::function<void()> apply_health;
    std::function<void()> apply_charge;
    std::function<void()> apply_trinkets;
    std::function<void()> apply_cards;
    std::function<void()> apply_pills;
    std::function<void()> apply_values;
    std::function<void()> create_checkpoint;
    std::function<void()> restore_checkpoint;
    std::function<void()> toggle_auto_checkpoint;
    std::function<void()> load_selected;
};

struct PresentationActions {
    std::function<void(int)> select_quick_tab;
    std::function<void()> show_quick_portrait;
    std::function<void()> open_enemy_wiki;
    std::function<void(std::size_t)> show_enemy_details;
    std::function<void()> show_context_details;
    std::function<void(PageId)> activate_page;
    std::function<void(DetailTab)> show_item_detail_tab;
    std::function<void()> detail_search_changed;
    std::function<void()> clear_detail_search;
    std::function<void()> copy_source;
    std::function<void()> toggle_library_filters;
    std::function<void()> toggle_detail_compact;
    std::function<void()> detail_header_give;
    std::function<void()> detail_header_basket;
    std::function<void()> detail_header_fav;
    std::function<void()> toggle_quick_fav_filter;
    std::function<void()> toggle_quick_basket_filter;
    std::function<void()> refresh_search;
    std::function<void()> refresh_enemy;
    std::function<void()> refresh_pocket;
    std::function<void()> refresh_game_events;
    std::function<void()> pickup_category_changed;
    std::function<void()> pickup_search_changed;
    std::function<void()> pickup_entry_changed;
    std::function<void()> pickup_method_changed;
    std::function<void()> pickup_count_changed;
    std::function<void()> pickup_manual_text_changed;
    std::function<void(HWND)> show_selected_item_details;
    std::function<void(std::size_t, bool)> show_selected_enemy;
    std::function<void(std::size_t, bool)> show_selected_pocket;
    std::function<void(std::uint32_t, bool)> show_game_event;
};

struct SystemActions {
    std::function<void()> refresh_target;
    std::function<void()> start_injection;
    std::function<void()> request_unload;
    std::function<void()> emergency_stop;
    std::function<void()> undo_last;
    std::function<void()> clear_game_events;
    std::function<void()> export_log;
    std::function<void()> export_diagnostics;
    std::function<void()> toggle_portrait;
    std::function<void()> toggle_always_on_top;
    std::function<void()> toggle_hotkeys;
    std::function<void()> open_hotkey_settings;
    std::function<bool(std::uint32_t, std::wstring&)> select_player;
    std::function<void(const std::wstring&)> post_log;
};

struct Context {
    AppState* app = nullptr;
    int* enemy_filter_selection = nullptr;
    int* enemy_combat_filter_selection = nullptr;
    int* enemy_family_filter_selection = nullptr;
    int* enemy_area_filter_selection = nullptr;
    int* pocket_filter_selection = nullptr;
    int* modifier_category = nullptr;
    const int* context_item_id = nullptr;
    EnemyDetailTab* enemy_detail_tab = nullptr;
    std::size_t* selected_enemy_index = nullptr;
    std::size_t* selected_pocket_index = nullptr;
    game_events::Filter* game_event_filter = nullptr;
    std::uint32_t* selected_game_event_id = nullptr;
    std::size_t enemy_database_size = 0;
    std::size_t pocket_database_size = 0;
    std::uint32_t player_count = 0;
    std::uint32_t confirmed_player_index = 0;

    MutationActions mutation;
    RoomActions room;
    LoadoutActions loadout;
    PresentationActions presentation;
    SystemActions system;
};

// Handles one WM_COMMAND payload. The return value is true for every command
// message, including an unknown control ID, matching WindowProc's historical
// “consume and return 0” behavior.
[[nodiscard]] bool Handle(WPARAM w_param, LPARAM l_param, Context& context);

} // namespace isaac_lens::controller::ui_commands
