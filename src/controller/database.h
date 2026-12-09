#pragma once

#include <filesystem>
#include <string>
#include <unordered_map>

#include "controller_types.h"

namespace isaac_lens::controller::database {

std::size_t LoadItemMetadata(const std::filesystem::path& source,
                             std::unordered_map<int, ItemMetadata>& destination);
std::size_t LoadItemPools(const std::filesystem::path& source,
                          ItemPoolMemberships& memberships,
                          ItemPoolLabels& labels);
std::size_t LoadManifest(const std::filesystem::path& source,
                         OfflineDatabaseInfo& destination);
std::size_t LoadItemNames(const std::filesystem::path& game_directory,
                          std::unordered_map<int, std::wstring>& destination);
std::size_t LoadItemDescriptions(const std::filesystem::path& game_directory,
                                 std::unordered_map<int, std::wstring>& destination);
std::size_t LoadSearchAliases(const std::filesystem::path& source,
                              std::unordered_map<int, std::wstring>& destination);
std::size_t LoadWikiCaches(const std::filesystem::path& directory,
                           std::unordered_map<int, WikiItem>& english_destination,
                           std::unordered_map<int, WikiItem>& merged_destination,
                           const std::unordered_map<int, std::wstring>& local_names,
                           std::wstring& fetched_at,
                           std::size_t& chinese_count);
std::size_t LoadEnemyDatabase(const std::filesystem::path& source,
                              std::vector<EnemyEntry>& destination,
                              std::vector<std::size_t>& result_indices);
std::size_t LoadEnemyRoomLocations(const std::filesystem::path& source,
                                   std::vector<EnemyEntry>& destination);
std::size_t LoadPocketDatabase(const std::filesystem::path& source,
                               std::vector<PocketEntry>& destination,
                               std::vector<std::size_t>& result_indices);

} // namespace isaac_lens::controller::database
