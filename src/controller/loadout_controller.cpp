#include "loadout_controller.h"

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <iomanip>
#include <sstream>

#include "text_utils.h"
#include "ui_helpers.h"
#include "restore_scope_dialog.h"
#include "controller_command_registry.h"

namespace isaac_lens::controller {
namespace {

using loadout::LoadoutActionPlan;
using loadout::LoadoutCollectibleApplyPlan;
using loadout::LoadoutMetadata;
using loadout::LoadoutSaveData;
using loadout::LoadoutSnapshotData;
using loadout::LoadoutValuePlanBuildResult;
using ui::SetText;

std::wstring NewSnapshotFileName(std::uint32_t player_index) {
    // Milliseconds aid readability; PID and a process-local serial separate
    // simultaneous saves. The writer also refuses to replace existing files.
    static std::atomic<std::uint64_t> next_serial{1};
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::wostringstream name;
    name << L"snapshot_" << std::setfill(L'0') << std::setw(4) << now.wYear
         << std::setw(2) << now.wMonth << std::setw(2) << now.wDay << L"_"
         << std::setw(2) << now.wHour << std::setw(2) << now.wMinute
         << std::setw(2) << now.wSecond << L"_" << std::setw(3) << now.wMilliseconds
         << L"_P" << player_index + 1 << L"_" << GetCurrentProcessId()
         << L"_" << next_serial.fetch_add(1, std::memory_order_relaxed) << L".json";
    return name.str();
}

std::wstring ControlText(HWND control) {
    if (control == nullptr) return L"";
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return L"";
    std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(length));
    return value;
}

void Status(const LoadoutViewContext& context, const std::wstring& text) {
    if (context.set_status) context.set_status(text);
    else if (context.app != nullptr) SetText(context.app->loadout_status, text);
}

void Log(const LoadoutViewContext& context, const std::wstring& text) {
    if (context.post_log) context.post_log(text);
}

bool Confirm(const LoadoutViewContext& context, const std::wstring& text,
             const std::wstring& title, UINT type = MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) {
    return context.confirm ? context.confirm(text, title, type)
                           : MessageBoxW(context.app == nullptr ? nullptr : context.app->window,
                                         text.c_str(), title.c_str(), type) == IDYES;
}

bool SelectScope(const LoadoutViewContext& context,
                 const LoadoutSnapshotData& snapshot,
                 loadout::RestoreScope& scope, const std::wstring& title,
                 const loadout::RestoreScope& allowed = {}) {
    return context.select_scope
        ? context.select_scope(snapshot, scope, title, allowed)
        : loadout::SelectRestoreScope(context.app == nullptr ? nullptr : context.app->window,
                                      snapshot, scope, title, allowed);
}

bool ValidateLiveTarget(const LoadoutViewContext& context, bool require_advanced = false,
                        std::uint64_t required_capabilities = 0) {
    std::wstring error;
    if (!context.validate_live_target || context.validate_live_target(
            require_advanced, required_capabilities, error)) return true;
    if (error.empty()) error = L"连接或所选玩家已变化，请重新预览";
    Status(context, L"快照应用未开始：" + error + L"。");
    Log(context, L"快照应用在确认后已拦截：" + error + L"。");
    return false;
}

bool CollectiblesAvailable(const LoadoutViewContext& context) {
    return context.collectibles != nullptr &&
        (!context.current_collectibles_available || context.current_collectibles_available());
}

bool PlanRequiresAdvanced(const LoadoutValuePlanBuildResult& plan) {
    return std::any_of(plan.groups.begin(), plan.groups.end(), [](const auto& group) {
        return group.command == isaac_lens::CommandType::run_set_property ||
            group.command == isaac_lens::CommandType::run_set_speed ||
            group.command == isaac_lens::CommandType::run_set_max_hearts ||
            group.command == isaac_lens::CommandType::run_set_active_item;
    });
}

std::uint64_t PlanCapabilities(const LoadoutValuePlanBuildResult& plan) {
    std::uint64_t required = 0;
    for (const auto& group : plan.groups) {
        if (const auto* descriptor = commands::Find(group.command))
            required |= descriptor->capability;
        for (const auto& step : group.steps) required |= commands::ValueCapability(step.kind);
    }
    return required;
}

std::uint64_t CurrentCapabilities(const LoadoutViewContext& context) {
    return context.current_mutation_capabilities
        ? context.current_mutation_capabilities() : context.mutation_capabilities;
}

std::uint64_t ActionCapabilities(const LoadoutActionPlan& plan) {
    std::uint64_t required = 0;
    if (const auto* descriptor = commands::Find(plan.command)) required |= descriptor->capability;
    for (const auto& step : plan.steps) required |= commands::ValueCapability(step.kind);
    return required;
}

template<class Build>
bool RevalidateConfirmedAction(const LoadoutViewContext& context,
    const LoadoutActionPlan& confirmed, const Build& build, LoadoutActionPlan& verified) {
    if (!ValidateLiveTarget(context, false, ActionCapabilities(confirmed))) return false;
    auto latest = build();
    if (!loadout::SameConfirmedAction(confirmed, latest)) {
        Status(context, L"预览期间数值、装备或读写条件已变化：本次未发送，请重新预览后应用。");
        Log(context, L"单组快照应用已停止：当前完整状态与已确认的计划不一致，未发送修改命令。");
        return false;
    }
    if (!ValidateLiveTarget(context, false, ActionCapabilities(latest))) return false;
    verified = std::move(latest);
    return true;
}

} // namespace

