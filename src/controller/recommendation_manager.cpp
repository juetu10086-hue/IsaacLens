#include "recommendation_manager.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string_view>
#include <system_error>

namespace isaac_lens::controller::recommendation {

namespace {

enum class ContextComponent {
    synergy,
    character,
    attribute,
    stage,
    resource,
};

void AddContextReason(ContextScore& result, int score, int rank,
                      const std::wstring& lead, const std::wstring& reason,
                      ContextComponent component) {
    result.value += score;
    switch (component) {
    case ContextComponent::synergy: result.synergy += score; break;
    case ContextComponent::character: result.character += score; break;
    case ContextComponent::attribute: result.attribute += score; break;
    case ContextComponent::stage: result.stage += score; break;
    case ContextComponent::resource: result.resource += score; break;
    }
    if (rank < result.group_rank) {
        result.group_rank = rank;
        if (score > 0 && !lead.empty()) result.lead = lead;
    } else if (result.lead.empty() && score > 0) {
        result.lead = lead;
    }
    if (!reason.empty()) result.reasons.push_back(reason);
}

std::wstring TransformationLabel(const std::wstring& tag) {
    if (tag == L"guppy") return L"猫套";
    if (tag == L"mushroom") return L"蘑菇套";
    if (tag == L"syringe") return L"药剂套";
    if (tag == L"book") return L"书虫";
    if (tag == L"mom") return L"妈妈套";
    if (tag == L"spider") return L"蜘蛛宝宝";
    if (tag == L"fly") return L"苍蝇套";
    return tag;
}

std::wstring Utf8ToWide(std::string_view value) {
    if (value.empty()) return L"";
    const int length = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) return L"";
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                        static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::vector<std::string> SplitTabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', begin);
        fields.push_back(line.substr(
            begin, tab == std::string::npos ? tab : tab - begin));
        if (tab == std::string::npos) break;
        begin = tab + 1;
    }
    return fields;
}

bool ParseInt(std::string_view text, int& value) {
    if (text.empty()) return false;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc{} && result.ptr == end;
}

RecommendationRuleKind ParseRuleKind(std::string_view value, bool& valid) {
    if (value == "synergy") return RecommendationRuleKind::synergy;
    if (value == "risk") return RecommendationRuleKind::risk;
    valid = false;
    return RecommendationRuleKind::synergy;
}

RiskLevel ParseRiskLevel(std::string_view value, bool& valid) {
    if (value.empty() || value == "none") return RiskLevel::none;
    if (value == "information") return RiskLevel::information;
    if (value == "conflict") return RiskLevel::conflict;
    if (value == "high") return RiskLevel::high;
    if (value == "fatal") return RiskLevel::fatal;
    valid = false;
    return RiskLevel::none;
}

EvidenceConfidence ParseConfidence(std::string_view value, bool& valid) {
    if (value == "inferred") return EvidenceConfidence::inferred;
    if (value == "documented") return EvidenceConfidence::documented;
    if (value == "verified") return EvidenceConfidence::verified;
    valid = false;
    return EvidenceConfidence::documented;
}

bool RuleMatchesContext(const SynergyRule& rule,
                        const RecommendationContext& context) {
    if (rule.player_type >= 0) {
        if (context.player == nullptr ||
            (context.player->flags & isaac_lens::player_state_type) == 0 ||
            context.player->player_type != rule.player_type) return false;
    }
    if (rule.min_stage > 0 || rule.max_stage > 0 || rule.room_type >= 0) {
        if (!context.game_context_available) return false;
        if (rule.min_stage > 0 && context.stage < rule.min_stage) return false;
        if (rule.max_stage > 0 && context.stage > rule.max_stage) return false;
        if (rule.room_type >= 0 && context.room_type != rule.room_type) return false;
    }
    return true;
}

int RiskPenalty(RiskLevel level) noexcept {
    switch (level) {
    case RiskLevel::none:
    case RiskLevel::information: return 0;
    case RiskLevel::conflict: return -8;
    case RiskLevel::high: return -24;
    case RiskLevel::fatal: return -100;
    }
    return 0;
}

int BaseScoreForQuality(int quality) noexcept {
    constexpr std::array<int, 5> scores{6, 12, 18, 25, 32};
    return quality >= 0 && quality < static_cast<int>(scores.size())
        ? scores[static_cast<std::size_t>(quality)] : 10;
}

RiskAssessment RuleRiskForItem(int item_id,
                               const RecommendationContext& context,
                               const ItemEffectMap& effects,
                               const std::vector<SynergyRule>& rules) {
    RiskAssessment result;
    const auto profile = effects.find(item_id);
    if (profile != effects.end()) {
        result.level = profile->second.base_risk;
        if (result.level != RiskLevel::none) result.reason = profile->second.note;
        if (profile->second.effects.contains(L"delayed_death")) {
            result.level = context.extra_lives > 0
                ? RiskLevel::high : RiskLevel::fatal;
            result.reason = context.extra_lives > 0
                ? L"该道具会延迟杀死角色；当前额外生命只能降低而不能消除风险。"
                : L"该道具会延迟杀死角色，当前没有读取到额外生命容错。";
        } else if (context.low_survival &&
                   profile->second.effects.contains(L"self_damage") &&
                   static_cast<int>(result.level) <
                       static_cast<int>(RiskLevel::high)) {
            result.level = RiskLevel::high;
            result.reason = L"当前生命储备较低，这件道具会主动造成自伤。";
        }
    }
    for (const auto& rule : rules) {
        if (rule.kind != RecommendationRuleKind::risk ||
            rule.partner != item_id || !RuleMatchesContext(rule, context)) continue;
        if (static_cast<int>(rule.risk_level) > static_cast<int>(result.level)) {
            result.level = rule.risk_level;
            result.reason = rule.reason;
        }
    }
    return result;
}

void ApplyRisk(RecommendationEntry& entry, const RiskAssessment& risk) {
    if (static_cast<int>(risk.level) <= static_cast<int>(entry.risk_level)) return;
    entry.breakdown.risk -= RiskPenalty(entry.risk_level);
    entry.risk_level = risk.level;
    entry.risk = static_cast<int>(risk.level) >=
        static_cast<int>(RiskLevel::conflict);
    entry.breakdown.risk = RiskPenalty(risk.level);
    if (!risk.reason.empty()) entry.reasons.push_back(risk.reason);
}

void FinalizeScore(RecommendationEntry& entry) {
    entry.score = std::clamp(entry.breakdown.Total(), 1, 100);
}

void ApplyContextBreakdown(ScoreBreakdown& breakdown, const ContextScore& contextual) {
    breakdown.synergy += std::clamp(contextual.synergy, -15, 25);
    breakdown.character += std::clamp(contextual.character, -20, 20);
    breakdown.attribute += std::clamp(contextual.attribute, -16, 24);
    breakdown.stage += std::clamp(contextual.stage, -18, 18);
    breakdown.resource += std::clamp(contextual.resource, -12, 18);
}

} // namespace

