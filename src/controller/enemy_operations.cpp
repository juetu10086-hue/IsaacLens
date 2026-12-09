#include "enemy_operations.h"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <cwchar>
#include <array>
#include <algorithm>
#include <initializer_list>

#include "text_utils.h"

namespace isaac_lens::controller::enemies {

namespace {

constexpr std::array<const wchar_t*, 8> kCombatFilters{
    L"全部方式", L"近战追击", L"远程射击", L"召唤/分裂",
    L"爆炸/区域", L"飞行/机动", L"防御/特殊", L"混合/未知",
};
constexpr std::array<const wchar_t*, 9> kFamilyFilters{
    L"全部家族", L"尸体/人形", L"昆虫/虫类", L"恶魔/堕化",
    L"骨骼/亡灵", L"肉块/史莱姆", L"机械/器械", L"植物/真菌", L"其他",
};
constexpr std::array<const wchar_t*, 16> kAreaFilters{
    L"全部区域", L"地下室系", L"洞穴系", L"下水道系", L"矿洞系", L"灰坑系",
    L"墓穴系", L"深牢系", L"子宫系", L"教堂系", L"阴间/暗室系", L"尸宫系",
    L"宝箱/玩具箱", L"虚空", L"家/特殊", L"资料未标注",
};

bool ContainsAny(const std::wstring& value,
                 std::initializer_list<const wchar_t*> tokens) {
    for (const wchar_t* token : tokens) {
        if (value.find(token) != std::wstring::npos) return true;
    }
    return false;
}

std::wstring SearchableName(const EnemyEntry& entry) {
    return text::Lowercase(entry.name + L"\n" + entry.english_name + L"\n" +
                           entry.behavior + L"\n" + entry.description);
}

} // namespace

std::wstring FormatHp(double hp) {
    if (hp <= 0.0) return L"未缓存";
    std::wostringstream value;
    if (std::abs(hp - std::round(hp)) < 0.0005) {
        value << static_cast<long long>(std::llround(hp));
    } else {
        value << std::fixed << std::setprecision(3) << hp;
    }
    std::wstring text = value.str();
    if (text.find(L'.') != std::wstring::npos) {
        while (!text.empty() && text.back() == L'0') text.pop_back();
        if (!text.empty() && text.back() == L'.') text.pop_back();
    }
    return text;
}

bool HasCachedDetail(const EnemyEntry& entry) {
    const auto usable = [](const std::wstring& value) {
        return !value.empty() && value.find(L"缓存补全") == std::wstring::npos &&
            value.find(L"行动说明见中文维基原条目") == std::wstring::npos;
    };
    return usable(entry.description) || usable(entry.behavior);
}

std::wstring ComputeCombatStyleLabel(const EnemyEntry& entry) {
    const std::wstring text = SearchableName(entry);
    // A location sentence such as "会生成在地下室" is not a summon attack.
    // Evaluate combat verbs clause by clause so ordinary spawn locations do not
    // overwhelm the actual attack description.
    bool has_summon = false;
    std::size_t begin = 0;
    while (begin < text.size()) {
        const std::size_t end = text.find_first_of(L"\r\n。；", begin);
        const std::wstring clause = text.substr(
            begin, end == std::wstring::npos ? end : end - begin);
        const bool location_clause = ContainsAny(clause, {
            L"生成在", L"生成于", L"会生成在", L"会生成于", L"仅生成在",
            L"出现在", L"出现于", L"可以在", L"位于", L"独有", L"的首领",
            L"的变种", L"found", L"spawns in", L"appears in"});
        if (!location_clause && ContainsAny(clause, {
                L"召唤", L"分裂", L"生成", L"死后生成", L"死亡后生成", L"击杀后生成",
                L"产出", L"spawn", L"summon"})) {
            has_summon = true;
            break;
        }
        if (end == std::wstring::npos) break;
        begin = end + 1;
    }
    if (has_summon)
        return kCombatFilters[3];
    if (ContainsAny(text, {L"爆炸", L"自爆", L"炸弹", L"爆破", L"explode", L"bomb"}))
        return kCombatFilters[4];
    if (ContainsAny(text, {L"发射", L"泪弹", L"眼泪", L"激光", L"射出", L"projectile", L"tear", L"laser"}))
        return kCombatFilters[2];
    if (ContainsAny(text, {L"飞行", L"漂浮", L"反弹", L"fly", L"flying", L"bounce"}))
        return kCombatFilters[5];
    if (ContainsAny(text, {L"外壳", L"护盾", L"免疫", L"不会受到伤害", L"armor", L"shield", L"immune"}))
        return kCombatFilters[6];
    if (ContainsAny(text, {L"接近", L"追逐", L"冲向", L"接触伤害", L"碰撞", L"chase", L"contact"}))
        return kCombatFilters[1];
    return kCombatFilters[7];
}

std::wstring ComputeFamilyLabel(const EnemyEntry& entry) {
    // Family is based on the entity name, not spawned entities mentioned in
    // the behavior text (for example, a corpse that creates flies).
    const std::wstring text = text::Lowercase(entry.name + L"\n" + entry.english_name);
    if (ContainsAny(text, {L"昆虫", L"苍蝇", L"飞虫", L"蝇", L"蜘蛛", L"蛆", L"蠕虫",
                           L"fly", L"spider", L"maggot", L"worm", L"beetle"}))
        return kFamilyFilters[2];
    if (ContainsAny(text, {L"恶魔", L"魔鬼", L"撒旦", L"堕化", L"devil", L"demon", L"tainted"}))
        return kFamilyFilters[3];
    if (ContainsAny(text, {L"骷髅", L"骨", L"亡灵", L"骨头", L"skeleton", L"bone", L"wraith"}))
        return kFamilyFilters[4];
    if (ContainsAny(text, {L"肉", L"史莱姆", L"血块", L"肉团", L"clot", L"slime", L"meat"}))
        return kFamilyFilters[5];
    if (ContainsAny(text, {L"机器", L"机械", L"机器人", L"炮台", L"炮", L"machine", L"robot", L"turret"}))
        return kFamilyFilters[6];
    if (ContainsAny(text, {L"蘑菇", L"植物", L"花", L"树", L"mushroom", L"plant", L"flower"}))
        return kFamilyFilters[7];
    if (ContainsAny(text, {L"尸", L"以撒", L"人形", L"修女", L"gaper", L"isaac", L"human"}))
        return kFamilyFilters[1];
    return kFamilyFilters[8];
}

namespace {

struct AreaToken {
    const wchar_t* token;
    const wchar_t* group;
};

struct AreaInfo {
    std::wstring group_label;
    std::wstring detail_label;
};

// Long names are intentionally checked before their shorter components.
// The parser still suppresses the embedded short token when both occur in a
// single location name, such as "淹水洞穴".
constexpr std::array<AreaToken, 36> kAreaTokens{{
    {L"第一章", L"地下室系"}, {L"第二章", L"洞穴系"},
    {L"第三章", L"深牢系"}, {L"第四章", L"子宫系"},
    {L"回溯中的地下室", L"地下室系"}, {L"燃烧地下室", L"地下室系"},
    {L"淹水洞穴", L"洞穴系"}, {L"阴湿深牢", L"深牢系"},
    {L"结痂子宫", L"子宫系"}, {L"灰烬坑", L"灰坑系"},
    {L"地下室", L"地下室系"}, {L"地窖", L"地下室系"},
    {L"洞穴", L"洞穴系"}, {L"下水道", L"下水道系"}, {L"污水井", L"下水道系"},
    {L"矿洞", L"矿洞系"}, {L"灰坑", L"灰坑系"},
    {L"陵墓", L"墓穴系"}, {L"墓穴", L"洞穴系"}, {L"炼狱", L"墓穴系"},
    {L"深牢", L"深牢系"}, {L"坟场", L"深牢系"},
    {L"血宫", L"子宫系"}, {L"子宫", L"子宫系"},
    {L"教堂", L"教堂系"}, {L"阴间", L"阴间/暗室系"}, {L"暗室", L"阴间/暗室系"},
    {L"尸宫", L"尸宫系"}, {L"玩具箱", L"宝箱/玩具箱"}, {L"宝箱", L"宝箱/玩具箱"},
    {L"虚空", L"虚空"}, {L"前往家", L"家/特殊"}, {L"家的第", L"家/特殊"},
    {L"家中", L"家/特殊"}, {L"家地图", L"家/特殊"}, {L"???", L"家/特殊"},
}};

bool IsEmbeddedShortToken(const std::wstring& clause, std::size_t position,
                          const wchar_t* token) {
    const std::wstring_view value(token);
    if (value == L"地下室") {
        const std::wstring_view burning = L"燃烧";
        const std::wstring_view rewind = L"回溯中的";
        if (position >= burning.size() &&
            std::wstring_view(clause).substr(position - burning.size(), burning.size()) == burning)
            return true;
        if (position >= rewind.size() &&
            std::wstring_view(clause).substr(position - rewind.size(), rewind.size()) == rewind)
            return true;
    }
    if (value == L"洞穴") {
        const std::wstring_view flooded = L"淹水";
        if (position >= flooded.size() &&
            std::wstring_view(clause).substr(position - flooded.size(), flooded.size()) == flooded)
            return true;
    }
    if (value == L"深牢") {
        const std::wstring_view damp = L"阴湿";
        if (position >= damp.size() &&
            std::wstring_view(clause).substr(position - damp.size(), damp.size()) == damp)
            return true;
    }
    if (value == L"子宫") {
        const std::wstring_view blood = L"血";
        const std::wstring_view scab = L"结痂";
        if (position >= blood.size() &&
            std::wstring_view(clause).substr(position - blood.size(), blood.size()) == blood)
            return true;
        if (position >= scab.size() &&
            std::wstring_view(clause).substr(position - scab.size(), scab.size()) == scab)
            return true;
    }
    if (value == L"灰坑") {
        const std::wstring_view ash = L"灰烬";
        if (position >= ash.size() &&
            std::wstring_view(clause).substr(position - ash.size(), ash.size()) == ash)
            return true;
    }
    return false;
}

bool IsPositiveSpawnClause(const std::wstring& clause) {
    const std::size_t excluded = clause.find(L"除了");
    const std::wstring positive = excluded == std::wstring::npos
        ? clause : clause.substr(0, excluded);
    if (ContainsAny(positive, {L"不会出现", L"不会生成", L"不在", L"无法在"}))
        return false;
    return ContainsAny(positive, {L"生成", L"出现在", L"出现于", L"会在", L"仅会", L"仅生成",
        L"作为头目", L"作为普通敌人", L"可以在", L"主要在", L"位于", L"独有",
        L"的最终头目", L"的最终首领", L"的首领", L"的头目", L"家的第",
        L"中可能出现", L"竞技场", L"天启骑士", L"头目房中"});
}

AreaInfo ExtractAreaInfo(const EnemyEntry& entry) {
    const std::wstring source = entry.description.empty()
        ? entry.behavior
        : (entry.behavior.empty() || entry.behavior == entry.description
            ? entry.description : entry.description + L"\r\n" + entry.behavior);
    std::vector<std::pair<std::size_t, std::pair<std::wstring, std::wstring>>> matches;
    std::size_t clause_begin = 0;
    while (clause_begin < source.size()) {
        const std::size_t clause_end = source.find_first_of(L"\r\n。；", clause_begin);
        const std::size_t length = clause_end == std::wstring::npos
            ? source.size() - clause_begin : clause_end - clause_begin;
        std::wstring clause = source.substr(clause_begin, length);
        // Excluded places must not be scanned after the positive prefix.
        const auto excluded = clause.find(L"除了");
        if (excluded != std::wstring::npos) clause.resize(excluded);
        if (IsPositiveSpawnClause(clause)) {
            for (const AreaToken& area : kAreaTokens) {
                std::size_t cursor = 0;
                while ((cursor = clause.find(area.token, cursor)) != std::wstring::npos) {
                    if (!IsEmbeddedShortToken(clause, cursor, area.token)) {
                        matches.emplace_back(clause_begin + cursor,
                            std::make_pair(std::wstring(area.group), std::wstring(area.token)));
                    }
                    cursor += std::wcslen(area.token);
                }
            }
        }
        if (clause_end == std::wstring::npos) break;
        clause_begin = clause_end + 1;
    }

    std::sort(matches.begin(), matches.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });
    AreaInfo result;
    for (const auto& match : matches) {
        const std::wstring& group = match.second.first;
        const std::wstring& detail = match.second.second;
        if (result.detail_label.find(detail) == std::wstring::npos) {
            if (!result.detail_label.empty()) result.detail_label += L"、";
            result.detail_label += detail;
        }
        if (result.group_label.find(group) == std::wstring::npos) {
            if (!result.group_label.empty()) result.group_label += L"、";
            result.group_label += group;
        }
    }
    if (result.group_label.empty()) result.group_label = L"资料未标注";
    if (result.detail_label.empty()) result.detail_label = L"资料未标注";
    return result;
}

} // namespace

