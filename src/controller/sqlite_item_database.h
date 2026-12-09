#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "controller_types.h"
#include "pickup_catalog.h"
#include "trinket_catalog.h"

namespace isaac_lens::controller::rich_database {

struct LoadResult {
    std::size_t item_count = 0;
    std::wstring diagnostic;
};

struct PocketLoadResult {
    std::size_t pocket_count = 0;
    std::wstring diagnostic;
};

struct EnemyLoadResult {
    std::size_t enemy_count = 0;
    std::wstring diagnostic;
};

struct PickupLoadResult {
    std::size_t pickup_count = 0;
    std::wstring diagnostic;
};

// Loads only the read-only item detail projections needed by the UI. The
// SQLite DLL is resolved dynamically; if it is unavailable, callers keep the
// existing TSV data path without changing behaviour.
LoadResult LoadItemDetails(
    const std::filesystem::path& database_path,
    std::unordered_map<int, ItemRichData>& destination) noexcept;

// Reads the structured 148-entry pocket projection when present. The caller
// can keep the existing TSV data as a fallback when pocket_count is zero.
PocketLoadResult LoadPocketData(
    const std::filesystem::path& database_path,
    std::vector<PocketEntry>& destination) noexcept;

// Reads the optional structured enemy projection. The TSV enemy cache remains
// the source of truth for the descriptive text; this call only enriches rows
// that already exist in that cache.
EnemyLoadResult LoadEnemyData(
    const std::filesystem::path& database_path,
    std::vector<EnemyEntry>& destination) noexcept;

// Reads authoritative pickup entity tuples plus pocket-card and trinket IDs.
// The destination is left untouched on failure so callers can keep the
// complete in-process fallback without mutating the offline database.
PickupLoadResult LoadPickupCatalog(
    const std::filesystem::path& database_path,
    std::vector<pickups::Entry>& destination) noexcept;

LoadResult LoadTrinkets(const std::filesystem::path& database_path,
                       std::vector<trinkets::Entry>& destination) noexcept;

} // namespace isaac_lens::controller::rich_database
