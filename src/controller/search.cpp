#include "search.h"

#include <Windows.h>

#include <algorithm>
#include <sstream>
#include <utility>

#include "text_utils.h"
#include "isaacbox_search_keywords.h"

namespace isaac_lens::controller::search {

using text::Lowercase;

const std::vector<AbilityOption>& AbilityOptions() {
    static const std::vector<AbilityOption> options{
        {L"flight", L"飞行"}, {L"homing", L"追踪"},
        {L"spectral", L"灵体泪弹"}, {L"piercing", L"穿透"},
        {L"damage_up", L"伤害提升"},
        {L"tears_up", L"射速提升"}, {L"speed_up", L"移速提升"},
        {L"range_up", L"射程提升"}, {L"luck_up", L"幸运提升"},
        {L"shot_speed_up", L"弹速提升"}, {L"shot_speed_down", L"弹速降低"},
        {L"health_up", L"生命提升"}, {L"shield", L"护盾 / 免伤"},
        {L"revive", L"复活"}, {L"active_charge", L"主动充能"},
        {L"coins", L"硬币来源"}, {L"bombs", L"炸弹来源"},
        {L"keys", L"钥匙来源"}, {L"attack_override", L"攻击方式改变"},
        {L"explosive", L"爆炸效果"}, {L"self_damage", L"自伤"},
        {L"random_stats", L"随机属性"}, {L"delayed_death", L"延迟死亡"},
    };
    return options;
}

std::wstring AbilityLabel(std::wstring_view token) {
    for (const auto& option : AbilityOptions()) {
        if (token == option.token) return option.label;
    }
    return std::wstring(token);
}

std::wstring AbilityFilterSummary(const AbilityFilter& filter) {
    if (filter.Empty()) return L"未启用能力筛选";
    std::wstring result;
    const auto append = [&](const auto& tokens, const wchar_t* separator) {
        for (std::size_t index = 0; index < tokens.size(); ++index) {
            if (index != 0) result += separator;
            result += AbilityLabel(tokens[index]);
        }
    };
    if (!filter.include.empty()) {
        result += filter.match_all ? L"全部满足：" : L"任一满足：";
        append(filter.include, filter.match_all ? L" + " : L" / ");
    }
    if (!filter.exclude.empty()) {
        if (!result.empty()) result += L"；";
        result += L"排除已标注：";
        append(filter.exclude, L"、");
    }
    return result;
}

bool MatchesAbilityFilter(int item_id, const AbilityFilter& filter,
                          const recommendation::ItemEffectMap& effects) {
    if (filter.Empty()) return true;
    const auto found = effects.find(item_id);
    // Unknown profiles cannot satisfy an inclusion or prove an exclusion.
    if (found == effects.end() || found->second.effects.empty()) return false;
    const auto& tokens = found->second.effects;
    if (std::any_of(filter.exclude.begin(), filter.exclude.end(),
                    [&](const auto& token) { return tokens.contains(token); })) return false;
    if (filter.include.empty()) return true;
    const auto has = [&](const auto& token) { return tokens.contains(token); };
    return filter.match_all
        ? std::all_of(filter.include.begin(), filter.include.end(), has)
        : std::any_of(filter.include.begin(), filter.include.end(), has);
}

namespace {

// Small, verified player vocabulary layered over the read-only offline alias
// catalog. Keep these as search-only terms; the canonical item name stays intact.
std::wstring_view PlayerNicknames(int item_id) {
    switch (item_id) {
    case 4:
        return L"狗头\n柯基猫的头\n柯基猫头\n麦克斯的头";
    case 38:
        return L"白猫头";
    case 224:
        return L"狗身\n柯基猫的身体";
    default:
        return {};
    }
}

} // namespace

void ApplyOfficialDisplayNames(
    std::unordered_map<int, std::wstring>& names,
    std::unordered_map<int, std::wstring>& aliases,
    const std::unordered_map<int, std::wstring>& official_names,
    const std::unordered_map<int, WikiItem>& wiki_items) {
    const auto add_alias = [&](int item_id, const std::wstring& candidate,
                               const std::wstring& title) {
        if (candidate.empty() || candidate == title) return;
        std::wstring& words = aliases[item_id];
        if (!words.empty()) words.push_back(L'\n');
        words += candidate;
    };
    for (const auto& [item_id, title] : official_names) {
        if (title.empty()) continue;
        const auto previous = names.find(item_id);
        if (previous != names.end()) add_alias(item_id, previous->second, title);
        const auto wiki = wiki_items.find(item_id);
        if (wiki != wiki_items.end() && wiki->second.chinese)
            add_alias(item_id, wiki->second.title, title);
        names[item_id] = title;
    }
}

void BuildIndex(const std::unordered_map<int, std::wstring>& item_names,
                const std::unordered_map<int, WikiItem>& english_items,
                const std::unordered_map<int, std::wstring>& aliases,
                std::vector<SearchEntry>& index,
                std::unordered_map<int, std::wstring>& display_by_id,
                const ItemPoolLabels* pool_labels) {
    std::vector<std::pair<int, std::wstring>> names;
    names.reserve(item_names.size());
    for (const auto& [id, name] : item_names) names.emplace_back(id, name);
    std::sort(names.begin(), names.end(), [](const auto& left, const auto& right) {
        return left.first < right.first;
    });

    index.clear();
    display_by_id.clear();
    index.reserve(names.size());
    for (const auto& [id, name] : names) {
        const auto english = english_items.find(id);
        const std::wstring english_name = english == english_items.end()
            ? L"" : english->second.title;
        const auto alias_iter = aliases.find(id);
        const std::wstring alias_text = alias_iter == aliases.end() ? L"" : alias_iter->second;
        SearchEntry entry;
        entry.id = id;
        entry.display = name + L"  [" + std::to_wstring(id) + L"]";
        const std::wstring chinese_sources = name + L"\n" + alias_text + L"\n" +
            std::wstring(PlayerNicknames(id));
        entry.searchable = text::Lowercase(name + L"\n" + english_name + L"\n" +
                                           std::to_wstring(id) + L"\n" + alias_text +
                                           L"\n" + std::wstring(PlayerNicknames(id)) +
                                           L"\n" + text::PinyinInitials(chinese_sources) +
                                           L"\n" + std::wstring(isaacbox_search::KeywordsFor('c', id)));
        if (pool_labels != nullptr) {
            const auto pool = pool_labels->find(id);
            if (pool != pool_labels->end() && !pool->second.empty()) {
                entry.searchable += L"\n" + text::Lowercase(pool->second) +
                    L"\n" + text::PinyinInitials(pool->second);
            }
        }
        entry.compact_searchable = text::CompactSearchKey(entry.searchable);
        display_by_id[id] = entry.display;
        index.push_back(std::move(entry));
    }
}

namespace {

bool HasMetadataTag(const std::wstring& tags, std::wstring_view token) {
    if (token.empty()) return true;
    const std::wstring_view view(tags);
    std::size_t pos = 0;
    while (pos < view.size()) {
        while (pos < view.size() && (view[pos] == L' ' || view[pos] == L'\t' ||
               view[pos] == L'\r' || view[pos] == L'\n')) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < view.size() && view[pos] != L' ' && view[pos] != L'\t' &&
               view[pos] != L'\r' && view[pos] != L'\n') {
            ++pos;
        }
        if (pos > start && view.substr(start, pos - start) == token) return true;
    }
    return false;
}

bool HasMetadataTag(const ItemMetadata& metadata, std::wstring_view token) {
    if (token.empty()) return true;
    if (!metadata.tag_tokens.empty()) {
        return metadata.tag_tokens.contains(Lowercase(std::wstring(token)));
    }
    return HasMetadataTag(metadata.tags, token);
}

bool IsOwnedItem(int item_id, const std::vector<isaac_lens::CollectibleStack>& collectibles) {
    return std::any_of(collectibles.begin(), collectibles.end(),
                       [item_id](const auto& stack) { return stack.item_id == item_id; });
}

} // namespace