std::filesystem::path LoadoutController::LoadoutDirectory() const {
    return loadout::LoadoutDirectory();
}

LoadoutSnapshotData LoadoutController::ReadSnapshot(
    const std::filesystem::path& path, const LoadoutViewContext& context) const {
    (void)context;
    return loadout::ReadLoadoutSnapshot(path);
}

LoadoutMetadata LoadoutController::ReadMetadata(
    const std::filesystem::path& path) const {
    return loadout::ReadLoadoutMetadata(path);
}

bool LoadoutController::ValidateTarget(const LoadoutSnapshotData& snapshot,
                                       const wchar_t* action,
                                       const LoadoutViewContext& context) const {
    std::wstring validation_error;
    if (loadout::ValidateLoadoutTarget(snapshot, context.selected_player_index,
                                       context.player, validation_error)) return true;
    Status(context, std::wstring(action) + L"未开始：" + validation_error);
    const wchar_t* reason = snapshot.player_index !=
        static_cast<int>(context.selected_player_index)
        ? L"玩家索引不匹配。" : L"角色类型不匹配。";
    Log(context, std::wstring(L"配装") + action + L"已拦截：" + reason);
    return false;
}

bool LoadoutController::SelectedPath(std::filesystem::path& path,
                                     const wchar_t* action,
                                     const LoadoutViewContext& context) const {
    if (context.app == nullptr || context.app->loadout_list == nullptr) return false;
    const LRESULT selection = SendMessageW(context.app->loadout_list, LB_GETCURSEL, 0, 0);
    if (selection == LB_ERR || static_cast<std::size_t>(selection) >= loadout_files_.size()) {
        Status(context, std::wstring(action) + L"未开始：请先选择一个本地快照。");
        return false;
    }
    path = loadout_files_[static_cast<std::size_t>(selection)];
    return true;
}

std::vector<std::wstring> LoadoutController::AvailableFileNames() const {
    std::vector<std::filesystem::path> files;
    loadout::EnumerateLoadoutFiles(files);
    std::vector<std::wstring> result;
    result.reserve(files.size());
    for (const auto& file : files) result.push_back(file.filename().wstring());
    return result;
}

