#include "loadout_manager.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

#include "json_utils.h"
#include "mutation_rules.h"
#include "value_transaction.h"
#include "health_layout_rules.h"
#include "controller_command_registry.h"

namespace isaac_lens::controller::loadout {

namespace {

bool CollectibleCounts(const std::vector<isaac_lens::CollectibleStack>& items,
    std::unordered_map<int, int>& counts) {
    if (items.size() > isaac_lens::kMaxCollectibleTypes) return false;
    std::unordered_map<int, int> checked;
    for (const auto& item : items) {
        if (item.item_id <= 0 || item.count <= 0) return false;
        auto& count = checked[item.item_id];
        if (item.count > (std::numeric_limits<int>::max)() - count) return false;
        count += item.count;
    }
    counts = std::move(checked);
    return true;
}

std::vector<int> ChangedCollectibles(std::unordered_map<int, int>& current,
    std::unordered_map<int, int>& target) {
    std::vector<int> ids;
    for (const auto& [id, count] : current)
        if (target[id] != count) ids.push_back(id);
    for (const auto& [id, count] : target)
        if (current[id] != count) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::string ReadJsonFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(controller::json::kMaximumDocumentBytes)) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    input.seekg(0);
    if (!input.read(result.data(), static_cast<std::streamsize>(result.size()))) return {};
    // Do not accept a prefix if another process replaced/appended the file.
    if (input.peek() != std::char_traits<char>::eof() || input.bad()) return {};
    return result;
}

double PlayerFireRate(const isaac_lens::PlayerState& player) noexcept {
    if (!std::isfinite(player.max_fire_delay) || player.max_fire_delay <= -0.999f) {
        return NAN;
    }
    const double rate = 30.0 / (static_cast<double>(player.max_fire_delay) + 1.0);
    return std::isfinite(rate) && rate > 0.0 ? rate : NAN;
}

std::filesystem::path ExecutableDirectory() {
    // 与原 main.cpp 的长路径处理保持一致，避免把配装目录限制在 MAX_PATH。
    std::array<wchar_t, 32768> buffer{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                             static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    return std::filesystem::path(buffer.data(), buffer.data() + length).parent_path();
}

} // namespace

RestoreScope RecordedRestoreScope(const LoadoutSnapshotData& snapshot) noexcept {
    RestoreScope result;
    result.properties = std::isfinite(snapshot.fire_rate) || std::any_of(
        snapshot.stats.begin(), snapshot.stats.end(),
        [](double value) { return std::isfinite(value); });
    result.resources = std::any_of(snapshot.resources.begin(), snapshot.resources.end(),
        [](int value) { return value >= 0; });
    result.collectibles = snapshot.collectibles_recorded;
    result.health = snapshot.health_layout_recorded || std::any_of(
        snapshot.health.begin(), snapshot.health.end(), [](int value) { return value >= 0; });
    result.equipment = snapshot.slots_recorded;
    return result;
}

RestoreScope IntersectRestoreScope(const RestoreScope& selected,
                                  const RestoreScope& available) noexcept {
    return RestoreScope{
        selected.properties && available.properties,
        selected.resources && available.resources,
        selected.collectibles && available.collectibles,
        selected.health && available.health,
        selected.equipment && available.equipment,
    };
}

LoadoutSnapshotData FilterLoadoutSnapshot(const LoadoutSnapshotData& snapshot,
                                         const RestoreScope& scope) {
    LoadoutSnapshotData filtered = snapshot;
    if (!scope.properties) {
        filtered.stats.fill(NAN);
        filtered.fire_rate = NAN;
    }
    if (!scope.resources) filtered.resources.fill(-1);
    if (!scope.collectibles) {
        filtered.collectibles.clear();
        filtered.collectibles_recorded = false;
    }
    if (!scope.health) {
        filtered.health.fill(-1);
        filtered.black_heart_mask = 0;
        filtered.bone_heart_mask = 0;
        filtered.health_layout_recorded = false;
    }
    if (!scope.equipment) {
        filtered.active_items.fill(-1);
        filtered.active_charges.fill(-1);
        filtered.cards.fill(-1);
        filtered.pills.fill(-1);
        filtered.trinkets.fill(-1);
        filtered.trinket_capacity = -1;
        filtered.pocket_capacity = -1;
        filtered.slots_recorded = false;
    }
    return filtered;
}

LoadoutSnapshotData SnapshotFromSaveData(const LoadoutSaveData& data) {
    LoadoutSnapshotData snapshot;
    snapshot.loaded = true;
    snapshot.compatible = true;
    snapshot.schema_version = 1;
    snapshot.player_index = data.player_index;
    snapshot.player_type = data.player_type;
    snapshot.game_sha256 = data.game_sha256;
    snapshot.metadata = {data.snapshot_name, data.note, data.role, data.tags};
    snapshot.collectibles = data.collectibles;
    snapshot.collectibles_recorded = data.collectibles_recorded;
    if (data.resources_recorded)
        snapshot.resources = {data.player.coins, data.player.bombs, data.player.keys};
    if (data.health_recorded) {
        snapshot.health = {data.player.hearts, data.player.max_hearts,
            data.player.soul_hearts, data.player.black_hearts,
            data.player.bone_hearts, data.player.rotten_hearts};
        snapshot.health_layout_recorded = data.health_layout_recorded;
        if (data.health_layout_recorded) {
            snapshot.black_heart_mask = data.player.black_heart_mask;
            snapshot.bone_heart_mask = data.player.bone_heart_mask;
        }
    }
    if (data.properties_recorded) {
        snapshot.stats = {data.player.damage, data.player.move_speed,
            data.player.tear_range, data.player.shot_speed, data.player.luck};
        snapshot.fire_rate = PlayerFireRate(data.player);
    }
    if (data.slots_recorded) {
        std::copy_n(data.player.active_items, kActiveSlotCount, snapshot.active_items.begin());
        std::copy_n(data.player.active_charges, kActiveSlotCount, snapshot.active_charges.begin());
        std::copy_n(data.player.cards, kPocketSlotCount, snapshot.cards.begin());
        std::copy_n(data.player.pills, kPocketSlotCount, snapshot.pills.begin());
        std::copy_n(data.player.trinkets, kTrinketSlotCount, snapshot.trinkets.begin());
        snapshot.trinket_capacity = (data.player.flags & player_state_trinket_capacity) != 0
            ? data.player.max_trinkets : -1;
        snapshot.pocket_capacity = (data.player.flags & player_state_pocket_capacity) != 0
            ? data.player.max_pocket_items : -1;
        snapshot.slots_recorded = true;
    }
    return snapshot;
}

std::wstring RestoreScopeText(const RestoreScope& scope) {
    std::wstring text;
    const auto append = [&](bool selected, const wchar_t* label) {
        if (!selected) return;
        if (!text.empty()) text += L"、";
        text += label;
    };
    append(scope.properties, L"属性");
    append(scope.resources, L"资源");
    append(scope.collectibles, L"道具");
    append(scope.health, L"心状态");
    append(scope.equipment, L"装备与口袋槽");
    return text.empty() ? L"无（不写入）" : text;
}

std::wstring SnapshotBoundaryText() {
    return L"不覆盖：房间与楼层、房间实体、已生成掉落/生成物、流程与即时消耗效果。\r\n"
           L"未勾选的范围不写入；道具效果可能联动属性或槽位，不能视为整局存档回滚。";
}

std::filesystem::path LoadoutDirectory() {
    const std::filesystem::path executable_directory = ExecutableDirectory();
    return executable_directory.empty() ? std::filesystem::path{}
                                         : executable_directory / L"loadouts";
}

LoadoutSnapshotData ReadLoadoutSnapshot(const std::filesystem::path& path) {
    const auto document = ReadJsonFile(path);
    if (!document.empty()) return ParseLoadoutSnapshot(document, path.stem().wstring());
    LoadoutSnapshotData result;
    result.collectibles_recorded = false;
    result.metadata.name = path.stem().wstring();
    result.compatibility_error = L"快照无法读取、内容为空或超过 8 MiB。";
    return result;
}

LoadoutSnapshotData ParseLoadoutSnapshot(std::string_view document,
    const std::wstring& fallback_name) {
    namespace j = controller::json;
    LoadoutSnapshotData snapshot;
    snapshot.loaded = !document.empty();
    snapshot.collectibles_recorded = false;
    snapshot.metadata.name = fallback_name;
    const auto fail = [&](const std::wstring& reason) {
        LoadoutSnapshotData invalid;
        invalid.loaded = snapshot.loaded;
        invalid.collectibles_recorded = false;
        invalid.metadata = snapshot.metadata;
        invalid.compatibility_error = reason;
        return invalid;
    };
    j::Value root;
    std::wstring error;
    if (!j::Parse(document, root, error) || root.type != j::Value::Type::object)
        return fail(error.empty() ? L"快照根节点必须是 JSON 对象。" : error);
    std::int64_t integer = 0;
    if (j::ReadString(root.Find("format")) != L"isaac_lens_loadout")
        return fail(L"格式标识不匹配。");
    if (!j::ReadInteger(root.Find("schema_version"), 1, 1, integer))
        return fail(L"快照数据格式版本不受支持或无效。");
    snapshot.schema_version = static_cast<int>(integer);
    if (!j::ReadInteger(root.Find("player_index"), 0, kMaxPlayers - 1, integer))
        return fail(L"玩家索引必须是有效整数。");
    snapshot.player_index = static_cast<int>(integer);
    const auto optional_integer = [&](const j::Value* object, const char* key,
        auto& result, std::int64_t minimum, std::int64_t maximum) {
        const auto* node = object == nullptr ? nullptr : object->Find(key);
        if (node == nullptr || node->type == j::Value::Type::null_value) return true;
        std::int64_t value = 0;
        if (!j::ReadInteger(node, minimum, maximum, value)) return false;
        result = static_cast<std::decay_t<decltype(result)>>(value);
        return true;
    };
    if (!optional_integer(&root, "player_type", snapshot.player_type, -1,
            (std::numeric_limits<int>::max)()))
        return fail(L"角色类型编号无效。");
    for (const auto key : {"name", "note", "role", "tags", "game_sha256"}) {
        const auto* node = root.Find(key);
        if (node != nullptr && node->type != j::Value::Type::null_value && node->type != j::Value::Type::string)
            return fail(L"快照名称、备注或来源字段类型无效。");
    }
    snapshot.game_sha256 = j::ReadString(root.Find("game_sha256"));
    snapshot.metadata.name = j::ReadString(root.Find("name"));
    snapshot.metadata.note = j::ReadString(root.Find("note"));
    snapshot.metadata.role = j::ReadString(root.Find("role"));
    snapshot.metadata.tags = j::ReadString(root.Find("tags"));
    if (snapshot.metadata.name.empty()) snapshot.metadata.name = fallback_name;

    const auto object_field = [&](const char* key, bool& valid) -> const j::Value* {
        const auto* node = root.Find(key);
        if (node == nullptr || node->type == j::Value::Type::null_value) return nullptr;
        if (node->type != j::Value::Type::object) { valid = false; return nullptr; }
        return node;
    };
    bool valid = true;
    const auto* resources = object_field("resources", valid);
    const std::array<const char*, 3> resource_keys{"coins", "bombs", "keys"};
    for (std::size_t i = 0; i < resource_keys.size(); ++i)
        valid = optional_integer(resources, resource_keys[i], snapshot.resources[i], -1, 9999) && valid;
    if (!valid) return fail(L"资源记录无效：需要完整整数，不能截取小数或超大数字。");

    const auto* health = object_field("health", valid);
    const std::array<const char*, 6> health_keys{
        "hearts", "max_hearts", "soul_hearts", "black_hearts", "bone_hearts", "rotten_hearts"
    };
    for (std::size_t i = 0; i < health_keys.size(); ++i)
        valid = optional_integer(health, health_keys[i], snapshot.health[i], -1, 4096) && valid;
    valid = optional_integer(health, "black_heart_mask", snapshot.black_heart_mask, 0,
        (std::numeric_limits<std::uint32_t>::max)()) && valid;
    valid = optional_integer(health, "bone_heart_mask", snapshot.bone_heart_mask, 0,
        (std::numeric_limits<std::uint32_t>::max)()) && valid;
    if (!valid) return fail(L"心量或黑心、骨心位图记录无效。");
    const auto recorded = [](const j::Value* value) {
        return value != nullptr && value->type != j::Value::Type::null_value;
    };
    const bool masks_recorded = health != nullptr && recorded(health->Find("black_heart_mask")) &&
        recorded(health->Find("bone_heart_mask"));
    snapshot.health_layout_recorded = masks_recorded && snapshot.health[0] >= 0 &&
        snapshot.health[2] >= 0 && snapshot.health[5] >= 0;
    if (snapshot.health_layout_recorded &&
        (!isaac_lens::health_layout::RedValid(snapshot.health[0], snapshot.health[5]) ||
         !isaac_lens::health_layout::NonRedValid(snapshot.health[2], snapshot.black_heart_mask, snapshot.bone_heart_mask)))
        return fail(L"心量布局与位图不一致，未把它作为可恢复状态。");

    const auto* stats = object_field("stats", valid);
    const std::array<const char*, 5> stat_keys{"damage", "move_speed", "tear_range", "shot_speed", "luck"};
    for (std::size_t i = 0; i < stat_keys.size(); ++i) {
        const auto* node = stats == nullptr ? nullptr : stats->Find(stat_keys[i]);
        if (recorded(node) && !j::ReadNumber(node, snapshot.stats[i])) valid = false;
    }
    const auto* fire = stats == nullptr ? nullptr : stats->Find("fire_rate");
    if (recorded(fire) && (!j::ReadNumber(fire, snapshot.fire_rate) || snapshot.fire_rate <= 0.0)) valid = false;
    if (!valid) return fail(L"属性记录不是有限数值或射速无效。");

    const auto read_array = [&](const char* key, auto& destination, const auto& element_valid) {
        const auto* node = root.Find(key);
        if (!recorded(node)) return 0;
        if (node->type != j::Value::Type::array || node->array.size() != destination.size()) return -1;
        auto parsed = destination;
        for (std::size_t i = 0; i < parsed.size(); ++i) {
            std::int64_t value = 0;
            if (!j::ReadInteger(&node->array[i], -1, (std::numeric_limits<int>::max)(), value) ||
                (value != -1 && !element_valid(static_cast<int>(value)))) return -1;
            parsed[i] = static_cast<int>(value);
        }
        destination = parsed;
        return 1;
    };
    // Preserve readable IDs (including mods). Actual write support is checked
    // per restore group; an unsupported slot must not invalidate resources,
    // health or inventory recorded in the same snapshot.
    const auto nonnegative = [](int value) { return value >= 0; };
    const int active_items = read_array("active_items", snapshot.active_items, nonnegative);
    const int charges = read_array("active_charges", snapshot.active_charges,
        [](int value) { return value >= 0 && value <= 9999; });
    const int cards = read_array("cards", snapshot.cards, nonnegative);
    const int pills = read_array("pills", snapshot.pills, nonnegative);
    const int trinkets = read_array("trinkets", snapshot.trinkets, nonnegative);
    if (active_items < 0 || charges < 0 || cards < 0 || pills < 0 || trinkets < 0)
        return fail(L"装备数组的数量、编号或类型无效，未生成空槽恢复计划。");
    if (!optional_integer(&root, "max_trinkets", snapshot.trinket_capacity, 0, kTrinketSlotCount) ||
        !optional_integer(&root, "max_pocket_items", snapshot.pocket_capacity, 0, kPocketSlotCount))
        return fail(L"装备或口袋容量记录无效。");
    const auto complete = [](const auto& values) {
        return std::all_of(values.begin(), values.end(), [](int value) { return value >= 0; });
    };
    snapshot.slots_recorded = active_items == 1 && charges == 1 && cards == 1 && pills == 1 && trinkets == 1 &&
        complete(snapshot.active_items) && complete(snapshot.active_charges) &&
        complete(snapshot.cards) && complete(snapshot.pills) && complete(snapshot.trinkets);

    const auto* collectibles = root.Find("collectibles");
    if (recorded(collectibles)) {
        if (collectibles->type != j::Value::Type::array || collectibles->array.size() > kMaxCollectibleTypes)
            return fail(L"道具清单不是有效数组或条目过多；未解释为空背包。");
        std::unordered_set<int> ids;
        for (const auto& entry : collectibles->array) {
            std::int64_t id = 0, count = 0;
            if (!j::ReadInteger(entry.Find("id"), 1, (std::numeric_limits<int>::max)(), id) ||
                !j::ReadInteger(entry.Find("count"), 1, (std::numeric_limits<int>::max)(), count) ||
                !ids.insert(static_cast<int>(id)).second)
                return fail(L"道具清单含无效、重复或不完整条目；未解释为空背包。");
            snapshot.collectibles.push_back({static_cast<int>(id), static_cast<int>(count)});
        }
        snapshot.collectibles_recorded = true; // Only an explicit [] means an empty inventory.
    }
    snapshot.compatible = true;
    return snapshot;
}

LoadoutMetadata ReadLoadoutMetadata(const std::filesystem::path& path) {
    LoadoutMetadata metadata;
    controller::json::Value root;
    std::wstring error;
    if (controller::json::Parse(ReadJsonFile(path), root, error)) {
        metadata.name = controller::json::ReadString(root.Find("name"));
        metadata.note = controller::json::ReadString(root.Find("note"));
        metadata.role = controller::json::ReadString(root.Find("role"));
        metadata.tags = controller::json::ReadString(root.Find("tags"));
    }
    if (metadata.name.empty()) metadata.name = path.stem().wstring();
    return metadata;
}

bool WriteLoadoutSnapshot(const std::filesystem::path& path,
                          const LoadoutSaveData& data,
                          std::wstring& error) {
    error.clear();
    const std::filesystem::path parent = path.parent_path().empty()
        ? std::filesystem::current_path() : path.parent_path();
    wchar_t temporary_name[MAX_PATH]{};
    if (GetTempFileNameW(parent.c_str(), L"isl", 0, temporary_name) == 0) {
        error = L"无法创建快照临时文件。";
        return false;
    }
    const std::filesystem::path temporary_path(temporary_name);
    std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);
    if (!output) {
        DeleteFileW(temporary_path.c_str());
        error = L"无法写入快照文件。";
        return false;
    }

