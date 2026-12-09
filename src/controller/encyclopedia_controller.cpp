#include "encyclopedia_controller.h"

#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <optional>
#include <sstream>
#include <utility>

#include "database.h"
#include "detail_renderer.h"
#include "enemy_operations.h"
#include "pocket_operations.h"
#include "sqlite_item_database.h"
#include "text_utils.h"
#include "ui_helpers.h"

namespace isaac_lens::controller {

namespace {

std::wstring ReadControlText(HWND control) {
    const int length = control == nullptr ? 0 : GetWindowTextLengthW(control);
    std::wstring text(static_cast<std::size_t>(std::max(0, length)) + 1, L'\0');
    if (length > 0) GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(std::max(0, length)));
    return text;
}

std::wstring DisplayValue(const std::wstring& value,
                          const wchar_t* fallback = L"未记录") {
    return value.empty() ? std::wstring(fallback) : value;
}

std::wstring DisplayFlag(int value) {
    if (value < 0) return L"未记录";
    return value == 0 ? L"否" : L"是";
}

std::wstring DisplayNumber(const std::optional<double>& value) {
    if (!value || !std::isfinite(*value) || *value < 0.0) return L"未记录";
    // FormatHp uses zero as its legacy TSV "unknown HP" sentinel. These
    // structured fields preserve presence separately, so render zero directly.
    return *value == 0.0 ? L"0" : enemies::FormatHp(*value);
}

} // namespace

std::size_t EncyclopediaController::LoadEnemies(
    const std::filesystem::path& source) {
    const std::size_t count =
        database::LoadEnemyDatabase(source, enemies_, enemy_results_);
    const std::filesystem::path database_path =
        source.parent_path() / L"isaac_lens.db";
    const rich_database::EnemyLoadResult rich =
        rich_database::LoadEnemyData(database_path, enemies_);
    const std::size_t room_count = database::LoadEnemyRoomLocations(
        source.parent_path() / L"enemy_room_locations.tsv", enemies_);
    if (rich.enemy_count != 0 || room_count != 0) {
        // Structured values are merged before derived labels and the search
        // index are built, so filters and details use one stable snapshot.
        enemy_database_diagnostic_ =
            L"已接入结构化怪物资料 " + std::to_wstring(rich.enemy_count) +
            L" 条，房间候选位置 " + std::to_wstring(room_count) + L" 条。";
    } else {
        enemy_database_diagnostic_.clear();
    }
    for (EnemyEntry& entry : enemies_) enemies::PopulateDerivedInfo(entry);
    enemies::ResolveRelatedAreas(enemies_);
    return count;
}

std::size_t EncyclopediaController::LoadPockets(
    const std::filesystem::path& source) {
    return database::LoadPocketDatabase(source, pockets_, pocket_results_);
}

std::size_t EncyclopediaController::UsePocketData(
    std::vector<PocketEntry> entries) {
    pockets_ = std::move(entries);
    std::sort(pockets_.begin(), pockets_.end(), [](const PocketEntry& left,
                                                  const PocketEntry& right) {
        if (left.kind != right.kind) return left.kind < right.kind;
        return left.id < right.id;
    });
    for (PocketEntry& entry : pockets_) {
        if (entry.search_index.empty()) {
            entry.search_index = text::Lowercase(
                entry.name + L"\n" + entry.english_name + L"\n" +
                std::to_wstring(entry.id) + L"\n" + entry.effect);
        }
    }
    pocket_results_.resize(pockets_.size());
    for (std::size_t index = 0; index < pockets_.size(); ++index)
        pocket_results_[index] = index;
    if (selected_pocket_index_ >= pockets_.size())
        selected_pocket_index_ = pockets_.empty() ? 0 : pockets_.size() - 1;
    return pockets_.size();
}