bool LoadoutController::SelectFileName(const std::wstring& file_name,
                                       const LoadoutViewContext& context) {
    if (context.app == nullptr || context.app->loadout_list == nullptr ||
        file_name.empty() || file_name.find_first_of(L"\\/") != std::wstring::npos ||
        file_name.find(L"..") != std::wstring::npos) return false;
    RefreshList(context);
    const auto found = std::find_if(
        loadout_files_.begin(), loadout_files_.end(),
        [&file_name](const std::filesystem::path& path) {
            return _wcsicmp(path.filename().c_str(), file_name.c_str()) == 0;
        });
    if (found == loadout_files_.end()) {
        Status(context, L"快捷操作未开始：找不到配装快照 " + file_name + L"。");
        return false;
    }
    const LRESULT index = static_cast<LRESULT>(
        std::distance(loadout_files_.begin(), found));
    SendMessageW(context.app->loadout_list, LB_SETCURSEL,
                 static_cast<WPARAM>(index), 0);
    SendMessageW(context.app->loadout_list, LB_SETTOPINDEX,
                 static_cast<WPARAM>(index), 0);
    return true;
}

void LoadoutController::RefreshList(const LoadoutViewContext& context) {
    if (context.app == nullptr || context.app->loadout_list == nullptr) return;
    const LRESULT selected_row = SendMessageW(
        context.app->loadout_list, LB_GETCURSEL, 0, 0);
    const LRESULT top_row = SendMessageW(
        context.app->loadout_list, LB_GETTOPINDEX, 0, 0);
    const std::filesystem::path previous_selected =
        selected_row >= 0 && static_cast<std::size_t>(selected_row) < loadout_files_.size()
            ? loadout_files_[static_cast<std::size_t>(selected_row)] : std::filesystem::path{};
    const std::filesystem::path previous_top =
        top_row >= 0 && static_cast<std::size_t>(top_row) < loadout_files_.size()
            ? loadout_files_[static_cast<std::size_t>(top_row)] : std::filesystem::path{};
    const bool redraw_suspended =
        ui::SuspendRedrawIfVisible(context.app->loadout_list);
    SendMessageW(context.app->loadout_list, LB_RESETCONTENT, 0, 0);
    loadout::EnumerateLoadoutFiles(loadout_files_);
    for (const auto& file : loadout_files_) {
        const LoadoutMetadata metadata = ReadMetadata(file);
        const std::wstring display = loadout::FormatLoadoutListEntry(file, metadata);
        SendMessageW(context.app->loadout_list, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(display.c_str()));
    }
    const auto row_for = [&](const std::filesystem::path& path) -> LRESULT {
        if (path.empty()) return LB_ERR;
        const auto found = std::find(loadout_files_.begin(), loadout_files_.end(), path);
        return found == loadout_files_.end()
            ? LB_ERR : static_cast<LRESULT>(std::distance(loadout_files_.begin(), found));
    };
    const LRESULT restored_selected = row_for(previous_selected);
    const LRESULT restored_top = row_for(previous_top);
    if (restored_selected != LB_ERR)
        SendMessageW(context.app->loadout_list, LB_SETCURSEL,
                     static_cast<WPARAM>(restored_selected), 0);
    if (restored_top != LB_ERR)
        SendMessageW(context.app->loadout_list, LB_SETTOPINDEX,
                     static_cast<WPARAM>(restored_top), 0);
    ui::ResumeRedrawIfSuspended(
        context.app->loadout_list, redraw_suspended);
    Status(context, loadout_files_.empty()
        ? L"本地还没有快照；填写名称、备注和标签后保存当前状态。"
        : L"本地快照 " + std::to_wstring(loadout_files_.size()) +
          L" 个；文件仅保存在控制器目录的 loadouts 文件夹。\r\n"
          L"列表显示名称、角色和标签；快照当前只读，不会自动写回游戏。");
}

