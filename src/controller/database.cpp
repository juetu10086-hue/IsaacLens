#include "database.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <numeric>
#include <sstream>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "text_utils.h"

namespace isaac_lens::controller::database {
namespace {

using isaac_lens::controller::text::Utf8ToWide;
using isaac_lens::controller::text::CleanDescriptionMarkup;
using isaac_lens::controller::text::Lowercase;
using isaac_lens::controller::text::UnescapeWikiField;

bool ReadBinaryFileBulk(const std::filesystem::path& source, std::string& contents) {
    std::ifstream file(source, std::ios::binary | std::ios::ate);
    if (!file) return false;
    const auto end_pos = file.tellg();
    if (end_pos < 0 || end_pos > 64 * 1024 * 1024) return false;
    contents.resize(static_cast<std::size_t>(end_pos));
    if (contents.empty()) return true;
    file.seekg(0, std::ios::beg);
    return static_cast<bool>(file.read(contents.data(), static_cast<std::streamsize>(contents.size())));
}

template <typename Callback>
void ForEachLine(std::string_view contents, Callback&& callback) {
    std::size_t pos = 0;
    while (pos < contents.size()) {
        const std::size_t nl = contents.find('\n', pos);
        std::string_view line = nl == std::string_view::npos
            ? contents.substr(pos)
            : contents.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        callback(line);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
}

template <std::size_t MaxFields>
std::size_t SplitTabsFixed(std::string_view line, std::array<std::string_view, MaxFields>& fields) {
    std::size_t count = 0;
    std::size_t begin = 0;
    while (count < MaxFields) {
        const std::size_t tab = line.find('\t', begin);
        if (tab == std::string_view::npos) {
            fields[count++] = line.substr(begin);
            return count;
        }
        fields[count++] = line.substr(begin, tab - begin);
        begin = tab + 1;
    }
    return count;
}

template <typename IntType>
bool ParseIntToken(std::string_view text, IntType& out) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    if (text.empty()) return false;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{};
}

bool ParseDoubleToken(std::string_view text, double& out) noexcept {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    if (text.empty()) return false;
    const auto* end = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(text.data(), end, out);
    return ec == std::errc{};
}

struct EnemyTripletHash {
    std::size_t operator()(const std::array<int, 3>& k) const noexcept {
        std::size_t h = static_cast<std::size_t>(k[0]);
        h = (h * 1315423911u) ^ static_cast<std::size_t>(k[1]);
        h = (h * 2654435761u) ^ static_cast<std::size_t>(k[2]);
        return h;
    }
};

} // namespace

bool ReadLuaQuotedString(const std::string& text, std::size_t& cursor, std::string& value) {
    const std::size_t quote = text.find('"', cursor);
    if (quote == std::string::npos) return false;
    value.clear();
    bool escaped = false;
    for (cursor = quote + 1; cursor < text.size(); ++cursor) {
        const char ch = text[cursor];
        if (escaped) {
            if (ch == 'n') value.push_back('\n');
            else if (ch == 'r') value.push_back('\r');
            else if (ch == 't') value.push_back('\t');
            else value.push_back(ch);
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == '"') {
            ++cursor;
            return true;
        } else {
            value.push_back(ch);
        }
    }
    return false;
}

std::size_t ParseDescriptionRegion(const std::filesystem::path& source,
                                   const std::string& begin_marker,
                                   const std::string& end_marker,
                                   std::unordered_map<int, std::wstring>& descriptions) {
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;
    const std::size_t begin = contents.find(begin_marker);
    if (begin == std::string::npos) return 0;
    const std::size_t end_found = contents.find(end_marker, begin + begin_marker.size());
    const std::size_t end = end_found == std::string::npos ? contents.size() : end_found;
    std::size_t loaded = 0;
    std::size_t cursor = begin + begin_marker.size();
    while (cursor < end) {
        const std::size_t brace = contents.find('{', cursor);
        if (brace == std::string::npos || brace >= end) break;
        const std::size_t line_end = std::min(contents.find('\n', brace), end);
        std::size_t field_cursor = brace + 1;
        std::string id_text, ignored_name, description;
        if (!ReadLuaQuotedString(contents, field_cursor, id_text) || field_cursor > line_end ||
            !ReadLuaQuotedString(contents, field_cursor, ignored_name) || field_cursor > line_end ||
            !ReadLuaQuotedString(contents, field_cursor, description) || field_cursor > line_end) {
            cursor = line_end == std::string::npos ? end : line_end + 1;
            continue;
        }
        try {
            const int item_id = std::stoi(id_text);
            const std::wstring wide = Utf8ToWide(description);
            if (item_id > 0 && !wide.empty()) {
                descriptions[item_id] = CleanDescriptionMarkup(wide);
                ++loaded;
            }
        } catch (...) {
        }
        cursor = line_end == std::string::npos ? end : line_end + 1;
    }
    return loaded;
}

std::size_t LoadItemNames(const std::filesystem::path& game_directory,
                          std::unordered_map<int, std::wstring>& destination) {
    const std::filesystem::path source = game_directory / L"mods" /
        L"external item descriptions_836319872" / L"descriptions" / L"names" / L"zh_cn.lua";
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) {
        destination.clear();
        return 0;
    }
    std::unordered_map<int, std::wstring> loaded;
    std::size_t cursor = 0;
    while ((cursor = contents.find("[C_ID .. ", cursor)) != std::string::npos) {
        const std::size_t id_begin = cursor + 9;
        const std::size_t id_end = contents.find(']', id_begin);
        const std::size_t equals = id_end == std::string::npos ? std::string::npos : contents.find('=', id_end);
        const std::size_t quote = equals == std::string::npos ? std::string::npos : contents.find('"', equals);
        if (id_end == std::string::npos || quote == std::string::npos) break;
        int item_id = 0;
        try {
            item_id = std::stoi(contents.substr(id_begin, id_end - id_begin));
        } catch (...) {
            cursor = id_end + 1;
            continue;
        }
        std::string name;
        bool escaped = false;
        std::size_t index = quote + 1;
        for (; index < contents.size(); ++index) {
            const char ch = contents[index];
            if (escaped) {
                name.push_back(ch);
                escaped = false;
            } else if (ch == '\\') {
                escaped = true;
            } else if (ch == '"') {
                break;
            } else {
                name.push_back(ch);
            }
        }
        const std::wstring wide_name = Utf8ToWide(name);
        if (item_id > 0 && !wide_name.empty()) loaded[item_id] = wide_name;
        cursor = index < contents.size() ? index + 1 : contents.size();
    }
    destination = std::move(loaded);
    return destination.size();
}