void EncyclopediaController::RefreshPockets(
    const EncyclopediaViewContext& context) {
    if (context.app == nullptr || context.app->pocket_list == nullptr) return;
    AppState& app = *context.app;
    pocket_search_text_ = text::Lowercase(ReadControlText(app.pocket_search));
    const LRESULT type_selection = app.pocket_type == nullptr
        ? CB_ERR : SendMessageW(app.pocket_type, CB_GETCURSEL, 0, 0);
    if (type_selection >= 0 && type_selection <= 3)
        pocket_filter_selection_ = static_cast<int>(type_selection);
    pocket_kind_ = static_cast<PocketKind>(
        std::clamp(pocket_filter_selection_, 0, 3));

    std::vector<std::size_t> next_results = pockets::FilterResults(
        pockets_, pocket_kind_, pocket_search_text_);
    const auto status = L"显示 " + std::to_wstring(next_results.size()) + L" 条 · 离线";
    if (context.set_status) context.set_status(app.pocket_status, status);
    else ui::SetText(app.pocket_status, status);

    const LRESULT current_count = SendMessageW(app.pocket_list, LB_GETCOUNT, 0, 0);
    if (next_results == pocket_results_ && current_count >= 0 &&
        static_cast<std::size_t>(current_count) == next_results.size()) {
        return;
    }

    const std::size_t previous_selection = selected_pocket_index_;
    const bool had_list_selection =
        SendMessageW(app.pocket_list, LB_GETCURSEL, 0, 0) != LB_ERR;
    std::vector<ui::StableListRow> rows;
    rows.reserve(next_results.size());
    for (const std::size_t index : next_results) {
        rows.push_back({pockets_[index].name, static_cast<LPARAM>(index)});
    }
    if (ui::ApplyStableListRowsChecked(app.pocket_list, rows) == ui::StableListUpdate::failed) {
        ui::SetText(app.pocket_status, L"列表未更新，请重新搜索或切换筛选。");
        return;
    }
    pocket_results_ = std::move(next_results);

    if (!pocket_results_.empty()) {
        LRESULT selected_row = ui::FindStableListRow(
            app.pocket_list, static_cast<LPARAM>(selected_pocket_index_));
        if (selected_row == LB_ERR) selected_row = 0;
        if (SendMessageW(app.pocket_list, LB_GETCURSEL, 0, 0) != selected_row) {
            SendMessageW(app.pocket_list, LB_SETCURSEL, selected_row, 0);
        }
        const LRESULT data = SendMessageW(app.pocket_list, LB_GETITEMDATA,
                                         selected_row, 0);
        selected_pocket_index_ = data == LB_ERR
            ? pocket_results_.front() : static_cast<std::size_t>(data);
        if (!had_list_selection || selected_pocket_index_ != previous_selection)
            ShowPocketDetails(selected_pocket_index_, context);
    } else {
        // Keep the model in the same state as the empty list. Otherwise a
        // later details refresh could resurrect the item that was selected
        // before a filter removed it from view.
        selected_pocket_index_ = pockets_.size();
        ShowPocketDetails(pockets_.size(), context);
    }
}

