#pragma once

#include <Windows.h>

#include <cstddef>

namespace isaac_lens::controller {

enum ControlId : int {
    id_refresh = 1001, id_inject = 1002, id_unload = 1003, id_process = 1004,
    id_build = 1005, id_agent = 1006, id_log = 1007, id_state = 1008,
    id_item_id = 1009, id_add_item = 1010, id_remove_item = 1011, id_search = 1012,
    id_search_results = 1013, id_owned_items = 1014, id_item_details = 1015,
    id_recommendations = 1016, id_search_group = 1017, id_owned_group = 1018,
    id_info_group = 1019, id_rec_group = 1020, id_log_group = 1021, id_nav_group = 1022,
    id_nav_overview = 1023, id_nav_library = 1024, id_nav_recommendations = 1025,
    id_nav_modifier = 1026, id_nav_loadouts = 1027, id_nav_history = 1028,
    id_nav_data = 1029, id_nav_settings = 1030, id_page_title = 1031,
    id_page_message = 1032, id_modify_label = 1033, id_role = 1034, id_data_status = 1035,
    id_item_header = 1036, id_detail_effects = 1037, id_detail_notes = 1038,
    id_detail_synergies = 1039, id_detail_source = 1040, id_detail_search = 1041,
    id_detail_clear = 1042, id_detail_filter_status = 1043, id_filter_quality = 1044,
    id_filter_type = 1045, id_filter_tag = 1046, id_filter_dlc = 1047,
    id_filter_owned = 1048, id_filter_recommended = 1049, id_filter_reset = 1050,
    id_filter_status = 1051, id_search_sort = 1052, id_source_copy = 1053,
    id_portrait_toggle = 1054, id_pin_toggle = 1055, id_hotkey_toggle = 1056,
    id_settings_status = 1057, id_player_selector = 1058, id_history_undo = 1059,
    id_history_list = 1060, id_emergency_stop = 1062,
    id_batch_ids = 1063, id_batch_add = 1064, id_batch_remove = 1065,
    id_batch_label = 1066, id_resource_label = 1067, id_resource_edit = 1068,
    id_resource_apply = 1069, id_health_label = 1070, id_health_edit = 1071,
    id_health_apply = 1072, id_life_label = 1073, id_life_edit = 1074,
    id_life_apply = 1075, id_charge_label = 1076, id_charge_edit = 1077,
    id_charge_apply = 1078, id_trinket_label = 1079, id_trinket_edit = 1080,
    id_trinket_apply = 1081, id_card_label = 1082, id_card_edit = 1083,
    id_card_apply = 1084, id_pill_label = 1085, id_pill_edit = 1086,
    id_pill_apply = 1087, id_modifier_items_group = 1088, id_modifier_values_group = 1089,
    id_room_group = 1097, id_room_status = 1098, id_room_clear = 1099,
    id_room_capability = 1100, id_room_previous = 1101, id_room_open_doors = 1102,
    id_room_reroll = 1103, id_room_reset = 1104, id_room_teleport = 1105,
    id_room_target_edit = 1106, id_room_enemy_edit = 1107, id_room_spawn_enemy = 1108,
    id_speed_label = 1109, id_speed_edit = 1110, id_speed_apply = 1111,
    id_speed_restore = 1112, id_room_pickup_edit = 1113, id_room_spawn_pickup = 1114,
    id_loadout_save = 1115, id_loadout_refresh = 1116, id_loadout_list = 1117,
    id_loadout_status = 1118, id_loadout_name = 1119, id_loadout_note = 1120,
    id_loadout_role = 1121, id_loadout_tags = 1122, id_loadout_delete = 1123,
    id_loadout_diff = 1124, id_loadout_apply = 1125, id_loadout_apply_resources = 1126,
    id_loadout_apply_health = 1127, id_loadout_apply_charge = 1128,
    id_loadout_apply_trinkets = 1129, id_loadout_apply_cards = 1130,
    id_loadout_apply_pills = 1131, id_loadout_apply_values = 1132,
    id_context_add_item = 1091, id_context_remove_item = 1092, id_context_details = 1093,
    id_spawn_item = 1094, id_item_quantity = 1095, id_quantity_label = 1096,
    id_log_export = 1133, id_diag_export = 1134, id_god_toggle = 1135,
    id_god_label = 1136, id_nav_enemies = 1137, id_enemy_group = 1138,
    id_enemy_search = 1139, id_enemy_list = 1140, id_enemy_detail = 1141,
    id_enemy_variant = 1142, id_enemy_quantity = 1143, id_enemy_generate = 1144,
    id_enemy_status = 1145, id_enemy_open_wiki = 1146, id_enemy_tab_summary = 1147,
    id_enemy_tab_behavior = 1148, id_enemy_tab_data = 1149, id_enemy_tab_source = 1150,
    id_enemy_detail_body = 1151, id_nav_pocket = 1152, id_pocket_group = 1153,
    id_pocket_search = 1154, id_pocket_list = 1155, id_pocket_detail = 1156,
    id_pocket_type = 1157, id_pocket_slot = 1158, id_pocket_assign = 1159,
    id_pocket_spawn = 1160, id_pocket_status = 1161, id_pocket_tab_card = 1162,
    id_pocket_tab_rune = 1163, id_pocket_tab_soul = 1164, id_pocket_tab_pill = 1165,
    id_modifier_tab_life = 1166, id_modifier_tab_resource = 1167,
    id_modifier_tab_stats = 1168, id_modifier_tab_equipment = 1169,
    id_modifier_tab_room = 1170, id_quick_coin = 1171, id_quick_bomb = 1172,
    id_quick_key = 1173, id_quick_coin_minus = 1174, id_quick_coin_plus = 1175,
    id_quick_bomb_minus = 1176, id_quick_bomb_plus = 1177, id_quick_key_minus = 1178,
    id_quick_key_plus = 1179, id_quick_coin_label = 1180, id_quick_bomb_label = 1181,
    id_quick_key_label = 1182, id_modifier_row_label_base = 1200,
    id_modifier_row_edit_base = 1240, id_modifier_row_minus_base = 1280,
    id_modifier_row_plus_base = 1320, id_modifier_row_status_base = 1360,
    id_modifier_row_pin_base = 1400, id_filter_pool = 1183,
    id_enemy_combat = 1184, id_enemy_family = 1185, id_enemy_area = 1186,
    id_hotkey_settings = 1187,
    id_pickup_category = 1188, id_pickup_item = 1189,
    id_pickup_method = 1190, id_pickup_count = 1191,
    id_pickup_preview = 1192, id_pickup_status = 1193,
    id_pickup_search = 1194, id_room_preset_combo = 1198, id_room_reference = 1199,
    id_library_filter_toggle = 1195, id_detail_compact_toggle = 1196,
    id_library_splitter = 1197,
    id_game_event_filter = 1500, id_game_event_clear = 1501,
    id_game_event_status = 1502, id_game_event_list = 1503,
    id_checkpoint_create = 1504, id_checkpoint_restore = 1505,
    id_checkpoint_auto = 1506, id_checkpoint_status = 1507,
    id_room_entities = 1508, id_nav_teleport = 1509, id_portrait_nav = 1510,
    id_quick_tab_common = 1511, id_quick_tab_resources = 1512,
    id_quick_tab_stats = 1513, id_quick_tab_room = 1514,
    id_quick_hint = 1515, id_global_search = 1516,
    id_draft_apply = 1517, id_draft_discard = 1518, id_draft_status = 1519,
    id_library_tools = 1520, id_connection_diagnostics = 1521,
    id_detail_back = 1522, id_nav_trinkets = 1523, id_detail_more = 1524,
    id_detail_header_give = 1525, id_detail_header_basket = 1526, id_detail_header_fav = 1527,
    id_quick_fav_filter = 1528, id_quick_basket_filter = 1529,
    id_enemy_spawn_friendly = 1530, id_enemy_spawn_random = 1531,
};

enum class PageId : int {
    overview = 0, library, recommendations, modifier, loadouts, history, data, settings, enemies, pocket, teleport, trinkets,
};

enum class DetailTab : int { effects = 0, notes, synergies, source };
enum class EnemyDetailTab : int { summary = 0, behavior, data, source };

enum class ModifierRow : std::size_t {
    red_max = 0, red_hearts, soul_hearts, black_hearts, bone_hearts, rotten_hearts,
    broken_hearts, eternal_hearts, golden_hearts, coins, bombs, keys, golden_bombs,
    golden_keys, damage, fire_rate, range, shot_speed, move_speed, luck, active_charge,
    extra_lives, god_mode, active_slot_one, active_slot_two, active_slot_three,
    trinket_slot_one, trinket_slot_two, card_slot_one, card_slot_two, pill_slot_one,
    pill_slot_two, count,
};

constexpr std::size_t kModifierRowCount = static_cast<std::size_t>(ModifierRow::count);

} // namespace isaac_lens::controller