    const auto json_int = [](bool recorded, std::int32_t value) {
        return recorded ? std::to_string(value) : std::string("null");
    };
    const auto json_float = [](bool recorded, double value) {
        return recorded && std::isfinite(value)
            ? std::to_string(value) : std::string("null");
    };
    const auto json_string = [](const std::wstring& value) {
        return controller::json::String(value);
    };

    output << "{\n"
           << "  \"schema_version\": 1,\n"
           << "  \"format\": \"isaac_lens_loadout\",\n"
           << "  \"name\": " << json_string(data.snapshot_name) << ",\n"
           << "  \"note\": " << json_string(data.note) << ",\n"
           << "  \"tags\": " << json_string(data.tags) << ",\n"
           << "  \"created_local\": " << json_string(data.created_local) << ",\n"
           << "  \"game_sha256\": " << json_string(data.game_sha256) << ",\n"
           << "  \"player_index\": " << data.player_index << ",\n"
           << "  \"player_type\": " << data.player_type << ",\n"
           << "  \"role\": " << json_string(data.role) << ",\n"
           << "  \"stage\": " << data.stage << ",\n"
           << "  \"room_index\": " << data.room_index << ",\n"
           << "  \"collectibles\": ";
    if (data.collectibles_recorded) {
        output << "[";
        for (std::size_t index = 0; index < data.collectibles.size(); ++index) {
            if (index != 0) output << ",";
            output << "{\"id\": " << data.collectibles[index].item_id
                   << ", \"count\": " << data.collectibles[index].count << "}";
        }
        output << "]";
    } else {
        output << "null";
    }
    output << ",\n  \"resources\": {\"coins\": "
           << json_int(data.resources_recorded, data.player.coins)
           << ", \"bombs\": " << json_int(data.resources_recorded, data.player.bombs)
           << ", \"keys\": " << json_int(data.resources_recorded, data.player.keys)
           << "},\n"
           << "  \"health\": {\"hearts\": "
           << json_int(data.health_recorded, data.player.hearts)
           << ", \"max_hearts\": " << json_int(data.health_recorded, data.player.max_hearts)
           << ", \"soul_hearts\": " << json_int(data.health_recorded, data.player.soul_hearts)
           << ", \"black_hearts\": " << json_int(data.health_recorded, data.player.black_hearts)
           << ", \"bone_hearts\": " << json_int(data.health_recorded, data.player.bone_hearts)
           << ", \"rotten_hearts\": " << json_int(data.health_recorded, data.player.rotten_hearts)
           << ", \"black_heart_mask\": "
           << (data.health_layout_recorded ? std::to_string(data.player.black_heart_mask) : "null")
           << ", \"bone_heart_mask\": "
           << (data.health_layout_recorded ? std::to_string(data.player.bone_heart_mask) : "null")
           << "},\n"
           << "  \"stats\": {\"damage\": "
           << json_float(data.properties_recorded, data.player.damage)
           << ", \"move_speed\": " << json_float(data.properties_recorded, data.player.move_speed)
           << ", \"tear_range\": " << json_float(data.properties_recorded, data.player.tear_range)
           << ", \"shot_speed\": " << json_float(data.properties_recorded, data.player.shot_speed)
           << ", \"luck\": " << json_float(data.properties_recorded, data.player.luck)
           << ", \"fire_rate\": " << json_float(data.properties_recorded, PlayerFireRate(data.player))
           << "},\n"
           << "  \"max_trinkets\": "
           << json_int(data.slots_recorded &&
                          (data.player.flags & isaac_lens::player_state_trinket_capacity) != 0,
                      data.player.max_trinkets)
           << ",\n  \"max_pocket_items\": "
           << json_int(data.slots_recorded &&
                          (data.player.flags & isaac_lens::player_state_pocket_capacity) != 0,
                      data.player.max_pocket_items)
           << ",\n";