void EncyclopediaController::RefreshEnemies(
    const EncyclopediaViewContext& context) {
    if (context.app == nullptr || context.app->enemy_list == nullptr) return;
    AppState& app = *context.app;
    enemy_search_text_ = text::Lowercase(ReadControlText(app.enemy_search));
    const LRESULT category_selection = app.enemy_variant == nullptr
        ? CB_ERR : SendMessageW(app.enemy_variant, CB_GETCURSEL, 0, 0);
    if (category_selection >= 0 && category_selection <= 3)
        enemy_filter_selection_ = static_cast<int>(category_selection);
    const LRESULT combat_selection = app.enemy_combat == nullptr
        ? CB_ERR : SendMessageW(app.enemy_combat, CB_GETCURSEL, 0, 0);
    if (combat_selection >= 0 && combat_selection < 8)
        enemy_combat_filter_selection_ = static_cast<int>(combat_selection);
    const LRESULT family_selection = app.enemy_family == nullptr
        ? CB_ERR : SendMessageW(app.enemy_family, CB_GETCURSEL, 0, 0);
    if (family_selection >= 0 && family_selection < 9)
        enemy_family_filter_selection_ = static_cast<int>(family_selection);
    const LRESULT area_selection = app.enemy_area == nullptr
        ? CB_ERR : SendMessageW(app.enemy_area, CB_GETCURSEL, 0, 0);
    if (area_selection >= 0 && area_selection < 16)
        enemy_area_filter_selection_ = static_cast<int>(area_selection);

    std::vector<std::size_t> next_results = enemies::FilterResults(
        enemies_, enemy_filter_selection_, enemy_search_text_,
        enemy_combat_filter_selection_, enemy_family_filter_selection_,
        enemy_area_filter_selection_);
    const std::size_t cached = static_cast<std::size_t>(std::count_if(
        enemies_.begin(), enemies_.end(), [](const EnemyEntry& entry) {
            return enemies::HasCachedDetail(entry);
        }));
    std::wstring status = L"维基列表 · 显示 " + std::to_wstring(next_results.size()) +
        L" / " + std::to_wstring(enemies_.size()) + L" 条 · 详情 " +
        std::to_wstring(cached) + L" 条已缓存";
    if (enemy_area_filter_selection_ > 0) {
        status += L" · 区域：" + enemies::AreaFilterLabel(enemy_area_filter_selection_);
    }
    if (context.set_status) context.set_status(app.enemy_status, status);
    else ui::SetText(app.enemy_status, status);

    const LRESULT current_count = SendMessageW(app.enemy_list, LB_GETCOUNT, 0, 0);
    if (next_results == enemy_results_ && current_count >= 0 &&
        static_cast<std::size_t>(current_count) == next_results.size()) {
        return;
    }

    const std::size_t previous_selection = selected_enemy_index_;
    const bool had_list_selection =
        SendMessageW(app.enemy_list, LB_GETCURSEL, 0, 0) != LB_ERR;
    std::vector<ui::StableListRow> rows;
    rows.reserve(next_results.size());
    for (const std::size_t index : next_results) {
        rows.push_back({enemies_[index].name, static_cast<LPARAM>(index)});
    }
    if (ui::ApplyStableListRowsChecked(app.enemy_list, rows) == ui::StableListUpdate::failed) {
        ui::SetText(app.enemy_status, L"列表未更新，请重新搜索或切换筛选。");
        return;
    }
    enemy_results_ = std::move(next_results);

    if (!enemy_results_.empty()) {
        LRESULT selected_row = ui::FindStableListRow(
            app.enemy_list, static_cast<LPARAM>(selected_enemy_index_));
        if (selected_row == LB_ERR) selected_row = 0;
        if (SendMessageW(app.enemy_list, LB_GETCURSEL, 0, 0) != selected_row) {
            SendMessageW(app.enemy_list, LB_SETCURSEL, selected_row, 0);
        }
        const LRESULT data = SendMessageW(app.enemy_list, LB_GETITEMDATA,
                                         selected_row, 0);
        selected_enemy_index_ = data == LB_ERR
            ? enemy_results_.front() : static_cast<std::size_t>(data);
        if (!had_list_selection || selected_enemy_index_ != previous_selection)
            ShowEnemyDetails(selected_enemy_index_, context);
    } else {
        // Use the container size as the explicit "no selection" sentinel;
        // index 0 is a valid enemy and would otherwise reappear on a later
        // details-only refresh after filtering to zero rows.
        selected_enemy_index_ = enemies_.size();
        ShowEnemyDetails(enemies_.size(), context);
    }
}

void EncyclopediaController::RenderEnemyDetails(
    const std::wstring& text, const EncyclopediaViewContext& context) const {
    if (context.app == nullptr) return;
    detail::RenderEnemy(context.app->enemy_detail_body, context.rich_edit_module,
                        text, context.field_color, context.text_color);
}