std::size_t LoadRules(const std::filesystem::path& source,
                      std::vector<SynergyRule>& destination,
                      std::wstring& version,
                      std::vector<std::wstring>& diagnostics) {
    std::ifstream file(source, std::ios::binary);
    destination.clear();
    diagnostics.clear();
    version.clear();
    if (!file) {
        diagnostics.push_back(L"未找到推荐规则文件，将使用内置降级规则。");
        return 0;
    }

    std::unordered_set<std::string> ids;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '#') {
            constexpr std::string_view marker = "# version=";
            if (line.rfind(marker, 0) == 0)
                version = Utf8ToWide(std::string_view(line).substr(marker.size()));
            continue;
        }
        const auto fields = SplitTabs(line);
        if (fields[0] == "id") continue;
        if (fields.size() != 14) {
            diagnostics.push_back(L"规则第 " + std::to_wstring(line_number) +
                                  L" 行字段数量不是 14，已跳过。");
            continue;
        }
        SynergyRule rule;
        rule.id = fields[0];
        bool valid = !rule.id.empty() && ids.insert(rule.id).second;
        rule.kind = ParseRuleKind(fields[1], valid);
        valid = ParseInt(fields[2], rule.trigger) && valid;
        valid = ParseInt(fields[3], rule.partner) && valid;
        valid = ParseInt(fields[4], rule.player_type) && valid;
        valid = ParseInt(fields[5], rule.min_stage) && valid;
        valid = ParseInt(fields[6], rule.max_stage) && valid;
        valid = ParseInt(fields[7], rule.room_type) && valid;
        valid = ParseInt(fields[8], rule.score_modifier) && valid;
        rule.risk_level = ParseRiskLevel(fields[9], valid);
        rule.confidence = ParseConfidence(fields[10], valid);
        rule.source = Utf8ToWide(fields[11]);
        rule.reason = Utf8ToWide(fields[12]);
        const std::wstring enabled = Utf8ToWide(fields[13]);
        if (enabled != L"1") continue;
        if (rule.partner <= 0 || rule.reason.empty() ||
            (rule.kind == RecommendationRuleKind::synergy &&
             (rule.trigger <= 0 || rule.trigger == rule.partner)) ||
            rule.player_type < -1 || rule.min_stage < 0 || rule.max_stage < 0 ||
            (rule.max_stage > 0 && rule.max_stage < rule.min_stage) ||
            rule.room_type < -1 || rule.score_modifier < -100 ||
            rule.score_modifier > 100) {
            valid = false;
        }
        if (!valid) {
            diagnostics.push_back(L"规则第 " + std::to_wstring(line_number) +
                                  L" 行内容无效或 ID 重复，已跳过。");
            continue;
        }
        destination.push_back(std::move(rule));
    }
    if (version.empty()) version = L"未标注";
    return destination.size();
}

std::vector<SynergyRule> BuiltInRules() {
    const auto synergy = [](const char* id, int trigger, int partner,
                            int score, const wchar_t* reason) {
        SynergyRule rule;
        rule.id = id;
        rule.trigger = trigger;
        rule.partner = partner;
        rule.score_modifier = score;
        rule.confidence = EvidenceConfidence::documented;
        rule.reason = reason;
        rule.source = L"内置降级规则";
        return rule;
    };
    return {
        synergy("apple_luck", 443, 46, 24, L"幸运提升能让苹果等幸运触发型泪弹效果更稳定。"),
        synergy("dr_fetus_pyromaniac", 52, 223, 38, L"纵火狂可把自己的爆炸转化为治疗，显著降低胎儿博士的风险。"),
        synergy("ipecac_pyromaniac", 149, 223, 38, L"纵火狂能抵消吐根造成的自伤风险。"),
        synergy("dr_fetus_host_hat", 52, 375, 34, L"寄居骷髅帽提供爆炸免疫，适合爆炸流。"),
        synergy("ipecac_host_hat", 149, 375, 34, L"寄居骷髅帽提供爆炸免疫，适合吐根。"),
        synergy("gnawed_leaf_cube", 210, 100, 30, L"啃骨叶静止无敌时，自动攻击跟班仍可持续造成伤害。"),
        synergy("soy_milk_libra", 330, 358, 34, L"天秤会重新分配豆浆的大量射速收益，形成强力属性组合。"),
        synergy("soy_milk_rock_bottom", 330, 562, 36, L"谷底石会保留豆浆带来的正面射速，同时限制负面属性覆盖。"),
        synergy("brimstone_sacred_heart", 118, 182, 32, L"圣心提供高伤害和追踪，让硫磺火更稳定。"),
        synergy("knife_brimstone", 114, 118, 34, L"妈妈的菜刀与硫磺火具有特殊复合攻击效果。"),
        synergy("tiny_planet_coal", 233, 132, 28, L"小小星球延长泪弹停留时间，可充分叠加煤块伤害。"),
        synergy("c_section_sacred_heart", 678, 182, 34, L"圣心的追踪和伤害非常适合剖腹产的胎儿弹。"),
        synergy("twenty_twenty_mutant_spider", 245, 153, 28, L"20/20 与变异蜘蛛组合能进一步增加正面弹幕覆盖。"),
    };
}

std::size_t LoadItemEffects(const std::filesystem::path& source,
                            ItemEffectMap& destination,
                            std::wstring& version,
                            std::vector<std::wstring>& diagnostics) {
    std::ifstream file(source, std::ios::binary);
    destination.clear();
    diagnostics.clear();
    version.clear();
    if (!file) {
        diagnostics.push_back(L"未找到结构化道具效果文件，将使用内置降级效果表。");
        return 0;
    }
    const std::unordered_map<std::string_view, std::wstring> allowed{
        {"damage_up", L"damage_up"}, {"tears_up", L"tears_up"}, {"range_up", L"range_up"},
        {"speed_up", L"speed_up"}, {"luck_up", L"luck_up"}, {"shot_speed_up", L"shot_speed_up"},
        {"shot_speed_down", L"shot_speed_down"}, {"health_up", L"health_up"}, {"flight", L"flight"},
        {"shield", L"shield"}, {"homing", L"homing"}, {"spectral", L"spectral"},
        {"piercing", L"piercing"}, {"explosive", L"explosive"}, {"self_damage", L"self_damage"},
        {"delayed_death", L"delayed_death"}, {"coins", L"coins"}, {"bombs", L"bombs"},
        {"keys", L"keys"}, {"active_charge", L"active_charge"}, {"revive", L"revive"},
        {"attack_override", L"attack_override"}, {"random_stats", L"random_stats"},
    };
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(file, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line[0] == '#') {
            constexpr std::string_view marker = "# version=";
            if (line.rfind(marker, 0) == 0)
                version = Utf8ToWide(std::string_view(line).substr(marker.size()));
            continue;
        }
        const auto fields = SplitTabs(line);
        if (fields[0] == "item_id") continue;
        if (fields.size() != 6) {
            diagnostics.push_back(L"效果表第 " + std::to_wstring(line_number) +
                                  L" 行字段数量不是 6，已跳过。");
            continue;
        }
        int item_id = 0;
        bool valid = ParseInt(fields[0], item_id) && item_id > 0;
        ItemEffectProfile profile;
        const std::string_view effect_view(fields[1]);
        std::size_t pos = 0;
        while (pos < effect_view.size()) {
            while (pos < effect_view.size() && (effect_view[pos] == ' ' || effect_view[pos] == '\t' ||
                   effect_view[pos] == '\r' || effect_view[pos] == '\n')) {
                ++pos;
            }
            const std::size_t start = pos;
            while (pos < effect_view.size() && effect_view[pos] != ' ' && effect_view[pos] != '\t' &&
                   effect_view[pos] != '\r' && effect_view[pos] != '\n') {
                ++pos;
            }
            if (pos > start) {
                const auto found = allowed.find(effect_view.substr(start, pos - start));
                if (found == allowed.end()) valid = false;
                else profile.effects.insert(found->second);
            }
        }
        profile.base_risk = ParseRiskLevel(fields[2], valid);
        profile.source = Utf8ToWide(fields[3]);
        profile.note = Utf8ToWide(fields[4]);
        const bool enabled = fields[5] == "1";
        if (!enabled) continue;
        if (!valid || profile.effects.empty() || profile.source.empty() ||
            !destination.emplace(item_id, std::move(profile)).second) {
            diagnostics.push_back(L"效果表第 " + std::to_wstring(line_number) +
                                  L" 行内容无效、标签未知或 ID 重复，已跳过。");
        }
    }
    if (version.empty()) version = L"未标注";
    return destination.size();
}

