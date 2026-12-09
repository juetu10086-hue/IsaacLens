#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::recommendation {

using TagReader = std::function<std::unordered_set<std::wstring>(int)>;
using RangeDisplayReader = std::function<double(float)>;

struct WikiSynergyLink {
    int item_id = 0;
    std::wstring effect;
};
using WikiSynergyIndex = std::unordered_map<int, std::vector<WikiSynergyLink>>;

// Context copied from the latest game snapshot.  The recommendation layer
// treats this as optional evidence so an unavailable field never becomes a
// guessed recommendation signal.
struct RecommendationGameContext {
    bool available = false;
    std::int32_t stage = 0;
    std::int32_t stage_type = 0;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
};

struct RecommendationContext {
    const isaac_lens::PlayerState* player = nullptr;
    bool stats_available = false;
    bool health_available = false;
    bool resources_available = false;
    bool combat_available = false;
    bool slots_available = false;
    bool game_context_available = false;
    float tear_rate = 0.0f;
    float shot_speed = 0.0f;
    float tear_height = 0.0f;
    double range_display_value = 0.0;
    int total_health_half_units = 0;
    int coins = 0;
    int bombs = 0;
    int keys = 0;
    int extra_lives = 0;
    int active_item_count = 0;
    int total_active_charge = 0;
    std::int32_t stage = 0;
    std::int32_t stage_type = 0;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    bool low_damage = false;
    bool low_tears = false;
    bool low_move_speed = false;
    bool low_range = false;
    bool low_luck = false;
    bool low_survival = false;
    bool near_tears_cap = false;
    bool near_move_speed_cap = false;
    bool can_fly = false;
    bool primary_active_occupied = false;
    int familiar_count = 0;
    std::wstring flow = L"通用";
    std::unordered_map<std::wstring, int> transformation_progress;
};

struct ContextScore {
    int value = 0;
    int synergy = 0;
    int character = 0;
    int attribute = 0;
    int stage = 0;
    int resource = 0;
    int group_rank = 5;
    std::wstring lead;
    std::vector<std::wstring> reasons;
};

enum class RecommendationRuleKind : int {
    synergy = 0,
    risk = 1,
};

enum class RiskLevel : int {
    none = 0,
    information = 1,
    conflict = 2,
    high = 3,
    fatal = 4,
};

enum class EvidenceConfidence : int {
    inferred = 1,
    documented = 2,
    verified = 3,
};

struct ItemEffectProfile {
    std::unordered_set<std::wstring> effects;
    RiskLevel base_risk = RiskLevel::none;
    std::wstring source;
    std::wstring note;
};
using ItemEffectMap = std::unordered_map<int, ItemEffectProfile>;

struct SynergyRule {
    std::string id;
    RecommendationRuleKind kind = RecommendationRuleKind::synergy;
    int trigger = 0;
    int partner = 0;
    int player_type = -1;
    int min_stage = 0;
    int max_stage = 0;
    int room_type = -1;
    int score_modifier = 30;
    RiskLevel risk_level = RiskLevel::none;
    EvidenceConfidence confidence = EvidenceConfidence::documented;
    std::wstring reason;
    std::wstring source;
};

struct RiskAssessment {
    RiskLevel level = RiskLevel::none;
    std::wstring reason;
};

struct ScoreBreakdown {
    int base = 0;
    int synergy = 0;
    int character = 0;
    int attribute = 0;
    int stage = 0;
    int resource = 0;
    int risk = 0;

    int Total() const noexcept {
        return base + synergy + character + attribute + stage + resource + risk;
    }
};

struct RecommendationEntry {
    int item_id = 0;
    int score = 0;
    int group_rank = 5;
    bool risk = false;
    RiskLevel risk_level = RiskLevel::none;
    std::wstring effect;
    std::vector<std::wstring> reasons;
    ScoreBreakdown breakdown;
};

std::size_t LoadRules(const std::filesystem::path& source,
                      std::vector<SynergyRule>& destination,
                      std::wstring& version,
                      std::vector<std::wstring>& diagnostics);

std::vector<SynergyRule> BuiltInRules();

std::size_t LoadItemEffects(const std::filesystem::path& source,
                            ItemEffectMap& destination,
                            std::wstring& version,
                            std::vector<std::wstring>& diagnostics);

ItemEffectMap BuiltInItemEffects();

const wchar_t* RiskLevelLabel(RiskLevel level) noexcept;

RecommendationContext BuildContext(
    const isaac_lens::PlayerState* player,
    const std::vector<isaac_lens::CollectibleStack>& collectibles,
    const std::unordered_map<int, ItemMetadata>& metadata,
    const TagReader& read_tags,
    const RangeDisplayReader& range_display,
    const RecommendationGameContext* game_context = nullptr);

ContextScore ScoreContext(
    int item_id,
    const RecommendationContext& context,
    const std::unordered_map<int, ItemMetadata>& metadata,
    const ItemEffectMap& effects,
    const TagReader& read_tags);

bool RunContextSelfCheck(
    const std::unordered_map<int, ItemMetadata>& metadata,
    const ItemEffectMap& effects,
    const TagReader& read_tags);

struct BuildInput {
    const std::vector<isaac_lens::CollectibleStack>& collectibles;
    const std::unordered_map<int, WikiItem>& wiki_items;
    const WikiSynergyIndex& wiki_synergy_index;
    const std::unordered_map<int, ItemMetadata>& metadata;
    const ItemEffectMap& item_effects;
    const std::vector<SynergyRule>& local_rules;
    const RecommendationContext& context;
    std::size_t limit = 18;
    std::function<std::wstring(int)> item_display_name;
    std::function<int(int)> item_quality;
    TagReader read_tags;
    std::function<RiskAssessment(const std::wstring&)> risk_mention;
    // Inspection keeps every scored candidate before display group quotas.
    bool apply_selection_limits = true;
};

std::vector<RecommendationEntry> BuildEntries(const BuildInput& input);

struct CandidateEvaluation {
    RecommendationEntry entry;
    bool context_available = false;
    bool effects_known = false;
    bool already_owned = false;
    bool qualifies_for_recommendation = false;
    std::vector<std::wstring> coverage;
    std::vector<std::wstring> evidence;
    std::vector<std::wstring> limitations;
    std::wstring not_recommended_reason;
};

// Uses the same context scoring, rule matching, risk penalties and candidate
// construction as BuildEntries, including candidates outside the visible top 18.
CandidateEvaluation EvaluateCandidate(int item_id, const BuildInput& input,
                                      bool inventory_available);

} // namespace isaac_lens::controller::recommendation