void EncyclopediaController::RenderPocketDetails(
    const std::wstring& text, const EncyclopediaViewContext& context) const {
    if (context.app == nullptr) return;
    detail::RenderPocket(context.app->pocket_detail, context.rich_edit_module,
                         text, context.field_color, context.text_color);
}

void EncyclopediaController::ShowPocketDetails(
    std::size_t index, const EncyclopediaViewContext& context) {
    if (context.app == nullptr || context.app->pocket_detail == nullptr) return;
    if (index >= pockets_.size()) {
        selected_pocket_index_ = pockets_.size();
        RenderPocketDetails(
            L"口袋图鉴\r\n\r\n请选择左侧卡牌、符文、魂石或胶囊。\r\n"
            L"右侧按钮可直接写入口袋槽或在角色附近生成。", context);
        return;
    }
    selected_pocket_index_ = index;
    const PocketEntry& entry = pockets_[index];
    std::wstring text;
    text.reserve(entry.name.size() + entry.english_name.size() +
                 entry.effect.size() + entry.source.size() + 192);
    text += entry.name;
    text += L"\r\n";
    text += entry.english_name;
    text += L"  ·  ";
    text += pockets::KindLabel(entry.kind);
    text += L"  ·  ID ";
    text += std::to_wstring(entry.id);
    text += L"\r\n\r\n效果\r\n";
    text += entry.effect;
    text += L"\r\n\r\n当前状态\r\n";
    text += (entry.kind == PocketKind::pill
        ? L"胶囊槽写入使用当前局颜色值；巨大胶囊由高级参数保留标志位。"
        : L"双击或点击按钮可写入选定口袋槽；目标槽已有内容时直接替换。");
    text += L"\r\n\r\n来源\r\n";
    text += entry.source;
    RenderPocketDetails(text, context);
}