ItemEffectMap BuiltInItemEffects() {
    ItemEffectMap result;
    const auto add = [&](int item_id, std::initializer_list<const wchar_t*> effects,
                         RiskLevel risk, const wchar_t* note) {
        ItemEffectProfile profile;
        for (const wchar_t* effect : effects) profile.effects.insert(effect);
        profile.base_risk = risk;
        profile.source = L"内置降级效果表";
        profile.note = note;
        result.emplace(item_id, std::move(profile));
    };
    add(1, {L"tears_up"}, RiskLevel::none, L"射速提升。");
    add(12, {L"damage_up", L"speed_up", L"range_up", L"health_up"}, RiskLevel::none, L"多项属性提升。");
    add(14, {L"speed_up", L"range_up"}, RiskLevel::none, L"移速与射程提升。");
    add(17, {L"keys"}, RiskLevel::none, L"立即补充钥匙。");
    add(18, {L"coins"}, RiskLevel::none, L"立即补充硬币。");
    add(20, {L"flight"}, RiskLevel::none, L"提供飞行。");
    add(29, {L"range_up"}, RiskLevel::none, L"射程提升。");
    add(30, {L"range_up"}, RiskLevel::none, L"射程提升。");
    add(31, {L"range_up"}, RiskLevel::none, L"射程提升。");
    add(46, {L"luck_up"}, RiskLevel::none, L"幸运提升。");
    add(52, {L"attack_override", L"explosive", L"self_damage"}, RiskLevel::information, L"爆炸攻击存在自伤可能。");
    add(63, {L"active_charge"}, RiskLevel::none, L"扩展主动充能。");
    add(81, {L"revive"}, RiskLevel::information, L"提供复活，但会改变心之容器。");
    add(82, {L"speed_up", L"flight"}, RiskLevel::none, L"提供移速和飞行。");
    add(101, {L"damage_up", L"tears_up", L"speed_up", L"range_up", L"health_up"}, RiskLevel::none, L"全属性提升。");
    add(114, {L"attack_override"}, RiskLevel::information, L"会改变主要攻击方式。");
    add(116, {L"active_charge"}, RiskLevel::none, L"改善主动道具充能。");
    add(118, {L"attack_override"}, RiskLevel::information, L"会改变主要攻击方式。");
    add(126, {L"self_damage"}, RiskLevel::high, L"使用时会主动造成伤害。");
    add(131, {L"bombs"}, RiskLevel::none, L"持续生成炸弹。");
    add(135, {L"self_damage", L"coins"}, RiskLevel::high, L"以生命换取硬币。");
    add(143, {L"speed_up", L"shot_speed_up"}, RiskLevel::none, L"移速与弹速提升。");
    add(149, {L"damage_up", L"attack_override", L"explosive", L"self_damage", L"shot_speed_down"}, RiskLevel::information, L"爆炸泪弹存在自伤可能。");
    add(181, {L"flight", L"speed_up"}, RiskLevel::none, L"提供飞行和移速。");
    add(182, {L"damage_up", L"health_up", L"homing"}, RiskLevel::none, L"高伤害、生命与追踪。");
    add(185, {L"flight", L"spectral"}, RiskLevel::none, L"提供飞行和灵体泪弹。");
    add(186, {L"self_damage"}, RiskLevel::high, L"使用时会主动造成伤害。");
    add(190, {L"bombs"}, RiskLevel::none, L"立即补充炸弹。");
    add(199, {L"keys"}, RiskLevel::none, L"补充钥匙并强化箱子。");
    add(205, {L"active_charge", L"self_damage"}, RiskLevel::conflict, L"以生命为主动道具充能。");
    add(227, {L"coins"}, RiskLevel::none, L"提供持续硬币来源。");
    add(240, {L"random_stats"}, RiskLevel::information, L"属性变化具有随机性。");
    add(313, {L"shield"}, RiskLevel::none, L"每个房间提供一次护盾。");
    add(356, {L"active_charge"}, RiskLevel::none, L"强化主动道具使用效果。");
    add(475, {L"delayed_death"}, RiskLevel::fatal, L"使用后会延迟杀死角色。");
    add(603, {L"active_charge"}, RiskLevel::none, L"补充主动充能与电池。");
    add(647, {L"active_charge"}, RiskLevel::none, L"通过伤害敌人为主动道具充能。");
    add(678, {L"attack_override"}, RiskLevel::information, L"会改变主要攻击方式。");
    add(713, {L"self_damage"}, RiskLevel::high, L"非堕化夏娃使用时会消耗生命。");
    return result;
}

const wchar_t* RiskLevelLabel(RiskLevel level) noexcept {
    switch (level) {
    case RiskLevel::none: return L"无";
    case RiskLevel::information: return L"提醒";
    case RiskLevel::conflict: return L"一般冲突";
    case RiskLevel::high: return L"高风险";
    case RiskLevel::fatal: return L"致命";
    }
    return L"未知";
}