bool MatchesSearchEntry(const SearchEntry& entry,
                        std::wstring_view query,
                        std::wstring_view compact_query) {
    if (query.empty()) return true;
    if (entry.searchable.find(query) != std::wstring::npos ||
        (!compact_query.empty() &&
         entry.compact_searchable.find(compact_query) != std::wstring::npos)) {
        return true;
    }
    return query.find_first_of(L" \t") != std::wstring_view::npos &&
           text::MatchesMultiTokenSearch(entry.searchable, query);
}

bool MatchesItemFilters(int item_id, const FilterOptions& options,
                        const FilterDataView& data) {
    if (options.abilities != nullptr && !options.abilities->Empty() &&
        (data.item_effects == nullptr ||
         !MatchesAbilityFilter(item_id, *options.abilities, *data.item_effects))) return false;
    const auto metadata = data.metadata.find(item_id);
    const ItemMetadata* item = metadata == data.metadata.end() ? nullptr : &metadata->second;
    if (options.quality_filter == 7) {
        if (data.favorite_item_ids == nullptr || !data.favorite_item_ids->contains(item_id)) return false;
    } else if (options.quality_filter == 8) {
        if (data.basket_item_ids == nullptr || !data.basket_item_ids->contains(item_id)) return false;
    } else if (options.quality_filter > 0) {
        const int wanted_quality = options.quality_filter <= 5
            ? options.quality_filter - 1 : -1;
        if (item == nullptr || item->quality != wanted_quality) return false;
    }
    if (!options.type_value.empty() &&
        (item == nullptr || item->type != options.type_value)) return false;
    if (!options.tag_token.empty() &&
        (item == nullptr || !HasMetadataTag(*item, options.tag_token))) return false;
    if (!options.dlc_value.empty() &&
        (item == nullptr || item->dlc != options.dlc_value)) return false;
    if (!options.pool_value.empty()) {
        if (data.pool_memberships == nullptr) return false;
        const auto pools = data.pool_memberships->find(item_id);
        if (options.pool_value == L"__none__") {
            if (pools != data.pool_memberships->end() && !pools->second.empty()) return false;
        } else if (pools == data.pool_memberships->end() ||
                   !pools->second.contains(std::wstring(options.pool_value))) return false;
    }
    if (options.owned_filter == 3) {
        if (data.favorite_item_ids == nullptr || !data.favorite_item_ids->contains(item_id)) return false;
    } else if (options.owned_filter == 4) {
        if (data.basket_item_ids == nullptr || !data.basket_item_ids->contains(item_id)) return false;
    } else if (options.owned_filter != 0) {
        const bool owned = data.owned_item_ids != nullptr
            ? data.owned_item_ids->contains(item_id)
            : IsOwnedItem(item_id, data.collectibles);
        if (options.owned_filter == 1 && !owned) return false;
        if (options.owned_filter == 2 && owned) return false;
    }
    if (options.recommendation_filter != 0) {
        const bool recommended = data.recommended_item_ids.contains(item_id);
        if (options.recommendation_filter == 1 && !recommended) return false;
        if (options.recommendation_filter == 2 && recommended) return false;
    }
    return true;
}

