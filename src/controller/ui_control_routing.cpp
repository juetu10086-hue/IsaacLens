#include "ui_control_routing.h"

#include <algorithm>

namespace isaac_lens::controller::ui {

bool NavPageForControl(UINT control_id, PageId& page) {
    switch (control_id) {
    case id_nav_overview: page = PageId::overview; return true;
    case id_nav_library: page = PageId::library; return true;
    case id_nav_recommendations: page = PageId::recommendations; return true;
    case id_nav_modifier: page = PageId::modifier; return true;
    case id_nav_loadouts: page = PageId::loadouts; return true;
    case id_nav_history: page = PageId::history; return true;
    case id_nav_data: page = PageId::data; return true;
    case id_nav_settings: page = PageId::settings; return true;
    case id_nav_enemies: page = PageId::enemies; return true;
    case id_nav_pocket: page = PageId::pocket; return true;
    case id_nav_teleport: page = PageId::teleport; return true;
    case id_nav_trinkets: page = PageId::trinkets; return true;
    default: return false;
    }
}

bool DetailTabForControl(UINT control_id, DetailTab& tab) {
    switch (control_id) {
    case id_detail_effects: tab = DetailTab::effects; return true;
    case id_detail_notes: tab = DetailTab::notes; return true;
    case id_detail_synergies: tab = DetailTab::synergies; return true;
    case id_detail_source: tab = DetailTab::source; return true;
    default: return false;
    }
}

bool EnemyDetailTabForControl(UINT control_id, EnemyDetailTab& tab) {
    switch (control_id) {
    case id_enemy_tab_summary: tab = EnemyDetailTab::summary; return true;
    case id_enemy_tab_behavior: tab = EnemyDetailTab::behavior; return true;
    case id_enemy_tab_data: tab = EnemyDetailTab::data; return true;
    case id_enemy_tab_source: tab = EnemyDetailTab::source; return true;
    default: return false;
    }
}

bool IsGroupControl(UINT control_id) {
    switch (control_id) {
    case id_nav_group:
    case id_search_group:
    case id_owned_group:
    case id_info_group:
    case id_rec_group:
    case id_log_group:
    case id_modifier_items_group:
    case id_modifier_values_group:
    case id_room_group:
    case id_enemy_group:
    case id_pocket_group:
        return true;
    default:
        return false;
    }
}

bool IsStatusControl(UINT control_id) {
    return control_id == id_process || control_id == id_build || control_id == id_agent ||
           control_id == id_role || control_id == id_data_status || control_id == id_state ||
           control_id == id_quick_hint;
}

COLORREF AdjustColor(COLORREF color, int delta) {
    const auto adjust = [delta](BYTE component) {
        return static_cast<BYTE>(std::clamp(static_cast<int>(component) + delta, 0, 255));
    };
    return RGB(adjust(GetRValue(color)), adjust(GetGValue(color)), adjust(GetBValue(color)));
}

} // namespace isaac_lens::controller::ui