std::size_t LoadItemDescriptions(const std::filesystem::path& game_directory,
                                 std::unordered_map<int, std::wstring>& destination) {
    const std::filesystem::path root = game_directory / L"mods" /
        L"external item descriptions_836319872" / L"descriptions";
    std::unordered_map<int, std::wstring> loaded;
    ParseDescriptionRegion(root / L"ab+" / L"zh_cn.lua", "collectibles={", ".trinkets={", loaded);
    ParseDescriptionRegion(root / L"rep" / L"zh_cn.lua", "local repCollectibles={",
                           "EID:updateDescriptionsViaTable(repCollectibles", loaded);
    ParseDescriptionRegion(root / L"rep+" / L"zh_cn.lua", "local collectibles = {",
                           "EID:updateDescriptionsViaTable(collectibles", loaded);
    destination = std::move(loaded);
    return destination.size();
}

std::size_t LoadSearchAliases(const std::filesystem::path& source,
                              std::unordered_map<int, std::wstring>& destination) {
    destination.clear();
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;
    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty() || line.front() == '#') return;
        std::array<std::string_view, 4> fields{};
        SplitTabsFixed(line, fields);
        int item_id = 0;
        if (!ParseIntToken(fields[0], item_id) || item_id <= 0) return;
        std::string combined;
        combined.reserve(fields[1].size() + fields[2].size() + fields[3].size() + 2);
        combined.append(fields[1]).push_back('\n');
        combined.append(fields[2]).push_back('\n');
        combined.append(fields[3]);
        const std::wstring tokens = Utf8ToWide(combined);
        if (!tokens.empty()) destination[item_id] = Lowercase(tokens);
    });
    return destination.size();
}

