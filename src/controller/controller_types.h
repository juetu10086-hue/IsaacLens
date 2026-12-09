#pragma once

#include <Windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "protocol.h"

namespace isaac_lens::controller {

struct InventorySnapshot {
    // Identifies the controller pipe session that produced this snapshot.
    // Zero is reserved for controller-generated inactive/reset snapshots.
    std::uint64_t session_id = 0;
    // Monotonic agent sequence. Zero is reserved for controller-generated
    // inactive/reset snapshots and is accepted without ordering checks.
    std::uint64_t snapshot_sequence = 0;
    std::uint64_t monotonic_milliseconds = 0;
    bool active = false;
    // A missing readback is distinct from a confirmed empty inventory.
    bool collectibles_available = true;
    std::uint32_t player_count = 0;
    std::uint32_t selected_player_index = 0;
    std::uint32_t context_flags = 0;
    std::int32_t stage = 0;
    std::int32_t stage_type = 0;
    std::int32_t room_index = 0;
    std::int32_t previous_room_index = -1;
    std::int32_t room_type = 0;
    std::int32_t difficulty = 0;
    std::uint32_t frame_count = 0;
    std::int32_t alive_enemies = -1;
    std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers> players{};
    std::vector<isaac_lens::CollectibleStack> collectibles;
    std::uint32_t total_room_entity_types = 0;
    std::uint32_t total_room_entities = 0;
    std::vector<isaac_lens::RoomEntityStack> room_entities;
    // Controller-side event; not part of the agent's wire protocol.
    bool run_time_rewound = false;
};

struct GameStateMessage {
    std::uint64_t session_id = 0;
    std::uint64_t snapshot_sequence = 0;
    std::wstring text;
};

struct AgentStatusMessage {
    std::uint64_t session_id = 0;
    std::uint32_t status = 0;
    ULONGLONG heartbeat_milliseconds = 0;
};

struct WikiItem {
    int quality = -1;
    std::uint64_t revision = 0;
    std::wstring title;
    std::wstring quote;
    std::wstring description;
    std::wstring synergies;
    std::wstring url;
    std::wstring source_label = L"wiki.gg";
    std::wstring license = L"CC BY-SA 4.0";
    bool chinese = false;
};

struct ItemSynergyRecord {
    int partner_id = 0;
    std::wstring locale;
    std::wstring text;
    std::wstring confidence;
};

struct ItemPoolRule {
    std::wstring pool_key;
    std::wstring pool_label;
    double weight = 0.0;
    double decrease_by = 0.0;
    double remove_on = 0.0;
    std::wstring source_version;
};

struct ItemSourceRecord {
    std::wstring locale;
    std::wstring label;
    std::wstring url;
    std::uint64_t revision = 0;
    std::wstring license;
    std::wstring fetched_at;
};

struct ItemMediaRecord {
    std::wstring role;
    std::wstring title;
    std::wstring local_path;
    std::wstring match_status;
    bool animated = false;
};

struct ItemReviewRecord {
    int record_id = 0;
    std::wstring field;
    int priority = 0;
    std::wstring reason;
    std::wstring current_value;
    std::wstring offline_value;
    std::wstring suggested_value;
    std::wstring status;
    std::wstring notes;
};

struct ItemConflictRecord {
    int partner_id = 0;
    std::wstring reason;
    std::wstring severity;
    std::wstring source;
};

struct ItemTransformationRecord {
    std::wstring set_name;
    int minimum_count = 0;
    std::wstring bonus;
    std::wstring source;
};

// Fields merged from the rich offline SQLite database. These are runtime-only
// and do not replace the existing TSV/Wiki records, so older packages remain
// fully compatible when SQLite is unavailable.
struct ItemRichData {
    bool loaded = false;
    // Data:Item.tabx namezh is the canonical Chinese item label. Keep it
    // separate from the older runtime/Wiki cache title and search aliases.
    std::wstring wiki_official_title_zh;
    std::wstring wiki_name_list;
    std::wstring effective_title_zh;
    std::wstring effective_description_zh;
    std::wstring effect_summary;
    std::wstring aliases;
    std::wstring tags;
    std::wstring runtime_dlc;
    std::wstring wiki_source;
    std::wstring applied_fallbacks;
    std::wstring runtime_title_zh;
    std::wstring wiki_name_zh;
    std::wstring appearance;
    std::wstring unlock;
    std::wstring charge;
    std::wstring subtype;
    std::wstring entity;
    std::wstring tear;
    std::wstring item_type;
    std::wstring item_source;
    std::wstring pill_polarity;
    std::wstring tag_repp;
    std::wstring charge_repp;
    int pill_class = -1;
    int quality_repp = -1;
    int craft_quality = -1;
    int craft_quality_repp = -1;
    std::wstring runtime_type;
    std::wstring name_zh_status;
    std::wstring description_zh_status;
    std::wstring icon_status;
    std::wstring runtime_description_zh;
    std::wstring wiki_desc_zh;
    std::wstring wiki_effect;
    std::wstring runtime_icon_path;
    std::wstring runtime_icon_sha1;
    std::wstring api_appearance;
    std::wstring api_tag;
    std::wstring api_unlock;
    std::wstring api_charge;
    std::wstring api_subtype;
    std::wstring api_entity;
    std::wstring api_tear;
    int quality_delta = 0;
    int api_shop_price = -1;
    int api_devil_price = -1;
    std::wstring source_document;
    std::wstring merge_state;
    std::wstring review_summary;
    int effective_quality = -1;
    int runtime_quality = -1;
    int wiki_quality = -1;
    int shop_price = -1;
    int devil_price = -1;
    std::vector<ItemReviewRecord> reviews;
    std::vector<ItemConflictRecord> conflicts;
    std::vector<ItemTransformationRecord> transformations;
    std::vector<ItemSynergyRecord> synergies;
    std::vector<ItemPoolRule> pool_rules;
    std::vector<ItemSourceRecord> sources;
    std::vector<ItemMediaRecord> media;
};

struct EnemyEntry {
    int type = 0;
    int variant = 0;
    int subtype = 0;
    double hp = 0.0;
    bool boss = false;
    std::wstring name;
    std::wstring english_name;
    std::wstring category;
    std::wstring behavior;
    std::wstring description;
    std::wstring url;
    // Structured fields from entity_data/enemy_catalog. They are optional so
    // older TSV-only packages remain fully usable.
    std::wstring image;
    std::wstring icon;
    std::wstring sprite;
    std::wstring entity_tag;
    std::wstring entity_tips;
    std::wstring entity_source;
    std::wstring label;
    std::wstring special_drop;
    // A recorded zero (no shield/contact damage) is not a missing value.
    // TSV-only records leave these structured numeric fields unset.
    std::optional<double> stage_hp;
    std::optional<double> shield_strength;
    std::optional<double> collision_damage;
    int unlock = 0;
    int champion = -1;
    bool bestiary = false;
    int bestiary_position = 0;
    // These fields come from the offline room-layout projection. They are
    // explicitly labelled as candidates because room templates include test,
    // challenge, greed and copied layouts.
    std::wstring room_area_label;
    std::wstring room_area_detail;
    std::wstring room_types;
    std::wstring room_stages;
    std::wstring room_source_status;
    int room_count = 0;
    int room_spawn_count = 0;
    bool room_data_loaded = false;
    // Derived from cached Chinese spawn-description sentences at runtime.
    // These fields are not serialized back to the offline database.
    std::wstring area_label;
    std::wstring area_detail;
    std::wstring combat_label;
    std::wstring family_label;
    std::wstring threat_label;
    // Lowercase, normalized search text built once after loading. Keeping it
    // on the row avoids rebuilding and lowercasing six fields on every key.
    std::wstring search_index;
};

enum class PocketKind : int { card = 0, rune, soul, pill };

struct PocketEntry {
    PocketKind kind = PocketKind::card;
    int id = 0;
    std::wstring name;
    std::wstring english_name;
    std::wstring effect;
    std::wstring source;
    bool positive = true;
    std::wstring search_index;
};

// The offline provider deliberately distinguishes a usable directory from a
// complete, identity-verified database.  Older packages can still use their
// TSV fallback, while the controller no longer presents an unverified SQLite
// snapshot as a complete data set.
enum class OfflineDataStatus : std::uint8_t {
    unavailable = 0,
    root_invalid,
    manifest_missing,
    required_files_missing,
    schema_unsupported,
    database_hash_missing,
    database_hash_unavailable,
    database_hash_mismatch,
    sqlite_unavailable,
    ready,
};

inline const wchar_t* OfflineDataStatusLabel(
    OfflineDataStatus status) noexcept {
    switch (status) {
    case OfflineDataStatus::ready:
        return L"完整校验通过";
    case OfflineDataStatus::database_hash_mismatch:
        return L"数据库摘要不一致";
    case OfflineDataStatus::database_hash_unavailable:
        return L"数据库摘要无法校验";
    case OfflineDataStatus::database_hash_missing:
        return L"清单未提供数据库摘要";
    case OfflineDataStatus::sqlite_unavailable:
        return L"数据库已校验但读取接口不可用";
    case OfflineDataStatus::schema_unsupported:
        return L"清单版本不受支持";
    case OfflineDataStatus::required_files_missing:
        return L"运行资料文件不完整";
    case OfflineDataStatus::manifest_missing:
        return L"资料清单未载入";
    case OfflineDataStatus::root_invalid:
        return L"资料目录不可用";
    case OfflineDataStatus::unavailable:
    default:
        return L"离线资料不可用";
    }
}

struct OfflineDatabaseInfo {
    bool loaded = false;
    OfflineDataStatus status = OfflineDataStatus::unavailable;
    bool manifest_verified = false;
    bool required_files_complete = false;
    bool database_verified = false;
    std::size_t required_files_present = 0;
    std::size_t required_files_total = 0;
    int schema_version = 0;
    std::size_t item_count = 0;
    std::size_t alias_count = 0;
    std::size_t tag_count = 0;
    std::size_t source_count = 0;
    std::size_t synergy_count = 0;
    std::size_t english_wiki_count = 0;
    std::size_t chinese_wiki_count = 0;
    std::size_t metadata_count = 0;
    std::size_t enemy_count = 0;
    std::wstring generated_at;
    std::wstring database_sha256;
    std::wstring actual_database_sha256;
    std::wstring validation;
    std::wstring license_zh;
    std::wstring license_en;
};

struct ItemMetadata {
    int quality = -1;
    std::wstring type;
    std::wstring tags;
    std::wstring dlc;
    // Normalized tag tokens are derived at load time so filtering does not
    // repeatedly tokenize the same metadata string. They are runtime-only.
    std::unordered_set<std::wstring> tag_tokens;
};

using ItemPoolMemberships = std::unordered_map<int, std::unordered_set<std::wstring>>;
using ItemPoolLabels = std::unordered_map<int, std::wstring>;

struct TagFilterOption {
    const wchar_t* label;
    const wchar_t* token;
};

struct SearchEntry {
    int id = 0;
    std::wstring display;
    std::wstring searchable;
    std::wstring compact_searchable;
};

} // namespace isaac_lens::controller