void LoadoutController::LoadSelectedMetadata(const LoadoutViewContext& context) {
    std::filesystem::path path;
    if (!SelectedPath(path, L"载入快照", context)) return;
    const LoadoutMetadata metadata = ReadMetadata(path);
    SetText(context.app->loadout_name, metadata.name);
    SetText(context.app->loadout_note, metadata.note);
    SetText(context.app->loadout_role,
            metadata.role.empty() ? L"未指定角色" : metadata.role);
    SetText(context.app->loadout_tags, metadata.tags);
    Status(context, L"已载入本地快照元数据：" + path.filename().wstring() +
            L"\r\n修改上方字段后点击“保存当前快照”会生成新的 JSON，不会覆盖这个文件。");
}

void LoadoutController::RequestDiffPreview(const LoadoutViewContext& context) {
    std::filesystem::path path;
    if (!SelectedPath(path, L"差异预览", context)) return;
    if (!context.inventory_active || context.player == nullptr) {
        Status(context, L"差异预览未开始：当前没有可用的局内玩家状态。");
        return;
    }
    const LoadoutSnapshotData snapshot = ReadSnapshot(path, context);
    if (!snapshot.loaded || !snapshot.compatible) {
        const std::wstring reason = snapshot.compatibility_error.empty()
            ? L"文件为空或无法读取" : snapshot.compatibility_error;
        Status(context, L"差异预览失败：" + reason + L"。");
        Log(context, L"离线配装差异预览失败：" + reason + L"。");
        return;
    }
    const bool collectibles_available = CollectiblesAvailable(context);
    const std::vector<isaac_lens::CollectibleStack> no_collectibles;
    const std::wstring report = loadout::BuildLoadoutDiffReport(
        path, snapshot, collectibles_available ? *context.collectibles : no_collectibles,
        *context.player, context.item_display_name, collectibles_available);
    if (context.app != nullptr)
        MessageBoxW(context.app->window, report.c_str(), L"配装差异预览",
                    MB_OK | MB_ICONINFORMATION);
    Status(context, L"已生成差异预览：" + snapshot.metadata.name +
            L"；仅比较当前回读状态，不会自动写回游戏。");
    Log(context, L"已预览离线配装差异：" + path.filename().wstring() + L"。");
}

void LoadoutController::RequestApplyItems(const LoadoutViewContext& context) {
    std::filesystem::path path;
    if (!SelectedPath(path, L"应用", context)) return;
    if (!context.inventory_active || context.player == nullptr) {
        Status(context, L"应用未开始：当前没有可用的局内玩家状态。");
        return;
    }
    if (!CollectiblesAvailable(context)) {
        Status(context, L"道具应用未开始：当前玩家道具尚未回读；其他已读取的数值仍可单独应用。");
        return;
    }
    const LoadoutSnapshotData snapshot = ReadSnapshot(path, context);
    if (!snapshot.loaded || !snapshot.compatible) {
        Status(context, L"应用失败：快照格式或版本不兼容。");
        Log(context, L"配装道具应用失败：无法读取 " + path.filename().wstring() + L"。");
        return;
    }
    if (!ValidateTarget(snapshot, L"道具应用", context)) return;
    const LoadoutCollectibleApplyPlan plan = loadout::BuildCollectibleApplyPlan(
        snapshot, *context.collectibles, context.selected_player_index,
        context.item_display_name, context.validate_collectible,
        context.collectible_flags, context.protection_reason,
        context.metadata_exists);
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, L"确认应用配装道具差异")) {
        Log(context, L"已取消配装道具应用。");
        return;
    }
    if (!ValidateLiveTarget(context)) return;
    if (!CollectiblesAvailable(context)) {
        Status(context, L"道具应用未开始：预览期间道具回读已失效，请等待同步后重试。");
        return;
    }
    const LoadoutCollectibleApplyPlan latest_plan = loadout::BuildCollectibleApplyPlan(
        snapshot, *context.collectibles, context.selected_player_index,
        context.item_display_name, context.validate_collectible,
        context.collectible_flags, context.protection_reason,
        context.metadata_exists);
    if (!latest_plan.ready || latest_plan.commands != plan.commands ||
        latest_plan.item_ids != plan.item_ids ||
        latest_plan.command_flags != plan.command_flags) {
        Status(context, L"道具应用未开始：预览期间道具或操作条件已变化，请重新预览后再应用。");
        Log(context, L"配装道具应用已停止：当前差异与已确认的预览不一致，未发送修改命令。");
        return;
    }
    if (plan.commands.empty() || plan.item_ids.empty() || plan.command_flags.empty()) {
        Log(context, L"配装道具应用未开始：没有可执行的差异步骤。");
        return;
    }
    const auto first_command = plan.commands.front();
    const int first_item_id = plan.item_ids.front();
    const std::uint32_t first_flags = plan.command_flags.front();
    if (!context.begin_batch || !context.begin_batch(
            first_command, plan.commands, context.selected_player_index,
            plan.item_ids, plan.command_flags, true,
            L"配装应用未开始：已有修改事务正在等待回读。")) {
        Log(context, L"配装应用未开始：已有修改事务正在等待回读。");
        return;
    }
    if (context.post_mutation_refresh) context.post_mutation_refresh();
    std::wstring error;
    if (!context.send_collectible || !context.send_collectible(
            first_command, first_item_id, first_flags, error)) {
        if (context.cancel_batch)
            context.cancel_batch(L"配装道具应用未能发送第一项：" + error + L"。");
        return;
    }
    Status(context, L"配装道具应用已开始：逐项回读中；失败会自动逆序恢复。");
    Log(context, L"配装道具应用已开始，共 " +
        std::to_wstring(plan.item_ids.size()) + L" 步。");
}