std::size_t LoadWikiCacheFile(const std::filesystem::path& source,
                              std::unordered_map<int, WikiItem>& destination,
                              bool chinese, const std::wstring& source_label,
                              std::wstring* fetched_at) {
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;
    std::unordered_map<int, WikiItem> loaded;
    loaded.reserve(1024);
    std::wstring cache_license = L"CC BY-SA 4.0";
    ForEachLine(contents, [&](std::string_view line) {
        if (line.starts_with("# fetched_at=")) {
            const std::wstring timestamp = Utf8ToWide(line.substr(13));
            if (fetched_at != nullptr)
                *fetched_at = timestamp.size() >= 10 ? timestamp.substr(0, 10) : timestamp;
            return;
        }
        if (line.starts_with("# license=")) {
            cache_license = Utf8ToWide(line.substr(10));
            return;
        }
        if (line.empty() || line.front() == '#') return;
        std::array<std::string_view, 9> fields{};
        if (SplitTabsFixed(line, fields) != 8) return;
        int item_id = 0;
        int quality = -1;
        std::uint64_t revision = 0;
        if (!ParseIntToken(fields[0], item_id) || item_id <= 0 ||
            !ParseIntToken(fields[1], quality) ||
            !ParseIntToken(fields[2], revision)) {
            return;
        }
        WikiItem item;
        item.quality = quality;
        item.revision = revision;
        item.title = UnescapeWikiField(fields[3]);
        item.quote = UnescapeWikiField(fields[4]);
        item.description = UnescapeWikiField(fields[5]);
        item.synergies = UnescapeWikiField(fields[6]);
        item.url = UnescapeWikiField(fields[7]);
        item.source_label = source_label;
        item.license = cache_license;
        item.chinese = chinese;
        loaded[item_id] = std::move(item);
    });
    destination = std::move(loaded);
    return destination.size();
}

std::size_t LoadWikiCaches(const std::filesystem::path& directory,
                           std::unordered_map<int, WikiItem>& english_destination,
                           std::unordered_map<int, WikiItem>& merged_destination,
                           const std::unordered_map<int, std::wstring>& local_names,
                           std::wstring& fetched_at,
                           std::size_t& chinese_count) {
    fetched_at = L"未找到缓存";
    english_destination.clear();
    merged_destination.clear();
    LoadWikiCacheFile(directory / L"wiki_items.tsv", english_destination,
                      false, L"wiki.gg", &fetched_at);
    merged_destination = english_destination;

    std::unordered_map<int, WikiItem> chinese_items;
    std::wstring chinese_date;
    chinese_count = LoadWikiCacheFile(directory / L"wiki_items_zh.tsv", chinese_items,
                                      true, L"以撒中文维基（灰机）", &chinese_date);
    for (auto& [item_id, chinese_item] : chinese_items) {
        const auto english = merged_destination.find(item_id);
        if (chinese_item.title.empty()) {
            const auto local_name = local_names.find(item_id);
            if (local_name != local_names.end()) chinese_item.title = local_name->second;
        }
        if (english != merged_destination.end()) {
            if (chinese_item.quality < 0) chinese_item.quality = english->second.quality;
            if (chinese_item.revision == 0) chinese_item.revision = english->second.revision;
            if (chinese_item.title.empty()) chinese_item.title = english->second.title;
            if (chinese_item.quote.empty()) chinese_item.quote = english->second.quote;
            if (chinese_item.description.empty()) chinese_item.description = english->second.description;
            if (chinese_item.synergies.empty()) chinese_item.synergies = english->second.synergies;
        }
        merged_destination[item_id] = std::move(chinese_item);
    }
    if (!chinese_date.empty()) fetched_at = chinese_date;
    return merged_destination.size();
}