RecommendationContext BuildContext(
    const isaac_lens::PlayerState* player,
    const std::vector<isaac_lens::CollectibleStack>& collectibles,
    const std::unordered_map<int, ItemMetadata>& metadata,
    const TagReader& read_tags,
    const RangeDisplayReader& range_display,
    const RecommendationGameContext* game_context) {
    RecommendationContext context;
    context.player = player;
    if (game_context != nullptr && game_context->available) {
        context.game_context_available = true;
        context.stage = game_context->stage;
        context.stage_type = game_context->stage_type;
        context.room_type = game_context->room_type;
        context.difficulty = game_context->difficulty;
    }
    std::unordered_map<std::wstring, int> tag_counts;
    for (const auto& stack : collectibles) {
        const auto metadata_it = metadata.find(stack.item_id);
        if (metadata_it == metadata.end()) continue;
        if (metadata_it->second.type == L"familiar") ++context.familiar_count;
        const auto tags = read_tags ? read_tags(stack.item_id)
                                    : std::unordered_set<std::wstring>{};
        for (const auto& tag : tags) ++tag_counts[tag];
    }
    constexpr std::array<const wchar_t*, 7> transformations{
        L"guppy", L"mushroom", L"syringe", L"book", L"mom", L"spider", L"fly",
    };
    for (const wchar_t* tag : transformations) {
        const auto found = tag_counts.find(tag);
        context.transformation_progress[tag] = found == tag_counts.end() ? 0 : found->second;
    }
    if (context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_properties) != 0) {
        context.stats_available = true;
        context.tear_rate = context.player->max_fire_delay > -0.99f
            ? 30.0f / (context.player->max_fire_delay + 1.0f) : 0.0f;
        context.shot_speed = context.player->shot_speed;
        context.tear_height = context.player->tear_height;
        context.low_damage = context.player->damage < 3.5f;
        context.low_tears = context.tear_rate < 2.5f;
        context.low_move_speed = context.player->move_speed < 1.0f;
        context.range_display_value = range_display
            ? range_display(context.player->tear_range)
            : static_cast<double>(context.player->tear_range);
        context.low_range = context.range_display_value < 7.5;
        context.low_luck = context.player->luck < 0.0f;
        context.near_tears_cap = context.tear_rate >= 5.0f;
        context.near_move_speed_cap = context.player->move_speed >= 1.9f;
    }
    if (context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_health) != 0) {
        context.health_available = true;
        // Hearts and soul hearts are reported in half-heart units.  Black
        // hearts are included in soul_hearts, so do not count them twice.
        context.total_health_half_units =
            (std::max)(0, context.player->hearts) +
            (std::max)(0, context.player->soul_hearts) +
            (std::max)(0, context.player->bone_hearts) * 2;
        context.low_survival = context.total_health_half_units <= 4;
    }
    if (context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_resources) != 0) {
        context.resources_available = true;
        context.coins = context.player->coins;
        context.bombs = context.player->bombs;
        context.keys = context.player->keys;
    }
    if (context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_combat) != 0) {
        context.combat_available = true;
        const auto has_weapon = [&](int type) {
            return (context.player->weapon_type_mask &
                    (1u << static_cast<unsigned int>(type - 1))) != 0;
        };
        context.can_fly = (context.player->combat_flags &
                           isaac_lens::player_combat_can_fly) != 0;
        if (has_weapon(10)) context.flow = L"骨系近战";
        else if (has_weapon(2)) context.flow = L"硫磺火";
        else if (has_weapon(5) || has_weapon(14)) context.flow = L"爆炸";
        else if (has_weapon(3) || has_weapon(9)) context.flow = L"科技";
    }
    if (context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_slots) != 0) {
        context.slots_available = true;
        context.primary_active_occupied = context.player->active_items[0] > 0;
        for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
            if (context.player->active_items[slot] > 0) ++context.active_item_count;
            context.total_active_charge +=
                (std::max)(0, context.player->active_charges[slot]) +
                (std::max)(0, context.player->battery_charges[slot]);
        }
    }
    if (context.player != nullptr) {
        context.extra_lives = (std::max)(0, context.player->extra_lives);
    }
    if (context.flow == L"通用") {
        if (context.familiar_count >= 3) context.flow = L"跟班";
        else if (tag_counts[L"explosive"] + tag_counts[L"bob"] >= 2) context.flow = L"爆炸";
        else if (tag_counts[L"tech"] >= 2) context.flow = L"科技";
        else if (tag_counts[L"book"] >= 2) context.flow = L"书本主动";
        else context.flow = L"泪弹输出";
    }
    return context;
}

