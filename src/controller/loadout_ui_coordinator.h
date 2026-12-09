#pragma once

#include <functional>
#include <string>
#include <vector>

#include "controller_context.h"
#include "loadout_manager.h"

namespace isaac_lens::controller::loadout_ui {

struct Context {
    ControllerContext* controller = nullptr;
    std::function<std::wstring(int)> item_display_name;
    std::function<bool(isaac_lens::CommandType, int, std::wstring&)>
        validate_collectible;
    std::function<std::uint32_t(isaac_lens::CommandType, int)>
        collectible_flags;
    std::function<std::wstring(isaac_lens::CommandType, int, bool)>
        protection_reason;
    std::function<bool(int)> metadata_exists;
    std::function<std::wstring(int)> trinket_label;
    std::function<std::wstring(int)> player_type_label;
    std::function<bool(const std::wstring&, const std::wstring&, UINT)> confirm;
    std::function<bool(const loadout::LoadoutSnapshotData&, loadout::RestoreScope&,
                       const std::wstring&, const loadout::RestoreScope&)> select_scope;
    std::function<bool(isaac_lens::CommandType, int, std::uint32_t,
                       std::wstring&)> send_collectible;
    std::function<void(const std::wstring&)> cancel_batch;
    std::function<void()> post_mutation_refresh;
    std::function<void()> post_history_refresh;
    std::function<void()> send_next_value_step;
    std::function<void(bool)> value_plan_finished;
    std::function<void()> before_batch_mutation;
    std::function<void()> before_value_plan;
    std::function<void(const std::wstring&)> post_log;
};

void RefreshList(Context& context);
void LoadSelectedMetadata(Context& context);
void RequestDiffPreview(Context& context);
void RequestApplyItems(Context& context);
void RequestApplyResources(Context& context);
void RequestApplyHealth(Context& context);
void RequestApplyCharge(Context& context);
void RequestApplyTrinkets(Context& context);
void RequestApplyPocket(bool card, Context& context);
void RequestApplyValues(Context& context);
void RequestSave(Context& context);
void RequestDelete(Context& context);
[[nodiscard]] std::vector<std::wstring> AvailableFileNames(Context& context);
[[nodiscard]] bool SelectFileName(Context& context,
                                  const std::wstring& file_name);

bool StartValueTransaction(Context& context, isaac_lens::CommandType command,
                           std::vector<ValueMutationStep> steps,
                           const std::wstring& status,
                           const std::wstring& log_message);
void StartValuePlanGroup(Context& context, std::size_t group_index,
                         bool rollback);
void HandleValuePlanApplyCompleted(
    Context& context, std::size_t group_index,
    const std::vector<ValueMutationStep>& steps);
void HandleValuePlanRollbackCompleted(Context& context,
                                      std::size_t group_index);
void HandleValuePlanFailure(Context& context, const std::wstring& reason);

} // namespace isaac_lens::controller::loadout_ui