    const auto write_array = [&](const auto* values, std::size_t count) {
        if (!data.slots_recorded) {
            output << "null";
            return;
        }
        output << "[";
        for (std::size_t index = 0; index < count; ++index) {
            if (index != 0) output << ", ";
            output << values[index];
        }
        output << "]";
    };
    output << "  \"active_items\": ";
    write_array(data.player.active_items, kActiveSlotCount);
    output << ",\n  \"active_charges\": ";
    write_array(data.player.active_charges, kActiveSlotCount);
    output << ",\n  \"cards\": ";
    write_array(data.player.cards, kPocketSlotCount);
    output << ",\n  \"pills\": ";
    write_array(data.player.pills, kPocketSlotCount);
    output << ",\n  \"trinkets\": ";
    write_array(data.player.trinkets, kTrinketSlotCount);
    output << "\n}\n";
    output.close();
    if (!output) {
        DeleteFileW(temporary_path.c_str());
        error = L"快照文件写入不完整。";
        return false;
    }
    // GetTempFileNameW(..., 0, ...) reserves a unique file in the target
    // directory. Publishing must also be no-clobber, including races between
    // two saves: never replace an existing user snapshot.
    if (!MoveFileExW(temporary_path.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
        const DWORD publish_error = GetLastError();
        DeleteFileW(temporary_path.c_str());
        error = publish_error == ERROR_ALREADY_EXISTS || publish_error == ERROR_FILE_EXISTS
            ? L"同名快照已存在，原文件未被覆盖，请重新保存。"
            : L"无法发布快照文件，原有快照未被覆盖。";
        return false;
    }
    return true;
}

bool DeleteLoadoutSnapshot(const std::filesystem::path& path, std::string& error) {
    error.clear();
    std::error_code filesystem_error;
    const bool removed = std::filesystem::remove(path, filesystem_error);
    if (removed && !filesystem_error) return true;
    error = filesystem_error ? filesystem_error.message() : "file does not exist";
    return false;
}

bool ValidateLoadoutTarget(const LoadoutSnapshotData& snapshot,
                           std::uint32_t selected_player_index,
                           const isaac_lens::PlayerState* selected_player,
                           std::wstring& error) {
    error.clear();
    if (snapshot.player_index != static_cast<int>(selected_player_index)) {
        error = L"快照属于玩家 " + std::to_wstring(snapshot.player_index + 1) +
                L"，当前选择的是玩家 " + std::to_wstring(selected_player_index + 1) + L"。";
        return false;
    }
    if (snapshot.player_type >= 0 && selected_player != nullptr &&
        (selected_player->flags & isaac_lens::player_state_type) != 0 &&
        selected_player->player_type != snapshot.player_type) {
        error = L"快照角色与当前角色不一致。";
        return false;
    }
    return true;
}

std::wstring BuildLoadoutDiffReport(
    const std::filesystem::path& path,
    const LoadoutSnapshotData& snapshot,
    const std::vector<isaac_lens::CollectibleStack>& current_collectibles,
    const isaac_lens::PlayerState& player,
    const std::function<std::wstring(int)>& item_display_name,
    bool current_collectibles_available) {
    std::unordered_map<int, int> current_counts;
    std::unordered_map<int, int> target_counts;
    const bool counts_valid = (!current_collectibles_available ||
        CollectibleCounts(current_collectibles, current_counts)) &&
        (!snapshot.collectibles_recorded || CollectibleCounts(snapshot.collectibles, target_counts));
    const auto changed_ids = counts_valid ? ChangedCollectibles(current_counts, target_counts) : std::vector<int>{};

    std::wostringstream report;
    report << L"配装差异预览\r\n\r\n目标：" << snapshot.metadata.name << L"\r\n"
           << L"文件：" << path.filename().wstring() << L"\r\n\r\n"
           << L"收藏品（当前 → 快照）\r\n";
    if (!current_collectibles_available) {
        report << L"  当前玩家道具尚未回读，已跳过道具对比\r\n";
    } else if (!snapshot.collectibles_recorded) {
        report << L"  未记录（不会调整当前道具）\r\n";
    } else if (!counts_valid) {
        report << L"  道具清单包含无效编号、数量或累加溢出，未计算差异\r\n";
    } else if (changed_ids.empty()) {
        report << L"  无差异（当前收藏品数量与快照一致）\r\n";
    } else {
        constexpr std::size_t kMaxDiffLines = 48;
        std::size_t line_count = 0;
        for (const int item_id : changed_ids) {
            if (line_count++ >= kMaxDiffLines) {
                report << L"  … 其余 " << (changed_ids.size() - kMaxDiffLines)
                       << L" 项未展开\r\n";
                break;
            }
            const int current = current_counts[item_id];
            const int target = target_counts[item_id];
            report << L"  " << (current < target ? L"＋ " : L"－ ")
                   << item_display_name(item_id) << L" [" << item_id << L"]  "
                   << current << L" → " << target << L"\r\n";
        }
    }

    const bool resources_available =
        (player.flags & isaac_lens::player_state_resources) != 0;
    const std::array<int, 3> current_resources{
        resources_available ? player.coins : -1,
        resources_available ? player.bombs : -1,
        resources_available ? player.keys : -1,
    };
    const std::array<const wchar_t*, 3> resource_labels{L"硬币", L"炸弹", L"钥匙"};
    report << L"\r\n资源\r\n";
    for (std::size_t index = 0; index < current_resources.size(); ++index) {
        report << L"  " << resource_labels[index] << L"  ";
        if (current_resources[index] >= 0) report << current_resources[index];
        else report << L"未读取";
        report << L" → ";
        if (snapshot.resources[index] >= 0) report << snapshot.resources[index];
        else report << L"未记录";
        report << L"\r\n";
    }

    const bool health_available =
        (player.flags & isaac_lens::player_state_health) != 0;
    const std::array<int, 6> current_health{
        health_available ? player.hearts : -1,
        health_available ? player.max_hearts : -1,
        health_available ? player.soul_hearts : -1,
        health_available ? player.black_hearts : -1,
        health_available ? player.bone_hearts : -1,
        health_available ? player.rotten_hearts : -1,
    };
    const std::array<const wchar_t*, 6> health_labels{
        L"红心", L"最大红心", L"魂心", L"黑心", L"骨心", L"腐心"
    };
    report << L"\r\n心状态\r\n";
    for (std::size_t index = 0; index < current_health.size(); ++index) {
        report << L"  " << health_labels[index] << L"  ";
        if (current_health[index] >= 0) report << current_health[index];
        else report << L"未读取";
        report << L" → ";
        if (snapshot.health[index] >= 0) report << snapshot.health[index];
        else report << L"未记录";
        report << L"\r\n";
    }

    report << L"  黑心位图  ";
    if (health_available &&
        (player.flags & isaac_lens::player_state_health_layout) != 0) {
        report << L"0x" << std::hex << player.black_heart_mask;
    } else {
        report << L"未读取";
    }
    report << std::dec << L" → ";
    if (snapshot.health_layout_recorded) {
        report << L"0x" << std::hex << snapshot.black_heart_mask;
    } else {
        report << L"未记录";
    }
    report << std::dec << L"\r\n  骨心槽位图  ";
    if (health_available &&
        (player.flags & isaac_lens::player_state_health_layout) != 0) {
        report << L"0x" << std::hex << player.bone_heart_mask;
    } else {
        report << L"未读取";
    }
    report << std::dec << L" → ";
    if (snapshot.health_layout_recorded) {
        report << L"0x" << std::hex << snapshot.bone_heart_mask;
    } else {
        report << L"未记录";
    }
    report << std::dec << L"\r\n  最大红心  只读信息，不会由快照应用按钮修改\r\n";

    report << L"\r\n槽位\r\n";
    if (!snapshot.slots_recorded ||
        (player.flags & isaac_lens::player_state_slots) == 0) {
        report << L"  未记录或当前未读取完整槽位\r\n";
    } else {
        for (std::size_t index = 0; index < snapshot.active_items.size(); ++index) {
            report << L"  主动 " << index << L"："
                   << item_display_name(player.active_items[index]) << L" / "
                   << player.active_charges[index] << L" 格 → "
                   << item_display_name(snapshot.active_items[index]) << L" / "
                   << snapshot.active_charges[index] << L" 格\r\n";
        }
        for (std::size_t index = 0; index < snapshot.trinkets.size(); ++index) {
            report << L"  饰品 " << index << L"："
                   << mutation_rules::TrinketDisplayLabel(player.trinkets[index]) << L" → "
                   << mutation_rules::TrinketDisplayLabel(snapshot.trinkets[index]) << L"\r\n";
        }
        for (std::size_t index = 0; index < snapshot.cards.size(); ++index) {
            report << L"  卡牌 " << index << L"：" << player.cards[index] << L" → "
                   << snapshot.cards[index] << L"；胶囊 " << player.pills[index] << L" → "
                   << snapshot.pills[index] << L"\r\n";
        }
    }

    const bool stats_available =
        (player.flags & isaac_lens::player_state_properties) != 0;
    const std::array<double, 5> current_stats{
        stats_available ? player.damage : NAN,
        stats_available ? player.move_speed : NAN,
        stats_available ? mutation_rules::TearRangeDisplayValue(player.tear_range) : NAN,
        stats_available ? player.shot_speed : NAN,
        stats_available ? player.luck : NAN,
    };
    const std::array<const wchar_t*, 5> stat_labels{
        L"伤害", L"移速", L"射程", L"弹速", L"幸运"
    };
    report << L"\r\n主要属性（当前 → 快照）\r\n";
    report << std::fixed << std::setprecision(2);
    for (std::size_t index = 0; index < current_stats.size(); ++index) {
        report << L"  " << stat_labels[index] << L"  ";
        if (std::isfinite(current_stats[index])) report << current_stats[index];
        else report << L"未读取";
        report << L" → ";
        if (std::isfinite(snapshot.stats[index])) {
            report << (index == 2
                ? snapshot.stats[index] / isaac_lens::kTearRangeInternalUnitsPerDisplayUnit
                : snapshot.stats[index]);
        } else {
            report << L"未记录";
        }
        report << L"\r\n";
    }
    report << L"  射速  ";
    const double current_fire_rate = stats_available ? PlayerFireRate(player) : NAN;
    if (std::isfinite(current_fire_rate)) report << current_fire_rate;
    else report << L"未读取";
    report << L" → ";
    if (std::isfinite(snapshot.fire_rate)) report << snapshot.fire_rate;
    else report << L"未记录（旧快照不会恢复射速）";
    report << L"\r\n\r\n" << SnapshotBoundaryText() << L"\r\n";
    if (!snapshot.metadata.note.empty())
        report << L"\r\n备注：" << snapshot.metadata.note << L"\r\n";
    return report.str();
}

LoadoutValuePlanBuildResult BuildLoadoutValuePlan(
    const LoadoutSnapshotData& source_snapshot,
    const isaac_lens::PlayerState& player,
    std::uint64_t mutation_capabilities,
    const ResourceValueReader& read_resource,
    const MutationValueReader& read_mutation,
    bool force_write,
    bool include_advanced,
    const RestoreScope& scope) {
    LoadoutValuePlanBuildResult result;
    result.scope = scope;
    const LoadoutSnapshotData snapshot = FilterLoadoutSnapshot(source_snapshot, scope);
    const auto add_group = [&](isaac_lens::CommandType command, const wchar_t* label,
                               std::vector<ValueMutationStep> steps) {
        if (!steps.empty()) {
            // 预览必须包含实际回读值，而非只有步骤数；模态确认后的重新
            // 建计划可据此识别“数值变了但步骤数相同”的过期预览。
            for (const auto& step : steps) {
                std::int32_t current = -1;
                std::int32_t aux = -1;
                std::int32_t aux2 = -1;
                bool readable = false;
                std::wstring value_label = mutation_rules::MutationValueLabel(step.kind);
                const bool property = command == isaac_lens::CommandType::run_set_property ||
                    command == isaac_lens::CommandType::run_set_speed;
                if (command == isaac_lens::CommandType::run_set_speed) {
                    value_label = L"移动速度";
                    readable = std::isfinite(player.move_speed);
                    if (readable) current = static_cast<int>(std::lround(player.move_speed * 100.0));
                } else if (command == isaac_lens::CommandType::set_resource) {
                    current = read_resource ? read_resource(step.kind) : -1;
                    readable = current >= 0;
                } else if (read_mutation) {
                    const bool slotted = step.kind == isaac_lens::mutation_active_charge ||
                        step.kind == isaac_lens::mutation_card_layout ||
                        step.kind == isaac_lens::mutation_pill_layout ||
                        (step.kind >= isaac_lens::mutation_active_item_one &&
                         step.kind <= isaac_lens::mutation_active_item_three);
                    readable = read_mutation(step.kind, current, aux, aux2,
                        slotted ? step.target_aux : 0);
                    if (step.kind == isaac_lens::mutation_active_charge ||
                        step.kind == isaac_lens::mutation_card_layout ||
                        step.kind == isaac_lens::mutation_pill_layout) {
                        value_label += L" " + std::to_wstring(step.target_aux);
                    }
                }
                std::wostringstream change;
                change << value_label << L"  ";
                if (!readable) change << L"未读取";
                else if (property) change << std::fixed << std::setprecision(2)
                    << static_cast<double>(current) / 100.0;
                else change << current;
                change << L" → ";
                if (property) change << std::fixed << std::setprecision(2)
                    << static_cast<double>(step.target) / 100.0;
                else change << step.target;
                if (step.kind == isaac_lens::mutation_red_rotten_layout) {
                    change << L"；腐心 " << aux << L" → " << step.target_aux;
                } else if (step.kind == isaac_lens::mutation_health_layout) {
                    change << L"；黑心位图 " << aux << L" → " << step.target_aux
                           << L"；骨心位图 " << aux2 << L" → " << step.target_aux2;
                } else if (step.kind == isaac_lens::mutation_trinket_layout) {
                    change << L"；第二槽 " << aux << L" → " << step.target_aux
                           << L"；当前容量 " << aux2;
                } else if (step.kind == isaac_lens::mutation_card_layout ||
                           step.kind == isaac_lens::mutation_pill_layout) {
                    change << L"；同槽另一类 " << aux << L"；当前容量 " << aux2;
                }
                result.changes.push_back(change.str());
            }
            result.groups.push_back(
                LoadoutValuePlanGroup{command, label, std::move(steps), {}});
        }
    };

    if (scope.resources) {
        auto resource_plan = BuildResourceApplyPlan(snapshot, 0, mutation_capabilities, read_resource, force_write);
        if (resource_plan.ready)
            add_group(isaac_lens::CommandType::set_resource, L"资源", std::move(resource_plan.steps));
        else if (!resource_plan.no_change)
            result.skipped.push_back(resource_plan.status);
    }

    if (scope.health && include_advanced && read_mutation &&
        snapshot.health[1] >= 0 && snapshot.health[1] <= 4096 &&
        (mutation_capabilities & isaac_lens::mutation_capability_max_hearts) != 0) {
        std::int32_t current = -1;
        std::int32_t aux = -1;
        std::int32_t aux2 = -1;
        if (read_mutation(isaac_lens::mutation_red_max, current, aux, aux2, 0)) {
            std::vector<ValueMutationStep> steps;
            if (force_write || current != snapshot.health[1]) {
                steps.push_back(ValueMutationStep{
                    isaac_lens::mutation_red_max, snapshot.health[1], 0, 0});
            }
            add_group(isaac_lens::CommandType::run_set_max_hearts,
                      L"红心上限", std::move(steps));
        }
    } else if (scope.health && include_advanced && snapshot.health[1] >= 0) {
        result.skipped.push_back(L"红心上限能力未解析");
    }

    constexpr std::uint64_t health_capabilities =
        isaac_lens::mutation_capability_red_hearts |
        isaac_lens::mutation_capability_soul_black_layout |
        isaac_lens::mutation_capability_rotten_hearts;
    if (scope.health && read_mutation && snapshot.health_layout_recorded &&
        (mutation_capabilities & health_capabilities) == health_capabilities) {
        std::int32_t current = -1;
        std::int32_t aux = -1;
        std::int32_t aux2 = -1;
        std::vector<ValueMutationStep> steps;
        const bool red_valid = isaac_lens::health_layout::RedValid(snapshot.health[0], snapshot.health[5]) &&
            read_mutation(isaac_lens::mutation_red_rotten_layout, current, aux, aux2, 0);
        if (red_valid) {
            if (force_write || current != snapshot.health[0] || aux != snapshot.health[5]) {
                steps.push_back(ValueMutationStep{
                    isaac_lens::mutation_red_rotten_layout,
                    snapshot.health[0], snapshot.health[5], 0});
            }
        }
        const bool nonred_valid = isaac_lens::health_layout::NonRedValid(snapshot.health[2],
            snapshot.black_heart_mask, snapshot.bone_heart_mask) &&
            read_mutation(isaac_lens::mutation_health_layout, current, aux, aux2, 0);
        if (nonred_valid && (force_write || current != snapshot.health[2] ||
             static_cast<std::uint32_t>(aux) != snapshot.black_heart_mask ||
             static_cast<std::uint32_t>(aux2) != snapshot.bone_heart_mask)) {
            steps.push_back(ValueMutationStep{
                isaac_lens::mutation_health_layout,
                snapshot.health[2],
                static_cast<int>(snapshot.black_heart_mask),
                static_cast<int>(snapshot.bone_heart_mask)});
        }
        if (red_valid && nonred_valid)
            add_group(isaac_lens::CommandType::set_health, L"心状态", std::move(steps));
        else
            result.skipped.push_back(L"心状态布局无效或当前布局未完整读取，未部分应用");
    } else if (scope.health) {
        result.skipped.push_back(L"心状态布局未记录或能力未解析");
    }

    if (scope.properties && include_advanced && read_mutation &&
        (mutation_capabilities & isaac_lens::mutation_capability_run_properties) != 0 &&
        (player.flags & isaac_lens::player_state_properties) != 0) {
        const std::array<std::int32_t, 5> kinds{
            isaac_lens::mutation_damage,
            isaac_lens::mutation_fire_rate,
            isaac_lens::mutation_range,
            isaac_lens::mutation_shot_speed,
            isaac_lens::mutation_luck,
        };
        const std::array<double, 5> targets{
            snapshot.stats[0], snapshot.fire_rate,
            std::isfinite(snapshot.stats[2])
                ? mutation_rules::TearRangeDisplayValue(
                    static_cast<float>(snapshot.stats[2])) : NAN,
            snapshot.stats[3], snapshot.stats[4],
        };
        const std::array<double, 5> minimums{0.0, 0.1, 0.0, 0.0, -100.0};
        const std::array<double, 5> maximums{1000.0, 30.0, 1000.0, 10.0, 100.0};
        std::vector<ValueMutationStep> steps;
        bool recorded = true;
        for (std::size_t index = 0; index < kinds.size(); ++index) {
            if (!std::isfinite(targets[index]) || targets[index] < minimums[index] ||
                targets[index] > maximums[index]) {
                recorded = false;
                continue;
            }
            std::int32_t current = -1;
            std::int32_t aux = -1;
            std::int32_t aux2 = -1;
            if (!read_mutation(kinds[index], current, aux, aux2, 0)) {
                recorded = false;
                continue;
            }
            const int target = static_cast<int>(std::lround(targets[index] * 100.0));
            if (force_write || current != target) {
                steps.push_back(ValueMutationStep{kinds[index], target, 0, 0});
            }
        }
        add_group(isaac_lens::CommandType::run_set_property,
                  L"玩家属性", std::move(steps));
        if (!recorded) result.skipped.push_back(L"部分玩家属性未记录");
    } else if (scope.properties && include_advanced &&
               (std::isfinite(snapshot.stats[0]) || std::isfinite(snapshot.fire_rate))) {
        result.skipped.push_back(L"玩家属性能力未解析");
    }

    if (scope.properties && include_advanced && std::isfinite(snapshot.stats[1]) &&
        snapshot.stats[1] >= 0.1 &&
        snapshot.stats[1] <= 5.0 &&
        (mutation_capabilities & isaac_lens::mutation_capability_run_speed) != 0 &&
        (player.flags & isaac_lens::player_state_properties) != 0) {
        const int target = static_cast<int>(std::lround(snapshot.stats[1] * 100.0));
        const int current = static_cast<int>(std::lround(player.move_speed * 100.0));
        if (force_write || current != target) {
            add_group(isaac_lens::CommandType::run_set_speed, L"移动速度", {
                ValueMutationStep{0, target, 0, 0}
            });
        }
    } else if (scope.properties && include_advanced && std::isfinite(snapshot.stats[1])) {
        result.skipped.push_back(L"移动速度能力未解析");
    }
    if (scope.properties && include_advanced && !std::isfinite(snapshot.fire_rate))
        result.skipped.push_back(L"射速未记录（旧快照保留当前射速）");

    if (scope.equipment && snapshot.slots_recorded &&
        (player.flags & isaac_lens::player_state_slots) != 0) {
        bool active_items_will_match = std::equal(
            snapshot.active_items.begin(), snapshot.active_items.end(), player.active_items);
        if (include_advanced && (mutation_capabilities &
             isaac_lens::mutation_capability_active_items) != 0) {
            std::vector<ValueMutationStep> steps;
            bool valid = true;
            for (std::size_t index = 0; index < snapshot.active_items.size(); ++index) {
                const int target = snapshot.active_items[index];
                if (target < 0 || target > isaac_lens::kMaxSupportedCollectibleId) {
                    valid = false;
                    break;
                }
                if (force_write || player.active_items[index] != target) {
                    steps.push_back(ValueMutationStep{
                        isaac_lens::mutation_active_item_one + static_cast<int>(index),
                        target, static_cast<int>(index), 0});
                }
            }
            if (valid) {
                add_group(isaac_lens::CommandType::run_set_active_item,
                          L"主动道具槽", std::move(steps));
                active_items_will_match = true;
            } else {
                result.skipped.push_back(L"主动道具槽记录无效");
            }
        } else if (include_advanced) {
            result.skipped.push_back(L"主动道具槽能力未解析");
        }

        if (active_items_will_match && (mutation_capabilities &
             isaac_lens::mutation_capability_active_charge) != 0) {
            std::vector<ValueMutationStep> steps;
            bool valid = true;
            for (std::size_t index = 0; index < snapshot.active_items.size(); ++index) {
                if (snapshot.active_charges[index] < 0 ||
                    snapshot.active_charges[index] > 9999) {
                    valid = false;
                    break;
                }
                if (force_write ||
                    snapshot.active_items[index] != player.active_items[index] ||
                    player.active_charges[index] != snapshot.active_charges[index]) {
                    steps.push_back(ValueMutationStep{
                        isaac_lens::mutation_active_charge,
                        snapshot.active_charges[index],
                        static_cast<int>(index), 0});
                }
            }
            if (valid) {
                add_group(isaac_lens::CommandType::set_active_charge,
                          L"主动充能", std::move(steps));
            } else {
                result.skipped.push_back(L"主动充能记录无效");
            }
        } else {
            result.skipped.push_back(active_items_will_match
                ? L"主动充能能力未解析"
                : L"主动道具与快照不一致且本次无法恢复装备，保留当前充能");
        }

        if ((mutation_capabilities &
             isaac_lens::mutation_capability_trinket_layout) != 0 &&
            (player.flags & isaac_lens::player_state_trinket_capacity) != 0 &&
            isaac_lens::IsValidTrinketValue(snapshot.trinkets[0]) &&
            isaac_lens::IsValidTrinketValue(snapshot.trinkets[1]) &&
            !(snapshot.trinkets[0] == 0 && snapshot.trinkets[1] != 0) &&
            (player.max_trinkets >= 2 || snapshot.trinkets[1] == 0)) {
            if (force_write || player.trinkets[0] != snapshot.trinkets[0] ||
                player.trinkets[1] != snapshot.trinkets[1]) {
                add_group(isaac_lens::CommandType::set_trinket, L"饰品", {
                    ValueMutationStep{
                        isaac_lens::mutation_trinket_layout,
                        snapshot.trinkets[0], snapshot.trinkets[1],
                        player.max_trinkets}
                });
            }
        } else {
            result.skipped.push_back(L"饰品槽能力或容量未解析");
        }

        // Each physical pocket slot has one target, not independent card and
        // pill targets. A later "pill = 0" must never erase a restored card.
        std::vector<ValueMutationStep> card_steps;
        std::vector<ValueMutationStep> pill_steps;
        std::wstring pocket_error;
        if ((player.flags & isaac_lens::player_state_pocket_capacity) == 0 ||
            player.max_pocket_items < 1 || player.max_pocket_items >
                static_cast<int>(isaac_lens::kPocketSlotCount)) {
            pocket_error = L"口袋槽容量不可可靠读取";
        }
        for (int slot = 0; pocket_error.empty() &&
             slot < static_cast<int>(isaac_lens::kPocketSlotCount); ++slot) {
            const int target_card = snapshot.cards[static_cast<std::size_t>(slot)];
            const int target_pill = snapshot.pills[static_cast<std::size_t>(slot)];
            if (!value_transaction::ValidPocketState(
                    isaac_lens::mutation_card_layout, target_card, target_pill)) {
                pocket_error = L"口袋槽快照缺失、无效或同一槽同时记录卡牌和胶囊";
                break;
            }
            if (slot >= player.max_pocket_items) {
                if (target_card != 0 || target_pill != 0)
                    pocket_error = L"当前口袋容量不足，未截断或清空快照物品";
                continue;
            }
            const int current_card = player.cards[slot];
            const int current_pill = player.pills[slot];
            if (!value_transaction::ValidPocketState(
                    isaac_lens::mutation_card_layout, current_card, current_pill)) {
                pocket_error = L"当前口袋槽数据无效";
                break;
            }
            if (!force_write && current_card == target_card && current_pill == target_pill)
                continue;
            const bool card = target_card > 0 ||
                (target_pill == 0 && (current_card > 0 || (current_pill == 0 &&
                    (mutation_capabilities & isaac_lens::mutation_capability_card_layout) != 0)));
            const auto capability = card ? isaac_lens::mutation_capability_card_layout
                                         : isaac_lens::mutation_capability_pill_layout;
            const auto restore_capability = current_card > 0
                ? isaac_lens::mutation_capability_card_layout
                : current_pill > 0 ? isaac_lens::mutation_capability_pill_layout : capability;
            if ((mutation_capabilities & capability) != capability ||
                (mutation_capabilities & restore_capability) != restore_capability) {
                pocket_error = L"口袋槽应用或原物品恢复能力不可用";
                break;
            }
            (card ? card_steps : pill_steps).push_back(ValueMutationStep{
                card ? isaac_lens::mutation_card_layout : isaac_lens::mutation_pill_layout,
                card ? target_card : target_pill, slot, player.max_pocket_items});
        }
        if (!pocket_error.empty()) {
            result.skipped.push_back(std::move(pocket_error));
        } else {
            add_group(isaac_lens::CommandType::set_card, L"卡牌", std::move(card_steps));
            add_group(isaac_lens::CommandType::set_pill, L"胶囊", std::move(pill_steps));
        }
    } else if (scope.equipment) {
        result.skipped.push_back(L"槽位数组未记录或当前槽位不可读");
    }

    return result;
}

std::wstring BuildLoadoutValuePlanPreview(
    const LoadoutSnapshotData& snapshot,
    const LoadoutValuePlanBuildResult& plan) {
    std::wstring preview = L"将按顺序应用快照“" + snapshot.metadata.name +
        L"”的数值与槽位：\r\n范围：" + RestoreScopeText(plan.scope) + L"\r\n\r\n";
    for (const auto& group : plan.groups) {
        preview += L"• " + group.label + L"（" +
            std::to_wstring(group.steps.size()) + L" 项）\r\n";
    }
    if (!plan.changes.empty()) {
        preview += L"\r\n变化（当前 → 快照）：\r\n";
        for (const auto& change : plan.changes) preview += L"  " + change + L"\r\n";
    }
    if (!plan.skipped.empty()) {
        preview += L"\r\n未应用的安全部分：";
        for (const auto& item : plan.skipped) preview += L"\r\n  · " + item;
    }
    preview += L"\r\n\r\n" + SnapshotBoundaryText() +
        L"\r\n每组逐项回读；任一组失败会逆序恢复此前已完成的组。"
        L"道具差异由独立道具事务处理。继续吗？";
    return preview;
}

LoadoutActionPlan BuildResourceApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint32_t selected_player_index,
    std::uint64_t mutation_capabilities,
    const ResourceValueReader& read_resource, bool force_write) {
    LoadoutActionPlan result;
    result.command = isaac_lens::CommandType::set_resource;
    result.title = L"确认应用快照资源";
    constexpr std::array<int, 3> kinds{
        isaac_lens::mutation_coins,
        isaac_lens::mutation_bombs,
        isaac_lens::mutation_keys,
    };
    constexpr std::array<const wchar_t*, 3> labels{L"硬币", L"炸弹", L"钥匙"};
    std::uint64_t required = 0;
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        const int target = snapshot.resources[index];
        if (target == -1) continue; // Not recorded is not a zero write.
        if (target < 0 || target > 9999) {
            result.status = L"资源应用未开始：快照中的" + std::wstring(labels[index]) + L"超出 0–9999。";
            return result;
        }
        required |= commands::ValueCapability(kinds[index]);
    }
    if (required == 0) {
        result.no_change = true;
        result.status = L"资源应用未开始：快照未记录资源，当前资源保持不变。";
        return result;
    }
    if ((mutation_capabilities & required) != required || !read_resource) {
        result.status = L"资源应用未开始：已记录资源的读写能力不完整。";
        return result;
    }
    std::array<int, 3> current{};
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        if (snapshot.resources[index] < 0) continue;
        current[index] = read_resource(kinds[index]);
        if (current[index] < 0 || current[index] > 9999) {
            result.status = L"资源应用未开始：当前" + std::wstring(labels[index]) + L"不可可靠读取。";
            return result;
        }
    }
    result.preview = L"将把玩家 " + std::to_wstring(selected_player_index + 1) +
        L" 的资源恢复为快照“" + snapshot.metadata.name + L"”：\r\n";
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        if (snapshot.resources[index] < 0) {
            result.preview += L"\r\n" + std::wstring(labels[index]) + L"：未记录，保留当前值";
            continue;
        }
        result.observed_values.push_back({kinds[index], 0, current[index], 0, 0});
        result.preview += L"\r\n" + std::wstring(labels[index]) + L"：" +
            std::to_wstring(current[index]) + L" → " +
            std::to_wstring(snapshot.resources[index]);
        if (force_write || current[index] != snapshot.resources[index]) {
            result.steps.push_back(
                ValueMutationStep{kinds[index], snapshot.resources[index], 0, 0});
        }
    }
    if (result.steps.empty()) {
        result.no_change = true;
        result.status = L"资源应用未开始：当前资源与快照一致。";
        result.log = L"配装资源应用未开始：当前资源与快照一致。";
        return result;
    }
    result.ready = true;
    result.preview += L"\r\n\r\n每一项都会逐步写入并精确回读；失败会自动逆序恢复。继续吗？";
    return result;
}