void LoadoutController::RequestApplyResources(const LoadoutViewContext& context) {
    std::filesystem::path path;
    if (!SelectedPath(path, L"资源应用", context)) return;
    if (!context.inventory_active || context.player == nullptr) {
        Status(context, L"资源应用未开始：当前没有可用的局内玩家状态。");
        return;
    }
    const LoadoutSnapshotData snapshot = ReadSnapshot(path, context);
    if (!snapshot.loaded || !snapshot.compatible) {
        Status(context, L"资源应用失败：快照格式或版本不兼容。");
        return;
    }
    if (!ValidateTarget(snapshot, L"资源应用", context)) return;
    const auto make_plan = [&] {
        return loadout::BuildResourceApplyPlan(snapshot, context.selected_player_index,
            CurrentCapabilities(context), context.read_resource);
    };
    const LoadoutActionPlan plan = make_plan();
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, plan.title)) {
        Log(context, L"已取消配装资源应用。");
        return;
    }
    LoadoutActionPlan verified;
    if (!RevalidateConfirmedAction(context, plan, make_plan, verified)) return;
    if (context.start_value_transaction)
        context.start_value_transaction(verified.command, verified.steps,
            L"快照资源应用已开始：逐项回读中；失败会自动恢复。",
            L"配装资源应用已开始。");
}

void LoadoutController::RequestApplyHealth(const LoadoutViewContext& context) {
    LoadoutSnapshotData snapshot;
    if (!ReadSelected(snapshot, L"心状态应用", context)) return;
    const auto make_plan = [&] {
        return loadout::BuildHealthApplyPlan(snapshot, CurrentCapabilities(context),
            context.read_mutation, context.selected_player_index);
    };
    const LoadoutActionPlan plan = make_plan();
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, plan.title)) {
        Log(context, L"已取消配装心状态应用。");
        return;
    }
    LoadoutActionPlan verified;
    if (!RevalidateConfirmedAction(context, plan, make_plan, verified)) return;
    if (context.start_value_transaction)
        context.start_value_transaction(verified.command, verified.steps,
            L"快照心状态应用已开始：逐项回读中；失败会自动恢复。",
            L"配装心状态应用已开始。");
}