std::size_t LoadEnemyDatabase(const std::filesystem::path& source,
                              std::vector<EnemyEntry>& destination,
                              std::vector<std::size_t>& result_indices) {
    destination.clear();
    result_indices.clear();
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;

    destination.reserve(1024);
    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty() || line.front() == '#') return;
        std::array<std::string_view, 12> fields{};
        if (SplitTabsFixed(line, fields) != 11) return;
        EnemyEntry entry;
        if (!ParseIntToken(fields[0], entry.type) ||
            !ParseIntToken(fields[1], entry.variant) ||
            !ParseIntToken(fields[2], entry.subtype) ||
            !ParseDoubleToken(fields[6], entry.hp)) {
            return;
        }
        entry.name = UnescapeWikiField(fields[3]);
        entry.english_name = UnescapeWikiField(fields[4]);
        entry.category = UnescapeWikiField(fields[5]);
        entry.boss = fields[7] == "1";
        entry.behavior = UnescapeWikiField(fields[8]);
        entry.description = UnescapeWikiField(fields[9]);
        entry.url = UnescapeWikiField(fields[10]);
        if (entry.type > 0 && entry.variant >= 0 && entry.subtype >= 0 && !entry.name.empty()) {
            destination.push_back(std::move(entry));
        }
    });
    result_indices.resize(destination.size());
    std::iota(result_indices.begin(), result_indices.end(), 0);
    return destination.size();
}

std::size_t LoadEnemyRoomLocations(const std::filesystem::path& source,
                                   std::vector<EnemyEntry>& destination) {
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;
    std::unordered_map<std::array<int, 3>, EnemyEntry*, EnemyTripletHash> by_triplet;
    by_triplet.reserve(destination.size());
    for (EnemyEntry& entry : destination) {
        by_triplet.try_emplace({entry.type, entry.variant, entry.subtype}, &entry);
    }
    std::size_t matched = 0;
    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty() || line.front() == '#') return;
        std::array<std::string_view, 9> fields{};
        if (SplitTabsFixed(line, fields) != 8) return;
        const std::string_view key = fields[0];
        const std::size_t first = key.find('.');
        const std::size_t second = first == std::string_view::npos
            ? std::string_view::npos : key.find('.', first + 1);
        if (first == std::string_view::npos || second == std::string_view::npos) return;
        int type = 0, variant = 0, subtype = 0;
        int room_count = 0, room_spawn_count = 0;
        if (!ParseIntToken(key.substr(0, first), type) ||
            !ParseIntToken(key.substr(first + 1, second - first - 1), variant) ||
            !ParseIntToken(key.substr(second + 1), subtype) ||
            !ParseIntToken(fields[6], room_count) ||
            !ParseIntToken(fields[7], room_spawn_count)) {
            return;
        }
        const auto it = by_triplet.find({type, variant, subtype});
        if (it == by_triplet.end()) return;
        EnemyEntry* found = it->second;
        found->room_area_label = UnescapeWikiField(fields[1]);
        found->room_area_detail = UnescapeWikiField(fields[2]);
        found->room_types = UnescapeWikiField(fields[3]);
        found->room_stages = UnescapeWikiField(fields[4]);
        found->room_source_status = UnescapeWikiField(fields[5]);
        found->room_count = std::max(0, room_count);
        found->room_spawn_count = std::max(0, room_spawn_count);
        found->room_data_loaded = true;
        ++matched;
    });
    return matched;
}

