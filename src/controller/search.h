#pragma once

#include <string>
#include <string_view>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "controller_types.h"
#include "recommendation_manager.h"

namespace isaac_lens::controller::search {

// Structured effect tags are incomplete evidence, never a promise of safety.
struct AbilityFilter {
    std::vector<std::wstring> include;
    std::vector<std::wstring> exclude;
    bool match_all = true;

    bool Empty() const noexcept { return include.empty() && exclude.empty(); }
};

struct AbilityOption {
    const wchar_t* token;
    const wchar_t* label;
};

const std::vector<AbilityOption>& AbilityOptions();
std::wstring AbilityLabel(std::wstring_view token);
std::wstring AbilityFilterSummary(const AbilityFilter& filter);
bool MatchesAbilityFilter(int item_id, const AbilityFilter& filter,
                          const recommendation::ItemEffectMap& effects);

// Data:Item.tabx namezh is the visible name. Runtime/cache titles and the
// Data:Item.tabx namelist remain search-only alternatives.
void ApplyOfficialDisplayNames(
    std::unordered_map<int, std::wstring>& names,
    std::unordered_map<int, std::wstring>& aliases,
    const std::unordered_map<int, std::wstring>& official_names,
    const std::unordered_map<int, WikiItem>& wiki_items);

void BuildIndex(const std::unordered_map<int, std::wstring>& item_names,
                const std::unordered_map<int, WikiItem>& english_items,
                const std::unordered_map<int, std::wstring>& aliases,
                std::vector<SearchEntry>& index,
                std::unordered_map<int, std::wstring>& display_by_id,
                const ItemPoolLabels* pool_labels = nullptr);

struct FilterOptions {
    int quality_filter = 0;
    std::wstring_view type_value;
    std::wstring_view tag_token;
    std::wstring_view dlc_value;
    std::wstring_view pool_value;
    int owned_filter = 0;
    int recommendation_filter = 0;
    const AbilityFilter* abilities = nullptr;
};

struct FilterDataView {
    const std::unordered_map<int, ItemMetadata>& metadata;
    const std::vector<isaac_lens::CollectibleStack>& collectibles;
    const std::unordered_set<int>* owned_item_ids = nullptr;
    const std::unordered_set<int>& recommended_item_ids;
    const ItemPoolMemberships* pool_memberships = nullptr;
    const recommendation::ItemEffectMap* item_effects = nullptr;
    const std::unordered_set<int>* favorite_item_ids = nullptr;
    const std::unordered_set<int>* basket_item_ids = nullptr;
};

bool MatchesSearchEntry(const SearchEntry& entry,
                        std::wstring_view query,
                        std::wstring_view compact_query);
bool MatchesItemFilters(int item_id, const FilterOptions& options,
                        const FilterDataView& data);
std::vector<int> FilterResults(const std::vector<SearchEntry>& index,
                               std::wstring_view query,
                               std::wstring_view compact_query,
                               const FilterOptions& options,
                               const FilterDataView& data);

struct SortDataView {
    std::function<int(int)> item_quality;
    std::function<std::wstring(int)> item_name;
    const std::unordered_map<int, int>* recommendation_scores = nullptr;
};

int CompareNames(const std::wstring& left, const std::wstring& right);
void SortItemIds(std::vector<int>& item_ids, int sort_mode,
                 const SortDataView& data);

} // namespace isaac_lens::controller::search