ContextScore ScoreContext(
    int item_id,
    const RecommendationContext& context,
    const std::unordered_map<int, ItemMetadata>& metadata,
    const ItemEffectMap& effects,
    const TagReader& read_tags) {
    ContextScore result;
    const auto tags = read_tags ? read_tags(item_id)
                                : std::unordered_set<std::wstring>{};
    const auto metadata_it = metadata.find(item_id);
    const int quality = metadata_it == metadata.end() ? -1 : metadata_it->second.quality;
    const auto effect_it = effects.find(item_id);
    const auto has_tag = [&](const wchar_t* tag) { return tags.contains(tag); };
    const auto has_effect = [&](const wchar_t* effect) {
        return effect_it != effects.end() && effect_it->second.effects.contains(effect);
    };
    if ((context.stats_available || context.low_tears) &&
        context.low_tears && (has_effect(L"tears_up") || has_tag(L"tearsup")))
        AddContextReason(result, 16, 1, L"补足短板：当前射速偏低，这件道具带有射速提升。", L"补射速", ContextComponent::attribute);
    if ((context.stats_available || context.low_damage) &&
        context.low_damage &&
        (has_effect(L"damage_up") || (has_tag(L"offensive") && quality >= 3)))
        AddContextReason(result, 9, 1, L"补足短板：当前伤害偏低，优先考虑高品质输出。", L"补伤害", ContextComponent::attribute);
    if ((context.stats_available || context.low_move_speed) &&
        context.low_move_speed && has_effect(L"speed_up"))
        AddContextReason(result, 15, 1, L"补足短板：当前移速偏低。", L"补移速", ContextComponent::attribute);
    if ((context.stats_available || context.low_range) &&
        context.low_range && has_effect(L"range_up"))
        AddContextReason(result, 13, 1, L"补足短板：当前射程偏低。", L"补射程", ContextComponent::attribute);
    if ((context.stats_available || context.low_luck) &&
        context.low_luck && has_effect(L"luck_up"))
        AddContextReason(result, 12, 1, L"补足短板：当前幸运为负。", L"补幸运", ContextComponent::attribute);
    if ((context.health_available || context.low_survival) &&
        context.low_survival && (has_effect(L"health_up") || has_tag(L"food")))
        AddContextReason(result, 13, 2, L"生存补强：当前生命储备偏低。", L"补生命", ContextComponent::attribute);
    if ((context.stats_available || context.near_tears_cap) &&
        context.near_tears_cap && (has_effect(L"tears_up") || has_tag(L"tearsup")))
        AddContextReason(result, -8, 6, L"上限提醒：当前射速已经很高。", L"射速收益可能折损", ContextComponent::attribute);
    if ((context.stats_available || context.near_move_speed_cap) &&
        context.near_move_speed_cap && has_effect(L"speed_up"))
        AddContextReason(result, -8, 6, L"上限提醒：当前移速接近上限。", L"移速收益可能折损", ContextComponent::attribute);
    if (context.stats_available && context.shot_speed < 0.8f &&
        has_effect(L"shot_speed_up"))
        AddContextReason(result, 7, 2, L"补足短板：当前弹速偏低。", L"补弹速", ContextComponent::attribute);
    if (context.stats_available && context.shot_speed > 1.5f &&
        has_effect(L"shot_speed_up"))
        AddContextReason(result, -3, 6, L"上限提醒：当前弹速已经较高。", L"弹速收益较低", ContextComponent::attribute);
    if (context.can_fly && has_effect(L"flight"))
        AddContextReason(result, -7, 6, L"能力重复：当前已经拥有飞行，新增飞行的边际收益较低。", L"飞行重复", ContextComponent::attribute);
    else if (context.combat_available && !context.can_fly && has_effect(L"flight"))
        AddContextReason(result, 8, 3, L"能力补强：当前没有飞行能力。", L"获得飞行", ContextComponent::attribute);
    if (context.low_survival && has_effect(L"shield"))
        AddContextReason(result, 15, 1, L"生存补强：当前生命较低，护盾能提高容错。", L"护盾保命", ContextComponent::attribute);
    if (context.low_survival && has_effect(L"revive"))
        AddContextReason(result, 10, 2, L"生存补强：当前生命较低，额外复活能提高容错。", L"复活保命", ContextComponent::attribute);
    if (context.extra_lives > 0 && has_effect(L"revive"))
        AddContextReason(result, -4, 6, L"能力重复：当前已经拥有额外生命。", L"复活收益递减", ContextComponent::attribute);

    const int player_type = context.player != nullptr &&
        (context.player->flags & isaac_lens::player_state_type) != 0
        ? context.player->player_type : -1;
    const auto is_familiar = metadata_it != metadata.end() &&
        metadata_it->second.type == L"familiar";
    if ((player_type == 13 || player_type == 32) &&
        (has_tag(L"baby") || is_familiar))
        AddContextReason(result, 14, 2, L"角色适配：莉莉丝更擅长放大跟班收益。", L"莉莉丝适配", ContextComponent::character);
    if ((player_type == 10 || player_type == 31) &&
        (has_effect(L"revive") || has_effect(L"shield")))
        AddContextReason(result, 20, 2, L"角色适配：游魂优先考虑可靠的保命层。", L"游魂保命", ContextComponent::character);
    if ((player_type == 10 || player_type == 31) && has_tag(L"food"))
        AddContextReason(result, -14, 6, L"角色提醒：常规红心道具对游魂收益很低。", L"角色收益较低", ContextComponent::character);
    if ((player_type == 14 || player_type == 33) && has_tag(L"food"))
        AddContextReason(result, -10, 6, L"角色提醒：店主不使用常规红心容器。", L"角色收益较低", ContextComponent::character);
    if ((player_type == 18 || player_type == 36) &&
        (has_tag(L"book") || has_tag(L"battery")))
        AddContextReason(result, 12, 2, L"角色适配：伯大尼能充分利用主动与充能体系。", L"伯大尼适配", ContextComponent::character);
    if ((player_type == 7 || player_type == 28) &&
        has_effect(L"range_up"))
        AddContextReason(result, 11, 2, L"角色适配：阿撒泻勒需要射程改善近距离攻击。", L"阿撒泻勒适配", ContextComponent::character);
    if (player_type == 21) {
        if (quality >= 3)
            AddContextReason(result, 8, 2, L"角色适配：堕化以撒的有限槽位更看重单格质量。", L"高槽位价值", ContextComponent::character);
        else if (quality <= 1)
            AddContextReason(result, -8, 6, L"角色提醒：有限槽位不宜长期占用低品质道具。", L"槽位价值偏低", ContextComponent::character);
    }
    const bool active_item = metadata_it != metadata.end() &&
        metadata_it->second.type == L"active";
    if (context.slots_available && context.primary_active_occupied && active_item) {
        if (quality <= 2)
            AddContextReason(result, -9, 6, L"槽位提醒：主主动槽已占用，低品质主动道具替换价值有限。", L"主动槽已占用", ContextComponent::character);
        else
            AddContextReason(result, -3, 6, L"槽位提醒：主主动槽已占用，需要考虑替换成本。", L"主动槽替换", ContextComponent::character);
    }
    if (context.slots_available && context.active_item_count > 0 &&
        has_effect(L"active_charge"))
        AddContextReason(result, 9, 3, L"槽位适配：当前携带主动道具，充能类效果可以直接发挥作用。", L"主动充能适配", ContextComponent::character);

    if (context.flow == L"跟班" && is_familiar)
        AddContextReason(result, 10, 4, L"流派适配：当前是跟班流。", L"跟班流", ContextComponent::synergy);
    else if (context.flow == L"爆炸" && (has_tag(L"explosive") || has_tag(L"bob")))
        AddContextReason(result, 10, 4, L"流派适配：当前是爆炸流。", L"爆炸流", ContextComponent::synergy);
    else if (context.flow == L"科技" && has_tag(L"tech"))
        AddContextReason(result, 10, 4, L"流派适配：当前是科技流。", L"科技流", ContextComponent::synergy);
    else if (context.flow == L"书本主动" && (has_tag(L"book") || has_tag(L"battery")))
        AddContextReason(result, 10, 4, L"流派适配：当前是书本主动流。", L"主动流", ContextComponent::synergy);
    else if ((context.flow == L"骨系近战" || context.flow == L"硫磺火") && has_tag(L"offensive"))
        AddContextReason(result, 5, 4, L"流派适配：候选与当前攻击形态同属输出向。", context.flow, ContextComponent::synergy);

    if (context.game_context_available) {
        if (context.stage <= 3) {
            if (has_tag(L"offensive") && quality >= 2)
                AddContextReason(result, 6, 4, L"阶段适配：前期优先建立稳定输出。", L"前期输出", ContextComponent::stage);
            if (has_tag(L"tearsup"))
                AddContextReason(result, 4, 4, L"阶段适配：前期射速提升能改善清房节奏。", L"前期射速", ContextComponent::stage);
        } else if (context.stage <= 6) {
            if (has_tag(L"offensive") && quality >= 3)
                AddContextReason(result, 7, 4, L"阶段适配：中期优先补强已成型的输出体系。", L"中期成型", ContextComponent::stage);
        } else {
            if (has_tag(L"offensive") && quality >= 4)
                AddContextReason(result, 9, 4, L"阶段适配：后期更看重高质量、稳定的输出收益。", L"后期输出", ContextComponent::stage);
            else if (has_tag(L"offensive") && quality >= 3)
                AddContextReason(result, 5, 4, L"阶段适配：后期优先选择收益明确的输出道具。", L"后期稳定", ContextComponent::stage);
        }
        if (context.room_type == 2 && context.resources_available &&
            context.coins >= 15 && quality >= 3) {
            AddContextReason(result, 5, 4, L"房间适配：当前在商店且硬币充足，可优先考虑高品质收益。", L"商店购买力", ContextComponent::stage);
        }
        if (context.room_type == 5) {
            if (has_tag(L"offensive") && quality >= 3)
                AddContextReason(result, 8, 4, L"房间适配：当前是头目房，稳定输出的即时价值更高。", L"头目房输出", ContextComponent::stage);
            if (context.low_survival && has_tag(L"food"))
                AddContextReason(result, 6, 3, L"房间适配：头目战前生命储备偏低，生存收益优先。", L"头目房生存", ContextComponent::stage);
        }
        if (context.room_type == 11 || context.room_type == 17) {
            if (context.low_survival && has_tag(L"food"))
                AddContextReason(result, 8, 3, L"房间适配：挑战房内生命储备偏低，优先提高容错。", L"挑战房生存", ContextComponent::stage);
            else if (has_tag(L"offensive") && quality >= 3)
                AddContextReason(result, 5, 4, L"房间适配：挑战房更需要可靠清场能力。", L"挑战房输出", ContextComponent::stage);
        }
        if ((context.difficulty == 2 || context.difficulty == 3) &&
            has_tag(L"nogreed")) {
            AddContextReason(result, -18, 6, L"难度提醒：资料标记该道具不适用于贪婪模式。", L"贪婪模式不可用", ContextComponent::stage);
        }
        if (context.stage_type >= 3) {
            if (context.low_survival &&
                (has_effect(L"health_up") || has_effect(L"shield")))
                AddContextReason(result, 4, 3, L"路线适配：忏悔路线危险度较高，当前更需要生存容错。", L"忏悔路线生存", ContextComponent::stage);
            else if (has_effect(L"damage_up") && quality >= 3)
                AddContextReason(result, 3, 4, L"路线适配：忏悔路线更看重稳定输出。", L"忏悔路线输出", ContextComponent::stage);
        }
    }

    if (context.resources_available) {
        if (context.coins <= 5 && has_effect(L"coins")) {
            if (item_id == 18)
                AddContextReason(result, 12, 3, L"资源补强：当前硬币很少，一美元可立即补满购买力。", L"补硬币", ContextComponent::resource);
            else if (item_id == 227)
                AddContextReason(result, 7, 3, L"资源补强：当前硬币偏少，小猪存钱罐可提供持续硬币来源。", L"补硬币", ContextComponent::resource);
            else
                AddContextReason(result, 5, 3, L"资源补强：当前硬币偏少，该道具能改善硬币获取。", L"补硬币", ContextComponent::resource);
        } else if (context.coins >= 50 && item_id == 202) {
            AddContextReason(result, 7, 4, L"资源适配：当前硬币充足，点金术可获得更高接触伤害。", L"硬币联动", ContextComponent::resource);
        }
        if (context.bombs <= 2 && has_effect(L"bombs")) {
            if (item_id == 190)
                AddContextReason(result, 12, 3, L"资源补强：当前炸弹不足，烟火盛宴可立即补充99个炸弹。", L"补炸弹", ContextComponent::resource);
            else if (item_id == 131)
                AddContextReason(result, 8, 3, L"资源补强：当前炸弹不足，炸弹袋可持续生成炸弹。", L"补炸弹", ContextComponent::resource);
            else
                AddContextReason(result, 5, 3, L"资源补强：当前炸弹不足，该道具能改善炸弹获取。", L"补炸弹", ContextComponent::resource);
        }
        if (context.keys <= 1 && has_effect(L"keys")) {
            if (item_id == 17)
                AddContextReason(result, 12, 3, L"资源补强：当前钥匙不足，骷髅钥匙可立即补充99个钥匙。", L"补钥匙", ContextComponent::resource);
            else if (item_id == 199)
                AddContextReason(result, 8, 3, L"资源补强：当前钥匙不足，妈妈的钥匙会补充钥匙并提高箱子收益。", L"补钥匙", ContextComponent::resource);
            else
                AddContextReason(result, 5, 3, L"资源补强：当前钥匙不足，该道具能改善钥匙获取。", L"补钥匙", ContextComponent::resource);
        }
    }

    for (const auto& [tag, progress] : context.transformation_progress) {
        if (progress <= 0 || progress >= 3 || !tags.contains(tag)) continue;
        const std::wstring label = TransformationLabel(tag);
        AddContextReason(result, progress * 6, 3,
                         L"变身进度：" + label + L"目前 " + std::to_wstring(progress) + L"/3。",
                         label + L" " + std::to_wstring(progress) + L"/3",
                         ContextComponent::synergy);
    }
    return result;
}

