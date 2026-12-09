#include "library_navigation_regressions.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <vector>

#include "encyclopedia_controller.h"
#include "global_search.h"
#include "item_detail_navigation.h"
#include "library_collection.h"
#include "library_visit_retry.h"
#include "collection_journal_rules.h"
#include "collection_replay_state.h"
#include "win32_utils.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

std::filesystem::path NewJournalFixture() {
    std::array<wchar_t, 32768> executable{};
    const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
                                            static_cast<DWORD>(executable.size()));
    Require(length != 0 && length < executable.size(), "Cannot locate test artifacts");
    const auto directory = std::filesystem::path(executable.data()).parent_path();
    std::array<wchar_t, MAX_PATH> filename{};
    Require(GetTempFileNameW(directory.c_str(), L"ilc", 0, filename.data()) != 0,
            "Cannot create new collection fixture");
    // Preserve newly generated fixtures with this build, never overwrite or
    // remove a user's journal or a previous build's artifacts.
    return filename.data();
}

void AppendFixture(const std::filesystem::path& file, const std::string& text) {
    std::ofstream output(file, std::ios::binary | std::ios::app);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    output.flush();
    Require(static_cast<bool>(output), "Cannot append isolated journal fixture");
}
} // namespace

void RunLibraryNavigationRegressions() {
    using namespace library_collection;
    const Key item{Kind::item, 4};
    const Key enemy{Kind::enemy, 20, 1, 2};
    const Key rune{Kind::pocket, 32, 0, 0, static_cast<int>(PocketKind::rune)};
    const Key card{Kind::pocket, 32, 0, 0, static_cast<int>(PocketKind::card)};
    const Key pill_zero{Kind::pocket, 0, 0, 0, static_cast<int>(PocketKind::pill)};
    const Key pickup{Kind::pickup, 0, 40, 7};
    for (const Key& key : {item, enemy, rune, card, pill_zero, pickup}) {
        Require(Valid(key), "Stable key incorrectly rejected");
        Require(Decode(Encode(key)) == std::optional<Key>(key), "Stable key round-trip failed");
    }
    Require(rune != card, "Pocket category must participate in stable identity");
    for (const char* invalid : {"", "c:0", "e:20:1", "e:20:-1:0", "p:4:1",
                                "p:0:0", "d:0:7", "c:4:2", "c:2147483648", "c:4x"})
        Require(!Decode(invalid), "Malformed stable key accepted");

    journal::Record record;
    Require(journal::Parse(" 12\tv p:3:0\r", 11, record) && record.revision == 12 &&
            record.operation == 'v' && record.key == pill_zero, "Journal token parsing changed stable identity");
    const auto old_record = record;
    for (const char* invalid : {"", "0 + c:4", "11 + c:4", "-2 + c:4", "+12 + c:4",
        "18446744073709551615 + c:4", "18446744073709551616 + c:4", "12x + c:4",
        "12 ? c:4", "12 ++ c:4", "12 + c:0", "12 + c:4 extra", "12 +"}) {
        Require(!journal::Parse(invalid, 11, record) && record.revision == old_record.revision &&
                record.key == old_record.key && record.operation == old_record.operation,
                "Malformed journal line changed parsed output");
    }
    Require(!journal::Parse(std::string(257, ' '), 0, record), "Oversized journal line accepted");
    Require(journal::FitsAppend(journal::kMaximumBytes - 10, 10, 1) &&
            !journal::FitsAppend(journal::kMaximumBytes - 10, 11, 1) &&
            !journal::FitsAppend(journal::kMaximumBytes + 1, 0, 1) &&
            !journal::FitsAppend(0, 1, (std::numeric_limits<std::uint64_t>::max)() - 1),
            "Journal growth or revision overflow was not bounded before writing");

    journal::ReplayState indexed;
    std::vector<Key> expected_favorites, expected_recent, actual_favorites, actual_recent;
    std::uint64_t revision = 0;
    const auto compare_replay = [&](char operation, const Key& key) {
        Require(indexed.Apply({++revision, operation, key}), "Indexed replay rejected a valid record");
        auto& expected = operation == 'v' ? expected_recent : expected_favorites;
        const auto found = std::find(expected.begin(), expected.end(), key);
        if (found != expected.end()) expected.erase(found);
        if (operation == '+') expected.push_back(key);
        else if (operation == 'v') {
            expected.insert(expected.begin(), key);
            if (expected.size() > Store::kRecentLimit) expected.resize(Store::kRecentLimit);
        }
        indexed.Export(actual_favorites, actual_recent);
        Require(actual_favorites == expected_favorites && actual_recent == expected_recent &&
                indexed.Revision() == revision, "Indexed replay changed vector journal order/semantics");
    };
    for (const Key& key : {item, enemy, rune, card, pill_zero, pickup}) {
        compare_replay('+', key);compare_replay('v', key);
    }
    compare_replay('+', item); // An explicit repeated + moves to the end.
    compare_replay('-', rune);compare_replay('-', rune);compare_replay('+', rune);
    for (int id = 1; id <= 140; ++id) {
        compare_replay('v', {Kind::item, id});
        compare_replay('+', {Kind::item, id});
    }
    compare_replay('v', item); // Reintroduce an evicted recent entry.
    for (int step = 0; step < 1200; ++step) {
        const int id = 1 + (step * 37) % 211;
        compare_replay(step % 3 == 0 ? '+' : step % 3 == 1 ? '-' : 'v', {Kind::item, id});
    }
    const auto favorite_before_invalid = actual_favorites;
    const auto recent_before_invalid = actual_recent;
    for (const journal::Record& invalid : {
            journal::Record{0, '+', item}, journal::Record{revision, '+', item},
            journal::Record{revision + 1, '?', item}, journal::Record{revision + 1, '+', {Kind::item, -1}},
            journal::Record{(std::numeric_limits<std::uint64_t>::max)(), '+', item}})
        Require(!indexed.Apply(invalid) && indexed.Revision() == revision,
                "Invalid indexed record advanced the replay revision");
    indexed.Export(actual_favorites, actual_recent);
    Require(actual_favorites == favorite_before_invalid && actual_recent == recent_before_invalid,
            "Invalid record changed indexed replay content");

    Store store;
    const auto fixture = NewJournalFixture();
    std::wstring error;
    Require(store.Load(fixture, error), "Cannot load new journal");
    Require(store.ToggleFavorite(item, error) && store.IsFavorite(item), "Favorite did not persist");
    Require(store.SetFavorite(enemy, true, error), "Enemy favorite failed");
    Require(store.RecordVisit(item, error), "Visit append failed");
    const auto bytes = std::filesystem::file_size(fixture);
    Require(store.RecordVisit(item, error) && std::filesystem::file_size(fixture) == bytes,
            "Repeated redraw must not append duplicate visits");
    Require(store.RecordVisit(enemy, error) && store.RecordVisit(item, error), "Visit reorder failed");
    Require(store.Recent().size() == 2 && store.Recent().front() == item,
            "Recent order must be newest-first and unique");
    Require(store.SetFavorite(item, false, error), "Favorite removal failed");
    Store reloaded;
    Require(reloaded.Load(fixture, error) && !reloaded.IsFavorite(item) &&
            reloaded.IsFavorite(enemy) && reloaded.Recent() == store.Recent(),
            "Journal replay did not restore preferences");
    const auto valid_bytes = std::filesystem::file_size(fixture);
    Require(!store.RecordVisit({Kind::item, -1}, error) &&
            std::filesystem::file_size(fixture) == valid_bytes,
            "Invalid identity changed the journal");

    const auto saved_favorites = store.Favorites();
    const auto saved_recent = store.Recent();
    const auto saved_path = store.Path();
    const auto invalid_fixture = NewJournalFixture();
    AppendFixture(invalid_fixture, "NOT_A_COLLECTION\n1 + c:4\n");
    Require(!store.Load(invalid_fixture, error) && !error.empty() &&
            store.Path() == saved_path && store.Favorites() == saved_favorites && store.Recent() == saved_recent,
            "Failed reload erased live favorites or redirected their save path");
    Require(!store.Load({}, error) && store.Path() == saved_path && store.Favorites() == saved_favorites,
            "Empty reload path erased valid preferences");
    Require(store.SetFavorite(item, true, error), "Failed reload disabled the valid journal");
    {
        win32::UniqueHandle writer(CreateFileW(fixture.c_str(), GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        Require(writer.valid(), "Cannot lock isolated journal for a failure fixture");
        const auto old_favorites = store.Favorites();
        const auto old_recent = store.Recent();
        const auto old_bytes = std::filesystem::file_size(fixture);
        Require(!store.RecordVisit(rune, error) && store.Favorites() == old_favorites &&
                store.Recent() == old_recent && std::filesystem::file_size(fixture) == old_bytes,
                "Writer conflict changed memory or a locked journal");
    }
    const auto shared_fixture = NewJournalFixture();
    Store first, second;
    Require(first.Load(shared_fixture, error) && second.Load(shared_fixture, error), "Cannot load two journal owners");
    Require(first.SetFavorite(item, true, error) && second.SetFavorite(enemy, true, error) &&
            second.IsFavorite(item) && second.IsFavorite(enemy), "Concurrent owner's new favorite was not merged");
    Require(first.RecordVisit(rune, error) && first.IsFavorite(enemy), "Stale owner did not replay appended records");
    Store shared_reloaded;
    Require(shared_reloaded.Load(shared_fixture, error) && shared_reloaded.IsFavorite(item) &&
            shared_reloaded.IsFavorite(enemy) && shared_reloaded.Recent().front() == rune,
            "Duplicate revisions lost another instance's favorites on replay");

    const auto recovery_fixture = NewJournalFixture();
    AppendFixture(recovery_fixture, std::string(journal::kHeader) + "\n1 + c:4\n-2 + c:5\n" +
        "2 + c:6" + std::string(300, ' ') + "\n2 + c:7\n3 v c:4\n4 + c:");
    Store recovered;
    Require(recovered.Load(recovery_fixture, error) && recovered.IsFavorite(item) &&
            recovered.IsFavorite({Kind::item, 7}) && !recovered.IsFavorite({Kind::item, 5}) &&
            !recovered.IsFavorite({Kind::item, 6}), "Bounded replay consumed a negative revision or overlong line");
    Require(recovered.SetFavorite(enemy, true, error), "Cannot append after interrupted record");
    Store recovery_reloaded;
    Require(recovery_reloaded.Load(recovery_fixture, error) && recovery_reloaded.IsFavorite(enemy) &&
            recovery_reloaded.IsFavorite(item), "Newline isolation failed after interrupted final record");

    const auto order_fixture = NewJournalFixture();
    const std::string order_text = std::string(journal::kHeader) +
        "\n1 + c:4\n2 + e:20:1:2\n3 + c:4\n4 - e:20:1:2\n5 + p:1:32\n" +
        "6 v c:4\n7 v p:1:32\n8 v c:4\n7 + c:9\n9 + e:20:1:2\n";
    AppendFixture(order_fixture, order_text);
    const auto order_bytes = std::filesystem::file_size(order_fixture);
    Store ordered;
    Require(ordered.Load(order_fixture, error) && ordered.Favorites() ==
            std::vector<Key>({item, rune, enemy}) && ordered.Recent() ==
            std::vector<Key>({item, rune}) && std::filesystem::file_size(order_fixture) == order_bytes,
            "File replay changed favorite reinsertion order or rewrote the journal");
    Require(ordered.RecordVisit(pickup, error), "Indexed file replay did not resume normal append");
    Store order_reloaded;
    Require(order_reloaded.Load(order_fixture, error) && order_reloaded.Favorites() == ordered.Favorites() &&
            order_reloaded.Recent() == ordered.Recent(), "Indexed replay diverged after a normal append");

    global_search::Entry item_entry;
    item_entry.name = L"魔法蘑菇";
    item_entry.search_text = L"魔法蘑菇 蘑菇头 4";
    item_entry.compact_search_text = L"魔法蘑菇蘑菇头4";
    item_entry.key = item;
    global_search::Entry enemy_entry;
    enemy_entry.name = L"苍蝇";
    enemy_entry.search_text = L"苍蝇 20.1.2";
    enemy_entry.compact_search_text = L"苍蝇2012";
    enemy_entry.key = enemy;
    // Database order is reversed: saved keys must not follow old row indexes.
    const std::vector<global_search::Entry> entries{enemy_entry, item_entry};
    const std::vector<Key> saved{item, {Kind::item, 999999}, enemy, item};
    Require(global_search::FindCollection(entries, {}, saved) ==
            std::vector<std::size_t>({1, 0}), "Collection mapped a stale index or duplicate");
    Require(global_search::FindCollection(entries, L"蘑菇头", saved) ==
            std::vector<std::size_t>({1}), "Favorite alias search failed");
    Require(global_search::FindCollection(entries, {}, saved, 1) ==
            std::vector<std::size_t>({1}), "Collection result limit failed");
    Require(global_search::FindCollection(entries, {}, saved, 0).empty(),
            "Zero collection limit ignored");
    Require(global_search::FindCollection({enemy_entry, item_entry, item_entry}, {}, {item, item}) ==
            std::vector<std::size_t>({1}), "Indexed collection changed first-entry identity or uniqueness");

    pickups::Catalog pickup_catalog;
    trinkets::Entry formal;
    formal.id = 1;
    formal.name = L"正式饰品名称";
    formal.english_name = L"Official Trinket";
    formal.aliases = L"测试别名";
    formal.subtitle = L"测试短述";
    formal.effect = L"效果关键词生命恢复";
    trinkets::Catalog trinket_catalog;
    trinket_catalog.Adopt({formal}, pickup_catalog);
    const auto combined = global_search::BuildEntries({}, {}, {}, pickup_catalog, trinket_catalog);
    const Key trinket_key{Kind::pickup, 0, 350, 1};
    const auto found_trinket = std::find_if(combined.begin(), combined.end(),
        [&](const auto& row) { return row.key == trinket_key; });
    Require(found_trinket != combined.end() && found_trinket->name == formal.name &&
            found_trinket->reference.kind == room_entity_inspector::ReferenceKind::trinket &&
            found_trinket->reference.id == 1,
            "Global trinket search did not retain the formal name or open rich warehouse details");
    Require(std::count_if(combined.begin(), combined.end(),
        [&](const auto& row) { return row.key == trinket_key; }) == 1,
        "Global search duplicated a trinket and its pickup-catalog projection");
    const auto rich_index = static_cast<std::size_t>(found_trinket - combined.begin());
    for (const wchar_t* query : {L"测试别名", L"生命恢复", L"测试短述", L"T1", L"5.350.1"}) {
        const auto matches = global_search::Find(combined, query);
        Require(std::find(matches.begin(), matches.end(), rich_index) != matches.end(),
                "Rich trinket search omitted aliases, effect, subtitle or stable numbers");
    }
    Require(global_search::FindCollection(combined, {}, {trinket_key}) ==
            std::vector<std::size_t>({rich_index}), "Old pickup-key favorite lost its trinket warehouse target");
    for (int id : {0, 2}) {
        const Key fallback_key{Kind::pickup, 0, 350, id};
        const auto fallback = std::find_if(combined.begin(), combined.end(),
            [&](const auto& row) { return row.key == fallback_key; });
        Require(fallback != combined.end() &&
                fallback->reference.kind == room_entity_inspector::ReferenceKind::pickup_catalog,
                "Random or missing rich trinket lost its existing pickup fallback");
    }
    const int golden = 1 | kTrinketGoldenFlag;
    const auto golden_reference = room_entity_inspector::TrinketReference(trinket_catalog, golden);
    Require(golden_reference.kind == room_entity_inspector::ReferenceKind::trinket &&
            golden_reference.id == golden, "Golden room trinket lost its warehouse variant");
    for (int invalid : {0, -1, 2, 47, 190, 1 | 0x10000})
        Require(room_entity_inspector::TrinketReference(trinket_catalog, invalid).kind ==
                room_entity_inspector::ReferenceKind::none, "Unmatched/invalid trinket was presented as rich offline data");

    VisitRetryGate retry;
    const std::filesystem::path retry_path(L"preferences\\collection.txt");
    Require(retry.ShouldAttempt(item, retry_path, 100), "First visit retry was blocked");
    retry.Complete(false, 100);
    Require(!retry.ShouldAttempt(item, retry_path, 101) &&
            !retry.ShouldAttempt(item, retry_path, 1099), "Failed redraw caused immediate repeated disk writes");
    Require(retry.ShouldAttempt(item, retry_path, 1100), "Same failed identity was permanently suppressed");
    retry.Complete(true, 1100);
    Require(retry.ShouldAttempt(item, retry_path, 1101), "Successful visit blocked Store's normal deduplication");
    retry.Complete(false, 1101);
    Require(retry.ShouldAttempt(enemy, retry_path, 1102), "Failed identity blocked a different browsed entry");
    retry.Complete(false, 1102);
    Require(retry.ShouldAttempt(enemy, L"other\\collection.txt", 1103), "New save path inherited a stale retry delay");
    retry.Complete(false, 1103);
    Require(retry.ShouldAttempt(enemy, L"other\\collection.txt", 1), "Clock rollback permanently blocked a retry");
    Require(!retry.ShouldAttempt({Kind::item, -1}, retry_path, 5000) &&
            !retry.ShouldAttempt(item, {}, 5000), "Invalid visit identity/path entered the retry gate");

    global_search::Entry duplicate = item_entry;
    duplicate.key = {Kind::item, 5};
    global_search::Entry prefix;
    prefix.name = L"魔法蘑菇套装";
    prefix.search_text = prefix.name;
    prefix.compact_search_text = prefix.name;
    prefix.key = {Kind::item, 6};
    const std::vector<global_search::Entry> ranked{prefix, duplicate, item_entry};
    Require(global_search::Find(ranked, L"魔法蘑菇", 2) ==
            std::vector<std::size_t>({1, 2}), "Limited rank sort lost exact matches or stable ties");
    Require(global_search::Find(ranked, L"魔法蘑菇", 0).empty(), "Zero search limit ignored");
    global_search::Entry mixed_case;
    mixed_case.name = L"The Head";
    mixed_case.normalized_name = L"the head";
    mixed_case.search_text = L"the head";
    mixed_case.compact_search_text = L"thehead";
    Require(global_search::Find({mixed_case}, L"THE HEAD") ==
            std::vector<std::size_t>({0}), "Cached name matching changed case-insensitive search");

    item_navigation::History history;
    auto location = item_navigation::Capture(nullptr, 4, DetailTab::synergies, L"狗头");
    location.scroll = {7, 300};
    location.selection = {10, 15};
    history.Push(location);
    const auto restored = history.Pop();
    Require(restored && restored->item_id == 4 && restored->tab == DetailTab::synergies &&
            restored->detail_search == L"狗头" && restored->scroll.y == 300 &&
            restored->selection.cpMax == 15, "Back navigation lost reading location");
    Require(!history.Pop(), "Empty navigation must not return a stale location");
    for (int id = 1; id <= 101; ++id)
        history.Push(item_navigation::Capture(nullptr, id, DetailTab::effects));
    for (int id = 101; id >= 2; --id) {
        const auto entry = history.Pop();
        Require(entry && entry->item_id == id, "Navigation order/cap failed");
    }
    Require(!history.Pop(), "Navigation history exceeded 100 entries");

    Require(ParseEnemySpawnQuantity(L"1") == 1 && ParseEnemySpawnQuantity(L" 16 ") == 16,
            "Valid entity quantity rejected");
    for (const wchar_t* invalid : {L"", L" ", L"0", L"17", L"-1", L"+1", L"1.0",
                                   L"1abc", L"999999999999999999999"})
        Require(!ParseEnemySpawnQuantity(invalid), "Invalid quantity silently defaulted");
}
} // namespace isaac_lens::controller::tests