std::size_t LoadPocketDatabase(const std::filesystem::path& source,
                               std::vector<PocketEntry>& destination,
                               std::vector<std::size_t>& result_indices) {
    destination.clear();
    std::unordered_set<std::uint64_t> existing_keys;
    existing_keys.reserve(256);
    const auto pocket_key = [](PocketKind kind, int id) noexcept -> std::uint64_t {
        return (static_cast<std::uint64_t>(kind) << 32) | static_cast<std::uint32_t>(id);
    };
    std::string contents;
    if (ReadBinaryFileBulk(source, contents)) {
        destination.reserve(200);
        ForEachLine(contents, [&](std::string_view line) {
            if (line.empty() || line.front() == '#') return;
            std::array<std::string_view, 8> fields{};
            if (SplitTabsFixed(line, fields) != 7) return;
            int kind = -1, id = -1;
            if (!ParseIntToken(fields[0], kind) || kind < 0 || kind > 3 ||
                !ParseIntToken(fields[1], id) || id < 0) {
                return;
            }
            PocketEntry entry;
            entry.kind = static_cast<PocketKind>(kind);
            entry.id = id;
            entry.name = UnescapeWikiField(fields[2]);
            if (entry.name.empty()) return;
            entry.english_name = UnescapeWikiField(fields[3]);
            entry.effect = UnescapeWikiField(fields[4]);
            entry.source = UnescapeWikiField(fields[5]);
            entry.positive = fields[6] != "0";
            entry.search_index = text::Lowercase(
                entry.name + L"\n" + entry.english_name + L"\n" +
                std::to_wstring(entry.id) + L"\n" + entry.effect);
            existing_keys.insert(pocket_key(entry.kind, entry.id));
            destination.push_back(std::move(entry));
        });
    }
    const auto add_missing = [&destination, &existing_keys, &pocket_key](
                                 PocketKind kind, int id, const wchar_t* prefix) {
        if (!existing_keys.insert(pocket_key(kind, id)).second) return;
        PocketEntry entry;
        entry.kind = kind;
        entry.id = id;
        entry.name = std::wstring(prefix) + L" " + std::to_wstring(id);
        entry.english_name = L"ID " + std::to_wstring(id);
        entry.effect = L"当前离线包未缓存该条目的完整中文效果；保留 ID、筛选与槽位写入入口。\r\n"
                       L"可将网页保存为本地缓存后重新导入，不会在运行期间联网。";
        entry.source = kind == PocketKind::pill
            ? L"https://isaac.huijiwiki.com/wiki/胶囊"
            : L"https://isaac.huijiwiki.com/wiki/卡牌";
        entry.positive = true;
        destination.push_back(std::move(entry));
    };
    const auto add_range = [&add_missing](PocketKind kind, int first, int last, const wchar_t* prefix) {
        for (int id = first; id <= last; ++id) add_missing(kind, id, prefix);
    };
    add_range(PocketKind::card, 1, 31, L"卡牌");
    add_range(PocketKind::card, 42, 54, L"卡牌");
    add_range(PocketKind::card, 56, 80, L"卡牌");
    add_range(PocketKind::rune, 32, 41, L"符文");
    add_missing(PocketKind::rune, 55, L"符文");
    add_range(PocketKind::soul, 81, 97, L"魂石");
    add_range(PocketKind::pill, 0, 49, L"胶囊");
    add_missing(PocketKind::pill, 9999, L"金胶囊");
    std::sort(destination.begin(), destination.end(), [](const PocketEntry& lhs, const PocketEntry& rhs) {
        if (lhs.kind != rhs.kind) return lhs.kind < rhs.kind;
        return lhs.id < rhs.id;
    });
    result_indices.resize(destination.size());
    std::iota(result_indices.begin(), result_indices.end(), 0);
    return destination.size();
}

std::size_t LoadItemMetadata(const std::filesystem::path& source,
                             std::unordered_map<int, ItemMetadata>& destination) {
    destination.clear();
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;

    destination.reserve(1024);
    bool header = true;
    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty()) return;
        if (header) {
            header = false;
            if (line.starts_with("id\t")) return;
        }
        std::array<std::string_view, 5> fields{};
        SplitTabsFixed(line, fields);
        int item_id = 0, quality = -1;
        if (!ParseIntToken(fields[0], item_id) || item_id <= 0 ||
            !ParseIntToken(fields[2], quality)) {
            return;
        }
        ItemMetadata metadata;
        metadata.type = Utf8ToWide(fields[1]);
        metadata.quality = quality;
        metadata.tags = Utf8ToWide(fields[3]);
        metadata.dlc = Utf8ToWide(fields[4]);
        const std::wstring_view tags_view(metadata.tags);
        std::size_t pos = 0;
        while (pos < tags_view.size()) {
            while (pos < tags_view.size() && (tags_view[pos] == L' ' || tags_view[pos] == L'\t')) ++pos;
            if (pos >= tags_view.size()) break;
            std::size_t end = pos;
            while (end < tags_view.size() && tags_view[end] != L' ' && tags_view[end] != L'\t') ++end;
            metadata.tag_tokens.insert(Lowercase(std::wstring(tags_view.substr(pos, end - pos))));
            pos = end;
        }
        destination[item_id] = std::move(metadata);
    });
    return destination.size();
}