bool RunContextSelfCheck(const std::unordered_map<int, ItemMetadata>& metadata,
                         const ItemEffectMap& effects,
                         const TagReader& read_tags) {
    RecommendationContext tears_context;
    tears_context.low_tears = true;
    tears_context.flow = L"泪弹输出";
    const ContextScore tears_item = ScoreContext(1, tears_context, metadata, effects, read_tags);
    const ContextScore plain_item = ScoreContext(2, tears_context, metadata, effects, read_tags);
    if (tears_item.value <= plain_item.value ||
        tears_item.lead.find(L"射速") == std::wstring::npos) return false;

    RecommendationContext transformation_context;
    transformation_context.transformation_progress[L"mushroom"] = 2;
    const ContextScore transformation =
        ScoreContext(12, transformation_context, metadata, effects, read_tags);
    if (transformation.value < 12 ||
        transformation.lead.find(L"蘑菇套") == std::wstring::npos) return false;
    const ContextScore repeated =
        ScoreContext(12, transformation_context, metadata, effects, read_tags);
    if (transformation.value != repeated.value ||
        transformation.group_rank != repeated.group_rank ||
        transformation.lead != repeated.lead ||
        transformation.reasons != repeated.reasons) return false;

    RecommendationContext resource_context;
    resource_context.resources_available = true;
    resource_context.coins = 2;
    resource_context.bombs = 1;
    resource_context.keys = 0;
    const ContextScore key_resource =
        ScoreContext(17, resource_context, metadata, effects, read_tags);
    return key_resource.resource > 0 &&
           key_resource.lead.find(L"钥匙") != std::wstring::npos &&
           transformation.group_rank == repeated.group_rank &&
           transformation.attribute == repeated.attribute &&
           transformation.synergy == repeated.synergy;
}