void EncyclopediaController::ShowEnemyDetails(
    std::size_t index, const EncyclopediaViewContext& context) {
    if (context.app == nullptr || context.app->enemy_detail == nullptr ||
        context.app->enemy_detail_body == nullptr) return;
    AppState& app = *context.app;
    InvalidateRect(app.enemy_detail, nullptr, FALSE);
    for (HWND tab : app.enemy_detail_tabs)
        if (tab != nullptr) InvalidateRect(tab, nullptr, FALSE);
    if (index >= enemies_.size()) {
        selected_enemy_index_ = enemies_.size();
        ui::SetText(app.enemy_detail,
            L"怪物档案\r\n普通怪物 · 小头目 · 头目\r\n请选择左侧实体");
        RenderEnemyDetails(
            L"选择一个怪物开始查看。\r\n\r\n"
            L"可分别查看中文简介、行动模式、实体数据和资料来源。", context);
        return;
    }
    selected_enemy_index_ = index;
    const EnemyEntry& entry = enemies_[index];
    const std::wstring category_label =
        entry.category.empty() || entry.category == L"未分类"
            ? L"怪物实体" : entry.category;
    const bool image_cached = context.enemy_icon && context.enemy_icon(entry) != nullptr;
    std::wstring header;
    header.reserve(entry.name.size() + entry.english_name.size() + category_label.size() + 96);
    header += entry.name;
    header += L"\r\n";
    header += entry.english_name.empty() ? L"中文维基条目" : entry.english_name;
    header += L"  ·  ";
    header += category_label;
    header += L"\r\n实体 ";
    header += std::to_wstring(entry.type);
    header += L".";
    header += std::to_wstring(entry.variant);
    header += L".";
    header += std::to_wstring(entry.subtype);
    header += L"  ·  HP ";
    header += enemies::FormatHp(entry.hp);
    ui::SetText(app.enemy_detail, header);

    std::wstring details;
    details.reserve(1024);
    if (context.enemy_detail_tab == EnemyDetailTab::summary) {
        details += L"分类标签\r\n实体级别\t";
        details += category_label;
        details += L"\r\n战斗方式\t";
        details += enemies::CombatStyleLabel(entry);
        details += L"\r\n怪物家族\t";
        details += enemies::FamilyLabel(entry);
        details += L"\r\n出现区域\t";
        details += enemies::AreaLabel(entry);
        details += L"\r\n详细地点\t";
        details += enemies::AreaDetailLabel(entry);
        details += L"\r\n房间类型\t";
        details += DisplayValue(entry.room_types);
        details += L"\r\n房间模板\t";
        if (entry.room_data_loaded) {
            details += std::to_wstring(entry.room_count);
            details += L" 个，生成候选 ";
            details += std::to_wstring(entry.room_spawn_count);
            details += L" 次";
        } else {
            details += L"未加载";
        }
        details += L"\r\n资料状态\t";
        details += DisplayValue(entry.room_source_status, L"仅有文字区域资料");
        details += L"\r\n威胁等级\t";
        details += enemies::ThreatLabel(entry);
        details += L"\r\n\r\n◆ 中文维基简介\r\n\r\n";
        details += entry.description.empty()
            ? L"当前实体暂无独立正文，已保留名称、分类、实体 ID、生命值和游戏贴图。"
            : entry.description;
    } else if (context.enemy_detail_tab == EnemyDetailTab::behavior) {
        details += L"↯ 行动模式\r\n\r\n";
        details += entry.behavior.empty()
            ? L"当前中文维基条目没有单独列出行动模式。可在“简介”查看已有说明。"
            : entry.behavior;
    } else if (context.enemy_detail_tab == EnemyDetailTab::data) {
        details += L"◫ 实体数据\r\n\r\n实体 ID\t";
        details += std::to_wstring(entry.type);
        details += L".";
        details += std::to_wstring(entry.variant);
        details += L".";
        details += std::to_wstring(entry.subtype);
        details += L"\r\n中文名称\t";
        details += entry.name;
        details += L"\r\n英文名称\t";
        details += entry.english_name.empty() ? L"未收录" : entry.english_name;
        details += L"\r\n实体分类\t";
        details += category_label;
        details += L"\r\n基础生命值\t";
        details += enemies::FormatHp(entry.hp);
        details += L"\r\n阶段生命值\t";
        details += DisplayNumber(entry.stage_hp);
        details += L"\r\n护盾强度\t";
        details += DisplayNumber(entry.shield_strength);
        details += L"\r\n碰撞伤害\t";
        details += DisplayNumber(entry.collision_damage);
        details += L"\r\n解锁条件\t";
        if (entry.unlock == 0) {
            details += L"无特殊解锁（0）";
        } else {
            details += L"需要解锁（";
            details += std::to_wstring(entry.unlock);
            details += L"）";
        }
        details += L"\r\n冠军变体\t";
        details += DisplayFlag(entry.champion);
        details += L"\r\n图鉴收录\t";
        details += entry.bestiary ? L"是" : L"否";
        details += L"\r\n图鉴位置\t";
        details += entry.bestiary_position > 0
            ? std::to_wstring(entry.bestiary_position) : L"未记录";
        details += L"\r\n战斗方式\t";
        details += enemies::CombatStyleLabel(entry);
        details += L"\r\n怪物家族\t";
        details += enemies::FamilyLabel(entry);
        details += L"\r\n出现区域\t";
        details += enemies::AreaLabel(entry);
        details += L"\r\n详细地点\t";
        details += enemies::AreaDetailLabel(entry);
        details += L"\r\n房间类型\t";
        details += DisplayValue(entry.room_types);
        details += L"\r\n房间阶段\t";
        details += DisplayValue(entry.room_stages);
        details += L"\r\n房间模板数量\t";
        details += entry.room_data_loaded ? std::to_wstring(entry.room_count) : L"未加载";
        details += L"\r\n生成候选数量\t";
        details += entry.room_data_loaded ? std::to_wstring(entry.room_spawn_count) : L"未加载";
        details += L"\r\n实体标签\t";
        details += DisplayValue(entry.entity_tag);
        details += L"\r\n实体提示\t";
        details += DisplayValue(entry.entity_tips);
        details += L"\r\n特殊掉落\t";
        details += DisplayValue(entry.special_drop);
        details += L"\r\n显示标签\t";
        details += DisplayValue(entry.label);
        details += L"\r\n资料来源\t";
        details += DisplayValue(entry.entity_source);
        details += L"\r\n图像文件\t";
        details += DisplayValue(entry.image);
        details += L"\r\n图标文件\t";
        details += DisplayValue(entry.icon);
        details += L"\r\n精灵文件\t";
        details += DisplayValue(entry.sprite);
        details += L"\r\n威胁等级\t";
        details += enemies::ThreatLabel(entry);
        details += L"\r\n游戏贴图\t";
        details += image_cached ? L"已从本地游戏资源缓存" : L"未缓存";
        details += L"\r\n中文详情\t";
        details += enemies::HasCachedDetail(entry) ? L"已离线缓存" : L"仅有基础资料";
    } else {
        details += L"↗ 资料来源\r\n\r\n资料名称\t以撒的结合中文维基（灰机 Wiki）\r\n条目类型\t";
        details += category_label;
        details += L"\r\n离线状态\t正文和贴图均可在断网时查看\r\n\r\n结构化资料来源\t";
        details += DisplayValue(entry.entity_source);
        details += L"\r\n房间资料状态\t";
        details += DisplayValue(entry.room_source_status, L"未加载房间投影");
        details += L"\r\n图鉴状态\t";
        details += entry.bestiary ? L"已收录" : L"未收录";
        details += L"\r\n\r\n原始条目\r\n";
        details += entry.url.empty() ? L"当前记录没有来源地址" : entry.url;
        details += L"\r\n\r\n点击上方“打开维基条目”可在默认浏览器查看原文。";
    }
    RenderEnemyDetails(details, context);
}