bool SameConfirmedAction(const LoadoutActionPlan& confirmed,
    const LoadoutActionPlan& latest) noexcept {
    if (!confirmed.ready || !latest.ready || confirmed.command != latest.command ||
        confirmed.steps.size() != latest.steps.size() || confirmed.observed_values.empty() ||
        confirmed.observed_values != latest.observed_values || confirmed.preview != latest.preview)
        return false;
    for (std::size_t i = 0; i < confirmed.steps.size(); ++i) {
        const auto& a = confirmed.steps[i];
        const auto& b = latest.steps[i];
        if (a.kind != b.kind || a.target != b.target || a.target_aux != b.target_aux || a.target_aux2 != b.target_aux2)
            return false;
    }
    return value_transaction::ValidPlan(latest.command, 0, latest.steps);
}

LoadoutCollectibleApplyPlan BuildCollectibleApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const std::vector<isaac_lens::CollectibleStack>& current_collectibles,
    std::uint32_t selected_player_index,
    const std::function<std::wstring(int)>& item_display_name,
    const CollectibleMutationValidator& validate_mutation,
    const CollectibleFlagReader& command_flags,
    const CollectibleProtectionFormatter& protection_reason,
    const std::function<bool(int)>& metadata_exists,
    const RestoreScope& scope) {
    LoadoutCollectibleApplyPlan result;
    if (!scope.collectibles || !snapshot.collectibles_recorded) {
        result.no_change = true;
        result.status = !scope.collectibles
            ? L"道具范围未勾选：保留当前道具。"
            : L"快照未记录道具：保留当前道具。";
        return result;
    }
    std::unordered_map<int, int> current_counts;
    std::unordered_map<int, int> target_counts;
    if (!CollectibleCounts(current_collectibles, current_counts) ||
        !CollectibleCounts(snapshot.collectibles, target_counts) ||
        !validate_mutation || !command_flags) {
        result.status = L"配装应用未开始：道具清单或操作上下文无效，未发送修改命令。";
        return result;
    }
    const auto changed_ids = ChangedCollectibles(current_counts, target_counts);

    result.preview = L"将把玩家 " + std::to_wstring(selected_player_index + 1) +
        L" 的收藏品数量调整为快照目标：\r\n\r\n目标快照：" +
        snapshot.metadata.name + L"\r\n";
    for (const int item_id : changed_ids) {
        const int current = current_counts[item_id];
        const int target = target_counts[item_id];
        const int delta = target - current;
        const int amount = std::abs(delta);
        if (amount <= 0) continue;
        if (amount > 64 || result.item_ids.size() + static_cast<std::size_t>(amount) > 128) {
            result.status = L"配装应用未开始：单个道具最多调整 64 个，整次最多 128 步。";
            return result;
        }
        const isaac_lens::CommandType command = delta > 0
            ? isaac_lens::CommandType::add_collectible
            : isaac_lens::CommandType::remove_collectible;
        std::wstring validation_error;
        if (!validate_mutation(command, item_id, validation_error)) {
            result.status = L"配装应用未开始：" + validation_error + L"。";
            result.log = L"配装应用已拦截：" + validation_error + L"。";
            return result;
        }
        const std::uint32_t flags = command_flags(command, item_id);
        result.preview += std::wstring(L"\r\n") + (delta > 0 ? L"＋ " : L"－ ") +
            item_display_name(item_id) + L" [" + std::to_wstring(item_id) + L"]  " +
            std::to_wstring(current) + L" → " + std::to_wstring(target) +
            L"（" + std::to_wstring(amount) + L" 步）";
        if ((flags & isaac_lens::command_flag_allow_protected_collectible) != 0) {
            const bool metadata_missing = !metadata_exists || !metadata_exists(item_id);
            if (protection_reason) {
                result.protected_summary += L"\r\n• " + item_display_name(item_id) + L"：" +
                    protection_reason(command, item_id, metadata_missing);
            }
        }
        for (int step = 0; step < amount; ++step) {
            result.item_ids.push_back(item_id);
            result.commands.push_back(command);
            result.command_flags.push_back(flags);
        }
    }
    if (result.item_ids.empty()) {
        result.no_change = true;
        result.status = L"应用未开始：当前收藏品已经与快照一致。";
        result.log = L"配装道具应用未开始：当前收藏品与快照一致。";
        return result;
    }
    result.ready = true;
    result.preview += L"\r\n\r\n" + SnapshotBoundaryText() +
                     L"\r\n每一步都会在游戏线程执行并精确回读；任一步失败会停止后续步骤，并逆序恢复已成功步骤。\r\n"
                     L"本按钮只应用收藏品差异，资源、心状态和属性仍需使用修改控制中的独立事务。是否继续？";
    return result;
}