std::vector<RecommendationEntry> BuildEntries(const BuildInput& input) {
    std::unordered_map<int, std::unordered_set<std::wstring>> tag_cache;
    tag_cache.reserve(input.wiki_items.size() + input.metadata.size());
    const auto tags_for = [&](int item_id) -> const std::unordered_set<std::wstring>& {
        const auto found = tag_cache.find(item_id);
        if (found != tag_cache.end()) return found->second;
        return tag_cache.emplace(
            item_id,
            input.read_tags ? input.read_tags(item_id)
                            : std::unordered_set<std::wstring>{}).first->second;
    };
    const TagReader cached_read_tags = [&](int item_id) {
        return tags_for(item_id);
    };

    std::unordered_map<int, bool> owned;
    std::unordered_set<std::wstring> owned_tags;
    for (const auto& stack : input.collectibles) {
        owned[stack.item_id] = true;
        const auto& tags = tags_for(stack.item_id);
        owned_tags.insert(tags.begin(), tags.end());
    }

    std::unordered_map<int, RecommendationEntry> entries;
    const auto add_entry = [&](RecommendationEntry entry) {
        ApplyRisk(entry, RuleRiskForItem(
            entry.item_id, input.context, input.item_effects, input.local_rules));
        FinalizeScore(entry);
        if (entry.risk_level == RiskLevel::fatal) return;
        auto existing = entries.find(entry.item_id);
        if (existing == entries.end()) {
            entries.emplace(entry.item_id, std::move(entry));
            return;
        }
        RecommendationEntry& current = existing->second;
        const RiskLevel strongest_risk = static_cast<int>(entry.risk_level) >
                static_cast<int>(current.risk_level)
            ? entry.risk_level : current.risk_level;
        if (entry.score > current.score) {
            std::vector<std::wstring> previous_reasons = std::move(current.reasons);
            current = std::move(entry);
            current.reasons.insert(current.reasons.end(),
                                   previous_reasons.begin(), previous_reasons.end());
        } else {
            if (entry.group_rank < current.group_rank && !entry.effect.empty()) {
                current.effect = entry.effect;
                current.group_rank = entry.group_rank;
            }
            current.reasons.insert(current.reasons.end(),
                                   entry.reasons.begin(), entry.reasons.end());
        }
        current.risk_level = strongest_risk;
        current.risk = static_cast<int>(strongest_risk) >=
            static_cast<int>(RiskLevel::conflict);
        current.breakdown.risk = RiskPenalty(strongest_risk);
        FinalizeScore(current);
        std::vector<std::wstring> unique_reasons;
        unique_reasons.reserve(current.reasons.size());
        for (const auto& reason : current.reasons) {
            if (reason.empty() ||
                std::find(unique_reasons.begin(), unique_reasons.end(), reason) !=
                    unique_reasons.end()) {
                continue;
            }
            unique_reasons.push_back(reason);
        }
        current.reasons = std::move(unique_reasons);
    };

    for (const auto& stack : input.collectibles) {
        const auto source = input.wiki_items.find(stack.item_id);
        const auto indexed = input.wiki_synergy_index.find(stack.item_id);
        if (source == input.wiki_items.end() ||
            indexed == input.wiki_synergy_index.end()) continue;
        for (const auto& link : indexed->second) {
            const int candidate = link.item_id;
            if (candidate == stack.item_id || owned.contains(candidate)) continue;
            const auto candidate_found = input.wiki_items.find(candidate);
            if (candidate_found == input.wiki_items.end()) continue;
            const std::wstring& effect = link.effect;
            if (effect.empty()) continue;
            const auto& candidate_tags = tags_for(candidate);
            int overlap = 0;
            for (const auto& tag : candidate_tags) {
                if (owned_tags.contains(tag)) ++overlap;
            }
            const int quality = input.item_quality(candidate);
            const ContextScore contextual = ScoreContext(
                candidate, input.context, input.metadata, input.item_effects,
                cached_read_tags);
            RecommendationEntry entry;
            entry.item_id = candidate;
            entry.group_rank = 0;
            entry.effect = effect;
            entry.reasons = contextual.reasons;
            entry.breakdown.base = BaseScoreForQuality(quality);
            entry.breakdown.synergy = std::clamp(30 + overlap * 4, 30, 44);
            ApplyContextBreakdown(entry.breakdown, contextual);
            const RiskAssessment text_risk = input.risk_mention
                ? input.risk_mention(effect)
                : RiskAssessment{};
            ApplyRisk(entry, text_risk);
            entry.reasons.insert(entry.reasons.begin(),
                                 L"与 " + input.item_display_name(stack.item_id) + L" 联动");
            if (overlap > 0) entry.reasons.push_back(L"标签互补");
            if (quality >= 3) entry.reasons.push_back(L"高品质");
            if (text_risk.level != RiskLevel::none)
                entry.reasons.push_back(std::wstring(RiskLevelLabel(text_risk.level)));
            add_entry(std::move(entry));
        }
    }

    for (const auto& rule : input.local_rules) {
        // A malformed rule must not recommend an invalid or self-referential
        // item, even if it came from a future external rule file.
        if (rule.kind != RecommendationRuleKind::synergy ||
            rule.trigger <= 0 || rule.partner <= 0 ||
            rule.trigger == rule.partner ||
            !RuleMatchesContext(rule, input.context)) {
            continue;
        }
        int candidate = 0;
        if (owned.contains(rule.trigger) && !owned.contains(rule.partner))
            candidate = rule.partner;
        else if (owned.contains(rule.partner) && !owned.contains(rule.trigger))
            candidate = rule.trigger;
        if (candidate == 0) continue;
        const ContextScore contextual = ScoreContext(
            candidate, input.context, input.metadata, input.item_effects,
            cached_read_tags);
        RecommendationEntry entry;
        entry.item_id = candidate;
        entry.group_rank = 0;
        entry.effect = rule.reason;
        entry.reasons = contextual.reasons;
        entry.breakdown.base = BaseScoreForQuality(input.item_quality(candidate));
        const int confidence_adjustment =
            rule.confidence == EvidenceConfidence::verified ? 2 :
            rule.confidence == EvidenceConfidence::inferred ? -4 : 0;
        entry.breakdown.synergy = std::clamp(
            rule.score_modifier + confidence_adjustment, 0, 45);
        ApplyContextBreakdown(entry.breakdown, contextual);
        entry.reasons.insert(entry.reasons.begin(), L"明确协同规则");
        if (!rule.source.empty()) entry.reasons.push_back(L"来源可追溯");
        add_entry(std::move(entry));
    }

    for (const auto& [candidate, item_metadata] : input.metadata) {
        if (owned.contains(candidate) || entries.contains(candidate)) continue;
        if (tags_for(candidate).contains(L"quest")) continue;
        const ContextScore contextual = ScoreContext(
            candidate, input.context, input.metadata, input.item_effects,
            cached_read_tags);
        if (contextual.value < 10 || contextual.lead.empty()) continue;
        const int quality = (std::max)(0, item_metadata.quality);
        RecommendationEntry entry;
        entry.item_id = candidate;
        entry.group_rank = contextual.group_rank;
        entry.effect = contextual.lead;
        entry.reasons = contextual.reasons;
        entry.breakdown.base = BaseScoreForQuality(quality);
        ApplyContextBreakdown(entry.breakdown, contextual);
        add_entry(std::move(entry));
    }

    if (entries.empty() && !input.collectibles.empty()) {
        constexpr std::array<int, 4> general_items{12, 182, 313, 562};
        for (int candidate : general_items) {
            if (owned.contains(candidate)) continue;
            RecommendationEntry entry;
            entry.item_id = candidate;
            entry.group_rank = 5;
            entry.effect = L"通用候选：收益稳定，但缺少当前局的确定协同证据。";
            entry.reasons = {L"通用保底"};
            entry.breakdown.base = BaseScoreForQuality(input.item_quality(candidate));
            entry.breakdown.synergy = 8;
            add_entry(std::move(entry));
        }
    }

    std::vector<RecommendationEntry> ranked;
    ranked.reserve(entries.size());
    for (auto& [id, entry] : entries) ranked.push_back(std::move(entry));
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& left, const auto& right) {
        if (left.score != right.score) return left.score > right.score;
        if (left.group_rank != right.group_rank) return left.group_rank < right.group_rank;
        return left.item_id < right.item_id;
    });
    if (!input.apply_selection_limits) return ranked;
    constexpr std::array<std::size_t, 7> group_limits{6, 5, 3, 3, 3, 2, 2};
    std::array<std::size_t, group_limits.size()> group_counts{};
    std::vector<RecommendationEntry> selected;
    selected.reserve((std::min)(input.limit, ranked.size()));
    for (auto& entry : ranked) {
        const std::size_t group = static_cast<std::size_t>(
            std::clamp(entry.group_rank, 0, 6));
        if (group_counts[group] >= group_limits[group]) continue;
        ++group_counts[group];
        selected.push_back(std::move(entry));
        if (selected.size() >= input.limit) break;
    }
    return selected;
}

