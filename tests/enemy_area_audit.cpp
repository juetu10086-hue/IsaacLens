#include "database.h"
#include "enemy_operations.h"
#include "sqlite_item_database.h"
#include <iostream>
#include <stdexcept>

using namespace isaac_lens::controller;
void Require(bool value) { if (!value) throw std::runtime_error("enemy area regression"); }
int wmain(int argc, wchar_t** argv) {
    try {
        for (const auto& [prose, expected] : std::vector<std::pair<std::wstring, std::wstring>>{
            {L"肉山可以在洞穴和淹水洞穴中找到。", L"洞穴系"},
            {L"主要在坟场出现。", L"深牢系"},
            {L"它是暗室的最终头目。", L"阴间/暗室系"},
            {L"是家的第一个头目。", L"家/特殊"},
            {L"是下水道独有的怪物。", L"下水道系"},
            {L"在尸宫Ⅱ的头目房中开始战斗。", L"尸宫系"},
            {L"它是第二章中的天启骑士。", L"洞穴系"},
            {L"会生成在墓穴中。", L"洞穴系"},
            {L"不会出现在地下室。", L"资料未标注"},
            {L"会生成在洞穴，除了地下室。", L"洞穴系"}}) {
            EnemyEntry e; e.behavior = prose; enemies::PopulateDerivedInfo(e);
            Require(enemies::AreaLabel(e) == expected);
        }
        std::vector<EnemyEntry> related(3);
        related[0].type = related[1].type = related[2].type = 20;
        related[0].name = L"萌死戳"; related[0].behavior = L"会生成在地下室。";
        related[1].name = L"萌死戳【红色变异】"; related[1].subtype = 1;
        related[2].name = L"其他实体"; related[2].subtype = 2;
        for (auto& e : related) enemies::PopulateDerivedInfo(e);
        enemies::ResolveRelatedAreas(related);
        Require(enemies::AreaLabel(related[1]) == L"地下室系");
        Require(enemies::AreaLabel(related[2]) == L"资料未标注");
        Require(argc == 2);
        const std::filesystem::path package(argv[1]);
        std::vector<EnemyEntry> rows; std::vector<std::size_t> indices;
        Require(database::LoadEnemyDatabase(package / L"wiki_enemies_zh.tsv", rows, indices) == 677);
        const auto original = rows;
        const auto rich = rich_database::LoadEnemyData(package / L"isaac_lens.db", rows);
        Require(rich.enemy_count == 677);
        for (std::size_t i=0; i<rows.size(); ++i) {
            Require(rows[i].behavior == original[i].behavior && rows[i].description == original[i].description);
        }
        Require(database::LoadEnemyRoomLocations(package / L"enemy_room_locations.tsv", rows) == 677);
        for (auto& e : rows) enemies::PopulateDerivedInfo(e);
        enemies::ResolveRelatedAreas(rows);
        int unknown=0, cached=0, reference=0;
        for (const auto& e : rows) {
            unknown += enemies::AreaLabel(e) == L"资料未标注";
            cached += enemies::HasCachedDetail(e);
            reference += e.area_detail.find(L"同主体变种") != std::wstring::npos;
        }
        std::cout << "PASS: area expressions, exclusions, variant isolation, SQLite text preservation\n"
                  << "rows=" << rows.size() << " unknown=" << unknown << " cached=" << cached
                  << " variant_references=" << reference << '\n';
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what(); return 1; }
}