void EncyclopediaController::OpenSelectedEnemyWiki(
    const EncyclopediaViewContext& context) {
    const auto log = [&](const std::wstring& message) {
        if (context.post_log) context.post_log(message);
    };
    if (context.app == nullptr || selected_enemy_index_ >= enemies_.size()) {
        log(L"请先从怪物图鉴选择一个实体。");
        return;
    }
    const EnemyEntry& entry = enemies_[selected_enemy_index_];
    if (entry.url.empty()) {
        log(L"当前怪物没有可打开的维基链接。");
        return;
    }
    const HINSTANCE result = ShellExecuteW(context.app->window, L"open",
        entry.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        log(L"打开维基条目失败，请检查系统默认浏览器。");
        ui::SetText(context.app->enemy_status,
                    L"打开失败 · 系统未接受维基链接");
        return;
    }
    log(L"已打开“" + entry.name + L"”的中文维基条目。");
    ui::SetText(context.app->enemy_status, L"已打开维基条目 · " + entry.name);
}

void EncyclopediaController::RequestPocketAssign(
    bool spawn_near_player, const EncyclopediaActionContext& context) {
    const auto log = [&](const std::wstring& message) {
        if (context.post_log) context.post_log(message);
    };
    if (context.app == nullptr || selected_pocket_index_ >= pockets_.size()) {
        log(L"请先从口袋图鉴选择一条记录。");
        return;
    }
    AppState& app = *context.app;
    const PocketEntry& entry = pockets_[selected_pocket_index_];

    if (spawn_near_player) {
        if ((context.mutation_capabilities &
             isaac_lens::mutation_capability_player_pickup_spawn) == 0) {
            log(L"当前连接尚不能在角色附近生成掉落物；请等待房间回读后重试。");
            ui::SetText(app.pocket_status, L"未发送 · 角色附近生成能力尚不可用");
            return;
        }
        if (!context.inventory_active ||
            (context.game_context_flags &
             isaac_lens::game_context_floor_room) == 0) {
            log(L"生成掉落物未开始：当前房间状态尚不可用。");
            return;
        }
        const int variant = entry.kind == PocketKind::pill ? 70 : 300;
        const bool valid_entry = entry.kind == PocketKind::pill
            ? isaac_lens::IsValidPillEffect(entry.id)
            : entry.id > 0 && isaac_lens::IsValidCardValue(entry.id);
        if (!valid_entry) {
            log(L"当前口袋资料没有可用于游戏生成的有效 ID。 ");
            ui::SetText(app.pocket_status, L"生成失败 · 资料 ID 不可映射");
            return;
        }
        std::wstring error;
        if (!context.send_mutation ||
            !context.send_mutation(
                isaac_lens::CommandType::room_spawn_player_pickup,
                context.player_index, variant, entry.id, 0, 1, 0, error)) {
            log(L"生成“" + entry.name + L"”失败：" + error + L"。");
            ui::SetText(app.pocket_status, L"生成失败 · " + error);
            return;
        }
        log(L"已发送“" + entry.name + L"”的生成请求，等待游戏确认。");
        ui::SetText(app.pocket_status, L"等待生成确认 · " + entry.name);
        return;
    }

    int slot = app.pocket_slot == nullptr ? 0 :
        static_cast<int>(SendMessageW(app.pocket_slot, CB_GETCURSEL, 0, 0));
    slot = std::clamp(slot, 0, 1);
    if (entry.kind != PocketKind::pill) {
        ui::SetText(app.card_edit,
                    std::to_wstring(slot) + L", " + std::to_wstring(entry.id));
        if (context.assign_card) context.assign_card();
        return;
    }
    if (!isaac_lens::IsValidPillEffect(entry.id)) {
        log(L"胶囊资料没有可映射的游戏效果 ID。 ");
        ui::SetText(app.pocket_status, L"写入失败 · 胶囊效果不可映射");
        return;
    }
    std::int32_t current = -1;
    std::int32_t current_aux = -1;
    std::int32_t capacity = -1;
    if (!context.read_mutation ||
        !context.read_mutation(
            static_cast<std::int32_t>(context.player_index),
            isaac_lens::mutation_pill_layout,
            current, current_aux, capacity, slot)) {
        log(L"胶囊写入未开始：当前胶囊槽快照不可用。 ");
        return;
    }
    std::wstring error;
    if (!context.send_mutation ||
        !context.send_mutation(
            isaac_lens::CommandType::set_pill, context.player_index,
            isaac_lens::mutation_pill_layout, entry.id, slot, capacity,
            isaac_lens::command_flag_pill_effect, error)) {
        log(L"写入“" + entry.name + L"”失败：" + error + L"。 ");
        ui::SetText(app.pocket_status, L"写入失败 · " + error);
        return;
    }
    log(L"正在把“" + entry.name + L"”映射为当前局胶囊颜色并写入口袋槽。 ");
    ui::SetText(app.pocket_status, L"正在写入 · " + entry.name);
}