std::size_t LoadItemPools(const std::filesystem::path& source,
                          ItemPoolMemberships& memberships,
                          ItemPoolLabels& labels) {
    memberships.clear();
    labels.clear();
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;

    memberships.reserve(1024);
    labels.reserve(1024);
    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty() || line.front() == '#') return;
        std::array<std::string_view, 6> fields{};
        SplitTabsFixed(line, fields);
        int item_id = 0;
        if (!ParseIntToken(fields[2], item_id) || item_id <= 0) return;
        const std::wstring pool = Utf8ToWide(fields[0]);
        if (pool.empty()) return;
        const std::wstring label = Utf8ToWide(fields[1]);
        memberships[item_id].insert(pool);
        if (!label.empty()) {
            std::wstring& item_label = labels[item_id];
            if (item_label.empty()) {
                item_label = label;
            } else if (item_label.find(label) == std::wstring::npos) {
                item_label += L"、" + label;
            }
        }
    });
    return memberships.size();
}

std::size_t LoadManifest(const std::filesystem::path& source,
                         OfflineDatabaseInfo& destination) {
    destination = {};
    std::string contents;
    if (!ReadBinaryFileBulk(source, contents)) return 0;

    ForEachLine(contents, [&](std::string_view line) {
        if (line.empty() || line.front() == '#') return;
        const std::size_t tab = line.find('\t');
        if (tab == std::string_view::npos) return;
        const std::string_view key = line.substr(0, tab);
        const std::string_view value = line.substr(tab + 1);
        std::uint64_t num = 0;
        if (key == "schema_version") { int v = 0; if (ParseIntToken(value, v)) destination.schema_version = v; }
        else if (key == "item_count") { if (ParseIntToken(value, num)) destination.item_count = static_cast<std::size_t>(num); }
        else if (key == "alias_count") { if (ParseIntToken(value, num)) destination.alias_count = static_cast<std::size_t>(num); }
        else if (key == "tag_count") { if (ParseIntToken(value, num)) destination.tag_count = static_cast<std::size_t>(num); }
        else if (key == "source_count") { if (ParseIntToken(value, num)) destination.source_count = static_cast<std::size_t>(num); }
        else if (key == "synergy_count") { if (ParseIntToken(value, num)) destination.synergy_count = static_cast<std::size_t>(num); }
        else if (key == "english_wiki_count") { if (ParseIntToken(value, num)) destination.english_wiki_count = static_cast<std::size_t>(num); }
        else if (key == "chinese_wiki_count") { if (ParseIntToken(value, num)) destination.chinese_wiki_count = static_cast<std::size_t>(num); }
        else if (key == "metadata_count") { if (ParseIntToken(value, num)) destination.metadata_count = static_cast<std::size_t>(num); }
        else if (key == "enemy_count") { if (ParseIntToken(value, num)) destination.enemy_count = static_cast<std::size_t>(num); }
        else if (key == "generated_at") destination.generated_at = Utf8ToWide(value);
        else if (key == "database_sha256") destination.database_sha256 = Utf8ToWide(value);
        else if (key == "validation") destination.validation = Utf8ToWide(value);
        else if (key == "license_zh") destination.license_zh = Utf8ToWide(value);
        else if (key == "license_en") destination.license_en = Utf8ToWide(value);
    });
    destination.loaded = destination.schema_version > 0 && destination.item_count > 0;
    return destination.loaded ? destination.item_count : 0;
}

} // namespace isaac_lens::controller::database