LoadoutActionPlan BuildHealthApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation,
    std::uint32_t selected_player_index) {
    LoadoutActionPlan result;
    result.command = isaac_lens::CommandType::set_health;
    result.title = L"确认应用快照心状态";
    if (!snapshot.health_layout_recorded) {
        result.status = L"心状态应用未开始：这个快照没有记录可靠的黑心/骨心布局位图。";
        result.log = L"配装心状态应用已拦截：旧快照缺少黑心/骨心布局，未把默认 0 当成真实值。";
        return result;
    }
    constexpr std::uint64_t required =
        isaac_lens::mutation_capability_red_hearts |
        isaac_lens::mutation_capability_soul_black_layout |
        isaac_lens::mutation_capability_rotten_hearts;
    if ((mutation_capabilities & required) != required) {
        result.status = L"心状态应用不可用：当前版本未通过心状态能力校验。";
        result.log = L"配装心状态应用已拦截：心状态 setter/getter 能力不完整。";
        return result;
    }
    const int target_red = snapshot.health[0];
    const int target_soul = snapshot.health[2];
    const int target_rotten = snapshot.health[5];
    if (!isaac_lens::health_layout::RedValid(target_red, target_rotten) ||
        !isaac_lens::health_layout::NonRedValid(target_soul,
            snapshot.black_heart_mask, snapshot.bone_heart_mask)) {
        result.status = L"心状态应用未开始：快照布局超出安全范围。";
        result.log = L"配装心状态应用已拦截：快照心状态字段越界。";
        return result;
    }
    std::int32_t current_value = -1;
    std::int32_t current_aux = -1;
    std::int32_t current_aux2 = -1;
    result.preview = L"将把玩家 " + std::to_wstring(selected_player_index + 1) +
        L" 的心状态恢复为快照“" + snapshot.metadata.name + L"”：\r\n\r\n"
        L"红心半心数：" + std::to_wstring(target_red) + L"\r\n"
        L"魂/黑心总半心数：" + std::to_wstring(target_soul) + L"\r\n";
    std::wostringstream masks;
    masks << L"黑心位图：0x" << std::hex << snapshot.black_heart_mask
          << L"\r\n骨心槽位图：0x" << snapshot.bone_heart_mask << std::dec;
    result.preview += masks.str() + L"\r\n腐心整颗数量：" +
        std::to_wstring(target_rotten) + L"\r\n最大红心：" +
        (snapshot.health[1] >= 0 ? std::to_wstring(snapshot.health[1]) : L"未记录") +
        L"（只读，不会由快照按钮修改）\r\n\r\n";
    if (!read_mutation || !read_mutation(isaac_lens::mutation_red_rotten_layout,
                       current_value, current_aux, current_aux2, 0) ||
        !isaac_lens::health_layout::RedValid(current_value, current_aux) || current_aux2 != 0) {
        result.status = L"心状态应用未开始：当前红心/腐心布局不可可靠读取。";
        return result;
    }
    result.observed_values.push_back({isaac_lens::mutation_red_rotten_layout,
        0, current_value, current_aux, current_aux2});
    if (current_value != target_red || current_aux != target_rotten) {
        result.steps.push_back(ValueMutationStep{
            isaac_lens::mutation_red_rotten_layout, target_red, target_rotten, 0});
    }
    if (!read_mutation(isaac_lens::mutation_health_layout,
                       current_value, current_aux, current_aux2, 0) ||
        !isaac_lens::health_layout::NonRedValid(current_value,
            static_cast<std::uint32_t>(current_aux), static_cast<std::uint32_t>(current_aux2))) {
        result.steps.clear();
        result.status = L"心状态应用未开始：当前魂心/黑心/骨心布局不可可靠读取。";
        return result;
    }
    result.observed_values.push_back({isaac_lens::mutation_health_layout,
        0, current_value, current_aux, current_aux2});
    if (current_value != target_soul ||
        static_cast<std::uint32_t>(current_aux) != snapshot.black_heart_mask ||
        static_cast<std::uint32_t>(current_aux2) != snapshot.bone_heart_mask) {
        result.steps.push_back(ValueMutationStep{
            isaac_lens::mutation_health_layout, target_soul,
            static_cast<int>(snapshot.black_heart_mask),
            static_cast<int>(snapshot.bone_heart_mask)});
    }
    if (result.steps.empty()) {
        result.no_change = true;
        result.status = L"心状态应用未开始：当前布局与快照一致。";
        result.log = L"配装心状态应用未开始：当前布局与快照一致。";
        return result;
    }
    result.ready = true;
    result.preview += L"所有布局会在游戏线程逐项写入并回读验证；失败会自动逆序恢复。继续吗？";
    return result;
}