std::wstring AreaLabel(const EnemyEntry& entry) {
    if (!entry.area_label.empty() && entry.area_label != L"资料未标注")
        return entry.area_label;
    if (!entry.room_area_label.empty()) return entry.room_area_label;
    if (entry.room_count > 0) return L"家/特殊（房间候选）";
    if (!entry.area_label.empty()) return entry.area_label;
    return ExtractAreaInfo(entry).group_label;
}

std::wstring AreaDetailLabel(const EnemyEntry& entry) {
    if (!entry.area_detail.empty() && entry.area_detail != L"资料未标注")
        return entry.area_detail;
    if (!entry.room_area_detail.empty()) return L"房间模板候选：" + entry.room_area_detail;
    if (!entry.area_detail.empty()) return entry.area_detail;
    return ExtractAreaInfo(entry).detail_label;
}

void PopulateAreaInfo(EnemyEntry& entry) {
    const AreaInfo info = ExtractAreaInfo(entry);
    entry.area_label = info.group_label;
    entry.area_detail = info.detail_label;
}

std::wstring CombatStyleLabel(const EnemyEntry& entry) {
    return entry.combat_label.empty() ? ComputeCombatStyleLabel(entry)
                                      : entry.combat_label;
}

std::wstring FamilyLabel(const EnemyEntry& entry) {
    return entry.family_label.empty() ? ComputeFamilyLabel(entry)
                                      : entry.family_label;
}