void EncyclopediaController::RequestSpawnSelectedEnemy(
    const EncyclopediaActionContext& context, bool friendly) {
    const auto log = [&](const std::wstring& message) {
        if (context.post_log) context.post_log(message);
    };
    if (context.app == nullptr || selected_enemy_index_ >= enemies_.size()) {
        log(L"请先从怪物图鉴选择一个实体。");
        return;
    }
    AppState& app = *context.app;
    if ((context.mutation_capabilities &
         isaac_lens::mutation_capability_room_spawn) == 0) {
        log(L"当前连接尚不能生成敌人；请等待房间回读后重试。");
        ui::SetText(app.enemy_status, L"未发送 · 实体生成能力尚不可用");
        return;
    }
    const auto count_value = ParseEnemySpawnQuantity(ReadControlText(app.enemy_quantity));
    if (!count_value) {
        log(L"生成数量无效：请输入 1-16 的整数；未发送生成请求。");
        ui::SetText(app.enemy_status, L"数量无效 · 请输入 1-16 的整数");
        if (app.enemy_quantity != nullptr) SetFocus(app.enemy_quantity);
        return;
    }
    const int count = *count_value;
    if (!context.inventory_active ||
        (context.game_context_flags & isaac_lens::game_context_floor_room) == 0) {
        log(L"生成敌人未开始：当前房间状态尚不可用。");
        return;
    }
    const EnemyEntry& entry = enemies_[selected_enemy_index_];
    const std::uint32_t flags = friendly
        ? isaac_lens::command_flag_spawn_friendly
        : isaac_lens::command_flag_none;
    std::wstring error;
    if (!context.send_mutation ||
        !context.send_mutation(
            isaac_lens::CommandType::room_spawn_enemy, context.player_index,
            entry.type, entry.variant, entry.subtype, count, flags, error)) {
        log((friendly ? L"召唤友军“" : L"生成“") + entry.name + L"”失败：" + error + L"。");
        ui::SetText(app.enemy_status, (friendly ? L"召唤失败 · " : L"生成失败 · ") + error);
        return;
    }
    log(std::wstring(friendly ? L"已发送召唤 " : L"已发送生成 ") + std::to_wstring(count) +
        (friendly ? L" 个永久友军“" : L" 个“") + entry.name + L"”的请求，等待游戏确认。");
    ui::SetText(app.enemy_status,
                (friendly ? L"等待友军确认 · 🤝 " : L"等待生成确认 · ") + entry.name + L" × " +
                std::to_wstring(count));
}