LoadoutActionPlan BuildActiveChargeApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const isaac_lens::PlayerState& player,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation) {
    LoadoutActionPlan result;
    result.command = isaac_lens::CommandType::set_active_charge;
    result.title = L"确认应用快照主动充能";
    if (!snapshot.slots_recorded) {
        result.status = L"主动充能应用未开始：快照没有记录完整槽位数据。";
        return result;
    }
    if ((mutation_capabilities & isaac_lens::mutation_capability_active_charge) == 0) {
        result.status = L"主动充能应用不可用：当前版本未通过槽位能力校验。";
        return result;
    }
    if ((player.flags & isaac_lens::player_state_slots) == 0) {
        result.status = L"主动充能应用未开始：当前槽位状态不可读取。";
        return result;
    }
    for (std::size_t index = 0; index < snapshot.active_items.size(); ++index) {
        if (snapshot.active_items[index] != player.active_items[index]) {
            result.status = L"主动充能应用未开始：主动道具与快照不一致，请先应用道具差异。";
            result.log = L"配装主动充能已拦截：不会把充能写入与快照不同的主动道具。";
            return result;
        }
    }
    result.preview = L"快照“" + snapshot.metadata.name + L"”主动充能：\r\n";
    for (std::size_t index = 0; index < snapshot.active_charges.size(); ++index) {
        const int target = snapshot.active_charges[index];
        std::int32_t current = -1;
        std::int32_t aux = -1;
        std::int32_t aux2 = -1;
        if (target < 0 || target > 9999 ||
            !read_mutation || !read_mutation(isaac_lens::mutation_active_charge,
                           current, aux, aux2, static_cast<int>(index)) ||
            current < 0 || current > 9999 || aux != static_cast<int>(index) || aux2 != 0) {
            result.status = L"主动充能应用未开始：快照或当前槽位数据超出安全范围。";
            result.steps.clear();
            return result;
        }
        result.observed_values.push_back({isaac_lens::mutation_active_charge,
            static_cast<int>(index), current, player.active_items[index], 0});
        result.preview += L"\r\n槽 " + std::to_wstring(index) + L"：" +
            std::to_wstring(current) + L" → " + std::to_wstring(target);
        if (current != target) {
            result.steps.push_back(ValueMutationStep{
                isaac_lens::mutation_active_charge, target,
                static_cast<int>(index), 0});
        }
    }
    if (result.steps.empty()) {
        result.no_change = true;
        result.status = L"主动充能应用未开始：当前充能与快照一致。";
        return result;
    }
    result.ready = true;
    result.preview += L"\r\n\r\n将逐槽写入并回读验证，失败会自动恢复。继续吗？";
    return result;
}

