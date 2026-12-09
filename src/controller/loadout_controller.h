#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "loadout_manager.h"
#include "ui_context.h"

namespace isaac_lens::controller {

using LoadoutSnapshotData = loadout::LoadoutSnapshotData;
using LoadoutMetadata = loadout::LoadoutMetadata;

struct LoadoutViewContext {
    AppState* app = nullptr;
    const std::vector<isaac_lens::CollectibleStack>* collectibles = nullptr;
    const isaac_lens::PlayerState* player = nullptr;
    std::uint32_t selected_player_index = 0;
    std::int32_t stage = 0;
    std::int32_t room_index = 0;
    std::uint64_t mutation_capabilities = 0;
    bool inventory_active = false;
    bool advanced_mode = false;
    std::function<std::wstring(int)> item_display_name;
    std::function<bool(isaac_lens::CommandType, int, std::wstring&)> validate_collectible;
    std::function<std::uint32_t(isaac_lens::CommandType, int)> collectible_flags;
    std::function<std::wstring(isaac_lens::CommandType, int, bool)> protection_reason;
    std::function<bool(int)> metadata_exists;
    std::function<int(std::int32_t)> read_resource;
    std::function<bool(std::int32_t, std::int32_t&, std::int32_t&, std::int32_t&,
                       std::int32_t)> read_mutation;
    std::function<std::wstring(int)> trinket_label;
    std::function<std::wstring(int)> player_type_label;
    std::function<bool(const std::wstring&, const std::wstring&, UINT)> confirm;
    std::function<bool(const LoadoutSnapshotData&, loadout::RestoreScope&,
                       const std::wstring&, const loadout::RestoreScope&)> select_scope;
    // 模态选择/确认期间连接或玩家可能变化；开始写入前必须再次校验。
    std::function<bool(bool, std::uint64_t, std::wstring&)> validate_live_target;
    // Last-good display caches are not a current collectible inventory.
    std::function<bool()> current_collectibles_available;
    std::function<std::uint64_t()> current_mutation_capabilities;
    std::function<bool()> current_advanced_mode;
    std::function<bool(isaac_lens::CommandType, std::vector<ValueMutationStep>,
                       const std::wstring&, const std::wstring&)> start_value_transaction;
    std::function<bool(std::vector<LoadoutValuePlanGroup>, const std::wstring&)> begin_value_plan;
    std::function<bool(isaac_lens::CommandType, const std::vector<isaac_lens::CommandType>&,
                       std::uint32_t, const std::vector<int>&,
                       const std::vector<std::uint32_t>&, bool, const std::wstring&)> begin_batch;
    std::function<bool(isaac_lens::CommandType, int, std::uint32_t, std::wstring&)> send_collectible;
    std::function<void(const std::wstring&)> cancel_batch;
    std::function<void()> post_mutation_refresh;
    std::function<void()> start_value_plan_group;
    std::function<void(const std::wstring&)> set_status;
    std::function<void(const std::wstring&)> post_log;
};

// Coordinates all配装页面 operations while leaving JSON parsing/serialization
// and mutation transaction mechanics in loadout_manager.cpp.
class LoadoutController {
public:
    void RefreshList(const LoadoutViewContext& context);
    void LoadSelectedMetadata(const LoadoutViewContext& context);
    void RequestDiffPreview(const LoadoutViewContext& context);
    void RequestApplyItems(const LoadoutViewContext& context);
    void RequestApplyResources(const LoadoutViewContext& context);
    void RequestApplyHealth(const LoadoutViewContext& context);
    void RequestApplyCharge(const LoadoutViewContext& context);
    void RequestApplyTrinkets(const LoadoutViewContext& context);
    void RequestApplyPocket(bool card, const LoadoutViewContext& context);
    void RequestApplyValues(const LoadoutViewContext& context);
    void RequestSave(const LoadoutViewContext& context);
    void RequestDelete(const LoadoutViewContext& context);

    [[nodiscard]] std::vector<std::wstring> AvailableFileNames() const;
    [[nodiscard]] bool SelectFileName(const std::wstring& file_name,
                                      const LoadoutViewContext& context);

    bool ReadSelected(LoadoutSnapshotData& snapshot, const wchar_t* action,
                      const LoadoutViewContext& context) const;
    const std::vector<std::filesystem::path>& Files() const noexcept {
        return loadout_files_;
    }

private:
    std::filesystem::path LoadoutDirectory() const;
    LoadoutSnapshotData ReadSnapshot(const std::filesystem::path& path,
                                     const LoadoutViewContext& context) const;
    LoadoutMetadata ReadMetadata(const std::filesystem::path& path) const;
    bool ValidateTarget(const LoadoutSnapshotData& snapshot,
                        const wchar_t* action,
                        const LoadoutViewContext& context) const;
    bool SelectedPath(std::filesystem::path& path, const wchar_t* action,
                      const LoadoutViewContext& context) const;

    std::vector<std::filesystem::path> loadout_files_;
};

} // namespace isaac_lens::controller
