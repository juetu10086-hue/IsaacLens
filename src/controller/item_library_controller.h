#pragma once

#include <Windows.h>

#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "controller_types.h"
#include "../shared/game_build_catalog.h"
#include "recommendation_manager.h"
#include "search.h"
#include "ui_context.h"
#include "trinket_catalog.h"

namespace isaac_lens::controller {

struct ItemLibraryViewContext {
    AppState* app = nullptr;
    const std::vector<isaac_lens::CollectibleStack>* collectibles = nullptr;
    const isaac_lens::PlayerState* player = nullptr;
    const trinkets::Catalog* trinkets = nullptr;
    search::FilterOptions search_filters{};
    int search_sort_mode = 0;
    bool inventory_active = false;
    bool collectibles_available = true;
    bool game_context_available = false;
    std::int32_t stage = 0;
    std::int32_t stage_type = 0;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    DetailTab detail_tab = DetailTab::effects;
    int* selected_item_id = nullptr;
    HMODULE rich_edit_module = nullptr;
    COLORREF field_color = RGB(27, 23, 22);
    COLORREF text_color = RGB(246, 235, 214);
    std::function<void(const std::wstring&)> post_log;
    std::function<bool(const std::wstring&, std::wstring&)> copy_to_clipboard;
    std::function<double(float)> range_display;
    std::function<void()> detail_presence_changed;
    std::unordered_set<int> favorite_item_ids;
    std::unordered_set<int> basket_item_ids;
};

// Owns the complete offline item library and the derived search/recommendation
// caches.  Window creation and mutation commands remain outside this class;
// this controller only coordinates item-library views.
class ItemLibraryController {
public:
    std::wstring DisplayName(int item_id) const;
    std::wstring Description(int item_id) const;
    const ItemMetadata* FindMetadata(int item_id) const;
    int Quality(int item_id) const;
    game_build::Family ActiveGameFamily() const noexcept { return active_game_family_; }
    bool SetActiveGameFamily(game_build::Family family) noexcept {
        const game_build::Family normalized =
            family == game_build::Family::unknown
                ? game_build::Family::repentance_plus
                : family;
        if (active_game_family_ == normalized) return false;
        active_game_family_ = normalized;
        last_search_signature_.clear();
        InvalidateRecommendationCache();
        detail_chrome_initialized_ = false;
        return true;
    }
    std::wstring SortName(int item_id) const;
    std::unordered_set<std::wstring> Tags(int item_id) const;
    std::wstring PoolLabel(int item_id) const;

    std::size_t LoadNames(const std::filesystem::path& game_directory);
    std::size_t LoadDescriptions(const std::filesystem::path& game_directory);
    std::size_t LoadWikiCaches(const std::filesystem::path& directory,
                               const ItemLibraryViewContext& context);
    void MergeWikiFallbacksIntoLocalNames();
    std::size_t LoadSearchAliases(const std::filesystem::path& source);
    std::size_t LoadMetadata(const std::filesystem::path& source);
    std::size_t LoadItemPools(const std::filesystem::path& source);
    std::size_t LoadItemEffects(const std::filesystem::path& source);
    std::size_t LoadRecommendationRules(const std::filesystem::path& source);
    std::size_t LoadRichDatabase(const std::filesystem::path& source);
    std::size_t RebuildWikiSynergyIndex();
    std::size_t LoadManifest(const std::filesystem::path& source,
                             const ItemLibraryViewContext& context);
    void RebuildSearchIndex();
    // UI-thread handoff after an isolated background loader has completed.
    // Does not replace mutexes, ability filters or the caller's selected ID.
    void AdoptOfflineData(ItemLibraryController& staged);

    void SortItemIds(std::vector<int>& item_ids, int sort_mode) const;
    bool RunSearchSortSelfCheck() const;
    bool RunSearchIndexSelfCheck(std::wstring& failed_query) const;
    bool RunRecommendationContextSelfCheck() const;
    bool RunRecommendationRuleSelfCheck() const noexcept {
        return recommendation_rule_self_check_passed_;
    }

    void RefreshSearchResults(const ItemLibraryViewContext& context);
    void RefreshRecommendations(const ItemLibraryViewContext& context);
    void RefreshOwnedItems(const ItemLibraryViewContext& context);
    void ShowItemDetails(int item_id, const ItemLibraryViewContext& context);
    void CopySelectedSourceUrl(const ItemLibraryViewContext& context);

    const search::AbilityFilter& AbilityFilter() const noexcept { return ability_filter_; }
    void SetAbilityFilter(search::AbilityFilter filter);
    recommendation::CandidateEvaluation EvaluateCandidate(
        int item_id, const ItemLibraryViewContext& context) const;

    int SearchResultIdAt(std::size_t index) const noexcept;