std::wstring ComputeThreatLabel(const EnemyEntry& entry) {
    if (entry.category == L"头目" || entry.boss) return L"高（头目）";
    if (entry.category == L"小头目") return L"中高（小头目）";
    if (entry.hp <= 0.0) return L"未缓存";
    if (entry.hp >= 80.0) return L"高（估算）";
    if (entry.hp >= 35.0) return L"中高（估算）";
    if (entry.hp >= 15.0) return L"中（估算）";
    return L"低（估算）";
}

std::wstring ThreatLabel(const EnemyEntry& entry) {
    return entry.threat_label.empty() ? ComputeThreatLabel(entry)
                                      : entry.threat_label;
}

void PopulateDerivedInfo(EnemyEntry& entry) {
    PopulateAreaInfo(entry);
    entry.combat_label = ComputeCombatStyleLabel(entry);
    entry.family_label = ComputeFamilyLabel(entry);
    entry.threat_label = ComputeThreatLabel(entry);
    entry.search_index = text::Lowercase(
        entry.name + L"\n" + entry.english_name + L"\n" + entry.category + L"\n" +
        entry.behavior + L"\n" + entry.description + L"\n" +
        entry.entity_tag + L"\n" + entry.entity_tips + L"\n" +
        entry.special_drop + L"\n" + entry.entity_source + L"\n" +
        entry.combat_label + L"\n" + entry.family_label + L"\n" +
        entry.area_label + L"\n" + entry.threat_label + L"\n" +
        entry.room_area_label + L"\n" + entry.room_area_detail + L"\n" +
        entry.room_types + L"\n" + entry.room_stages + L"\n" +
        std::to_wstring(entry.type) + L"." + std::to_wstring(entry.variant) + L"." +
        std::to_wstring(entry.subtype));
}