void LoadoutController::RequestApplyCharge(const LoadoutViewContext& context) {
    LoadoutSnapshotData snapshot;
    if (!ReadSelected(snapshot, L"主动充能应用", context) || context.player == nullptr) return;
    const auto make_plan = [&] {
        return loadout::BuildActiveChargeApplyPlan(snapshot, *context.player,
            CurrentCapabilities(context), context.read_mutation);
    };
    const LoadoutActionPlan plan = make_plan();
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, plan.title)) return;
    LoadoutActionPlan verified;
    if (!RevalidateConfirmedAction(context, plan, make_plan, verified)) return;
    if (context.start_value_transaction)
        context.start_value_transaction(verified.command, verified.steps,
            L"快照主动充能应用已开始：逐槽回读中。",
            L"配装主动充能应用已开始。");
}

void LoadoutController::RequestApplyTrinkets(const LoadoutViewContext& context) {
    LoadoutSnapshotData snapshot;
    if (!ReadSelected(snapshot, L"饰品快照应用", context)) return;
    const auto make_plan = [&] {
        return loadout::BuildTrinketApplyPlan(snapshot, CurrentCapabilities(context),
            context.read_mutation, context.trinket_label);
    };
    const LoadoutActionPlan plan = make_plan();
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, plan.title)) return;
    LoadoutActionPlan verified;
    if (!RevalidateConfirmedAction(context, plan, make_plan, verified)) return;
    if (context.start_value_transaction)
        context.start_value_transaction(verified.command, verified.steps,
            L"快照饰品应用已开始：双槽回读中。",
            L"配装饰品应用已开始。");
}

void LoadoutController::RequestApplyPocket(bool card,
                                           const LoadoutViewContext& context) {
    LoadoutSnapshotData snapshot;
    const wchar_t* action = card ? L"卡牌快照应用" : L"胶囊快照应用";
    if (!ReadSelected(snapshot, action, context) || context.player == nullptr) return;
    const auto make_plan = [&] {
        return loadout::BuildPocketApplyPlan(snapshot, *context.player, card,
            CurrentCapabilities(context), context.read_mutation);
    };
    const LoadoutActionPlan plan = make_plan();
    if (!plan.ready) {
        if (!plan.status.empty()) Status(context, plan.status);
        if (!plan.log.empty()) Log(context, plan.log);
        return;
    }
    if (!Confirm(context, plan.preview, plan.title)) return;
    LoadoutActionPlan verified;
    if (!RevalidateConfirmedAction(context, plan, make_plan, verified)) return;
    if (context.start_value_transaction)
        context.start_value_transaction(verified.command, verified.steps,
            std::wstring(L"快照") + (card ? L"卡牌" : L"胶囊") +
                L"应用已开始：逐槽回读中。",
            std::wstring(L"配装") + (card ? L"卡牌" : L"胶囊") + L"应用已开始。");
}

void LoadoutController::RequestApplyValues(const LoadoutViewContext& context) {
    LoadoutSnapshotData snapshot;
    if (!ReadSelected(snapshot, L"快照数值与槽位应用", context) || context.player == nullptr)
        return;
    loadout::RestoreScope scope;
    const loadout::RestoreScope allowed{true, true, true, true, true};
    if (!SelectScope(context, snapshot, scope, L"选择快照数值与装备范围", allowed)) return;
    scope = loadout::IntersectRestoreScope(scope, allowed);
    if (!scope.Any() || !ValidateLiveTarget(context)) return;
    const auto make_plan = [&] {
        return loadout::BuildLoadoutValuePlan(
            snapshot, *context.player,
            context.current_mutation_capabilities ? context.current_mutation_capabilities()
                                                   : context.mutation_capabilities,
            context.read_resource, context.read_mutation, false,
            true, scope);
    };
    const LoadoutValuePlanBuildResult plan = make_plan();
    if (plan.groups.empty()) {
        Status(context, L"快照应用未开始：所选范围没有可应用的差异（未记录字段将保留当前值）。");
        return;
    }
    if (!ValidateLiveTarget(context, PlanRequiresAdvanced(plan), PlanCapabilities(plan))) return;
    const std::wstring preview = loadout::BuildLoadoutValuePlanPreview(snapshot, plan);
    if (!Confirm(context, preview, L"应用快照 · 变化预览") ||
        !ValidateLiveTarget(context, PlanRequiresAdvanced(plan), PlanCapabilities(plan))) return;
    const LoadoutValuePlanBuildResult latest = make_plan();
    if (loadout::BuildLoadoutValuePlanPreview(snapshot, latest) != preview) {
        Status(context, L"预览期间游戏数值或能力已变化：当前状态已保留，请重新预览。");
        Log(context, L"快照应用未发送：预览已过期，请重新选择范围并预览。");
        return;
    }
    if (!ValidateLiveTarget(context, PlanRequiresAdvanced(latest), PlanCapabilities(latest))) return;
    if (!context.begin_value_plan || !context.begin_value_plan(
            latest.groups, snapshot.metadata.name)) {
        Log(context, L"快照总应用未开始：已有修改事务正在等待回读。");
        return;
    }
    if (context.start_value_plan_group) context.start_value_plan_group();
}