LoadoutActionPlan BuildTrinketApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation,
    const std::function<std::wstring(int)>& value_label) {
    LoadoutActionPlan result;
    result.command = isaac_lens::CommandType::set_trinket;
    result.title = L"确认应用快照饰品";
    if (!snapshot.slots_recorded) {
        result.status = L"饰品快照应用未开始：快照没有记录完整槽位数据。";
        return result;
    }
    if ((mutation_capabilities & isaac_lens::mutation_capability_trinket_layout) == 0) {
        result.status = L"饰品快照应用不可用：当前版本未通过双槽能力校验。";
        return result;
    }
    const int target_zero = snapshot.trinkets[0];
    const int target_one = snapshot.trinkets[1];
    if (!isaac_lens::IsValidTrinketValue(target_zero) ||
        !isaac_lens::IsValidTrinketValue(target_one) ||
        (target_zero == 0 && target_one != 0)) {
        result.status = L"饰品快照应用未开始：快照中的饰品值无效。";
        return result;
    }
    std::int32_t current_zero = -1;
    std::int32_t current_one = -1;
    std::int32_t capacity = -1;
    if (!read_mutation || !read_mutation(isaac_lens::mutation_trinket_layout,
                       current_zero, current_one, capacity, 0) ||
        !isaac_lens::IsValidTrinketValue(current_zero) || !isaac_lens::IsValidTrinketValue(current_one) ||
        (current_zero == 0 && current_one != 0) || capacity < 1 || capacity > 2 ||
        (capacity == 1 && current_one != 0)) {
        result.status = L"饰品快照应用未开始：当前双槽不可可靠读取。";
        return result;
    }
    result.observed_values.push_back({isaac_lens::mutation_trinket_layout,
        0, current_zero, current_one, capacity});
    if (capacity < 2 && target_one != 0) {
        result.status = L"饰品快照应用未开始：当前角色没有可用的第二饰品槽。";
        return result;
    }
    if (current_zero == target_zero && current_one == target_one) {
        result.no_change = true;
        result.status = L"饰品快照应用未开始：当前双槽与快照一致。";
        return result;
    }
    result.preview = L"快照“" + snapshot.metadata.name + L"”饰品双槽：\r\n\r\n"
        L"槽 0：" + (value_label ? value_label(current_zero) : mutation_rules::TrinketDisplayLabel(current_zero)) + L" → " +
        (value_label ? value_label(target_zero) : mutation_rules::TrinketDisplayLabel(target_zero)) + L"\r\n槽 1：" +
        (value_label ? value_label(current_one) : mutation_rules::TrinketDisplayLabel(current_one)) + L" → " +
        (value_label ? value_label(target_one) : mutation_rules::TrinketDisplayLabel(target_one)) +
        L"]\r\n\r\n将作为一个双槽事务写入并回读，失败会自动恢复。继续吗？";
    result.steps.push_back(ValueMutationStep{
        isaac_lens::mutation_trinket_layout, target_zero, target_one, capacity});
    result.ready = true;
    return result;
}

LoadoutActionPlan BuildPocketApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const isaac_lens::PlayerState& player,
    bool card,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation) {
    LoadoutActionPlan result;
    result.command = card ? isaac_lens::CommandType::set_card
                          : isaac_lens::CommandType::set_pill;
    const wchar_t* action = card ? L"卡牌快照应用" : L"胶囊快照应用";
    result.title = card ? L"确认应用快照卡牌" : L"确认应用快照胶囊";
    if (!snapshot.slots_recorded) {
        result.status = std::wstring(action) + L"未开始：快照没有记录完整槽位数据。";
        return result;
    }
    const std::uint64_t capability = card
        ? isaac_lens::mutation_capability_card_layout
        : isaac_lens::mutation_capability_pill_layout;
    if ((mutation_capabilities & capability) == 0) {
        result.status = std::wstring(action) + L"不可用：当前版本未通过口袋槽能力校验。";
        return result;
    }
    if ((player.flags & isaac_lens::player_state_slots) == 0 ||
        (player.flags & isaac_lens::player_state_pocket_capacity) == 0 ||
        player.max_pocket_items < 1 ||
        player.max_pocket_items > static_cast<int>(isaac_lens::kPocketSlotCount)) {
        result.status = std::wstring(action) + L"未开始：当前口袋容量不可可靠读取。";
        return result;
    }
    const auto& values = card ? snapshot.cards : snapshot.pills;
    const auto& other_values = card ? snapshot.pills : snapshot.cards;
    const int kind = card ? isaac_lens::mutation_card_layout
                          : isaac_lens::mutation_pill_layout;
    result.preview = L"快照“" + snapshot.metadata.name + L"”" +
        (card ? L"卡牌" : L"胶囊") + L"槽：\r\n";
    for (int slot = 0; slot < static_cast<int>(isaac_lens::kPocketSlotCount); ++slot) {
        const int target = values[static_cast<std::size_t>(slot)];
        const int target_other = other_values[static_cast<std::size_t>(slot)];
        if (!value_transaction::ValidPocketState(kind, target, target_other)) {
            result.status = std::wstring(action) + L"未开始：快照口袋槽缺失或卡牌、胶囊记录冲突。";
            return result;
        }
        if (slot >= player.max_pocket_items) {
            if (target != 0) {
                result.status = std::wstring(action) + L"未开始：当前口袋容量不足，未截断快照物品。";
                return result;
            }
            continue;
        }
        std::int32_t current = -1;
        std::int32_t aux = -1;
        std::int32_t aux2 = -1;
        if (!read_mutation || !read_mutation(kind, current, aux, aux2, slot) ||
            !value_transaction::ValidPocketState(kind, current, aux) ||
            aux2 != player.max_pocket_items) {
            result.status = std::wstring(action) + L"未开始：快照或当前槽位数据无效。";
            return result;
        }
        result.observed_values.push_back({kind, slot, current, aux, aux2});
        result.preview += L"\r\n槽 " + std::to_wstring(slot) + L"：" +
            std::to_wstring(current) + L" → " + std::to_wstring(target);
        if (current != target) {
            const auto step = value_transaction::PocketRestoreStep(
                kind, target, target_other, slot, aux2);
            const auto restore = value_transaction::PocketRestoreStep(
                kind, current, aux, slot, aux2);
            const auto required =
                (step.kind == isaac_lens::mutation_card_layout
                    ? isaac_lens::mutation_capability_card_layout
                    : isaac_lens::mutation_capability_pill_layout) |
                (restore.kind == isaac_lens::mutation_card_layout
                    ? isaac_lens::mutation_capability_card_layout
                    : isaac_lens::mutation_capability_pill_layout);
            if ((mutation_capabilities & required) != required) {
                result.status = std::wstring(action) + L"未开始：同槽物品的应用或恢复能力不可用。";
                return result;
            }
            result.preview += L"；同槽另一类 " + std::to_wstring(aux) +
                L" → " + std::to_wstring(target_other);
            result.steps.push_back(step);
        }
    }
    if (result.steps.empty()) {
        result.no_change = true;
        result.status = std::wstring(action) + L"未开始：当前槽位与快照一致。";
        return result;
    }
    result.ready = true;
    result.preview += L"\r\n\r\n将逐槽写入并回读验证，失败会自动恢复。继续吗？";
    return result;
}

