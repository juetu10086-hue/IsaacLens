#pragma once

#include <Windows.h>
#include <gdiplus.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <optional>
#include <vector>

#include "controller_types.h"
#include "ui_context.h"

namespace isaac_lens::controller {

// An empty or malformed field is not silently interpreted as one entity.
[[nodiscard]] inline std::optional<int> ParseEnemySpawnQuantity(std::wstring_view text) {
    const auto begin = text.find_first_not_of(L" \t\r\n");
    if (begin == std::wstring_view::npos) return {};
    const auto end = text.find_last_not_of(L" \t\r\n");
    text = text.substr(begin, end - begin + 1);
    int result = 0;
    for (wchar_t digit : text) {
        if (digit < L'0' || digit > L'9' || result > 16) return {};
        result = result * 10 + (digit - L'0');
        if (result > 16) return {};
    }
    return result >= 1 ? std::optional<int>(result) : std::nullopt;
}

struct EncyclopediaViewContext {
    AppState* app = nullptr;
    HMODULE rich_edit_module = nullptr;
    EnemyDetailTab enemy_detail_tab = EnemyDetailTab::summary;
    COLORREF field_color = RGB(27, 23, 22);
    COLORREF text_color = RGB(246, 235, 214);
    std::function<Gdiplus::Image*(const EnemyEntry&)> enemy_icon;
    std::function<void(const std::wstring&)> post_log;
    std::function<void(HWND, const std::wstring&)> set_status;
};

struct EncyclopediaActionContext {
    AppState* app = nullptr;
    bool advanced_mode = false;
    bool inventory_active = false;
    std::uint64_t mutation_capabilities = 0;
    std::uint32_t game_context_flags = 0;
    std::uint32_t player_index = 0;
    std::function<void(const std::wstring&)> post_log;
    std::function<bool(isaac_lens::CommandType, std::uint32_t,
                       int, int, int, int, std::uint32_t,
                       std::wstring&)> send_mutation;
    std::function<bool(std::int32_t, std::int32_t,
                       std::int32_t&, std::int32_t&, std::int32_t&,
                       std::int32_t)> read_mutation;
    std::function<void()> assign_card;
};

class EncyclopediaController final {
public:
    std::size_t LoadEnemies(const std::filesystem::path& source);
    std::size_t LoadPockets(const std::filesystem::path& source);
    // Replaces the TSV projection with a validated structured database
    // projection. Kept separate so an incomplete SQLite table can safely
    // fall back to the existing offline text source.
    std::size_t UsePocketData(std::vector<PocketEntry> entries);
    // A replacement can keep the same row count/indices while names change.
    // Force one content/selection synchronization after adopting new data.
    void InvalidateViewCaches() noexcept {
        enemy_results_.clear();
        pocket_results_.clear();
    }

    void RefreshEnemies(const EncyclopediaViewContext& context);
    void RefreshPockets(const EncyclopediaViewContext& context);
    void ShowEnemyDetails(std::size_t index,
                          const EncyclopediaViewContext& context);
    void ShowPocketDetails(std::size_t index,
                           const EncyclopediaViewContext& context);
    void OpenSelectedEnemyWiki(const EncyclopediaViewContext& context);
    void RequestPocketAssign(bool spawn_near_player,
                             const EncyclopediaActionContext& context);
    void RequestSpawnSelectedEnemy(const EncyclopediaActionContext& context,
                                   bool friendly = false);

    [[nodiscard]] const std::vector<EnemyEntry>& Enemies() const noexcept;
    [[nodiscard]] const std::vector<PocketEntry>& Pockets() const noexcept;
    [[nodiscard]] const std::vector<std::size_t>& EnemyResults() const noexcept;
    [[nodiscard]] const std::vector<std::size_t>& PocketResults() const noexcept;
    [[nodiscard]] std::size_t EnemyCount() const noexcept;
    [[nodiscard]] std::size_t PocketCount() const noexcept;
    [[nodiscard]] std::size_t SelectedEnemyIndex() const noexcept;
    [[nodiscard]] std::size_t SelectedPocketIndex() const noexcept;
    [[nodiscard]] const EnemyEntry* SelectedEnemy() const noexcept;
    [[nodiscard]] const PocketEntry* SelectedPocket() const noexcept;
    [[nodiscard]] PocketKind SelectedPocketKind() const noexcept;
    [[nodiscard]] const std::wstring& EnemyDatabaseDiagnostic() const noexcept {
        return enemy_database_diagnostic_;
    }

    std::size_t& SelectedEnemyIndexRef() noexcept;
    std::size_t& SelectedPocketIndexRef() noexcept;
    int& EnemyFilterSelectionRef() noexcept;
    int& EnemyCombatFilterSelectionRef() noexcept;
    int& EnemyFamilyFilterSelectionRef() noexcept;
    int& EnemyAreaFilterSelectionRef() noexcept;
    int& PocketFilterSelectionRef() noexcept;
    PocketKind& PocketKindRef() noexcept;

private:
    void RenderEnemyDetails(const std::wstring& text,
                            const EncyclopediaViewContext& context) const;
    void RenderPocketDetails(const std::wstring& text,
                             const EncyclopediaViewContext& context) const;

    std::vector<EnemyEntry> enemies_;
    std::vector<std::size_t> enemy_results_;
    std::size_t selected_enemy_index_ = 0;
    std::wstring enemy_search_text_;
    std::wstring enemy_database_diagnostic_;
    int enemy_filter_selection_ = 0;
    int enemy_combat_filter_selection_ = 0;
    int enemy_family_filter_selection_ = 0;
    int enemy_area_filter_selection_ = 0;

    std::vector<PocketEntry> pockets_;
    std::vector<std::size_t> pocket_results_;
    std::size_t selected_pocket_index_ = 0;
    std::wstring pocket_search_text_;
    int pocket_filter_selection_ = 0;
    PocketKind pocket_kind_ = PocketKind::card;
};

} // namespace isaac_lens::controller