bool LoadoutController::ReadSelected(LoadoutSnapshotData& snapshot,
                                     const wchar_t* action,
                                     const LoadoutViewContext& context) const {
    std::filesystem::path path;
    if (!SelectedPath(path, action, context)) return false;
    snapshot = ReadSnapshot(path, context);
    if (!snapshot.loaded || !snapshot.compatible) {
        Status(context, std::wstring(action) + L"失败：快照格式或版本不兼容。");
        if (!snapshot.compatibility_error.empty())
            Log(context, std::wstring(L"配装") + action + L"已拦截：" +
                snapshot.compatibility_error + L"。");
        return false;
    }
    if (!ValidateTarget(snapshot, action, context)) return false;
    if (!context.inventory_active || context.player == nullptr) {
        Status(context, std::wstring(action) +
            L"未开始：当前没有可用的局内玩家状态。");
        return false;
    }
    return true;
}

void LoadoutController::RequestSave(const LoadoutViewContext& context) {
    if (!context.inventory_active || context.player == nullptr) {
        Status(context, L"保存未开始：当前没有可用的局内玩家状态。\r\n"
            L"请先连接代理并进入一局。");
        Log(context, L"配装快照保存未开始：当前局内状态不可用。");
        return;
    }
    const auto& player = *context.player;
    std::wstring filename = NewSnapshotFileName(context.selected_player_index);
    const std::filesystem::path directory = LoadoutDirectory();
    std::filesystem::path path = directory / filename;
    const std::wstring input_name = text::TrimDetailText(ControlText(context.app->loadout_name));
    const std::wstring input_note = text::TrimDetailText(ControlText(context.app->loadout_note));
    const std::wstring input_role = text::TrimDetailText(ControlText(context.app->loadout_role));
    const std::wstring input_tags = text::TrimDetailText(ControlText(context.app->loadout_tags));
    const std::wstring snapshot_name = input_name.empty()
        ? L"玩家 " + std::to_wstring(context.selected_player_index + 1) + L" · " +
            (context.stage > 0 ? L"第" + std::to_wstring(context.stage) + L"层" : L"当前状态")
        : input_name;
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        Status(context, L"保存失败：无法创建本地 loadouts 文件夹。");
        Log(context, L"配装快照保存失败：" + text::Utf8ToWide(error.message()));
        return;
    }
    const std::wstring detected_role = (player.flags & isaac_lens::player_state_type) != 0
        ? (context.player_type_label ? context.player_type_label(player.player_type)
                                     : std::to_wstring(player.player_type))
        : L"未识别角色";
    const std::wstring role = input_role.empty() || input_role == L"未指定角色"
        ? detected_role : input_role;
    LoadoutSaveData save_data;
    save_data.snapshot_name = snapshot_name;
    save_data.note = input_note;
    save_data.role = role;
    save_data.tags = input_tags;
    save_data.created_local = filename;
    save_data.player_index = static_cast<std::int32_t>(context.selected_player_index);
    save_data.player_type = player.player_type;
    save_data.stage = context.stage;
    save_data.room_index = context.room_index;
    save_data.collectibles_recorded = CollectiblesAvailable(context);
    if (save_data.collectibles_recorded)
        save_data.collectibles = *context.collectibles;
    save_data.player = player;
    save_data.resources_recorded = (player.flags & isaac_lens::player_state_resources) != 0;
    save_data.health_recorded = (player.flags & isaac_lens::player_state_health) != 0;
    save_data.health_layout_recorded = save_data.health_recorded &&
        (player.flags & isaac_lens::player_state_health_layout) != 0;
    save_data.properties_recorded = (player.flags & isaac_lens::player_state_properties) != 0;
    save_data.slots_recorded = (player.flags & isaac_lens::player_state_slots) != 0;
    loadout::RestoreScope scope;
    const LoadoutSnapshotData available_snapshot = loadout::SnapshotFromSaveData(save_data);
    if (!SelectScope(context, available_snapshot, scope, L"选择保存快照范围")) {
        Log(context, L"已取消保存配装快照。");
        return;
    }
    scope = loadout::IntersectRestoreScope(scope,
        loadout::RecordedRestoreScope(available_snapshot));
    if (!scope.Any()) return;
    save_data.collectibles_recorded = save_data.collectibles_recorded && scope.collectibles;
    save_data.resources_recorded = save_data.resources_recorded && scope.resources;
    save_data.health_recorded = save_data.health_recorded && scope.health;
    save_data.health_layout_recorded = save_data.health_layout_recorded && scope.health;
    save_data.properties_recorded = save_data.properties_recorded && scope.properties;
    save_data.slots_recorded = save_data.slots_recorded && scope.equipment;
    std::wstring write_error;
    bool saved = false;
    for (int attempt = 0; attempt < 32; ++attempt) {
        save_data.created_local = filename;
        if (loadout::WriteLoadoutSnapshot(path, save_data, write_error)) {
            saved = true;
            break;
        }
        std::error_code collision_error;
        if (!std::filesystem::exists(path, collision_error) || collision_error) break;
        // A second process (or an old file after clock rollback) won this name.
        // Retain it and retry with a new identity, never a replacement flag.
        filename = NewSnapshotFileName(context.selected_player_index);
        path = directory / filename;
    }
    if (!saved) {
        Status(context, L"保存失败：" + write_error);
        Log(context, L"配装快照保存失败：" + write_error);
        return;
    }
    RefreshList(context);
    Status(context, L"已保存快照：" + snapshot_name + L"\r\n文件 " +
        filename + L"；范围：" + loadout::RestoreScopeText(scope) +
        L"。\r\n不包含房间/楼层/生成物、游戏路径或机器信息。");
    Log(context, L"已保存离线配装快照：" + filename + L"。");
}

void LoadoutController::RequestDelete(const LoadoutViewContext& context) {
    std::filesystem::path path;
    if (!SelectedPath(path, L"删除", context)) return;
    const LoadoutMetadata metadata = ReadMetadata(path);
    const std::wstring prompt = L"确定删除本地快照“" + metadata.name + L"”？\r\n\r\n"
        L"只会删除控制器目录中的 JSON，不会修改游戏状态。";
    if (!Confirm(context, prompt, L"确认删除快照")) return;
    std::string delete_error;
    if (!loadout::DeleteLoadoutSnapshot(path, delete_error)) {
        Status(context, L"删除失败：" + text::Utf8ToWide(delete_error));
        Log(context, L"删除离线配装快照失败：" + path.filename().wstring());
        return;
    }
    Log(context, L"已删除离线配装快照：" + path.filename().wstring() + L"。");
    RefreshList(context);
}

} // namespace isaac_lens::controller