void ResolveRelatedAreas(std::vector<EnemyEntry>& entries) {
    // Resolve only explicit colour variants. Equal type IDs alone do not
    // establish a location relationship (they also include projectiles).
    const auto original = entries;
    for (EnemyEntry& entry : entries) {
        if (AreaLabel(entry) != L"资料未标注") continue;
        const auto suffix = entry.name.find(L"【");
        if (entry.subtype > 0 && suffix != std::wstring::npos &&
            entry.name.find(L"色变异】", suffix) != std::wstring::npos) {
            const auto base = std::find_if(original.begin(), original.end(),
                [&](const EnemyEntry& candidate) {
                    return candidate.type == entry.type &&
                        candidate.variant == entry.variant && candidate.subtype == 0 &&
                        candidate.name == entry.name.substr(0, suffix);
                });
            if (base != original.end() && AreaLabel(*base) != L"资料未标注") {
                entry.area_label = AreaLabel(*base);
                entry.area_detail = L"同主体变种，参考“" + base->name + L"”：" +
                    AreaDetailLabel(*base) + L"（非独立房间记录）";
            }
        }
        if (AreaLabel(entry) == L"资料未标注") {
            const std::wstring prose = entry.behavior + L"\n" + entry.description;
            // These are statements about how this entity itself is created,
            // not a generic occurrence of the verb 'summon' in attack prose.
            const auto by = prose.find(entry.name + L"由实体 ");
            const auto only_by = prose.find(entry.name + L"通常仅由实体 ");
            const auto item = prose.find(entry.name + L"仅能通过");
            const auto console = prose.find(entry.name + L"只能通过在控制台");
            const auto start = std::min({by, only_by, item, console});
            if (start != std::wstring::npos) {
                const auto end = prose.find_first_of(L"。\r\n", start);
                entry.area_label = L"家/特殊（召唤或事件）";
                entry.area_detail = prose.substr(start,
                    end == std::wstring::npos ? end : end - start);
            }
        }
        entry.search_index += L"\n" + text::Lowercase(
            AreaLabel(entry) + L"\n" + AreaDetailLabel(entry));
    }
}