bool StartLoadoutValueTransaction(LoadoutTransactionContext& context,
                                  isaac_lens::CommandType command,
                                  std::vector<ValueMutationStep> steps,
                                  const std::wstring& status,
                                  const std::wstring& log_message) {
    if (steps.empty() || context.pending_mutex == nullptr ||
        context.batch_mutex == nullptr || context.value_mutex == nullptr ||
        context.pending == nullptr || context.batch == nullptr || context.value == nullptr) {
        return false;
    }
    {
        std::scoped_lock lock(*context.pending_mutex, *context.batch_mutex,
                              *context.value_mutex);
        if (context.pending->active || context.batch->active || context.value->active) {
            if (context.post_log) context.post_log(L"快照槽位应用未开始：已有修改事务正在等待回读。");
            return false;
        }
        context.value->active = true;
        context.value->mode = ValueTransactionMode::apply;
        context.value->origin_mode = ValueTransactionMode::apply;
        context.value->command = command;
        context.value->player_index = context.selected_player_index;
        context.value->group_id = context.next_request_id ? context.next_request_id() : 0;
        context.value->steps = std::move(steps);
    }
    if (context.set_status) context.set_status(status);
    if (context.post_log) context.post_log(log_message);
    if (context.post_mutation_refresh) context.post_mutation_refresh();
    if (context.send_next_value_step) context.send_next_value_step();
    return true;
}

void RecordLoadoutValuePlanHistory(const LoadoutTransactionContext& context,
                                   const std::vector<LoadoutValuePlanGroup>& groups,
                                   std::uint32_t player_index) {
    if (context.history_mutex == nullptr || context.history == nullptr) return;
    for (const auto& group : groups) {
        if (group.applied_steps.empty()) continue;
        CommandHistoryEntry history{};
        history.request_id = context.next_request_id ? context.next_request_id() : 0;
        history.session_id = context.active_session_id ? context.active_session_id() : 0;
        history.command = group.command;
        history.player_index = static_cast<std::int32_t>(player_index);
        history.status = ERROR_SUCCESS;
        for (const auto& step : group.applied_steps) {
            const bool pocket_layout =
                step.kind == isaac_lens::mutation_card_layout ||
                step.kind == isaac_lens::mutation_pill_layout;
            history.value_changes.push_back(CommandHistoryEntry::ValueChange{
                step.kind, step.before_value, step.after_value,
                step.before_aux, step.after_aux,
                pocket_layout ? step.target_aux : step.before_aux2,
                pocket_layout ? step.target_aux : step.after_aux2,
            });
        }
        std::lock_guard lock(*context.history_mutex);
        context.history->push_back(std::move(history));
        while (context.history->size() > 100) context.history->pop_front();
    }
}

void StartLoadoutValuePlanGroup(LoadoutTransactionContext& context,
                                std::size_t group_index, bool rollback) {
    if (context.plan_mutex == nullptr || context.plan == nullptr ||
        context.pending_mutex == nullptr || context.pending == nullptr ||
        context.batch_mutex == nullptr || context.batch == nullptr ||
        context.value_mutex == nullptr || context.value == nullptr) return;

    LoadoutValuePlanGroup group;
    std::vector<ValueMutationStep> steps;
    std::uint32_t player_index = 0;
    {
        std::lock_guard lock(*context.plan_mutex);
        if (!context.plan->active || group_index >= context.plan->groups.size()) return;
        group = context.plan->groups[group_index];
        player_index = context.plan->player_index;
        if (rollback) {
            for (auto step = group.applied_steps.rbegin();
                 step != group.applied_steps.rend(); ++step) {
                steps.push_back(value_transaction::RestoreStep(group.command, *step));
            }
        } else {
            steps = group.steps;
        }
    }
    if (steps.empty()) {
        HandleLoadoutValuePlanRollbackCompleted(context, group_index);
        return;
    }
    if (!value_transaction::ValidPlan(group.command, player_index, steps)) {
        if (rollback && context.commands_stopped) *context.commands_stopped = true;
        HandleLoadoutValuePlanFailure(context, rollback
            ? L"跨组恢复参数不完整，未发送恢复命令，请核对已完成的数值组。"
            : L"跨组数值计划包含无效参数，本组未发送。");
        return;
    }

    bool queue_conflict = false;
    {
        std::scoped_lock lock(*context.pending_mutex, *context.batch_mutex,
                              *context.value_mutex);
        if (context.pending->active || context.batch->active || context.value->active) {
            queue_conflict = true;
        } else {
            *context.value = {};
            context.value->active = true;
            context.value->mode = rollback ? ValueTransactionMode::rollback
                                            : ValueTransactionMode::apply;
            context.value->origin_mode = ValueTransactionMode::apply;
            context.value->command = group.command;
            context.value->player_index = player_index;
            context.value->group_id = context.next_request_id ? context.next_request_id() : 0;
            context.value->steps = std::move(steps);
            context.value->loadout_plan = true;
            context.value->loadout_group_index = group_index;
            if (rollback) context.value->failure_reason = L"跨组事务自动恢复";
        }
    }
    if (queue_conflict) {
        HandleLoadoutValuePlanFailure(context, L"跨组事务无法取得独占修改队列。");
        return;
    }
    if (context.set_status) {
        context.set_status(rollback
            ? L"跨组快照事务正在恢复之前已完成的组。"
            : L"跨组快照事务正在逐组应用：" + group.label + L"。");
    }
    if (context.post_log) {
        context.post_log(rollback ? L"跨组快照事务正在逆序恢复：" + group.label + L"。"
                                  : L"跨组快照事务正在应用：" + group.label + L"。");
    }
    if (context.post_mutation_refresh) context.post_mutation_refresh();
    if (context.send_next_value_step) context.send_next_value_step();
}

void HandleLoadoutValuePlanApplyCompleted(
    LoadoutTransactionContext& context, std::size_t group_index,
    const std::vector<ValueMutationStep>& steps) {
    if (context.plan_mutex == nullptr || context.plan == nullptr) return;
    bool has_next = false;
    std::size_t next_group = 0;
    std::vector<LoadoutValuePlanGroup> completed_groups;
    std::uint32_t player_index = 0;
    {
        std::lock_guard lock(*context.plan_mutex);
        if (!context.plan->active || group_index >= context.plan->groups.size()) return;
        context.plan->groups[group_index].applied_steps = steps;
        context.plan->next_group = group_index + 1;
        next_group = context.plan->next_group;
        player_index = context.plan->player_index;
        has_next = next_group < context.plan->groups.size();
        if (!has_next) {
            completed_groups = context.plan->groups;
            *context.plan = {};
        }
    }
    if (has_next) {
        StartLoadoutValuePlanGroup(context, next_group, false);
        return;
    }
    RecordLoadoutValuePlanHistory(context, completed_groups, player_index);
    if (context.set_status)
        context.set_status(L"快照数值与槽位全部完成：每个组都已回读验证。");
    if (context.post_log)
        context.post_log(L"跨组快照事务完成；各组均已精确回读，可在历史页分别撤销。");
    if (context.post_history_refresh) context.post_history_refresh();
    if (context.post_mutation_refresh) context.post_mutation_refresh();
    if (context.plan_finished) context.plan_finished(true);
}

void HandleLoadoutValuePlanRollbackCompleted(
    LoadoutTransactionContext& context, std::size_t group_index) {
    if (context.plan_mutex == nullptr || context.plan == nullptr) return;
    bool has_previous = false;
    bool current_group_recovered = false;
    std::size_t previous_group = 0;
    {
        std::lock_guard lock(*context.plan_mutex);
        if (!context.plan->active) return;
        if (!context.plan->recovering) {
            current_group_recovered = true;
        } else if (group_index == 0) {
            *context.plan = {};
        } else {
            previous_group = group_index - 1;
            context.plan->rollback_group = previous_group;
            has_previous = true;
        }
    }
    if (current_group_recovered) {
        HandleLoadoutValuePlanFailure(
            context, L"当前数值组未通过回读，组内步骤已自动恢复。");
        return;
    }
    if (has_previous) {
        StartLoadoutValuePlanGroup(context, previous_group, true);
        return;
    }
    if (context.set_status)
        context.set_status(L"跨组快照事务失败，但已恢复此前完成的组。");
    if (context.post_log)
        context.post_log(L"跨组快照事务失败：已完成的数值与槽位组均已恢复。");
    if (context.post_mutation_refresh) context.post_mutation_refresh();
    if (context.plan_finished) context.plan_finished(false);
}

void HandleLoadoutValuePlanFailure(LoadoutTransactionContext& context,
                                   const std::wstring& reason) {
    if (context.plan_mutex == nullptr || context.plan == nullptr) return;
    bool start_recovery = false;
    std::size_t rollback_group = 0;
    {
        std::lock_guard lock(*context.plan_mutex);
        if (!context.plan->active) return;
        if (context.plan->recovering ||
            (context.commands_stopped && context.commands_stopped->load())) {
            *context.plan = {};
            if (context.commands_stopped) *context.commands_stopped = true;
        } else if (context.plan->next_group > 0) {
            context.plan->recovering = true;
            context.plan->failure_reason = reason;
            rollback_group = context.plan->next_group - 1;
            context.plan->rollback_group = rollback_group;
            start_recovery = true;
        } else {
            *context.plan = {};
        }
    }
    if (start_recovery) {
        if (context.post_log)
            context.post_log(L"跨组快照事务失败，正在逆序恢复已完成的组：" + reason);
        StartLoadoutValuePlanGroup(context, rollback_group, true);
    } else if (context.commands_stopped && context.commands_stopped->load()) {
        if (context.post_log)
            context.post_log(L"跨组快照事务自动恢复失败，新的写入已锁定：" + reason);
        if (context.set_status)
            context.set_status(L"跨组恢复失败：已停止新的写入，请核对当前状态。");
    } else if (context.post_log) {
        context.post_log(L"跨组快照事务未完成：" + reason);
    }
    if (!start_recovery && context.plan_finished) context.plan_finished(false);
    if (context.post_mutation_refresh) context.post_mutation_refresh();
}

void EnumerateLoadoutFiles(std::vector<std::filesystem::path>& files) {
    files.clear();
    const std::filesystem::path directory = LoadoutDirectory();
    if (directory.empty()) return;

    std::error_code error;
    if (std::filesystem::exists(directory, error)) {
        for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
            if (error) break;
            if (entry.is_regular_file(error) && entry.path().extension() == L".json")
                files.push_back(entry.path());
        }
    }

    std::sort(files.begin(), files.end(), [](const auto& left, const auto& right) {
        return left.filename().wstring() > right.filename().wstring();
    });
}

std::wstring FormatLoadoutListEntry(const std::filesystem::path& path,
                                    const LoadoutMetadata& metadata) {
    std::wstring display = L"◆  " + metadata.name;
    if (!metadata.role.empty()) display += L"  ·  " + metadata.role;
    if (!metadata.tags.empty()) display += L"  ·  #" + metadata.tags;
    display += L"    [" + path.filename().wstring() + L"]";
    return display;
}

} // namespace isaac_lens::controller::loadout