CandidateEvaluation EvaluateCandidate(int item_id, const BuildInput& input,
                                      bool inventory_available) {
    CandidateEvaluation result;
    result.entry.item_id = item_id;
    result.context_available = inventory_available;
    const auto profile = input.item_effects.find(item_id);
    result.effects_known = profile != input.item_effects.end() &&
        !profile->second.effects.empty();
    std::unordered_set<int> owned;
    for (const auto& stack : input.collectibles) {
        if (stack.item_id > 0 && stack.count > 0) owned.insert(stack.item_id);
    }
    result.already_owned = inventory_available && owned.contains(item_id);
    if (result.effects_known) {
        if (!profile->second.note.empty()) result.evidence.push_back(profile->second.note);
        if (!profile->second.source.empty())
            result.evidence.push_back(L"结构化效果来源：" + profile->second.source);
    } else {
        result.limitations.push_back(L"没有结构化能力记录；不能据此判断没有自伤、覆盖或其他风险。");
    }
    if (!inventory_available) {
        result.not_recommended_reason = L"等待读取当前局：离线仍可筛选能力、查看资料；当前局收益、协同和风险尚未评估。";
        result.limitations.push_back(L"未读取到有效当前局快照，不展示局内评分。");
        return result;
    }

    if (!input.context.stats_available) result.limitations.push_back(L"当前属性未读取：射速 / 移速上限与短板收益暂不能判断。");
    if (!input.context.health_available) result.limitations.push_back(L"当前生命未读取：低血量与生命支付风险暂不能完整判断。");
    if (!input.context.resources_available) result.limitations.push_back(L"当前资源未读取：硬币、炸弹、钥匙适配暂不能判断。");
    if (!input.context.combat_available) result.limitations.push_back(L"当前攻击 / 飞行未读取：能力重复与攻击形态适配暂不能完整判断。");
    if (!input.context.slots_available) result.limitations.push_back(L"当前主动槽未读取：替换成本与充能收益暂不能判断。");
    if (!input.context.game_context_available) result.limitations.push_back(L"当前楼层 / 房间未读取：阶段及场景规则未参与判断。");

    const ContextScore contextual = ScoreContext(item_id, input.context,
        input.metadata, input.item_effects, input.read_tags);
    result.entry.effect = contextual.lead;
    result.entry.reasons = contextual.reasons;
    result.entry.group_rank = contextual.group_rank;
    result.entry.breakdown.base = BaseScoreForQuality(
        input.item_quality ? input.item_quality(item_id) : -1);
    ApplyContextBreakdown(result.entry.breakdown, contextual);
    ApplyRisk(result.entry, RuleRiskForItem(
        item_id, input.context, input.item_effects, input.local_rules));
    FinalizeScore(result.entry);

    // This is the ordinary recommendation construction with only the display
    // quotas removed, not a second scoring model.
    BuildInput inspection = input;
    inspection.apply_selection_limits = false;
    const auto entries = BuildEntries(inspection);
    const auto found = std::find_if(entries.begin(), entries.end(),
        [&](const auto& entry) { return entry.item_id == item_id; });
    if (found != entries.end()) {
        result.entry = *found;
        result.qualifies_for_recommendation = true;
    }

    if (result.effects_known) {
        const auto has_effect = [&](const wchar_t* token) {
            return profile->second.effects.contains(token);
        };
        if (has_effect(L"flight") && input.context.combat_available && input.context.can_fly)
            result.coverage.push_back(L"飞行重复：当前已会飞行；规则已降低此项边际收益。");
        if (has_effect(L"attack_override"))
            result.coverage.push_back(L"会改变主要攻击方式；现有攻击的具体覆盖 / 复合效果须核对组合资料。");
        if (has_effect(L"revive") && input.context.extra_lives > 0)
            result.coverage.push_back(L"复活重复：已读取到额外生命；规则已计入收益递减。");
        if (has_effect(L"tears_up") && input.context.near_tears_cap)
            result.coverage.push_back(L"射速已很高，规则计入上限提醒；不同道具的突破上限机制仍需核对。");
        if (has_effect(L"speed_up") && input.context.near_move_speed_cap)
            result.coverage.push_back(L"移速接近上限，规则已降低此项收益。");
    }
    if (result.coverage.empty()) result.coverage.push_back(L"已覆盖的规则未找到确定的能力重复；不等于其他效果不会被覆盖。");

    for (const int owned_id : owned) {
        const auto indexed = input.wiki_synergy_index.find(owned_id);
        if (indexed == input.wiki_synergy_index.end()) continue;
        for (const auto& link : indexed->second) {
            if (link.item_id != item_id || link.effect.empty()) continue;
            const std::wstring name = input.item_display_name
                ? input.item_display_name(owned_id) : std::to_wstring(owned_id);
            result.evidence.push_back(L"与 " + name + L" 的离线组合资料：" + link.effect);
            // Keep the ordinary candidate score unchanged. The complete source
            // text remains visible even where its risk did not win an entry.
            if (input.risk_mention) {
                const auto risk = input.risk_mention(link.effect);
                if (risk.level != RiskLevel::none)
                    result.evidence.push_back(L"组合资料风险提示（不另改推荐评分）：" + risk.reason);
                if (risk.level == RiskLevel::fatal) {
                    // A fatal documented outcome must never be described as
                    // a recommended candidate, even if another path ranked it.
                    result.entry.risk_level = RiskLevel::fatal;
                    result.entry.risk = true;
                }
            }
        }
    }
    for (const auto& rule : input.local_rules) {
        if (!RuleMatchesContext(rule, input.context)) continue;
        const bool relevant_pair = rule.kind == RecommendationRuleKind::synergy &&
            ((rule.partner == item_id && owned.contains(rule.trigger)) ||
             (rule.trigger == item_id && owned.contains(rule.partner)));
        const bool relevant_risk = rule.kind == RecommendationRuleKind::risk && rule.partner == item_id;
        if (!relevant_pair && !relevant_risk) continue;
        const wchar_t* confidence = rule.confidence == EvidenceConfidence::verified
            ? L"已验证" : rule.confidence == EvidenceConfidence::inferred ? L"推断" : L"资料记录";
        result.evidence.push_back(std::wstring(confidence) + L" · " + rule.reason +
            (rule.source.empty() ? L"" : L"（来源：" + rule.source + L"）"));
    }
    FinalizeScore(result.entry);
    if (result.entry.risk_level == RiskLevel::fatal) {
        result.qualifies_for_recommendation = false;
        result.not_recommended_reason = L"现有规则或组合资料命中致命风险，本次评估排除该候选；不能依据参考分选用。";
        if (result.already_owned)
            result.not_recommended_reason += L"当前已持有，使用前须核对致命结果与复活条件。";
    } else if (result.already_owned)
        result.not_recommended_reason = L"当前已持有：推荐列表排除已拥有道具；再次拾取是否叠加不能从此评分推断。";
    else if (!result.qualifies_for_recommendation) {
        const auto tags = input.read_tags ? input.read_tags(item_id) : std::unordered_set<std::wstring>{};
        result.not_recommended_reason = tags.contains(L"quest")
            ? L"资料标为任务道具，常规属性推荐不会自动收录；明确协同仍以规则为准。"
            : L"未满足现有明确协同或属性候选阈值（上下文收益不足 10 / 无主理由）；不等于没有收益。";
    }
    result.limitations.push_back(L"规则评分用于比较当前资料命中，不是精确伤害、实际胜率或拾取后的属性模拟。");
    if (result.entry.risk_level == RiskLevel::none)
        result.limitations.push_back(L"现有规则未命中风险，不代表无风险；能力表和组合资料并未覆盖全部道具。");
    return result;
}

} // namespace isaac_lens::controller::recommendation