std::vector<std::wstring> CombatFilterLabels() {
    return {kCombatFilters.begin(), kCombatFilters.end()};
}

std::vector<std::wstring> FamilyFilterLabels() {
    return {kFamilyFilters.begin(), kFamilyFilters.end()};
}

std::vector<std::wstring> AreaFilterLabels() {
    return {kAreaFilters.begin(), kAreaFilters.end()};
}

std::wstring CombatFilterLabel(int selection) {
    return selection >= 0 && selection < static_cast<int>(kCombatFilters.size())
        ? kCombatFilters[static_cast<std::size_t>(selection)] : kCombatFilters[0];
}

std::wstring FamilyFilterLabel(int selection) {
    return selection >= 0 && selection < static_cast<int>(kFamilyFilters.size())
        ? kFamilyFilters[static_cast<std::size_t>(selection)] : kFamilyFilters[0];
}

std::wstring AreaFilterLabel(int selection) {
    return selection >= 0 && selection < static_cast<int>(kAreaFilters.size())
        ? kAreaFilters[static_cast<std::size_t>(selection)] : kAreaFilters[0];
}

std::vector<std::size_t> FilterResults(const std::vector<EnemyEntry>& database,
                                       int category_selection, std::wstring_view query,
                                       int combat_selection, int family_selection,
                                       int area_selection) {
    const std::wstring normalized_query = text::Lowercase(std::wstring(query));
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < database.size(); ++index) {
        const EnemyEntry& entry = database[index];
        const std::wstring combat_label = CombatStyleLabel(entry);
        const std::wstring family_label = FamilyLabel(entry);
        const std::wstring area_label = AreaLabel(entry);
        const std::wstring threat_label = ThreatLabel(entry);
        bool category_matches = true;
        switch (category_selection) {
        case 1: category_matches = entry.category == L"怪物"; break;
        case 2: category_matches = entry.category == L"小头目"; break;
        case 3: category_matches = entry.category == L"头目"; break;
        default: break;
        }
        if (!category_matches) continue;
        if (combat_selection > 0 &&
            combat_label != CombatFilterLabel(combat_selection)) continue;
        if (family_selection > 0 &&
            family_label != FamilyFilterLabel(family_selection)) continue;
        if (area_selection > 0) {
            const std::wstring wanted = AreaFilterLabel(area_selection);
            if (wanted == kAreaFilters.back()) {
                if (area_label != wanted) continue;
            } else if (area_label.find(wanted) == std::wstring::npos) {
                continue;
            }
        }
        const std::wstring haystack = (entry.search_index.empty()
            ? text::Lowercase(entry.name + L"\n" + entry.english_name + L"\n" +
                entry.category + L"\n" + combat_label + L"\n" + family_label + L"\n" +
                area_label + L"\n" + threat_label + L"\n" +
                std::to_wstring(entry.type) + L"." + std::to_wstring(entry.variant) + L"." +
                std::to_wstring(entry.subtype))
            : entry.search_index) + L"\n" + text::PinyinInitials(entry.name);
        if (text::MatchesMultiTokenSearch(haystack, normalized_query)) {
            result.push_back(index);
        }
    }
    return result;
}

} // namespace isaac_lens::controller::enemies
