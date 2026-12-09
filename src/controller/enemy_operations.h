#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::enemies {

std::wstring FormatHp(double hp);
bool HasCachedDetail(const EnemyEntry& entry);
std::wstring CombatStyleLabel(const EnemyEntry& entry);
std::wstring FamilyLabel(const EnemyEntry& entry);
std::wstring AreaLabel(const EnemyEntry& entry);
std::wstring AreaDetailLabel(const EnemyEntry& entry);
void PopulateAreaInfo(EnemyEntry& entry);
void PopulateDerivedInfo(EnemyEntry& entry);
void ResolveRelatedAreas(std::vector<EnemyEntry>& entries);
std::wstring ThreatLabel(const EnemyEntry& entry);
std::vector<std::wstring> CombatFilterLabels();
std::vector<std::wstring> FamilyFilterLabels();
std::vector<std::wstring> AreaFilterLabels();
std::wstring CombatFilterLabel(int selection);
std::wstring FamilyFilterLabel(int selection);
std::wstring AreaFilterLabel(int selection);
std::vector<std::size_t> FilterResults(const std::vector<EnemyEntry>& database,
                                       int category_selection, std::wstring_view query,
                                       int combat_selection = 0,
                                       int family_selection = 0,
                                       int area_selection = 0);

} // namespace isaac_lens::controller::enemies
