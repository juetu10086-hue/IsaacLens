#pragma once

#include <Windows.h>

#include <atomic>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "controller_types.h"
#include "command_types.h"

namespace isaac_lens::controller::loadout {

// 配装文件的数据结构。该类型是配装读写层与 UI/命令层之间的唯一数据契约，
// 避免在 main.cpp 和拆分模块中各维护一份容易漂移的定义。
struct LoadoutMetadata {
    std::wstring name;
    std::wstring note;
    std::wstring role;
    std::wstring tags;
};

// 一个范围对应一种可写状态；不勾选的范围不得产生修改命令。
// 全选是默认值，保持现有调用者与旧快照的行为兼容。
struct RestoreScope {
    bool properties = true;
    bool resources = true;
    bool collectibles = true;
    bool health = true;
    bool equipment = true;

    [[nodiscard]] bool Any() const noexcept {
        return properties || resources || collectibles || health || equipment;
    }
};

struct LoadoutSnapshotData {
    bool loaded = false;
    bool compatible = false;
    std::wstring compatibility_error;
    int schema_version = 0;
    int player_index = -1;
    int player_type = -1;
    std::wstring game_sha256;
    LoadoutMetadata metadata;
    std::vector<isaac_lens::CollectibleStack> collectibles;
    // null / 缺少数组表示未记录，不能被解释为“恢复为空背包”。
    bool collectibles_recorded = true;
    std::array<int, 3> resources{-1, -1, -1};
    std::array<int, 6> health{-1, -1, -1, -1, -1, -1};
    std::uint32_t black_heart_mask = 0;
    std::uint32_t bone_heart_mask = 0;
    bool health_layout_recorded = false;
    std::array<double, 5> stats{NAN, NAN, NAN, NAN, NAN};
    // schema 1 的可选 stats.fire_rate，单位为每秒发射次数。
    // 旧 JSON 缺少此字段时保留 NAN（未记录），不会写入默认射速。
    double fire_rate = NAN;
    std::array<int, isaac_lens::kActiveSlotCount> active_items{-1, -1, -1};
    std::array<int, isaac_lens::kActiveSlotCount> active_charges{-1, -1, -1};
    std::array<int, isaac_lens::kPocketSlotCount> cards{-1, -1, -1, -1};
    std::array<int, isaac_lens::kPocketSlotCount> pills{-1, -1, -1, -1};
    std::array<int, isaac_lens::kTrinketSlotCount> trinkets{-1, -1};
    int trinket_capacity = -1;
    int pocket_capacity = -1;
    bool slots_recorded = false;
};

// 保存层输入。由 UI/状态层组装，文件层只负责稳定地序列化到 JSON。
struct LoadoutSaveData {
    std::wstring snapshot_name;
    std::wstring note;
    std::wstring role;
    std::wstring tags;
    std::wstring created_local;
    std::wstring game_sha256;
    std::int32_t player_index = -1;
    std::int32_t player_type = -1;
    std::int32_t stage = 0;
    std::int32_t room_index = 0;
    std::vector<isaac_lens::CollectibleStack> collectibles;
    bool collectibles_recorded = true;
    isaac_lens::PlayerState player{};
    bool resources_recorded = false;
    bool health_recorded = false;
    bool health_layout_recorded = false;
    bool properties_recorded = false;
    bool slots_recorded = false;
};

RestoreScope RecordedRestoreScope(const LoadoutSnapshotData& snapshot) noexcept;
RestoreScope IntersectRestoreScope(const RestoreScope& selected,
                                  const RestoreScope& available) noexcept;
LoadoutSnapshotData FilterLoadoutSnapshot(const LoadoutSnapshotData& snapshot,
                                         const RestoreScope& scope);
LoadoutSnapshotData SnapshotFromSaveData(const LoadoutSaveData& data);
std::wstring RestoreScopeText(const RestoreScope& scope);
std::wstring SnapshotBoundaryText();

// 文件层：只负责定位、枚举和解析，不接触窗口、全局 UI 状态或命令管道。
std::filesystem::path LoadoutDirectory();
void EnumerateLoadoutFiles(std::vector<std::filesystem::path>& files);
LoadoutSnapshotData ReadLoadoutSnapshot(const std::filesystem::path& path);
LoadoutSnapshotData ParseLoadoutSnapshot(std::string_view document,
    const std::wstring& fallback_name = {});
LoadoutMetadata ReadLoadoutMetadata(const std::filesystem::path& path);
std::wstring FormatLoadoutListEntry(const std::filesystem::path& path,
                                    const LoadoutMetadata& metadata);
bool WriteLoadoutSnapshot(const std::filesystem::path& path,
                          const LoadoutSaveData& data,
                          std::wstring& error);
bool DeleteLoadoutSnapshot(const std::filesystem::path& path,
                           std::string& error);
bool ValidateLoadoutTarget(const LoadoutSnapshotData& snapshot,
                           std::uint32_t selected_player_index,
                           const isaac_lens::PlayerState* selected_player,
                           std::wstring& error);
std::wstring BuildLoadoutDiffReport(
    const std::filesystem::path& path,
    const LoadoutSnapshotData& snapshot,
    const std::vector<isaac_lens::CollectibleStack>& current_collectibles,
    const isaac_lens::PlayerState& player,
    const std::function<std::wstring(int)>& item_display_name,
    bool current_collectibles_available = true);

using ResourceValueReader = std::function<int(std::int32_t kind)>;
using MutationValueReader = std::function<bool(
    std::int32_t kind, std::int32_t& value, std::int32_t& aux,
    std::int32_t& aux2, std::int32_t context_slot)>;

struct LoadoutValuePlanBuildResult {
    std::vector<LoadoutValuePlanGroup> groups;
    std::vector<std::wstring> skipped;
    RestoreScope scope;
    std::vector<std::wstring> changes;
};

LoadoutValuePlanBuildResult BuildLoadoutValuePlan(
    const LoadoutSnapshotData& snapshot,
    const isaac_lens::PlayerState& player,
    std::uint64_t mutation_capabilities,
    const ResourceValueReader& read_resource,
    const MutationValueReader& read_mutation,
    bool force_write = false,
    bool include_advanced = true,
    const RestoreScope& scope = {});
std::wstring BuildLoadoutValuePlanPreview(
    const LoadoutSnapshotData& snapshot,
    const LoadoutValuePlanBuildResult& plan);

struct LoadoutActionPlan {
    struct ObservedValue {
        std::int32_t kind = 0;
        std::int32_t slot = 0;
        std::int32_t value = 0;
        std::int32_t aux = 0;
        std::int32_t aux2 = 0;
        bool operator==(const ObservedValue&) const = default;
    };
    bool ready = false;
    bool no_change = false;
    std::wstring status;
    std::wstring log;
    std::wstring preview;
    std::wstring title;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::vector<ValueMutationStep> steps;
    // Keep the complete observed layout, including unchanged fields. A
    // confirmation must not authorize the same targets against new state.
    std::vector<ObservedValue> observed_values;
};

bool SameConfirmedAction(const LoadoutActionPlan& confirmed,
                         const LoadoutActionPlan& latest) noexcept;

using CollectibleMutationValidator = std::function<bool(
    isaac_lens::CommandType command, int item_id, std::wstring& error)>;
using CollectibleFlagReader = std::function<std::uint32_t(
    isaac_lens::CommandType command, int item_id)>;
using CollectibleProtectionFormatter = std::function<std::wstring(
    isaac_lens::CommandType command, int item_id, bool metadata_missing)>;

struct LoadoutCollectibleApplyPlan {
    bool ready = false;
    bool no_change = false;
    std::wstring status;
    std::wstring log;
    std::wstring preview;
    std::wstring protected_summary;
    std::vector<int> item_ids;
    std::vector<isaac_lens::CommandType> commands;
    std::vector<std::uint32_t> command_flags;
};

LoadoutCollectibleApplyPlan BuildCollectibleApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const std::vector<isaac_lens::CollectibleStack>& current_collectibles,
    std::uint32_t selected_player_index,
    const std::function<std::wstring(int)>& item_display_name,
    const CollectibleMutationValidator& validate_mutation,
    const CollectibleFlagReader& command_flags,
    const CollectibleProtectionFormatter& protection_reason,
    const std::function<bool(int)>& metadata_exists,
    const RestoreScope& scope = {});