std::vector<int> FilterResults(const std::vector<SearchEntry>& index,
                               std::wstring_view query,
                               std::wstring_view compact_query,
                               const FilterOptions& options,
                               const FilterDataView& data) {
    std::vector<int> result;
    result.reserve(index.size());
    for (const SearchEntry& entry : index) {
        if (!MatchesSearchEntry(entry, query, compact_query)) continue;
        if (!MatchesItemFilters(entry.id, options, data)) continue;
        result.push_back(entry.id);
    }
    return result;
}

int CompareNames(const std::wstring& left, const std::wstring& right) {
    const int result = CompareStringEx(L"zh-CN", NORM_IGNORECASE, left.c_str(), -1,
                                       right.c_str(), -1, nullptr, nullptr, 0);
    if (result == CSTR_LESS_THAN) return -1;
    if (result == CSTR_GREATER_THAN) return 1;
    return 0;
}

void SortItemIds(std::vector<int>& item_ids, int sort_mode,
                 const SortDataView& data) {
    if (item_ids.size() < 2) return;
    if (sort_mode <= 0) {
        std::sort(item_ids.begin(), item_ids.end());
        return;
    }
    if (sort_mode == 1) {
        std::sort(item_ids.begin(), item_ids.end(), std::greater<int>{});
        return;
    }
    // The name provider takes a mutex and formats the official display name.
    // Read each needed key once, not twice per comparison (O(n log n) reads).
    // Keep the original zh-CN collation, missing-quality policy and ID tie-break.
    struct SortKey {
        int id = 0;
        int rank = 0;
        std::wstring name;
    };
    std::vector<SortKey> keys;
    keys.reserve(item_ids.size());
    for (const int id : item_ids) {
        SortKey key;
        key.id = id;
        if (sort_mode == 2 || sort_mode == 3) {
            const int quality = data.item_quality ? data.item_quality(id) : -1;
            key.rank = quality < 0 ? (sort_mode == 2 ? -1 : 999) : quality;
        } else if (sort_mode == 4) {
            key.name = data.item_name ? data.item_name(id) : std::to_wstring(id);
        } else if (data.recommendation_scores != nullptr) {
            const auto score = data.recommendation_scores->find(id);
            if (score != data.recommendation_scores->end()) key.rank = score->second;
        }
        keys.push_back(std::move(key));
    }
    std::stable_sort(keys.begin(), keys.end(), [&](const SortKey& left, const SortKey& right) {
        if (sort_mode == 2 || sort_mode == 3) {
            if (left.rank != right.rank)
                return sort_mode == 2 ? left.rank > right.rank : left.rank < right.rank;
            return left.id < right.id;
        }
        if (sort_mode == 4) {
            const int name_order = CompareNames(left.name, right.name);
            return name_order == 0 ? left.id < right.id : name_order < 0;
        }
        if (left.rank != right.rank) return left.rank > right.rank;
        return left.id < right.id;
    });
    for (std::size_t index = 0; index < keys.size(); ++index)
        item_ids[index] = keys[index].id;
}

} // namespace isaac_lens::controller::search