    std::mutex& NamesMutex() noexcept { return names_mutex_; }
    const std::unordered_map<int, std::wstring>& ItemNames() const noexcept { return item_names_; }
    const std::unordered_map<int, std::wstring>& ItemDescriptions() const noexcept {
        return item_descriptions_;
    }
    const std::unordered_map<int, WikiItem>& WikiItems() const noexcept { return wiki_items_; }
    const std::unordered_map<int, WikiItem>& EnglishWikiItems() const noexcept {
        return wiki_english_items_;
    }
    const std::unordered_map<int, ItemMetadata>& Metadata() const noexcept { return metadata_; }
    const std::unordered_map<int, std::wstring>& SearchAliases() const noexcept {
        return search_aliases_by_id_;
    }
    const ItemPoolMemberships& PoolMemberships() const noexcept {
        return pool_memberships_;
    }
    const ItemPoolLabels& PoolLabels() const noexcept { return pool_labels_; }
    const recommendation::ItemEffectMap& ItemEffects() const noexcept {
        return item_effects_;
    }
    const std::wstring& ItemEffectVersion() const noexcept {
        return item_effect_version_;
    }
    const std::vector<std::wstring>& ItemEffectDiagnostics() const noexcept {
        return item_effect_diagnostics_;
    }
    const std::vector<recommendation::SynergyRule>& RecommendationRules() const noexcept {
        return recommendation_rules_;
    }
    std::size_t WikiSynergySourceCount() const noexcept {
        return wiki_synergy_index_.size();
    }
    std::size_t WikiSynergyPairCount() const noexcept {
        return wiki_synergy_pair_count_;
    }
    const std::wstring& RecommendationRuleVersion() const noexcept {
        return recommendation_rule_version_;
    }
    const ItemRichData* RichData(int item_id) const noexcept;
    const std::wstring& RichDatabaseDiagnostic() const noexcept {
        return rich_database_diagnostic_;
    }
    const std::vector<std::wstring>& RecommendationRuleDiagnostics() const noexcept {
        return recommendation_rule_diagnostics_;
    }
    const std::vector<SearchEntry>& SearchIndex() const noexcept { return search_index_; }
    const std::vector<int>& SearchResultIds() const noexcept { return search_result_ids_; }
    const std::unordered_set<int>& RecommendedItemIds() const noexcept {
        return recommended_item_ids_;
    }
    const std::unordered_set<int>& ConflictingItemIds() const noexcept {
        return conflicting_item_ids_;
    }
    const std::unordered_map<int, int>& RecommendationScores() const noexcept {
        return recommendation_scores_;
    }
    const std::unordered_map<int, std::wstring>& SearchDisplayById() const noexcept {
        return search_display_by_id_;
    }
    const std::wstring& WikiFetchedAt() const noexcept { return wiki_fetched_at_; }
    const std::size_t& ChineseWikiCount() const noexcept { return chinese_wiki_count_; }
    const std::size_t& LocalDescriptionCount() const noexcept { return local_description_count_; }
    const OfflineDatabaseInfo& OfflineDatabase() const noexcept { return offline_database_; }
    OfflineDatabaseInfo& OfflineDatabaseRef() noexcept { return offline_database_; }
    bool OfflineDataReady() const noexcept { return offline_data_ready_; }
    bool& OfflineDataReadyRef() noexcept { return offline_data_ready_; }
    const std::filesystem::path& OfflineDataRoot() const noexcept { return offline_data_root_; }
    std::filesystem::path& OfflineDataRootRef() noexcept { return offline_data_root_; }
    const std::filesystem::path& OfflineGameRoot() const noexcept { return offline_game_root_; }
    std::filesystem::path& OfflineGameRootRef() noexcept { return offline_game_root_; }

private:
    void ValidateRecommendationRules();

    void InvalidateRecommendationCache() noexcept {
        last_recommendation_signature_.clear();
        recommendation_render_count_ = 0;
    }

    mutable std::mutex names_mutex_;
    std::unordered_map<int, std::wstring> item_names_;
    std::unordered_map<int, std::wstring> item_descriptions_;
    std::unordered_map<int, WikiItem> wiki_items_;
    std::unordered_map<int, WikiItem> wiki_english_items_;
    std::unordered_map<int, ItemMetadata> metadata_;
    std::unordered_map<int, std::wstring> search_aliases_by_id_;
    ItemPoolMemberships pool_memberships_;
    ItemPoolLabels pool_labels_;
    recommendation::WikiSynergyIndex wiki_synergy_index_;
    std::size_t wiki_synergy_pair_count_ = 0;
    recommendation::ItemEffectMap item_effects_;
    std::wstring item_effect_version_;
    std::vector<std::wstring> item_effect_diagnostics_;
    std::vector<recommendation::SynergyRule> recommendation_rules_;
    std::wstring recommendation_rule_version_;
    std::vector<std::wstring> recommendation_rule_diagnostics_;
    bool recommendation_rule_self_check_passed_ = false;
    std::vector<SearchEntry> search_index_;
    std::vector<int> search_result_ids_;
    std::uint64_t search_index_generation_ = 0;
    std::wstring last_search_signature_;
    search::AbilityFilter ability_filter_;
    std::unordered_set<int> recommended_item_ids_;
    std::unordered_set<int> conflicting_item_ids_;
    std::unordered_map<int, int> recommendation_scores_;
    std::vector<int> recommendation_order_;
    std::wstring last_recommendation_signature_;
    std::size_t recommendation_render_count_ = 0;
    std::wstring owned_items_signature_;
    bool detail_chrome_initialized_ = false;
    int detail_chrome_item_id_ = 0;
    DetailTab detail_chrome_tab_ = DetailTab::effects;
    std::unordered_map<int, std::wstring> search_display_by_id_;
    std::unordered_map<int, ItemRichData> rich_item_data_;
    std::wstring rich_database_diagnostic_;
    std::wstring wiki_fetched_at_ = L"未知";
    std::size_t chinese_wiki_count_ = 0;
    std::size_t local_description_count_ = 0;
    OfflineDatabaseInfo offline_database_;
    bool offline_data_ready_ = false;
    std::filesystem::path offline_data_root_;
    std::filesystem::path offline_game_root_;
    game_build::Family active_game_family_ = game_build::Family::repentance_plus;
};

} // namespace isaac_lens::controller