LoadoutActionPlan BuildResourceApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint32_t selected_player_index,
    std::uint64_t mutation_capabilities,
    const ResourceValueReader& read_resource,
    bool force_write = false);
LoadoutActionPlan BuildHealthApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation,
    std::uint32_t selected_player_index);
LoadoutActionPlan BuildActiveChargeApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const isaac_lens::PlayerState& player,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation);
LoadoutActionPlan BuildTrinketApplyPlan(
    const LoadoutSnapshotData& snapshot,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation,
    const std::function<std::wstring(int)>& value_label);
LoadoutActionPlan BuildPocketApplyPlan(
    const LoadoutSnapshotData& snapshot,
    const isaac_lens::PlayerState& player,
    bool card,
    std::uint64_t mutation_capabilities,
    const MutationValueReader& read_mutation);

// 事务编排上下文。模块只操作传入的状态和回调，不持有窗口/管道全局变量。
struct LoadoutTransactionContext {
    std::mutex* plan_mutex = nullptr;
    LoadoutValuePlanState* plan = nullptr;
    std::mutex* pending_mutex = nullptr;
    PendingMutationState* pending = nullptr;
    std::mutex* batch_mutex = nullptr;
    BatchCommandState* batch = nullptr;
    std::mutex* value_mutex = nullptr;
    ValueTransactionState* value = nullptr;
    std::atomic<bool>* commands_stopped = nullptr;
    std::uint32_t selected_player_index = 0;
    std::function<std::uint64_t()> next_request_id;
    std::function<void(const std::wstring&)> set_status;
    std::function<void(const std::wstring&)> post_log;
    std::function<void()> post_mutation_refresh;
    std::function<void()> post_history_refresh;
    std::function<void()> send_next_value_step;
    std::function<void(bool)> plan_finished;
    std::mutex* history_mutex = nullptr;
    std::deque<CommandHistoryEntry>* history = nullptr;
    std::function<std::uint64_t()> active_session_id;
};

bool StartLoadoutValueTransaction(LoadoutTransactionContext& context,
                                  isaac_lens::CommandType command,
                                  std::vector<ValueMutationStep> steps,
                                  const std::wstring& status,
                                  const std::wstring& log_message);
void StartLoadoutValuePlanGroup(LoadoutTransactionContext& context,
                                std::size_t group_index, bool rollback);
void HandleLoadoutValuePlanApplyCompleted(
    LoadoutTransactionContext& context, std::size_t group_index,
    const std::vector<ValueMutationStep>& steps);
void HandleLoadoutValuePlanRollbackCompleted(
    LoadoutTransactionContext& context, std::size_t group_index);
void HandleLoadoutValuePlanFailure(LoadoutTransactionContext& context,
                                   const std::wstring& reason);

} // namespace isaac_lens::controller::loadout