const std::vector<EnemyEntry>& EncyclopediaController::Enemies() const noexcept {
    return enemies_;
}

const std::vector<PocketEntry>& EncyclopediaController::Pockets() const noexcept {
    return pockets_;
}

const std::vector<std::size_t>& EncyclopediaController::EnemyResults() const noexcept {
    return enemy_results_;
}

const std::vector<std::size_t>& EncyclopediaController::PocketResults() const noexcept {
    return pocket_results_;
}

std::size_t EncyclopediaController::EnemyCount() const noexcept { return enemies_.size(); }
std::size_t EncyclopediaController::PocketCount() const noexcept { return pockets_.size(); }
std::size_t EncyclopediaController::SelectedEnemyIndex() const noexcept {
    return selected_enemy_index_;
}
std::size_t EncyclopediaController::SelectedPocketIndex() const noexcept {
    return selected_pocket_index_;
}
const EnemyEntry* EncyclopediaController::SelectedEnemy() const noexcept {
    return selected_enemy_index_ < enemies_.size() ? &enemies_[selected_enemy_index_] : nullptr;
}
const PocketEntry* EncyclopediaController::SelectedPocket() const noexcept {
    return selected_pocket_index_ < pockets_.size() ? &pockets_[selected_pocket_index_] : nullptr;
}
PocketKind EncyclopediaController::SelectedPocketKind() const noexcept {
    return pocket_kind_;
}
std::size_t& EncyclopediaController::SelectedEnemyIndexRef() noexcept {
    return selected_enemy_index_;
}
std::size_t& EncyclopediaController::SelectedPocketIndexRef() noexcept {
    return selected_pocket_index_;
}
int& EncyclopediaController::EnemyFilterSelectionRef() noexcept {
    return enemy_filter_selection_;
}

int& EncyclopediaController::EnemyCombatFilterSelectionRef() noexcept {
    return enemy_combat_filter_selection_;
}

int& EncyclopediaController::EnemyFamilyFilterSelectionRef() noexcept {
    return enemy_family_filter_selection_;
}

int& EncyclopediaController::EnemyAreaFilterSelectionRef() noexcept {
    return enemy_area_filter_selection_;
}
int& EncyclopediaController::PocketFilterSelectionRef() noexcept {
    return pocket_filter_selection_;
}
PocketKind& EncyclopediaController::PocketKindRef() noexcept {
    return pocket_kind_;
}

} // namespace isaac_lens::controller
