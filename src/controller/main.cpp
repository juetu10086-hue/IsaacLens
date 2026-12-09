#include <Windows.h>
#include "controller_command_registry.h"
#include "../agent/agent_handshake.h"
#include "../shared/game_build_probe.h"
#include "equipment_command_rules.h"
#include "resource_command_rules.h"
#include "health_layout_rules.h"
#include <Windowsx.h>
#include <shellapi.h>
#include <CommCtrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <Richedit.h>
#include <TlHelp32.h>
#include <Uxtheme.h>

#include "resource.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cwctype>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <initializer_list>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "hotkey_manager.h"
#include "hotkey_settings_dialog.h"
#include "library_fit_dialog.h"
#include "connection_diagnostics.h"
#include "restore_scope_dialog.h"
#include "modifier_drafts.h"
#include "user_operation_queue.h"
#include "user_operation_policy.h"
#include "modifier_feedback_lifecycle.h"
#include "item_operations.h"
#include "item_library_controls.h"
#include "inventory_presenter.h"
#include "offline_data_coordinator.h"
#include "offline_data_loader.h"
#include "library_collection.h"
#include "library_visit_retry.h"
#include "catalog_interaction_rules.h"
#include "item_detail_navigation.h"
#include "history_manager.h"
#include "recommendation_manager.h"
#include "room_operations.h"
#include "teleport_panel.h"
#include "teleport_rules.h"
#include "trinket_library_panel.h"
#include "boss_practice_live_panel.h"
#include "room_command_handlers.h"
#include "process_injection.h"
#include "mutation_input.h"
#include "game_labels.h"
#include "pocket_operations.h"
#include "pickup_catalog_ui.h"
#include "enemy_operations.h"
#include "agent_protocol.h"
#include "agent_result_router.h"
#include "agent_state_adapter.h"
#include "agent_ui_messages.h"
#include "ui_command_router.h"
#include "ui_draw_router.h"
#include "ui_visibility.h"
#include "ui_quick_panel.h"
#include "ui_window_init.h"
#include "ui_page_controller.h"
#include "ui_window_router.h"
#include "target_refresh.h"
#include "command_messages.h"
#include "logging.h"
#include "protocol.h"
#include "trinket_inventory.h"
#include "controller_types.h"
#include "command_state.h"
#include "controller_context.h"
#include "mutation_service.h"
#include "command_types.h"
#include "mutation_rules.h"
#include "modifier_action.h"
#include "modifier_ui.h"
#include "modifier_requests.h"
#include "mutation_command_handlers.h"
#include "value_transaction.h"
#include "database.h"
#include "agent_messages.h"
#include "agent_service.h"
#include "batch_commands.h"
#include "detail_formatter.h"
#include "detail_renderer.h"
#include "game_state.h"
#include "loadout_manager.h"
#include "loadout_ui_coordinator.h"
#include "test_checkpoint.h"
#include "search.h"
#include "text_utils.h"
#include "ui_helpers.h"
#include "ui_creation.h"
#include "ui_layout.h"
#include "ui_quick_layout.h"
#include "ui_control_routing.h"
#include "ui_background.h"
#include "process_exit_watcher.h"
#include "ui_alpha_blit.h"
#include "ui_assets.h"
#include "ui_group_box.h"
#include "ui_page_metadata.h"
#include "ui_basic_drawing.h"
#include "ui_dashboard_drawing.h"
#include "ui_item_drawing.h"
#include "ui_button_drawing.h"
#include "ui_page_drawing.h"
#include "ui_status_drawing.h"
#include "ui_drawing_coordinator.h"
#include "ui_encyclopedia_lists.h"
#include "ui_enemy_detail.h"
#include "ui_types.h"
#include "ui_dark_theme.h"
#include "ui_context.h"
#include "win32_utils.h"

#pragma comment(lib, "Shell32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

using namespace isaac_lens::controller;
using isaac_lens::controller::text::CleanDescriptionMarkup;
using isaac_lens::controller::text::HumanizeWikiMarkup;
using isaac_lens::controller::text::Lowercase;
using isaac_lens::controller::text::MatchingBrace;
using isaac_lens::controller::text::ReplaceAll;
using isaac_lens::controller::text::TrimDetailText;
using isaac_lens::controller::text::TrimListToken;
using isaac_lens::controller::text::UnescapeWikiField;
using isaac_lens::controller::text::Utf8ToWide;
using isaac_lens::controller::win32::FormatWindowsError;
using isaac_lens::controller::win32::IsTargetProcessAlive;
using isaac_lens::controller::win32::CaseInsensitiveEquals;
using isaac_lens::controller::win32::UniqueHandle;
using isaac_lens::controller::ui::MoveWindowIfChanged;
using isaac_lens::controller::ui::SetControlEnabled;
using isaac_lens::controller::ui::SetText;
using isaac_lens::controller::ui::ShowControl;
using isaac_lens::controller::AgentStatusMessage;
using isaac_lens::controller::BatchCommandState;
using isaac_lens::controller::CommandHistoryEntry;
using isaac_lens::controller::CommandResultDisposition;
using isaac_lens::controller::EnemyEntry;
using isaac_lens::controller::GameStateStore;
using isaac_lens::controller::GameStateMessage;
using isaac_lens::controller::InventorySnapshot;
using isaac_lens::controller::ItemMetadata;
using isaac_lens::controller::PocketEntry;
using isaac_lens::controller::PocketKind;
using isaac_lens::controller::ItemLibraryViewContext;
using isaac_lens::controller::ControlId;
using isaac_lens::controller::PageId;
using isaac_lens::controller::DetailTab;
using isaac_lens::controller::EnemyDetailTab;
using isaac_lens::controller::ModifierRow;
using isaac_lens::controller::kModifierRowCount;
using isaac_lens::controller::AppState;
using isaac_lens::controller::ModifierRowUi;
using isaac_lens::controller::LoadoutValuePlanGroup;
using isaac_lens::controller::LoadoutValuePlanState;
using isaac_lens::controller::MutationPurpose;
using isaac_lens::controller::PendingMutationState;
using isaac_lens::controller::ValueMutationStep;
using isaac_lens::controller::ValueTransactionMode;
using isaac_lens::controller::ValueTransactionState;
namespace game_events = isaac_lens::controller::game_events;
constexpr std::size_t kPinnedDirectPropertyCount =
    isaac_lens::controller::ControllerContext::kPinnedDirectPropertyCount;

constexpr wchar_t kWindowClass[] = L"IsaacLens.Controller.Window";
constexpr wchar_t kSearchGridClass[] = L"IsaacLens.Controller.SearchGrid";
constexpr wchar_t kWindowTitle[] = L"Isaac Lens - 离线修改器";
constexpr wchar_t kTargetProcess[] = L"isaac-ng.exe";
using isaac_lens::controller::window_messages::kMessageLog;
using isaac_lens::controller::window_messages::kMessageAgentStatus;
using isaac_lens::controller::window_messages::kMessageGameState;
using isaac_lens::controller::window_messages::kMessageInventory;
using isaac_lens::controller::window_messages::kMessageSearchGridRefresh;
using isaac_lens::controller::window_messages::kMessageFocusSearch;
using isaac_lens::controller::window_messages::kMessageUiRefresh;
using isaac_lens::controller::window_messages::kMessageCommandResult;
using isaac_lens::controller::window_messages::kMessageOfflineStart;
using isaac_lens::controller::window_messages::kMessageOfflineDone;
using isaac_lens::controller::window_messages::kMessageItemLink;
using isaac_lens::controller::window_messages::kMessageUserOperations;
using isaac_lens::controller::window_messages::kMessageTargetProcessExited;
constexpr UINT_PTR kTimerFocusSearch = 1;
constexpr UINT_PTR kTimerIconWarmup = 2;
constexpr UINT_PTR kTimerProcessWatch = 3;
constexpr UINT_PTR kTimerMutationWatch = 4;
constexpr UINT_PTR kTimerFloatingStrip = 5;
constexpr UINT_PTR kTimerUserOperations = 6;
constexpr UINT_PTR kTimerPickupSearch = 7;
constexpr UINT_PTR kTimerCloseAfterUnload = 8;
constexpr ULONGLONG kCommandMinIntervalMilliseconds = 80;
constexpr ULONGLONG kMutationTimeoutMilliseconds = 5000;
constexpr UINT kEquipmentMenuUse = 1;
constexpr UINT kEquipmentMenuFullCharge = 2;
constexpr UINT kEquipmentMenuDrop = 3;
constexpr UINT kEquipmentMenuClear = 4;

struct EquipmentActionPacket {
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player_index = 0;
    int item_id = 0;
    int value = 0;
    int slot = 0;
    int aux = 0;
    std::uint64_t snapshot_token = 0;
    std::wstring action_label;
};

// THESIS: Isaac Lens 是摊在游戏旁边的地窖手册，不是换成棕色的管理后台。
// OWN-WORLD: 深木工作台承载操作，旧纸承载档案，暗红只标记主写入；人物、道具、怪物使用原版像素素材。
// STORY: 用户先看懂当前角色与房间，再在同一视野中找资料、比较搭配并执行修改。
// FIRST VIEWPORT: 原版角色头像主导共享状态甲板，左侧是钉住的目录，右侧内容画布先给结论再给工具。
// FORM: code-led Operate；SEED=A-地窖手册（用户已确认）；功能模块使用带说明的动作板，不再把底层参数排成按钮墙。
// FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
constexpr COLORREF kColorBackground = RGB(24, 19, 18);
constexpr COLORREF kColorPanel = RGB(39, 30, 27);
constexpr COLORREF kColorField = RGB(27, 23, 22);
constexpr COLORREF kColorSurface = RGB(55, 41, 35);
constexpr COLORREF kColorSurfaceRaised = RGB(69, 50, 41);
constexpr COLORREF kColorBorder = RGB(111, 82, 62);
constexpr COLORREF kColorHairline = RGB(75, 55, 46);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);
constexpr COLORREF kColorAccent = RGB(145, 48, 39);
constexpr COLORREF kColorAccentStrong = RGB(190, 69, 50);
constexpr COLORREF kColorSuccess = RGB(88, 145, 102);
constexpr COLORREF kColorWarning = RGB(190, 132, 62);
constexpr COLORREF kColorDanger = RGB(177, 52, 46);
constexpr COLORREF kColorPaper = RGB(229, 210, 169);
constexpr COLORREF kColorPaperEdge = RGB(164, 117, 74);
constexpr COLORREF kColorPaperText = RGB(57, 39, 29);

// 用户选择“普通操作”：写入按钮本身就是确认，不再弹出第二层确认框。
// 保留非操作类信息框（诊断、差异预览和退出提示），不使用全局宏污染 Win32 API。
constexpr bool kRequireMutationConfirmations = false;
int IsaacLensMessageBox(HWND owner, LPCWSTR text, LPCWSTR title, UINT type) {
    if (!kRequireMutationConfirmations && title != nullptr &&
        title[0] == L'确' && title[1] == L'认') {
        return IDYES;
    }
    return ::MessageBoxW(owner, text, title, type);
}

using ModifierRowDefinition = isaac_lens::controller::modifier_ui::RowDefinition;

std::size_t ModifierRowIndex(ModifierRow row) {
    return modifier_ui::RowIndex(row);
}

const ModifierRowDefinition& ModifierRowInfo(ModifierRow row) {
    return modifier_ui::RowInfo(row);
}

int ModifierRowCategory(ModifierRow row) {
    return modifier_ui::RowCategory(row);
}

isaac_lens::controller::ControllerContext g_controller_context;
user_operations::Queue g_user_operations;
bool g_dispatching_user_operation = false;
bool g_pocket_feedback_requested = false;
std::uint64_t g_operation_snapshot_barrier = 0;
ULONGLONG g_operation_refresh_due = 0;
bool g_last_value_result_verified = false;
bool g_deferred_state_refresh = false;
struct OperationInputs {
    std::unordered_map<HWND, std::wstring> texts;
    int row = -1;
    std::uint64_t revision = 0;
    bool pocket_feedback = false;
    bool manual_pickup = false;
};
OperationInputs* g_operation_inputs = nullptr;
struct OperationInputScope {
    OperationInputs inputs;
    OperationInputs* previous;
    bool previous_pocket_feedback;
    explicit OperationInputScope(OperationInputs captured)
        : inputs(std::move(captured)), previous(g_operation_inputs),
          previous_pocket_feedback(g_pocket_feedback_requested) {
        g_operation_inputs = &inputs;
        g_pocket_feedback_requested = inputs.pocket_feedback;
    }
    ~OperationInputScope() {
        g_operation_inputs = previous;
        g_pocket_feedback_requested = previous_pocket_feedback;
    }
};
isaac_lens::controller::HotkeySettingsDialog g_hotkey_settings_dialog;
LibraryFitDialog g_library_fit_dialog;
offline_data::BackgroundLoader g_offline_loader;
std::unique_ptr<offline_data::BackgroundLoader::Result> g_offline_ready;
library_collection::Store g_library_collection;
item_navigation::History g_item_navigation;
bool g_item_navigation_updating = false;

struct EncyclopediaFeedback {
    std::uint64_t request = 0, session = 0;
    isaac_lens::CommandType command = isaac_lens::CommandType::none;
    std::uint32_t player = 0;
    HWND status = nullptr;
    std::wstring name;
    ULONGLONG started = 0;
};
EncyclopediaFeedback g_encyclopedia_feedback;
struct EncyclopediaStatusMemo { HWND control = nullptr; std::wstring text; ULONGLONG until = 0; };
std::array<EncyclopediaStatusMemo, 2> g_encyclopedia_status;

// Forward declarations are kept together because the controller intentionally
// groups UI helpers, command transport, and page handlers in one translation
// unit.  Several handlers are used by window procedures before their concrete
// definitions later in this file.
LRESULT CALLBACK SearchGridProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param);
void SelectSearchGridIndex(HWND window, int index, bool notify_parent);
void ApplyPageVisibility(HWND window);
void LayoutControls(HWND window);
void RequestUiRefresh(UiDirty dirty);
bool HandleUiRefreshMessage(UINT message);
void RefreshOwnedItems();
void RefreshRecommendations();
void ApplyPlayerSelector(const InventorySnapshot& snapshot);
void ApplyPlayerSelectorVisuals(const InventorySnapshot& snapshot);
void UpdateHistoryUndoControl();
bool FindLatestUndoableHistoryEntry(CommandHistoryEntry& result);
void RequestUndoLast();
void RefreshHistoryView();
void RefreshGameEvents();
void ShowGameEvent(std::uint32_t event_id, bool open_details);
void ClearGameEvents();
std::wstring ItemDisplayName(int item_id);
std::wstring EquipmentDisplayName(ModifierRow row, int value);
const ItemMetadata* FindItemMetadata(int item_id);
bool IsActivePipeSession();
bool IsWritablePipeSession();
bool IsUiWritablePipeSession();
void ResetAgentCapabilityState(bool connected = false);
bool CanExecuteHotkey(HotkeyAction action, std::wstring& reason);
void ExecuteHotkeyAction(HotkeyAction action);
void UpdateMutationControls();
std::wstring RoomTypeLabel(std::int32_t room_type);
std::wstring PreviousRoomLabel();
int CurrentResourceValue(std::int32_t player_index, std::int32_t kind);
void CancelBatchCommand(const std::wstring& reason);
void CancelValueTransaction(const std::wstring& reason);
void HandleValueTransactionResult(const isaac_lens::CommandResultPacket& packet,
                                  const CommandResultDisposition& disposition);
void StartLoadoutValuePlanGroup(std::size_t group_index, bool rollback);
void HandleLoadoutValuePlanApplyCompleted(std::size_t group_index,
                                          const std::vector<ValueMutationStep>& steps);
void HandleLoadoutValuePlanRollbackCompleted(std::size_t group_index);
void HandleLoadoutValuePlanFailure(const std::wstring& reason);
bool StartLoadoutValueTransaction(isaac_lens::CommandType command,
                                  std::vector<ValueMutationStep> steps,
                                  const std::wstring& status,
                                  const std::wstring& log_message);
batch_commands::ResultTransition HandleBatchCommandResult(const isaac_lens::CommandResultPacket& packet);
void UpdateSettingsControls();
void ApplyHotkeys();
void ShowHotkeySettings();
void ToggleLibraryFilters();
void ToggleDetailHeaderCompact();
void ShowRoomEntityInspector();
void OpenRoomEntityReference(
    const isaac_lens::controller::room_entity_inspector::Reference& reference);
void ExportRuntimeLog();
void ExportDiagnosticsReport();
void ShowConnectionDiagnostics();
void ShowLibraryTools();
void FinishModifierDrafts(bool success);
void FinishTestCheckpointRestore(bool success, const std::wstring& detail);
void UpdateModifierRows();
void ApplyReadyOfflineData();
void UpdatePracticeCatalog();
void NavigateBackItem();
void RecordLibraryVisit(const library_collection::Key& key);
void SetEncyclopediaFeedbackStatus(HWND control, const std::wstring& text, bool final = true);
std::wstring ModifierRowDisplayValue(ModifierRow row, const isaac_lens::PlayerState* player);
void ActivatePage(HWND window, PageId page);
Gdiplus::Image* ItemIcon(int item_id);
Gdiplus::Image* EnemyIcon(const EnemyEntry& entry);
Gdiplus::Image* PlayerPortrait(int player_type);
Gdiplus::Image* UiIcon(const std::wstring& name);
Gdiplus::Image* PickupImage(const std::wstring& relative_path);
Gdiplus::Image* PickupSprite(const pickups::Entry& entry);
void LoadPocketCardSprites();
void WarmPickupPreviewAssets();
void DrawPickupPreview(const DRAWITEMSTRUCT& item);
void RequestCollectibleCommand(isaac_lens::CommandType type);
void RequestCollectibleQuantityCommand(isaac_lens::CommandType type,
                                       int item_id, int quantity);
void RequestBatchCollectibleCommand(isaac_lens::CommandType type);
void RequestPocketTarget(bool card);
void RequestResourceTargets();
void RequestHealthTargets();
void RequestLifeTarget();
void RequestChargeTarget();
void RequestTrinketTarget();
void RequestSpeedTarget();
void RequestRestoreSpeed();
void RequestToggleGodMode();
void RequestSpawnCollectible();
void RequestSpawnCollectible(int item_id, int count);
void RequestSpawnBasicPickup();
void RequestSpawnBasicPickup(const pickups::SpawnRequest& request);
void RequestClearRoom();
void RequestPreviousRoom();
void RequestOpenDoors();
void RequestRerollRoom();
void RequestResetRoom();
void RequestTeleportRoom();
void RequestTeleportRoom(int target);
void RequestSpawnEnemy();
void RequestSpawnEnemy(int type, int variant, int subtype, int count);
void RequestQuickResourceChange(std::size_t index, int delta);
void RequestQuickResourceTargets();
void RequestSaveLoadout();
void RefreshLoadoutList();
void RequestLoadoutDiffPreview();
void RequestLoadoutApplyItems();
void RequestLoadoutApplyValues();
void RequestLoadoutApplyResources();
void RequestLoadoutApplyHealth();
void RequestLoadoutApplyCharge();
void RequestLoadoutApplyTrinkets();
void RequestLoadoutApplyCards();
void RequestLoadoutApplyPills();
void UpdateCheckpointControls();
void RequestCreateTestCheckpoint();
void RequestRestoreTestCheckpoint();
void ToggleAutomaticTestCheckpoint();
void MaybeCaptureAutomaticTestCheckpoint();
void HandleCheckpointValuePlanFinished(bool success);
bool RequestPresetLoadout(const std::wstring& file_name, bool values);
bool CanExecuteHotkeyPreset(HotkeyAction action, std::wstring& reason);
void ExecuteHotkeyPreset(HotkeyAction action);
void RequestModifierRowAction(ModifierRow row, int direction, bool apply_edit);
void RequestModifierPinOrAction(ModifierRow row);
void ShowEquipmentActionMenu(ModifierRow row);
bool PrepareEquipmentAction(ModifierRow row, UINT action,
                            EquipmentActionPacket& packet,
                            std::wstring& reason);
bool RequestEquipmentAction(ModifierRow row, UINT action,
                            std::uint64_t expected_session_id = 0,
                            const EquipmentActionPacket* expected = nullptr);
void SendNextValueTransactionStep();
void ShowPocketDetails(std::size_t index);

void RequestUiRefresh(UiDirty dirty) {
    g_controller_context.ui_refresh.Request(dirty);
}

void WakeDeferredVisualRefresh() {
    if (!g_controller_context.floating_strip.VisualsDeferred())
        g_controller_context.ui_runtime.images.FlushInvalidations();
    if (!g_controller_context.floating_strip.VisualsDeferred() &&
        g_controller_context.ui_refresh.HasPending())
        RequestUiRefresh(UiDirty::none);
}

void SetStateSurfaceText(const std::wstring& text) {
    g_controller_context.app.operation_feedback = text;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        g_controller_context.ui_refresh.Hold(UiDirty::state_surface);
        return;
    }
    SetText(g_controller_context.app.quick_hint, text);
}
void ShowEnemyDetails(std::size_t index);
std::wstring ControlText(HWND control);
OperationInputs CaptureOperationInputs(std::initializer_list<HWND> controls);
void SetOperationText(HWND control, const std::wstring& text);
std::uint64_t OperationInputRevision(ModifierRow row);
user_operations::Identity CurrentOperationIdentity(bool room_bound = false);
bool QueueUserOperation(user_operations::Operation operation);
void PumpUserOperations();
void SetQueuedRowFeedback(int row, const std::wstring& text);
void CancelQueuedUserOperations(const std::wstring& reason);
bool SendStateRefreshRequest(std::wstring& error);
void EnsureMutationWatchTimer();
void SyncMutationWatchTimer();
bool SendMutationCommand(isaac_lens::CommandType type, std::uint32_t player_index,
                         int item_id, int value, int slot, int aux, std::uint32_t flags,
                         MutationPurpose purpose, std::uint64_t undo_target_request_id,
                         std::wstring& error, std::uint64_t* request_id_out,
                         std::uint64_t reserved_request_id = 0);
bool SendCollectibleCommandForPlayer(isaac_lens::CommandType type, int item_id,
                                     std::uint32_t player_index, std::wstring& error,
                                     std::uint64_t* request_id_out = nullptr,
                                     MutationPurpose purpose = MutationPurpose::normal,
                                     std::uint64_t undo_target_request_id = 0,
                                     std::uint32_t flags = isaac_lens::command_flag_none);
Gdiplus::Image* ModifierRowDynamicIcon(ModifierRow row);
bool DrawModifierRowSprite(HDC context, ModifierRow row, const RECT& destination);
bool DrawPocketCardSprite(HDC context, PocketKind kind, int id, const RECT& destination);
LRESULT CALLBACK ModifierRowEditProc(HWND window, UINT message, WPARAM w_param,
                                     LPARAM l_param, UINT_PTR, DWORD_PTR reference_data);
LPCWSTR RoomEditPlaceholder(HWND window);
LRESULT CALLBACK RoomEditProc(HWND window, UINT message, WPARAM w_param,
                              LPARAM l_param, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK LibrarySplitterProc(HWND window, UINT message, WPARAM w_param,
                                     LPARAM l_param, UINT_PTR, DWORD_PTR);

int ModifierFastStepMultiplier(ModifierRow row) noexcept {
    if ((GetKeyState(VK_SHIFT) & 0x8000) == 0) return 1;
    if (row == ModifierRow::coins) return 10;
    if (row == ModifierRow::bombs || row == ModifierRow::keys ||
        row == ModifierRow::damage || row == ModifierRow::fire_rate ||
        row == ModifierRow::range || row == ModifierRow::shot_speed ||
        row == ModifierRow::move_speed || row == ModifierRow::luck ||
        row == ModifierRow::red_max || row == ModifierRow::red_hearts ||
        row == ModifierRow::soul_hearts || row == ModifierRow::black_hearts) {
        return 5;
    }
    return 1;
}

LRESULT CALLBACK ModifierRowEditProc(HWND window, UINT message, WPARAM w_param,
                                     LPARAM l_param, UINT_PTR, DWORD_PTR reference_data) {
    if (message == WM_KEYDOWN && ui::IsImeComposing(window))
        return DefSubclassProc(window, message, w_param, l_param);
    if (message == WM_MOUSEWHEEL && GetFocus() == window) {
        const auto row = static_cast<ModifierRow>(reference_data);
        if (row <= ModifierRow::luck &&
            !isaac_lens::controller::mutation_rules::ModifierRowIsGeneratedResource(row)) {
            const int wheel = GET_WHEEL_DELTA_WPARAM(w_param);
            if (wheel != 0) {
                const int step = ModifierFastStepMultiplier(row);
                RequestModifierRowAction(row, wheel > 0 ? step : -step, false);
                return 0;
            }
        }
    }
    if (message == WM_SETFOCUS) {
        wchar_t text[8]{};
        GetWindowTextW(window, text, static_cast<int>(std::size(text)));
        if (wcscmp(text, L"—") == 0 || wcscmp(text, L"--") == 0)
        {
            modifier_drafts::ControlUpdate update(g_controller_context.modifier_drafts);
            SetWindowTextW(window, L"");
        }
    }
    if (message == WM_KEYDOWN && w_param == VK_RETURN) {
        RequestModifierRowAction(static_cast<ModifierRow>(reference_data), 0, true);
        return 0;
    }
    if (message == WM_KEYDOWN && w_param == VK_ESCAPE &&
        !g_controller_context.modifier_drafts.batch_active) {
        const auto row = static_cast<ModifierRow>(reference_data);
        g_controller_context.modifier_drafts.Clear(row);
        const auto* player = g_controller_context.game_state.active &&
            g_controller_context.selected_player_index < g_controller_context.game_state.player_count
            ? &g_controller_context.game_state.player_states[g_controller_context.selected_player_index] : nullptr;
        modifier_drafts::ControlUpdate update(g_controller_context.modifier_drafts);
        SetText(window, ModifierRowDisplayValue(row, player));
        RequestUiRefresh(UiDirty::mutation_controls);
        return 0;
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

LPCWSTR RoomEditPlaceholder(HWND window) {
    switch (GetDlgCtrlID(window)) {
    case id_room_target_edit: return L"目标房间号";
    case id_room_enemy_edit: return L"敌人 类型,变体,子型,数量";
    case id_room_pickup_edit: return L"掉落：大炸弹/金炸弹/巨型电池，或 变体,子型,数量";
    default: return L"";
    }
}

LRESULT CALLBACK RoomEditProc(HWND window, UINT message, WPARAM w_param,
                              LPARAM l_param, UINT_PTR, DWORD_PTR) {
    const LPCWSTR placeholder = RoomEditPlaceholder(window);
    if (message == WM_SETFOCUS && placeholder[0] != L'\0') {
        if (ControlText(window) == placeholder) {
            SetWindowTextW(window, L"");
            SendMessageW(window, EM_SETSEL, 0, -1);
        }
    } else if (message == WM_KILLFOCUS && placeholder[0] != L'\0' &&
               ControlText(window).empty()) {
        SetWindowTextW(window, placeholder);
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

LRESULT CALLBACK LibrarySplitterProc(HWND window, UINT message, WPARAM w_param,
                                     LPARAM l_param, UINT_PTR, DWORD_PTR) {
    HWND parent = GetParent(window);
    if (message == WM_SETCURSOR) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
        return TRUE;
    }
    if (message == WM_LBUTTONDOWN) {
        SetCapture(window);
        SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
        return 0;
    }
    if (message == WM_LBUTTONUP) {
        if (GetCapture() == window) ReleaseCapture();
        return 0;
    }
    if (message == WM_LBUTTONDBLCLK) {
        g_controller_context.app.library_split_percent = 41;
        if (parent != nullptr) LayoutControls(parent);
        return 0;
    }
    if (message == WM_MOUSEMOVE && GetCapture() == window && parent != nullptr &&
        (w_param & MK_LBUTTON) != 0) {
        RECT search_rect{};
        RECT info_rect{};
        HWND search_group = GetDlgItem(parent, id_search_group);
        HWND info_group = GetDlgItem(parent, id_info_group);
        if (search_group == nullptr || info_group == nullptr ||
            !GetWindowRect(search_group, &search_rect) ||
            !GetWindowRect(info_group, &info_rect)) return 0;
        MapWindowPoints(HWND_DESKTOP, parent,
                        reinterpret_cast<POINT*>(&search_rect), 2);
        MapWindowPoints(HWND_DESKTOP, parent,
                        reinterpret_cast<POINT*>(&info_rect), 2);
        POINT cursor{};
        GetCursorPos(&cursor);
        ScreenToClient(parent, &cursor);
        const int total_width = info_rect.right - search_rect.left;
        if (total_width <= 0) return 0;
        const int next = std::clamp(
            static_cast<int>((cursor.x - search_rect.left) * 100 / total_width),
            30, 58);
        if (next != g_controller_context.app.library_split_percent) {
            g_controller_context.app.library_split_percent = next;
            LayoutControls(parent);
        }
        return 0;
    }
    return DefSubclassProc(window, message, w_param, l_param);
}

void PostLog(const std::wstring& message) {
    g_controller_context.logger.Post(message);
}

void PostResultLog(const std::wstring& message, LogSeverity severity) {
    g_controller_context.logger.Post(message, severity);
}

int CurrentCollectibleCount(std::int32_t item_id) {
    if (!g_controller_context.game_state.collectibles_available) return -1;
    return items::CurrentCollectibleCount(g_controller_context.game_state.active, g_controller_context.game_state.collectibles, item_id);
}

bool HasItemTag(int item_id, const wchar_t* expected_tag) {
    const ItemMetadata* metadata = FindItemMetadata(item_id);
    if (metadata == nullptr || expected_tag == nullptr || *expected_tag == L'\0') return false;
    if (!metadata->tag_tokens.empty()) {
        return metadata->tag_tokens.contains(expected_tag);
    }
    const std::wstring_view expected(expected_tag);
    const std::wstring_view tags(metadata->tags);
    std::size_t pos = 0;
    while (pos < tags.size()) {
        while (pos < tags.size() && (tags[pos] == L' ' || tags[pos] == L'\t' ||
               tags[pos] == L'\r' || tags[pos] == L'\n')) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < tags.size() && tags[pos] != L' ' && tags[pos] != L'\t' &&
               tags[pos] != L'\r' && tags[pos] != L'\n') {
            ++pos;
        }
        if (pos > start && (pos - start) == expected.size() &&
            Lowercase(std::wstring(tags.substr(start, pos - start))) == expected) {
            return true;
        }
    }
    return false;
}

std::int32_t CurrentSelectedPlayerType() {
    if (!g_controller_context.game_state.active || g_controller_context.selected_player_index >= g_controller_context.game_state.player_count ||
        g_controller_context.selected_player_index >= isaac_lens::kMaxPlayers) {
        return -1;
    }
    const auto& state = g_controller_context.game_state.player_states[g_controller_context.selected_player_index];
    return (state.flags & isaac_lens::player_state_type) != 0 ? state.player_type : -1;
}

isaac_lens::CollectibleProtection CollectibleProtectionForMutation(
    isaac_lens::CommandType type, int item_id) {
    if (HasItemTag(item_id, L"quest")) {
        return isaac_lens::CollectibleProtection::quest_progression;
    }
    return isaac_lens::ClassifyCollectibleProtection(
        item_id,
        CurrentSelectedPlayerType(),
        type == isaac_lens::CommandType::remove_collectible);
}

std::wstring CollectibleProtectionReason(isaac_lens::CollectibleProtection protection,
                                         bool metadata_missing) {
    return items::CollectibleProtectionReason(protection, metadata_missing);
}

bool ValidateCollectibleMutation(isaac_lens::CommandType type, int item_id, std::wstring& error) {
    if (type != isaac_lens::CommandType::add_collectible &&
        type != isaac_lens::CommandType::remove_collectible) {
        error = L"不是受支持的收藏品修改命令";
        return false;
    }
    const int max_supported_id = std::clamp(
        isaac_lens::game_build::MaxCollectibleIdForFamily(
            g_controller_context.item_library.ActiveGameFamily()),
        1, isaac_lens::kMaxSupportedCollectibleId);
    if (item_id <= 0 || item_id > max_supported_id) {
        error = L"当前游戏版本（" +
            std::wstring(isaac_lens::game_build::FamilyLabel(
                g_controller_context.item_library.ActiveGameFamily())) +
            L"）支持的收藏品 ID 范围是 1-" + std::to_wstring(max_supported_id);
        return false;
    }
    return true;
}

std::wstring TrinketDisplayLabel(std::int32_t value) {
    return isaac_lens::controller::mutation_rules::TrinketDisplayLabel(value);
}

std::uint32_t CollectibleCommandFlags(isaac_lens::CommandType type, int item_id) {
    const bool metadata_missing = FindItemMetadata(item_id) == nullptr;
    const auto protection = CollectibleProtectionForMutation(type, item_id);
    return metadata_missing || protection != isaac_lens::CollectibleProtection::none
        ? isaac_lens::command_flag_allow_protected_collectible
        : isaac_lens::command_flag_none;
}

std::wstring FormatModifierNumber(double value, int decimals = 2) {
    return isaac_lens::controller::mutation_rules::FormatModifierNumber(value, decimals);
}

double TearRangeDisplayValue(float internal) {
    return isaac_lens::controller::mutation_rules::TearRangeDisplayValue(internal);
}

std::wstring FormatHalfHearts(int half_hearts) {
    return isaac_lens::controller::mutation_rules::FormatHalfHearts(half_hearts);
}

std::uint32_t BuildBlackHeartMask(int total_soul_half_units, int target_black_half_units) {
    return isaac_lens::controller::mutation_rules::BuildBlackHeartMask(
        total_soul_half_units, target_black_half_units);
}

std::uint32_t BuildBoneHeartMask(int total_soul_half_units, int bones) {
    return isaac_lens::controller::mutation_rules::BuildBoneHeartMask(
        total_soul_half_units, bones);
}

bool ModifierRowUsesBasicPickup(ModifierRow row, int& variant, int& subtype) {
    return isaac_lens::controller::mutation_rules::ModifierRowUsesBasicPickup(
        row, variant, subtype);
}

bool ModifierRowUsesBasicPickup(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::ModifierRowUsesBasicPickup(row);
}

bool ModifierRowUsesBrokenHearts(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::ModifierRowUsesBrokenHearts(row);
}

bool ModifierRowIsGeneratedResource(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::ModifierRowIsGeneratedResource(row);
}

bool ModifierRowSupportsPin(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::ModifierRowSupportsPin(row);
}

int PropertyMutationKindForRow(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::PropertyMutationKindForRow(row);
}

int PropertyPinIndexForMutationKind(std::int32_t kind) {
    return isaac_lens::controller::mutation_rules::PropertyPinIndexForMutationKind(kind);
}

int PropertyPinIndexForRow(ModifierRow row) {
    return isaac_lens::controller::mutation_rules::PropertyPinIndexForRow(row);
}

bool ModifierRowIsPinned(ModifierRow row, std::uint32_t player_index) {
    if (!ModifierRowSupportsPin(row) || player_index >= isaac_lens::kMaxPlayers) return false;
    if (row == ModifierRow::move_speed) return g_controller_context.speed_pins[player_index];
    const int property_index = PropertyPinIndexForRow(row);
    return property_index >= 0 &&
        static_cast<std::size_t>(property_index) < kPinnedDirectPropertyCount &&
        g_controller_context.property_pins[player_index][static_cast<std::size_t>(property_index)];
}

bool ModifierRowPinForControl(UINT control_id, ModifierRow& row) {
    return modifier_ui::PinRowForControl(control_id, row);
}

mutation_rules::ModifierWriteContext CurrentModifierWriteContext(
    bool writable, std::uint64_t capabilities,
    bool include_transaction_busy = true) {
    mutation_rules::ModifierWriteContext context;
    context.writable = writable;
    context.transaction_busy = include_transaction_busy &&
        g_controller_context.mutation.Activity().Busy();
    context.advanced_mode = g_controller_context.advanced_mode;
    // When the presentation gate intentionally ignores a short readback
    // wait, keep the explanatory status text stable as well.  Strict command
    // paths pass writable=false during that wait and still report the normal
    // connection gate reason.
    context.active_pipe_session = IsActivePipeSession() ||
        (writable && g_controller_context.agent.HasPipe());
    context.inventory_active = g_controller_context.game_state.active;
    context.capabilities_known = g_controller_context.resolver_report_received.load();
    context.dispatcher_ready = g_controller_context.dispatcher_ready.load();
    context.capabilities = capabilities;
    context.selected_player_index = g_controller_context.selected_player_index;
    context.player_count = g_controller_context.game_state.player_count;
    if (g_controller_context.selected_player_index < g_controller_context.game_state.player_count &&
        g_controller_context.selected_player_index < isaac_lens::kMaxPlayers) {
        context.selected_player = &g_controller_context.game_state.player_states[g_controller_context.selected_player_index];
    }
    return context;
}

bool ModifierRowSupportsWrite(ModifierRow row, bool writable, std::uint64_t capabilities) {
    return mutation_rules::SupportsWrite(
        row, CurrentModifierWriteContext(writable, capabilities));
}

std::wstring ModifierRowLockReason(ModifierRow row, bool writable, std::uint64_t capabilities) {
    return mutation_rules::LockReason(
        row, CurrentModifierWriteContext(writable, capabilities));
}

std::wstring ModifierRowDisplayValue(ModifierRow row, const isaac_lens::PlayerState* player) {
    mutation_rules::ModifierDisplayContext context;
    context.god_mode_active = g_controller_context.god_mode_active.load();
    context.god_mode_player = g_controller_context.god_mode_player.load();
    context.selected_player_index = g_controller_context.selected_player_index;
    context.item_display_name = [](int item_id) { return ItemDisplayName(item_id); };
    context.equipment_display_name = EquipmentDisplayName;
    return mutation_rules::DisplayValue(row, player, context);
}

void SetModifierRowFeedback(ModifierRow row, const std::wstring& text,
                            std::uint64_t request_id = 0,
                            ULONGLONG visible_milliseconds = 7000) {
    const std::size_t index = ModifierRowIndex(row);
    if (index >= kModifierRowCount) return;
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        g_controller_context.modifier_row_feedback[index] = text;
        g_controller_context.modifier_row_feedback_until[index] =
            text.empty() ? 0 : GetTickCount64() + visible_milliseconds;
        g_controller_context.modifier_feedback_row =
            text.empty() ? -1 : static_cast<int>(index);
        g_controller_context.modifier_feedback_request_id = request_id;
    }
    RequestUiRefresh(UiDirty::mutation_controls);
    if (!text.empty()) EnsureMutationWatchTimer();
}

std::wstring ModifierRowFeedback(ModifierRow row) {
    const std::size_t index = ModifierRowIndex(row);
    if (index >= kModifierRowCount) return L"";
    std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
    if (modifier_feedback::CanExpire(index, GetTickCount64(),
            g_controller_context.modifier_row_feedback_until[index],
            g_controller_context.modifier_feedback_row,
            g_controller_context.modifier_feedback_request_id,
            g_controller_context.modifier_feedback_transaction_active)) {
        g_controller_context.modifier_row_feedback[index].clear();
        g_controller_context.modifier_row_feedback_until[index] = 0;
        if (g_controller_context.modifier_feedback_row == static_cast<int>(index))
            g_controller_context.modifier_feedback_row = -1;
    }
    return g_controller_context.modifier_row_feedback[index];
}

void HandleModifierRowFeedbackResult(
    const isaac_lens::CommandResultPacket& packet, bool final_single) {
    ModifierRow row = ModifierRow::red_max;
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        if (g_controller_context.modifier_feedback_row < 0 ||
            g_controller_context.modifier_feedback_row >=
                static_cast<int>(kModifierRowCount) ||
            g_controller_context.modifier_feedback_request_id == 0 ||
            g_controller_context.modifier_feedback_request_id != packet.request_id) {
            return;
        }
        row = static_cast<ModifierRow>(g_controller_context.modifier_feedback_row);
    }
    std::wstring text;
    if (packet.status == ERROR_SUCCESS) {
        auto& draft = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
        if (final_single && !g_controller_context.modifier_drafts.batch_active &&
            draft.submitted_revision != 0 && draft.revision == draft.submitted_revision)
            g_controller_context.modifier_drafts.Clear(row);
        if (packet.before_count >= 0 && packet.after_count >= 0 &&
            packet.before_count != packet.after_count) {
            text = L"成功 · " + std::to_wstring(packet.before_count) + L" → " +
                std::to_wstring(packet.after_count);
        } else {
            text = L"成功 · 游戏回读已确认";
        }
    } else {
        text = L"失败 · 状态码 " + std::to_wstring(packet.status);
    }
    if (final_single && !g_controller_context.modifier_drafts.batch_active)
        g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)].submitted_revision = 0;
    SetModifierRowFeedback(row, text, 0);
}

void BindModifierFeedbackRequest(std::uint64_t request_id) {
    if (request_id == 0) return;
    std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
    const int row = g_controller_context.modifier_feedback_row;
    if (row < 0 || row >= static_cast<int>(kModifierRowCount)) return;
    const std::wstring& text =
        g_controller_context.modifier_row_feedback[static_cast<std::size_t>(row)];
    if (!g_controller_context.modifier_feedback_transaction_active &&
        text.rfind(L"处理中", 0) != 0) return;
    g_controller_context.modifier_feedback_request_id = request_id;
}

void MarkModifierFeedbackTransaction(bool active) {
    std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
    g_controller_context.modifier_feedback_transaction_active = active;
}

void UpdateModifierRows() {
    if (g_controller_context.app.window == nullptr) return;
    const bool writable = IsUiWritablePipeSession() && g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped();
    const std::uint64_t capabilities = g_controller_context.mutation_capabilities.load();
    const isaac_lens::PlayerState* player =
        g_controller_context.game_state.active && g_controller_context.selected_player_index < g_controller_context.game_state.player_count
            ? &g_controller_context.game_state.player_states[g_controller_context.selected_player_index] : nullptr;
    modifier_ui::RowUpdateContext context;
    // Keep short readback waits from repainting every row as disabled. The
    // command handlers still call the strict busy-aware write gate below.
    context.write = CurrentModifierWriteContext(writable, capabilities, false);
    context.display.god_mode_active = g_controller_context.god_mode_active.load();
    context.display.god_mode_player = g_controller_context.god_mode_player.load();
    context.display.selected_player_index = g_controller_context.selected_player_index;
    context.display.item_display_name = [](int item_id) { return ItemDisplayName(item_id); };
    context.display.equipment_display_name = EquipmentDisplayName;
    context.player = player;
    auto& drafts = g_controller_context.modifier_drafts;
    if (drafts.Bind(g_controller_context.game_state.active ? g_controller_context.game_state.session_id : 0,
                    g_controller_context.selected_player_index))
        PostLog(L"玩家或局次已改变：上一目标的未提交输入已清除，不会写入新目标。");
    context.has_draft = [&drafts](ModifierRow row) {
        return drafts.entries[static_cast<std::size_t>(row)].dirty;
    };
    context.is_pinned = [](ModifierRow row) {
        return ModifierRowIsPinned(row, g_controller_context.selected_player_index);
    };
    context.direct_action_allowed = [writable, capabilities, player](ModifierRow row) {
        if (!writable || player == nullptr) return false;
        const auto command_allowed = [&](isaac_lens::CommandType command) {
            const commands::Context command_context{true, true, capabilities, 0, -1, 0, -1};
            return commands::Evaluate(command, command_context).allowed;
        };
        if (row >= ModifierRow::active_slot_one && row <= ModifierRow::active_slot_three) {
            const int slot = static_cast<int>(row) - static_cast<int>(ModifierRow::active_slot_one);
            return player->active_items[slot] > 0 && command_allowed(isaac_lens::CommandType::run_use_active_item);
        }
        if (row >= ModifierRow::trinket_slot_one && row <= ModifierRow::trinket_slot_two) {
            const int slot = static_cast<int>(row) - static_cast<int>(ModifierRow::trinket_slot_one);
            return player->trinkets[slot] != 0 && slot < player->max_trinkets &&
                command_allowed(isaac_lens::CommandType::run_drop_trinket);
        }
        if (row >= ModifierRow::card_slot_one && row <= ModifierRow::card_slot_two) {
            const int slot = static_cast<int>(row) - static_cast<int>(ModifierRow::card_slot_one);
            return player->cards[slot] != 0 && slot < player->max_pocket_items &&
                command_allowed(isaac_lens::CommandType::run_use_card);
        }
        if (row >= ModifierRow::pill_slot_one && row <= ModifierRow::pill_slot_two) {
            const int slot = static_cast<int>(row) - static_cast<int>(ModifierRow::pill_slot_one);
            return player->pills[slot] != 0 && slot < player->max_pocket_items &&
                command_allowed(isaac_lens::CommandType::run_use_pill);
        }
        return false;
    };
    context.feedback = [&drafts, player](ModifierRow row) {
        if (g_user_operations.HasRow(static_cast<int>(row)))
            return std::wstring(L"已排队 · 自动执行");
        const auto& entry = drafts.entries[static_cast<std::size_t>(row)];
        if (entry.dirty) {
            const auto feedback = ModifierRowFeedback(row);
            if (feedback.rfind(L"失败", 0) == 0 || feedback.rfind(L"未执行", 0) == 0)
                return feedback;
            if (entry.submitted_revision != 0)
                return std::wstring(L"处理中 · 等待游戏回读");
            return std::wstring(L"待提交 · 当前 ") + ModifierRowDisplayValue(row, player);
        }
        return ModifierRowFeedback(row);
    };
    modifier_drafts::ControlUpdate update(drafts);
    for (std::size_t i = 0; i < kModifierRowCount; ++i)
        if (drafts.entries[i].dirty)
            SetText(g_controller_context.app.modifier_rows[i].edit, drafts.entries[i].text);
    modifier_ui::UpdateRows(g_controller_context.app, context);
}

bool CanSpawnSelectedPickup(bool writable, std::wstring& reason) {
    reason.clear();
    if (!writable) {
        reason = L"请连接游戏并进入一局后再生成掉落。";
        return false;
    }
    auto command = isaac_lens::CommandType::room_spawn_basic_pickup;
    if (g_controller_context.pickup_catalog_state.manual_override) {
        int variant = 0, subtype = 0, count = 0;
        const auto text = ControlText(g_controller_context.app.room_pickup_edit);
        if (!items::ParseBasicPickupPreset(text, variant, subtype, count) &&
            !items::ParseBasicPickupParameters(text, variant, subtype, count)) {
            reason = L"基础掉落参数无效，请检查类型、子类型和数量。";
            return false;
        }
    } else {
        const auto request = pickup_catalog_ui::CurrentRequest(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        if (!request || request->safety == pickups::Safety::blocked ||
            request->method == pickups::SpawnMethod::none) {
            reason = L"请选择可生成的掉落及有效数量。";
            return false;
        }
        if (request->method == pickups::SpawnMethod::resource) {
            const auto capability = commands::ValueCapability(request->resource_kind);
            if (capability == 0 ||
                (g_controller_context.mutation_capabilities.load() & capability) != capability) {
                reason = L"当前连接未提供所选资源的修改能力。";
                return false;
            }
            const int current = ResourceValue(g_controller_context.game_state,
                static_cast<std::int32_t>(g_controller_context.selected_player_index),
                request->resource_kind);
            const auto delta = static_cast<std::int64_t>(request->resource_amount) * request->count;
            if (current < 0 || delta <= 0 || delta > 9999 || current > 9999 - delta) {
                reason = L"资源尚未回读或增加后超出可修改范围。";
                return false;
            }
            return true;
        }
        if (request->method == pickups::SpawnMethod::player)
            command = isaac_lens::CommandType::room_spawn_player_pickup;
    }
    const commands::Context context{
        writable, g_controller_context.advanced_mode,
        g_controller_context.mutation_capabilities.load(),
        g_controller_context.game_state.context_flags,
        g_controller_context.game_state.alive_enemies,
        g_controller_context.game_state.room_index,
        g_controller_context.game_state.previous_room_index};
    const auto result = commands::Evaluate(command, context);
    reason = result.reason;
    return result.allowed;
}

void UpdateMutationControls() {
    if (g_controller_context.app.window == nullptr) return;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        // Only the control presentation is held. Snapshot/transaction safety
        // gates continue updating independently of these visual affordances.
        g_controller_context.ui_refresh.Hold(UiDirty::mutation_controls);
        return;
    }
    if (g_controller_context.app.live_run_active != g_controller_context.game_state.active) {
        g_controller_context.app.live_run_active = g_controller_context.game_state.active;
        RequestUiRefresh(UiDirty::layout);
        if (g_controller_context.app.item_header != nullptr) {
            InvalidateRect(g_controller_context.app.item_header, nullptr, FALSE);
        }
    }
    const bool connected = g_controller_context.agent.HasPipe();
    const bool writable = IsUiWritablePipeSession() && g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped();
    modifier_ui::ControlUpdateContext context;
    context.connected = connected;
    context.writable = writable;
    context.advanced_mode = g_controller_context.advanced_mode;
    context.capabilities_known = g_controller_context.resolver_report_received.load();
    context.dispatcher_ready = g_controller_context.dispatcher_ready.load();
    context.capabilities = g_controller_context.mutation_capabilities.load();
    context.game_context_flags = g_controller_context.game_state.context_flags;
    context.alive_enemies = g_controller_context.game_state.alive_enemies;
    context.room_index = g_controller_context.game_state.room_index;
    context.previous_room_index = g_controller_context.game_state.previous_room_index;
    context.god_mode_selected = g_controller_context.god_mode_active.load();
    context.enemy_has_selection = g_controller_context.encyclopedia.SelectedEnemyIndexRef() < g_controller_context.encyclopedia.Enemies().size();
    context.pocket_has_selection = g_controller_context.encyclopedia.SelectedPocketIndexRef() < g_controller_context.encyclopedia.Pockets().size();
    if (context.pocket_has_selection) {
        context.pocket_kind = g_controller_context.encyclopedia.Pockets()[g_controller_context.encyclopedia.SelectedPocketIndexRef()].kind;
        context.pocket_id = g_controller_context.encyclopedia.Pockets()[g_controller_context.encyclopedia.SelectedPocketIndexRef()].id;
    }
    const AppState& app = g_controller_context.app;
    context.loadout_has_selection = app.loadout_list != nullptr &&
        SendMessageW(app.loadout_list, LB_GETCURSEL, 0, 0) != LB_ERR;
    context.loadout_has_player = g_controller_context.game_state.active &&
        g_controller_context.pending_player_selection == isaac_lens::kMaxPlayers &&
        g_controller_context.selected_player_index == g_controller_context.game_state.selected_player &&
        g_controller_context.selected_player_index <
            g_controller_context.game_state.player_count;
    modifier_ui::UpdateControls(g_controller_context.app, context);
    UpdateCheckpointControls();
    std::wstring pickup_reason;
    const bool pickup_writable = CanSpawnSelectedPickup(writable, pickup_reason);
    ui::SetControlEnabled(
        GetDlgItem(g_controller_context.app.window, id_room_spawn_pickup),
        pickup_writable);
    UpdateModifierRows();
}

WriteGateContext CurrentWriteGateContext() {
    WriteGateContext context;
    context.pipe_connected_to_target = g_controller_context.agent.IsConnectedTo(
        g_controller_context.app.process_id);
    context.supported_build = g_controller_context.app.supported_build;
    context.state_refresh_pending = g_controller_context.agent.IsStateRefreshPending();
    context.resolver_report_received =
        g_controller_context.resolver_report_received.load();
    context.dispatcher_ready = g_controller_context.dispatcher_ready.load();
    context.commands_stopped = g_controller_context.mutation.CommandsStopped();
    context.inventory_active = g_controller_context.game_state.active;
    context.selected_player_index = g_controller_context.selected_player_index;
    context.player_count = g_controller_context.game_state.player_count;
    context.resolver_flags = g_controller_context.resolver_flags.load();
    context.capabilities = g_controller_context.mutation_capabilities.load();
    const ULONGLONG last = g_controller_context.last_usable_snapshot_milliseconds.load();
    context.snapshot_usable = g_controller_context.snapshot_read_usable.load() &&
        g_controller_context.usable_snapshot_session.load() ==
            g_controller_context.agent.ActiveSessionId() &&
        g_controller_context.game_state.session_id == g_controller_context.agent.ActiveSessionId() &&
        g_controller_context.pending_player_selection == isaac_lens::kMaxPlayers &&
        g_controller_context.selected_player_index == g_controller_context.game_state.selected_player &&
        !g_controller_context.game_state.deferred_inventory &&
        last != 0 && GetTickCount64() - last < 5000;
    return context;
}

bool IsActivePipeSession() {
    const auto context = CurrentWriteGateContext();
    return context.pipe_connected_to_target && context.supported_build &&
        !context.state_refresh_pending;
}

bool IsWritablePipeSession() {
    WriteGateRequirement requirement;
    requirement.respect_commands_stopped = false;
    const auto result = EvaluateWriteGate(
        CurrentWriteGateContext(), requirement);
    return result.allowed;
}

// A short state readback is a transport detail, not a reason to repaint the
// entire modifier surface as disabled.  Keep the strict gate above for every
// command send; the presentation gate only ignores that transient flag so
// controls remain visually stable until the confirmed snapshot arrives.
bool IsUiWritablePipeSession() {
    WriteGateContext context = CurrentWriteGateContext();
    context.state_refresh_pending = false;
    WriteGateRequirement requirement;
    requirement.respect_commands_stopped = false;
    return EvaluateWriteGate(context, requirement).allowed;
}

void ResetAgentCapabilityState(bool connected) {
    g_controller_context.snapshot_read_usable = false;
    g_controller_context.last_usable_snapshot_milliseconds = 0;
    g_controller_context.usable_snapshot_session = 0;
    g_controller_context.resolver_flags.store(0);
    g_controller_context.mutation_capabilities.store(
        isaac_lens::mutation_capability_none);
    g_controller_context.runtime_disabled_capabilities.store(
        isaac_lens::mutation_capability_none);
    g_controller_context.resolver_report_received.store(false);
    g_controller_context.dispatcher_ready.store(false);
    g_controller_context.capability_state.store(
        connected ? AgentCapabilityState::connected
                  : AgentCapabilityState::disconnected);
    g_controller_context.capability_generation.fetch_add(1);
}

bool ValidateWriteSession(isaac_lens::CommandType type, std::wstring& error) {
    WriteGateRequirement requirement;
    requirement.resolver_flags =
        RequiredResolverFlagForCommand(type);
    const auto result = EvaluateWriteGate(
        CurrentWriteGateContext(), requirement);
    if (!result.allowed) error = result.reason;
    return result.allowed;
}

bool PrepareEquipmentAction(ModifierRow row, UINT action,
                            EquipmentActionPacket& packet,
                            std::wstring& reason) {
    packet = {};
    if (!g_controller_context.game_state.active ||
        g_controller_context.selected_player_index >=
            g_controller_context.game_state.player_count) {
        reason = L"等待当前玩家装备状态回读。";
        return false;
    }

    const auto& player = g_controller_context.game_state.player_states[
        g_controller_context.selected_player_index];
    std::uint64_t snapshot_token = 1469598103934665603ull;
    const auto mix_snapshot = [&snapshot_token](int value) {
        snapshot_token ^= static_cast<std::uint32_t>(value);
        snapshot_token *= 1099511628211ull;
    };
    for (std::size_t slot_index = 0;
         slot_index < isaac_lens::kActiveSlotCount; ++slot_index) {
        mix_snapshot(player.active_items[slot_index]);
        mix_snapshot(player.active_charges[slot_index]);
        mix_snapshot(player.battery_charges[slot_index]);
    }
    for (std::size_t slot_index = 0;
         slot_index < isaac_lens::kTrinketSlotCount; ++slot_index) {
        mix_snapshot(player.trinkets[slot_index]);
    }
    for (std::size_t slot_index = 0;
         slot_index < isaac_lens::kPocketSlotCount; ++slot_index) {
        mix_snapshot(player.cards[slot_index]);
        mix_snapshot(player.pills[slot_index]);
    }
    mix_snapshot(player.max_trinkets);
    mix_snapshot(player.max_pocket_items);
    const bool active = row >= ModifierRow::active_slot_one &&
        row <= ModifierRow::active_slot_three;
    const bool trinket = row >= ModifierRow::trinket_slot_one &&
        row <= ModifierRow::trinket_slot_two;
    const bool card = row >= ModifierRow::card_slot_one &&
        row <= ModifierRow::card_slot_two;
    const bool pill = row >= ModifierRow::pill_slot_one &&
        row <= ModifierRow::pill_slot_two;
    if (!active && !trinket && !card && !pill) {
        reason = L"该项目不是可操作的装备槽。";
        return false;
    }

    const int slot = active
        ? static_cast<int>(row) - static_cast<int>(ModifierRow::active_slot_one)
        : trinket
            ? static_cast<int>(row) - static_cast<int>(ModifierRow::trinket_slot_one)
            : card
                ? static_cast<int>(row) - static_cast<int>(ModifierRow::card_slot_one)
                : static_cast<int>(row) - static_cast<int>(ModifierRow::pill_slot_one);
    if (trinket && slot >= player.max_trinkets) {
        reason = L"当前角色尚未解锁该饰品槽。";
        return false;
    }
    if ((card || pill) && slot >= player.max_pocket_items) {
        reason = L"当前角色尚未解锁该口袋槽。";
        return false;
    }

    const int current = active ? player.active_items[slot]
        : trinket ? player.trinkets[slot]
        : card ? player.cards[slot] : player.pills[slot];
    if (current == 0) {
        reason = L"当前槽位为空。";
        return false;
    }

    packet.player_index = g_controller_context.selected_player_index;
    packet.snapshot_token = snapshot_token;
    packet.item_id = current;
    packet.slot = slot;
    if (active) {
        packet.item_id = isaac_lens::mutation_active_item_one + slot;
        packet.value = current;
        packet.aux = player.active_charges[slot];
        if (action == kEquipmentMenuUse) {
            packet.command = isaac_lens::CommandType::run_use_active_item;
            packet.action_label = L"使用";
        } else if (action == kEquipmentMenuFullCharge) {
            packet.command = isaac_lens::CommandType::run_full_charge_active;
            packet.action_label = L"充能";
        } else if (action == kEquipmentMenuClear) {
            packet.action_label = L"清空";
        } else {
            reason = L"该主动道具槽不支持所选操作。";
            return false;
        }
    } else if (trinket) {
        packet.value = player.trinkets[slot == 0 ? 1 : 0];
        packet.aux = player.max_trinkets;
        if (action == kEquipmentMenuDrop) {
            packet.command = isaac_lens::CommandType::run_drop_trinket;
            packet.action_label = L"丢弃";
        } else if (action == kEquipmentMenuClear) {
            packet.action_label = L"清空";
        } else {
            reason = L"该饰品槽不支持所选操作。";
            return false;
        }
    } else {
        packet.aux = player.max_pocket_items;
        if (action == kEquipmentMenuUse) {
            packet.command = card ? isaac_lens::CommandType::run_use_card
                                  : isaac_lens::CommandType::run_use_pill;
            packet.action_label = L"使用";
        } else if (action == kEquipmentMenuDrop) {
            packet.command = isaac_lens::CommandType::run_drop_pocket_item;
            packet.value = pill ? 1 : 0;
            packet.action_label = L"丢弃";
        } else if (action == kEquipmentMenuClear) {
            packet.action_label = L"清空";
        } else {
            reason = L"该口袋槽不支持所选操作。";
            return false;
        }
    }

    if (action == kEquipmentMenuClear) {
        if (!ModifierRowSupportsWrite(
                row, IsWritablePipeSession(),
                g_controller_context.mutation_capabilities.load())) {
            reason = L"当前连接未提供该装备槽的安全写入能力。";
            return false;
        }
        reason.clear();
        return true;
    }

    const commands::Context context{
        IsWritablePipeSession(), g_controller_context.advanced_mode,
        g_controller_context.mutation_capabilities.load(),
        g_controller_context.game_state.context_flags,
        g_controller_context.game_state.alive_enemies,
        g_controller_context.game_state.room_index,
        g_controller_context.game_state.previous_room_index};
    const auto availability = commands::Evaluate(packet.command, context);
    if (!availability.allowed) {
        reason = availability.reason;
        return false;
    }
    reason.clear();
    return true;
}

bool RequestEquipmentAction(ModifierRow row, UINT action,
                            std::uint64_t expected_session_id,
                            const EquipmentActionPacket* expected) {
    EquipmentActionPacket packet;
    std::wstring reason;
    if (!PrepareEquipmentAction(row, action, packet, reason)) {
        SetModifierRowFeedback(row, L"未执行 · " + reason);
        PostLog(std::wstring(ModifierRowInfo(row).label) + L"操作未执行：" + reason);
        return false;
    }
    if ((expected_session_id != 0 &&
         g_controller_context.agent.ActiveSessionId() != expected_session_id) ||
        (expected != nullptr &&
         (packet.command != expected->command ||
          packet.player_index != expected->player_index ||
          packet.item_id != expected->item_id || packet.value != expected->value ||
          packet.slot != expected->slot || packet.aux != expected->aux ||
          packet.snapshot_token != expected->snapshot_token))) {
        PostLog(L"装备状态或连接已变化，请重新打开操作菜单。");
        SetModifierRowFeedback(row, L"未执行 · 装备状态已变化");
        return false;
    }
    if (action == kEquipmentMenuClear) {
        const std::size_t index = ModifierRowIndex(row);
        if (index >= g_controller_context.app.modifier_rows.size()) return false;
        SetText(g_controller_context.app.modifier_rows[index].edit, L"0");
        RequestModifierRowAction(row, 0, true);
        return true;
    }

    std::wstring error;
    std::uint64_t request_id = 0;
    SetModifierRowFeedback(row, L"处理中 · 等待游戏回读");
    if (!SendMutationCommand(
            packet.command, packet.player_index, packet.item_id, packet.value,
            packet.slot, packet.aux, isaac_lens::command_flag_none,
            MutationPurpose::normal, 0, error, &request_id)) {
        SetModifierRowFeedback(row, L"失败 · " + error);
        PostLog(std::wstring(ModifierRowInfo(row).label) + packet.action_label +
                L"失败：" + error + L"。");
        return false;
    }
    SetModifierRowFeedback(row, L"处理中 · 等待游戏回读", request_id);
    PostLog(L"已发送" + std::wstring(ModifierRowInfo(row).label) +
            packet.action_label + L"请求，等待游戏回读。");
    return true;
}

bool ResolvePresetEquipmentAction(const HotkeyPreset& preset, ModifierRow& row,
                                  UINT& action, std::wstring& reason) {
    const int slot = preset.values[0] - 1;
    switch (preset.type) {
    case HotkeyPresetType::use_active_slot:
        row = static_cast<ModifierRow>(
            static_cast<int>(ModifierRow::active_slot_one) + slot);
        action = kEquipmentMenuUse;
        return true;
    case HotkeyPresetType::full_charge_active_slot:
        row = static_cast<ModifierRow>(
            static_cast<int>(ModifierRow::active_slot_one) + slot);
        action = kEquipmentMenuFullCharge;
        return true;
    case HotkeyPresetType::use_pocket_slot:
    case HotkeyPresetType::drop_pocket_slot: {
        if (!g_controller_context.game_state.active ||
            g_controller_context.selected_player_index >=
                g_controller_context.game_state.player_count) {
            reason = L"等待当前玩家装备状态回读。";
            return false;
        }
        const auto& player = g_controller_context.game_state.player_states[
            g_controller_context.selected_player_index];
        const bool pill = player.cards[slot] == 0 && player.pills[slot] != 0;
        row = static_cast<ModifierRow>(
            static_cast<int>(pill ? ModifierRow::pill_slot_one
                                  : ModifierRow::card_slot_one) + slot);
        action = preset.type == HotkeyPresetType::use_pocket_slot
            ? kEquipmentMenuUse : kEquipmentMenuDrop;
        return true;
    }
    case HotkeyPresetType::drop_trinket_slot:
        row = static_cast<ModifierRow>(
            static_cast<int>(ModifierRow::trinket_slot_one) + slot);
        action = kEquipmentMenuDrop;
        return true;
    default:
        reason = L"该快捷操作不是装备槽动作。";
        return false;
    }
}

bool CanExecuteHotkeyPreset(HotkeyAction action, std::wstring& reason) {
    const auto preset = g_controller_context.hotkeys.PresetForAction(action);
    if (!preset) {
        reason = L"快捷操作不存在。";
        return false;
    }
    if (!ValidateHotkeyPreset(*preset, reason)) {
        reason = L"快捷操作“" + preset->name + L"”未执行：" + reason;
        return false;
    }
    const auto command_allowed = [&](isaac_lens::CommandType command) {
        const isaac_lens::controller::commands::Context context{
            !g_controller_context.mutation.CollectibleCommandPending(),
            g_controller_context.advanced_mode,
            g_controller_context.mutation_capabilities.load(),
            g_controller_context.game_state.context_flags,
            g_controller_context.game_state.alive_enemies,
            g_controller_context.game_state.room_index,
            g_controller_context.game_state.previous_room_index};
        const auto availability = isaac_lens::controller::commands::Evaluate(
            command, context);
        if (!availability.allowed) reason = L"快捷操作未执行：" + availability.reason;
        return availability.allowed;
    };
    switch (preset->type) {
    case HotkeyPresetType::none:
        reason = L"快捷操作尚未配置。";
        return false;
    case HotkeyPresetType::add_collectible:
    case HotkeyPresetType::remove_collectible: {
        std::wstring validation;
        const auto command = preset->type == HotkeyPresetType::add_collectible
            ? isaac_lens::CommandType::add_collectible
            : isaac_lens::CommandType::remove_collectible;
        if (!ValidateCollectibleMutation(command, preset->values[0], validation)) {
            reason = L"快捷操作未执行：" + validation + L"。";
            return false;
        }
        return true;
    }
    case HotkeyPresetType::spawn_collectible:
        return command_allowed(isaac_lens::CommandType::room_spawn_pickup);
    case HotkeyPresetType::spawn_basic_pickup: {
        const pickups::Entry* entry = g_controller_context.pickup_catalog.Find(
            preset->values[0], preset->values[1]);
        if (entry == nullptr || entry->safety == pickups::Safety::blocked) {
            reason = L"快捷操作未执行：该基础掉落不在可生成的中文目录中。";
            return false;
        }
        const auto method = preset->option ==
            static_cast<int>(HotkeyPresetOption::player)
            ? pickups::SpawnMethod::player : pickups::SpawnMethod::room;
        if (!pickups::SupportsMethod(*entry, method)) {
            reason = L"快捷操作未执行：该条目不支持所选生成位置。";
            return false;
        }
        return command_allowed(method == pickups::SpawnMethod::player
            ? isaac_lens::CommandType::room_spawn_player_pickup
            : isaac_lens::CommandType::room_spawn_basic_pickup);
    }
    case HotkeyPresetType::add_resource: {
        const int kind = preset->option == 0 ? isaac_lens::mutation_coins
            : preset->option == 1 ? isaac_lens::mutation_bombs
                                  : isaac_lens::mutation_keys;
        const std::uint64_t capability = commands::ValueCapability(kind);
        if (capability == 0 ||
            (g_controller_context.mutation_capabilities.load() & capability) == 0) {
            reason = L"快捷操作未执行：当前连接未提供该资源的修改能力。";
            return false;
        }
        const int current = CurrentResourceValue(
            static_cast<std::int32_t>(g_controller_context.selected_player_index), kind);
        const int maximum = kind == isaac_lens::mutation_coins ? 999 : 99;
        if (current < 0 || preset->values[0] > maximum - current) {
            reason = L"快捷操作未执行：资源尚未回读或增加后会超过上限。";
            return false;
        }
        return true;
    }
    case HotkeyPresetType::teleport_room:
        return command_allowed(isaac_lens::CommandType::room_teleport);
    case HotkeyPresetType::spawn_enemy:
        return command_allowed(isaac_lens::CommandType::room_spawn_enemy);
    case HotkeyPresetType::use_active_slot:
    case HotkeyPresetType::full_charge_active_slot:
    case HotkeyPresetType::use_pocket_slot:
    case HotkeyPresetType::drop_pocket_slot:
    case HotkeyPresetType::drop_trinket_slot: {
        ModifierRow row = ModifierRow::active_slot_one;
        UINT equipment_action = 0;
        if (!ResolvePresetEquipmentAction(*preset, row, equipment_action, reason)) {
            reason = L"快捷操作未执行：" + reason;
            return false;
        }
        EquipmentActionPacket packet;
        if (!PrepareEquipmentAction(row, equipment_action, packet, reason)) {
            reason = L"快捷操作未执行：" + reason;
            return false;
        }
        return true;
    }
    case HotkeyPresetType::apply_loadout_items:
    case HotkeyPresetType::apply_loadout_values: {
        const auto files = g_controller_context.loadout.AvailableFileNames();
        const bool found = std::any_of(files.begin(), files.end(),
            [&preset](const std::wstring& file) {
                return _wcsicmp(file.c_str(), preset->text.c_str()) == 0;
            });
        if (!found) reason = L"快捷操作未执行：指定配装快照已经不存在。";
        return found;
    }
    }
    reason = L"快捷操作类型不可识别。";
    return false;
}

bool CanExecuteHotkey(HotkeyAction action, std::wstring& reason) {
    switch (action) {
    case HotkeyAction::toggle_portrait:
    case HotkeyAction::focus_search:
    case HotkeyAction::loadout_save:
    case HotkeyAction::loadout_refresh:
    case HotkeyAction::loadout_diff:
        return true;
    default: {
        const auto activity = g_controller_context.mutation.Activity();
        if (activity.Busy()) {
            reason = L"快捷键未执行：" + std::wstring(
                isaac_lens::controller::MutationService::ActivityPhaseLabel(
                    activity.phase)) + L"尚未完成。";
            return false;
        }
        WriteGateRequirement requirement;
        requirement.require_inventory = true;
        requirement.require_player = true;
        const auto gate = EvaluateWriteGate(
            CurrentWriteGateContext(), requirement);
        if (!gate.allowed) {
            reason = L"快捷键未执行：" + gate.reason + L"。";
            return false;
        }
        if (action == HotkeyAction::previous_room &&
            ((g_controller_context.game_state.context_flags &
              isaac_lens::game_context_previous_room) == 0 ||
              g_controller_context.game_state.previous_room_index < 0 ||
              g_controller_context.game_state.previous_room_index > 168)) {
            reason = L"返回上一房间未执行：当前没有可返回的上一房间记录。";
            return false;
        }
        break;
    }
    }
    if (g_controller_context.mutation.CommandsStopped()) {
        reason = L"快捷键未执行：写入命令已被停止，请先恢复连接或解除紧急停止。";
        return false;
    }
    if (IsPresetAction(action)) return CanExecuteHotkeyPreset(action, reason);
    if (action == HotkeyAction::spawn_basic_pickup) {
        const bool allowed = CanSpawnSelectedPickup(IsWritablePipeSession(), reason);
        if (!allowed) reason = L"快捷键未执行：" + reason;
        return allowed;
    }
    // Group editors have different requirements from individual transaction
    // packets; keep this preflight separate from the normal command gate.
    isaac_lens::CommandType editor{};
    switch (action) {
    case HotkeyAction::apply_resources: editor = isaac_lens::CommandType::set_resource; break;
    case HotkeyAction::apply_health: editor = isaac_lens::CommandType::set_health; break;
    case HotkeyAction::apply_charge: editor = isaac_lens::CommandType::set_active_charge; break;
    case HotkeyAction::apply_trinket: editor = isaac_lens::CommandType::set_trinket; break;
    case HotkeyAction::apply_card: editor = isaac_lens::CommandType::set_card; break;
    case HotkeyAction::apply_pill: editor = isaac_lens::CommandType::set_pill; break;
    default: break;
    }
    if (editor != isaac_lens::CommandType::none &&
        !commands::EditorAllowed(editor, true,
            g_controller_context.mutation_capabilities.load())) {
        reason = L"快捷键未执行：当前连接未提供该组修改所需的完整写入能力。";
        return false;
    }
    isaac_lens::CommandType command{};
    bool registered = true;
    switch (action) {
    case HotkeyAction::toggle_god_mode: command = isaac_lens::CommandType::run_set_god_mode; break;
    case HotkeyAction::previous_room: command = isaac_lens::CommandType::room_previous; break;
    case HotkeyAction::clear_room: command = isaac_lens::CommandType::room_clear; break;
    case HotkeyAction::open_doors: command = isaac_lens::CommandType::room_open_doors; break;
    case HotkeyAction::reroll_room: command = isaac_lens::CommandType::room_reroll; break;
    case HotkeyAction::reset_room: command = isaac_lens::CommandType::room_reset; break;
    case HotkeyAction::teleport_room: command = isaac_lens::CommandType::room_teleport; break;
    case HotkeyAction::spawn_enemy: command = isaac_lens::CommandType::room_spawn_enemy; break;
    case HotkeyAction::spawn_collectible: command = isaac_lens::CommandType::room_spawn_pickup; break;
    case HotkeyAction::apply_speed: command = isaac_lens::CommandType::run_set_speed; break;
    case HotkeyAction::restore_speed: command = isaac_lens::CommandType::run_restore_speed; break;
    default: registered = false; break;
    }
    if (registered) {
        const isaac_lens::controller::commands::Context context{
            !g_controller_context.mutation.CollectibleCommandPending(),
            g_controller_context.advanced_mode,
            g_controller_context.mutation_capabilities.load(),
            g_controller_context.game_state.context_flags,
            g_controller_context.game_state.alive_enemies,
            g_controller_context.game_state.room_index,
            g_controller_context.game_state.previous_room_index};
        const auto availability = isaac_lens::controller::commands::Evaluate(command, context);
        if (!availability.allowed) {
            reason = L"快捷键未执行：" + availability.reason;
            return false;
        }
    }
    return true;
}

void ExecuteHotkeyAction(HotkeyAction action) {
    if (IsPresetAction(action)) {
        ExecuteHotkeyPreset(action);
        return;
    }
    switch (action) {
    case HotkeyAction::toggle_god_mode: RequestToggleGodMode(); break;
    case HotkeyAction::previous_room: RequestPreviousRoom(); break;
    case HotkeyAction::clear_room: RequestClearRoom(); break;
    case HotkeyAction::open_doors: RequestOpenDoors(); break;
    case HotkeyAction::reroll_room: RequestRerollRoom(); break;
    case HotkeyAction::reset_room: RequestResetRoom(); break;
    case HotkeyAction::teleport_room: RequestTeleportRoom(); break;
    case HotkeyAction::spawn_enemy: RequestSpawnEnemy(); break;
    case HotkeyAction::spawn_basic_pickup: RequestSpawnBasicPickup(); break;
    case HotkeyAction::spawn_collectible: RequestSpawnCollectible(); break;
    case HotkeyAction::add_collectible:
        RequestCollectibleCommand(isaac_lens::CommandType::add_collectible); break;
    case HotkeyAction::remove_collectible:
        RequestCollectibleCommand(isaac_lens::CommandType::remove_collectible); break;
    case HotkeyAction::batch_add_collectibles:
        RequestBatchCollectibleCommand(isaac_lens::CommandType::add_collectible); break;
    case HotkeyAction::batch_remove_collectibles:
        RequestBatchCollectibleCommand(isaac_lens::CommandType::remove_collectible); break;
    case HotkeyAction::apply_speed: RequestSpeedTarget(); break;
    case HotkeyAction::restore_speed: RequestRestoreSpeed(); break;
    case HotkeyAction::apply_resources: RequestResourceTargets(); break;
    case HotkeyAction::apply_health: RequestHealthTargets(); break;
    case HotkeyAction::apply_life: RequestLifeTarget(); break;
    case HotkeyAction::apply_charge: RequestChargeTarget(); break;
    case HotkeyAction::apply_trinket: RequestTrinketTarget(); break;
    case HotkeyAction::apply_card: RequestPocketTarget(true); break;
    case HotkeyAction::apply_pill: RequestPocketTarget(false); break;
    case HotkeyAction::quick_resource_targets: RequestQuickResourceTargets(); break;
    case HotkeyAction::quick_coins_plus: RequestQuickResourceChange(0, 1); break;
    case HotkeyAction::quick_coins_minus: RequestQuickResourceChange(0, -1); break;
    case HotkeyAction::quick_bombs_plus: RequestQuickResourceChange(1, 1); break;
    case HotkeyAction::quick_bombs_minus: RequestQuickResourceChange(1, -1); break;
    case HotkeyAction::quick_keys_plus: RequestQuickResourceChange(2, 1); break;
    case HotkeyAction::quick_keys_minus: RequestQuickResourceChange(2, -1); break;
    case HotkeyAction::loadout_save: RequestSaveLoadout(); break;
    case HotkeyAction::loadout_refresh: RefreshLoadoutList(); break;
    case HotkeyAction::loadout_diff: RequestLoadoutDiffPreview(); break;
    case HotkeyAction::loadout_apply_items: RequestLoadoutApplyItems(); break;
    case HotkeyAction::loadout_apply_values: RequestLoadoutApplyValues(); break;
    case HotkeyAction::loadout_apply_resources: RequestLoadoutApplyResources(); break;
    case HotkeyAction::loadout_apply_health: RequestLoadoutApplyHealth(); break;
    case HotkeyAction::loadout_apply_charge: RequestLoadoutApplyCharge(); break;
    case HotkeyAction::loadout_apply_trinkets: RequestLoadoutApplyTrinkets(); break;
    case HotkeyAction::loadout_apply_cards: RequestLoadoutApplyCards(); break;
    case HotkeyAction::loadout_apply_pills: RequestLoadoutApplyPills(); break;
    case HotkeyAction::toggle_portrait:
    case HotkeyAction::focus_search:
    case HotkeyAction::preset_1:
    case HotkeyAction::preset_2:
    case HotkeyAction::preset_3:
    case HotkeyAction::preset_4:
    case HotkeyAction::preset_5:
    case HotkeyAction::preset_6:
    case HotkeyAction::preset_7:
    case HotkeyAction::preset_8:
        break;
    }
}

void CancelBatchCommand(const std::wstring& reason) {
    const bool was_active = g_controller_context.mutation.CancelBatch();
    if (was_active && !reason.empty()) PostLog(reason);
}

void CancelValueTransaction(const std::wstring& reason) {
    const bool was_active = g_controller_context.mutation.CancelValueTransaction();
    if (was_active && g_controller_context.modifier_drafts.batch_active) FinishModifierDrafts(false);
    if (was_active && !reason.empty()) PostLog(reason);
}

const wchar_t* MutationValueLabel(std::int32_t kind) {
    return isaac_lens::controller::mutation_rules::MutationValueLabel(kind);
}

std::uint64_t MutationCapabilityForKind(std::int32_t kind) {
    return isaac_lens::controller::mutation_rules::MutationCapabilityForKind(kind);
}

int CurrentResourceValue(std::int32_t player_index, std::int32_t kind) {
    return isaac_lens::controller::ResourceValue(g_controller_context.game_state, player_index, kind);
}

bool ValidateTargetPlayer(std::uint32_t player_index, std::wstring& error) {
    if (!g_controller_context.game_state.active || g_controller_context.game_state.player_count == 0) {
        error = L"当前不在有效游戏局内";
        return false;
    }
    if (g_controller_context.player_count == 0 || player_index >= g_controller_context.player_count ||
        player_index >= g_controller_context.game_state.player_count ||
        player_index >= isaac_lens::kMaxPlayers) {
        error = L"目标玩家已失效，请等待状态刷新后重新选择";
        return false;
    }
    return true;
}

bool CurrentMutationValue(std::int32_t player_index, std::int32_t kind,
                          std::int32_t& value, std::int32_t& aux,
                          std::int32_t& aux2, std::int32_t context_slot = 0) {
    return isaac_lens::controller::ReadMutationValue(
        g_controller_context.game_state, player_index, kind, value, aux, aux2, context_slot);
}

bool IsUndoableHistoryEntry(const CommandHistoryEntry& entry) {
    return isaac_lens::controller::history::IsUndoable(entry);
}

void UpdateHistoryUndoControl() {
    if (g_controller_context.app.history_undo == nullptr) return;
    bool enabled = false;
    CommandHistoryEntry latest{};
    bool has_latest = false;
    has_latest = FindLatestUndoableHistoryEntry(latest);
    enabled = has_latest && !g_controller_context.mutation.IsBusy() &&
        !g_controller_context.mutation.CommandsStopped() && IsWritablePipeSession();
    std::wstring label = L"↶  撤销（状态不匹配）";
    if (enabled) {
        const std::wstring action = latest.value_changes.empty()
            ? ItemDisplayName(latest.item_id)
            : history::ValueLabel(latest.command, latest.value_changes.front().kind);
        label = L"↶  撤销：" + action;
    }
    SetText(g_controller_context.app.history_undo, label);
    ui::SetControlEnabled(g_controller_context.app.history_undo, enabled);
}

bool IsPendingUndoRequest(std::uint64_t request_id) {
    return g_controller_context.mutation.IsPendingUndoRequest(request_id);
}


bool RecordCommandResult(const isaac_lens::CommandResultPacket& packet) {
    bool undo_completed = false;
    const bool recorded = g_controller_context.mutation.RecordCommandResult(
        packet, g_controller_context.agent.ActiveSessionId(), undo_completed);
    if (!recorded) return false;
    RequestUiRefresh(UiDirty::history);
    return undo_completed;
}


bool CopyUnicodeTextToClipboard(const std::wstring& text, std::wstring& error) {
    return isaac_lens::controller::win32::CopyUnicodeTextToClipboard(
        g_controller_context.app.window, text, error);
}

std::wstring ItemDisplayName(int item_id) {
    return g_controller_context.item_library.DisplayName(item_id);
}

std::wstring EquipmentDisplayName(ModifierRow row, int value) {
    if (row == ModifierRow::trinket_slot_one || row == ModifierRow::trinket_slot_two) {
        const auto* entry = g_controller_context.pickup_catalog.Find(
            350, value & isaac_lens::kTrinketIdMask);
        return entry != nullptr ? entry->name : L"";
    }
    if (row == ModifierRow::pill_slot_one || row == ModifierRow::pill_slot_two) {
        return (value & isaac_lens::kPillGiantFlag) != 0
            ? L"巨型胶囊外观" : L"胶囊外观";
    }
    for (const auto& entry : g_controller_context.encyclopedia.Pockets()) {
        if (entry.kind != PocketKind::pill && entry.id == value) return entry.name;
    }
    return L"";
}

EncyclopediaViewContext MakeEncyclopediaViewContext() {
    EncyclopediaViewContext context;
    context.app = &g_controller_context.app;
    context.rich_edit_module = g_controller_context.rich_edit_module;
    context.enemy_detail_tab = g_controller_context.enemy_detail_tab;
    context.field_color = kColorField;
    context.text_color = kColorText;
    context.enemy_icon = [](const EnemyEntry& entry) { return EnemyIcon(entry); };
    context.post_log = [](const std::wstring& message) { PostLog(message); };
    context.set_status = [](HWND control, const std::wstring& text) {
        for (const auto& memo : g_encyclopedia_status)
            if (memo.control == control && memo.until > GetTickCount64()) {
                SetText(control, memo.text); return;
            }
        SetText(control, text);
    };
    return context;
}

void RefreshPocketResults() {
    g_controller_context.encyclopedia.RefreshPockets(MakeEncyclopediaViewContext());
}

void ShowPocketDetails(std::size_t index) {
    g_controller_context.encyclopedia.ShowPocketDetails(index, MakeEncyclopediaViewContext());
    const auto& entries = g_controller_context.encyclopedia.Pockets();
    if (index < entries.size()) RecordLibraryVisit({library_collection::Kind::pocket,
        entries[index].id, 0, 0, static_cast<int>(entries[index].kind)});
}

EncyclopediaActionContext MakeEncyclopediaActionContext() {
    EncyclopediaActionContext context;
    context.app = &g_controller_context.app;
    context.advanced_mode = g_controller_context.advanced_mode;
    context.inventory_active = g_controller_context.game_state.active;
    context.mutation_capabilities = g_controller_context.mutation_capabilities.load();
    context.game_context_flags = g_controller_context.game_state.context_flags;
    context.player_index = g_controller_context.selected_player_index;
    context.post_log = [](const std::wstring& message) { PostLog(message); };
    context.send_mutation = [](
        isaac_lens::CommandType command, std::uint32_t player_index,
        int item_id, int value, int slot, int aux, std::uint32_t flags,
        std::wstring& error) {
        std::uint64_t request = 0;
        const bool sent = SendMutationCommand(
            command, player_index, item_id, value, slot, aux, flags,
            MutationPurpose::normal, 0, error, &request);
        if (sent) {
            const bool enemy = command == isaac_lens::CommandType::room_spawn_enemy;
            const auto* selected_enemy = g_controller_context.encyclopedia.SelectedEnemy();
            const auto* selected_pocket = g_controller_context.encyclopedia.SelectedPocket();
            g_encyclopedia_feedback = {request, g_controller_context.agent.ActiveSessionId(),
                command, player_index, enemy ? g_controller_context.app.enemy_status
                                            : g_controller_context.app.pocket_status,
                enemy && selected_enemy ? selected_enemy->name :
                    selected_pocket ? selected_pocket->name : L"所选实体",
                GetTickCount64()};
            SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status,
                g_encyclopedia_feedback.name + L" · 等待游戏确认。", false);
        }
        return sent;
    };
    context.read_mutation = [](
        std::int32_t player_index, std::int32_t kind,
        std::int32_t& value, std::int32_t& aux, std::int32_t& aux2,
        std::int32_t slot) {
        return CurrentMutationValue(
            player_index, kind, value, aux, aux2, slot);
    };
    context.assign_card = [] {
        g_pocket_feedback_requested = true;
        SetText(g_controller_context.app.pocket_status, L"正在准备写入口袋槽位…");
        RequestPocketTarget(true);
        g_pocket_feedback_requested = false;
    };
    return context;
}

void RequestPocketAssign(bool spawn_near_player) {
    g_encyclopedia_status[1] = {};
    g_controller_context.encyclopedia.RequestPocketAssign(
        spawn_near_player, MakeEncyclopediaActionContext());
}

bool ReadModifierEditDouble(HWND edit, double& value) {
    return modifier_action::ReadDouble(edit, value);
}

bool ReadModifierEditInt(HWND edit, int& value) {
    return modifier_action::ReadInt(edit, value);
}


void RequestModifierPinToggle(ModifierRow row) {
    if (!ModifierRowSupportsPin(row)) return;
    const std::size_t index = ModifierRowIndex(row);
    if (index >= g_controller_context.app.modifier_rows.size()) return;
    const bool writable = IsWritablePipeSession() && g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped();
    if (!ModifierRowSupportsWrite(row, writable, g_controller_context.mutation_capabilities.load())) {
        SetModifierRowFeedback(row, L"未执行 · 当前不可固定");
        PostLog(std::wstring(ModifierRowInfo(row).label) + L"当前不可固定：" +
                ModifierRowLockReason(row, writable, g_controller_context.mutation_capabilities.load()));
        return;
    }
    if (g_controller_context.selected_player_index >= g_controller_context.game_state.player_count) {
        PostLog(std::wstring(ModifierRowInfo(row).label) + L"：当前没有可用的游戏回读。 ");
        return;
    }
    const auto& player = g_controller_context.game_state.player_states[g_controller_context.selected_player_index];
    if ((player.flags & isaac_lens::player_state_properties) == 0) {
        PostLog(std::wstring(ModifierRowInfo(row).label) + L"：当前属性回读尚不可用。 ");
        return;
    }
    const bool pin = !ModifierRowIsPinned(row, g_controller_context.selected_player_index);
    const std::uint32_t flags = pin ? isaac_lens::command_flag_pin_property
                                    : isaac_lens::command_flag_none;
    std::wstring error;
    SetModifierRowFeedback(row, pin ? L"处理中 · 正在固定" : L"处理中 · 正在取消固定");
    if (row == ModifierRow::move_speed) {
        if (!std::isfinite(player.move_speed) || player.move_speed < 0.10f ||
            player.move_speed > 5.00f) {
            PostLog(L"移速：当前属性回读不可用。 ");
            return;
        }
        const int encoded = static_cast<int>(std::lround(player.move_speed * 100.0f));
        std::uint64_t request_id = 0;
        if (!SendMutationCommand(isaac_lens::CommandType::run_set_speed,
                                 g_controller_context.selected_player_index, 0, encoded, 0, 0, flags,
                                 MutationPurpose::property_pin, 0, error, &request_id)) {
            SetModifierRowFeedback(row, L"失败 · " + error);
            PostLog(L"移速固定请求发送失败：" + error + L"。 ");
            return;
        }
        SetModifierRowFeedback(row, L"处理中 · 等待游戏回读", request_id);
    } else {
        const int kind = PropertyMutationKindForRow(row);
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (kind == 0 || !CurrentMutationValue(
                static_cast<std::int32_t>(g_controller_context.selected_player_index), kind,
                current, aux, aux2)) {
            PostLog(std::wstring(ModifierRowInfo(row).label) + L"：当前属性回读尚不可用。 ");
            return;
        }
        std::uint64_t request_id = 0;
        if (!SendMutationCommand(isaac_lens::CommandType::run_set_property,
                                 g_controller_context.selected_player_index, kind, current, 0, 0, flags,
                                 MutationPurpose::property_pin, 0, error, &request_id)) {
            SetModifierRowFeedback(row, L"失败 · " + error);
            PostLog(std::wstring(ModifierRowInfo(row).label) +
                    (pin ? L"固定" : L"取消固定") + L"请求发送失败：" + error + L"。 ");
            return;
        }
        SetModifierRowFeedback(row, L"处理中 · 等待游戏回读", request_id);
    }
    PostLog(std::wstring(ModifierRowInfo(row).label) +
            (pin ? L"正在固定当前回读值。" : L"正在取消固定，后续随游戏回算。"));
}

void HandlePinMutationResult(const isaac_lens::CommandResultPacket& packet,
                             const CommandResultDisposition& disposition) {
    if (!disposition.matched || packet.status != ERROR_SUCCESS ||
        !disposition.payload_matches) {
        return;
    }
    const auto& pending = disposition.pending;
    const bool pinned = (pending.flags & isaac_lens::command_flag_pin_property) != 0;
    if (pending.player_index >= isaac_lens::kMaxPlayers) return;
    if (pending.command == isaac_lens::CommandType::run_set_speed &&
        pending.item_id == 0) {
        g_controller_context.speed_pins[pending.player_index] = pinned;
        RequestUiRefresh(UiDirty::mutation_controls);
        return;
    }
    if (pending.command == isaac_lens::CommandType::run_restore_speed &&
        pending.item_id == 0) {
        g_controller_context.speed_pins[pending.player_index] = false;
        RequestUiRefresh(UiDirty::mutation_controls);
        return;
    }
    if (pending.command == isaac_lens::CommandType::run_set_property) {
        const int property_index = PropertyPinIndexForMutationKind(pending.item_id);
        if (property_index < 0 ||
            static_cast<std::size_t>(property_index) >= kPinnedDirectPropertyCount) return;
        g_controller_context.property_pins[pending.player_index][static_cast<std::size_t>(property_index)] = pinned;
        RequestUiRefresh(UiDirty::mutation_controls);
        return;
    }
    if (pending.command == isaac_lens::CommandType::run_restore_property) {
        const int property_index = PropertyPinIndexForMutationKind(pending.item_id);
        if (property_index < 0 ||
            static_cast<std::size_t>(property_index) >= kPinnedDirectPropertyCount) return;
        g_controller_context.property_pins[pending.player_index][static_cast<std::size_t>(property_index)] = false;
        RequestUiRefresh(UiDirty::mutation_controls);
    }
}

void RequestModifierRowAction(ModifierRow row, int direction, bool apply_edit) {
    const std::size_t index = ModifierRowIndex(row);
    if (index >= g_controller_context.app.modifier_rows.size()) return;
    const bool life_spawn_fallback = row == ModifierRow::extra_lives &&
        user_operations::LifeUsesSpawnFallback(g_controller_context.mutation_capabilities.load());
    const bool generated = mutation_rules::ModifierRowIsGeneratedResource(row) || life_spawn_fallback;
    if (!g_dispatching_user_operation) {
        const HWND edit = g_controller_context.app.modifier_rows[index].edit;
        auto inputs = CaptureOperationInputs({edit});
        inputs.row = static_cast<int>(index);
        inputs.revision = g_controller_context.modifier_drafts.entries[index].revision;
        user_operations::Operation operation;
        operation.identity = CurrentOperationIdentity(generated);
        operation.label = ModifierRowInfo(row).label;
        operation.row = static_cast<int>(index);
        operation.amount = direction;
        if (direction == 0 && !generated)
            operation.replace_key = 100 + static_cast<int>(index);
        else if (row != ModifierRow::god_mode && !generated)
            operation.merge_key = 200 + static_cast<int>(index);
        operation.execute = [row, apply_edit, life_spawn_fallback, inputs = std::move(inputs)](int delta) {
            if (row == ModifierRow::extra_lives && life_spawn_fallback !=
                    user_operations::LifeUsesSpawnFallback(g_controller_context.mutation_capabilities.load())) {
                SetQueuedRowFeedback(static_cast<int>(row), L"未执行 · 生命操作方式已变化，请重新操作");
                PostLog(L"生命操作未发送：直接修改与 1UP 底座替代的方式已变化，未重新解释原输入。");
                return;
            }
            OperationInputScope scope(inputs);
            RequestModifierRowAction(row, delta, apply_edit);
        };
        operation.cancel = [row](const std::wstring& reason) {
            SetQueuedRowFeedback(static_cast<int>(row), L"未执行 · " + reason);
            SetStateSurfaceText(std::wstring(ModifierRowInfo(row).label) + L" · 未执行：" + reason);
            PostLog(std::wstring(ModifierRowInfo(row).label) + L"：" + reason);
        };
        static_cast<void>(QueueUserOperation(std::move(operation)));
        return;
    }
    const auto* player =
        (g_controller_context.game_state.active && g_controller_context.selected_player_index < g_controller_context.game_state.player_count)
            ? &g_controller_context.game_state.player_states[g_controller_context.selected_player_index] : nullptr;
    const bool writable = IsWritablePipeSession() && g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped();
    const std::uint64_t capabilities = g_controller_context.mutation_capabilities.load();
    if (!ModifierRowSupportsWrite(row, writable, capabilities)) {
        SetModifierRowFeedback(row, L"未执行 · " +
            ModifierRowLockReason(row, writable, capabilities));
        PostLog(std::wstring(ModifierRowInfo(row).label) + L"不可修改：" +
                ModifierRowLockReason(row, writable, capabilities));
        return;
    }
    if (g_controller_context.mutation.IsBusy() || g_controller_context.mutation.CollectibleCommandPending()) {
        SetModifierRowFeedback(row, L"未执行 · 请等待当前操作回读；输入仍保留");
        return;
    }

    modifier_requests::RequestContext context;
    context.app = &g_controller_context.app;
    context.row = row;
    context.direction = direction;
    context.apply_edit = apply_edit;
    context.life_spawn_fallback = life_spawn_fallback;
    context.player_index = g_controller_context.selected_player_index;
    context.player = player;
    context.row_label = [](ModifierRow value) {
        return std::wstring(ModifierRowInfo(value).label);
    };
    context.read_text = [](HWND control) { return ControlText(control); };
    context.set_text = [row, direction, generated](HWND control, const std::wstring& text) {
        auto& drafts = g_controller_context.modifier_drafts;
        if (direction != 0 && !generated &&
            control == g_controller_context.app.modifier_rows[static_cast<std::size_t>(row)].edit &&
            drafts.entries[static_cast<std::size_t>(row)].revision == OperationInputRevision(row)) {
            const auto* current = g_controller_context.selected_player_index < g_controller_context.game_state.player_count
                ? &g_controller_context.game_state.player_states[g_controller_context.selected_player_index] : nullptr;
            drafts.Edit(row, text, ModifierRowDisplayValue(row, current));
            if (g_operation_inputs && g_operation_inputs->row == static_cast<int>(row))
                g_operation_inputs->revision = drafts.entries[static_cast<std::size_t>(row)].revision;
        }
        modifier_drafts::ControlUpdate update(drafts);
        SetOperationText(control, text);
    };
    context.post_log = [](const std::wstring& message) {
        PostLog(message);
        SetStateSurfaceText(message);
    };
    context.item_display_name = [](int item_id) { return ItemDisplayName(item_id); };
    context.read_mutation = [](std::int32_t player_index, std::int32_t kind,
                               std::int32_t& value, std::int32_t& aux,
                               std::int32_t& aux2) {
        return CurrentMutationValue(player_index, kind, value, aux, aux2);
    };
    SetModifierRowFeedback(row, L"处理中 · 等待游戏确认");
    context.send_mutation = [row, apply_edit, generated](isaac_lens::CommandType command, std::uint32_t player_index,
                               int item_id, int value, int slot, int aux,
                               std::uint32_t flags, MutationPurpose purpose,
                               std::uint64_t undo_target, std::wstring& error) {
        std::uint64_t request_id = 0;
        const bool sent = SendMutationCommand(command, player_index, item_id, value,
            slot, aux, flags, purpose, undo_target, error, &request_id);
        if (sent && (apply_edit || !generated)) {
            auto& entry = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
            entry.submitted_revision = OperationInputRevision(row);
        }
        SetModifierRowFeedback(row,
            sent ? L"处理中 · 等待游戏回读" : L"失败 · " + error,
            sent ? request_id : 0);
        return sent;
    };
    context.confirm = [](const std::wstring& text, const std::wstring& title) {
        return IsaacLensMessageBox(g_controller_context.app.window, text.c_str(), title.c_str(),
                                   MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    };
    context.begin_transaction = [row](isaac_lens::CommandType command,
                                   const std::vector<ValueMutationStep>& steps,
                                   const std::wstring& busy_message,
                                   const std::wstring& start_message) {
        if (!g_controller_context.mutation.BeginValueTransaction(
                command, g_controller_context.selected_player_index, steps,
                [] { return g_controller_context.agent.NextRequestId(); },
                busy_message, start_message)) {
            PostLog(busy_message);
            SetModifierRowFeedback(row, L"未执行 · " + busy_message);
            return false;
        }
        SetModifierRowFeedback(row, L"处理中 · 正在写入并回读");
        auto& entry = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
        entry.submitted_revision = OperationInputRevision(row);
        {
            std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
            g_controller_context.modifier_feedback_transaction_active = true;
        }
        PostLog(start_message);
        SendNextValueTransactionStep();
        return true;
    };
    context.request_resource = [] {
        MarkModifierFeedbackTransaction(true);
        RequestResourceTargets();
    };
    context.request_health = [row] {
        MarkModifierFeedbackTransaction(true);
        RequestHealthTargets();
        if (g_controller_context.mutation.IsBusy()) {
            auto& draft = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
            draft.submitted_revision = OperationInputRevision(row);
        }
    };
    const auto mark_submitted_input = [row] {
        bool submitted = g_controller_context.mutation.IsBusy();
        if (!submitted) {
            std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
            submitted = g_controller_context.modifier_feedback_row == static_cast<int>(row) &&
                g_controller_context.modifier_feedback_request_id != 0;
        }
        if (submitted) {
            auto& entry = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
            entry.submitted_revision = OperationInputRevision(row);
        } else {
            MarkModifierFeedbackTransaction(false);
        }
    };
    context.request_speed = [mark_submitted_input] {
        MarkModifierFeedbackTransaction(true);
        RequestSpeedTarget();
        mark_submitted_input();
    };
    context.request_charge = [mark_submitted_input] {
        MarkModifierFeedbackTransaction(true);
        RequestChargeTarget();
        mark_submitted_input();
    };
    context.request_life = [mark_submitted_input] {
        MarkModifierFeedbackTransaction(true);
        RequestLifeTarget();
        mark_submitted_input();
    };
    context.request_trinket = [row] {
        MarkModifierFeedbackTransaction(true);
        RequestTrinketTarget();
        if (g_controller_context.mutation.IsBusy()) {
            auto& draft = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
            draft.submitted_revision = OperationInputRevision(row);
        }
    };
    context.request_pocket = [row](bool card) {
        MarkModifierFeedbackTransaction(true);
        RequestPocketTarget(card);
        if (g_controller_context.mutation.IsBusy()) {
            auto& draft = g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)];
            draft.submitted_revision = OperationInputRevision(row);
        }
    };
    context.toggle_god_mode = [] {
        MarkModifierFeedbackTransaction(true);
        RequestToggleGodMode();
    };
    context.current_god_mode = [] {
        return g_controller_context.god_mode_active.load();
    };

    const bool handled = modifier_requests::Handle(context);
    const bool pending = g_controller_context.mutation.IsBusy();
    // Invalid input, unchanged targets and dismissed confirmations never
    // start a transaction. Do not leave a display-only owner protected forever.
    if (!pending) MarkModifierFeedbackTransaction(false);
    if (!handled) {
        SetModifierRowFeedback(row, L"未执行 · 当前协议没有安全写入接口");
        PostLog(std::wstring(ModifierRowInfo(row).label) +
                L"目前为只读项目，当前协议没有安全 setter。");
    } else if (!pending &&
               ModifierRowFeedback(row).rfind(L"处理中", 0) == 0) {
        SetModifierRowFeedback(row, L"未执行 · 无需修改或输入无效，详见历史");
    }
}

void RequestModifierPinOrAction(ModifierRow row) {
    if (mutation_rules::ModifierRowSupportsActions(row)) {
        ShowEquipmentActionMenu(row);
    } else {
        RequestModifierPinToggle(row);
    }
}

void ShowEquipmentActionMenu(ModifierRow row) {
    const std::size_t index = ModifierRowIndex(row);
    if (index >= g_controller_context.app.modifier_rows.size()) return;
    const bool active = row >= ModifierRow::active_slot_one && row <= ModifierRow::active_slot_three;
    const bool trinket = row >= ModifierRow::trinket_slot_one && row <= ModifierRow::trinket_slot_two;
    const bool card = row >= ModifierRow::card_slot_one && row <= ModifierRow::card_slot_two;
    const bool pill = row >= ModifierRow::pill_slot_one && row <= ModifierRow::pill_slot_two;
    if (!active && !trinket && !card && !pill) return;

    struct MenuOption {
        UINT id;
        const wchar_t* label;
        bool enabled = false;
        EquipmentActionPacket packet;
    };
    std::array<MenuOption, 4> options{};
    int option_count = 0;
    if (active) {
        options[option_count++] = {kEquipmentMenuUse, L"使用当前主动道具"};
        options[option_count++] = {kEquipmentMenuFullCharge, L"充满当前主动道具"};
        options[option_count++] = {kEquipmentMenuClear, L"清空当前主动道具槽"};
    } else if (trinket) {
        options[option_count++] = {kEquipmentMenuDrop, L"丢到角色脚边"};
        options[option_count++] = {kEquipmentMenuClear, L"清空当前饰品槽"};
    } else {
        options[option_count++] = {kEquipmentMenuUse,
            card ? L"使用当前卡牌" : L"使用当前胶囊"};
        options[option_count++] = {kEquipmentMenuDrop, L"丢到角色脚边"};
        options[option_count++] = {kEquipmentMenuClear,
            card ? L"清空当前卡牌槽" : L"清空当前胶囊槽"};
    }
    bool any_available = false;
    std::wstring first_reason;
    for (int option_index = 0; option_index < option_count; ++option_index) {
        std::wstring reason;
        options[option_index].enabled = PrepareEquipmentAction(
            row, options[option_index].id, options[option_index].packet, reason);
        any_available = any_available || options[option_index].enabled;
        if (first_reason.empty() && !reason.empty()) first_reason = reason;
    }
    if (!any_available) {
        PostLog(L"装备操作暂不可用：" +
                (first_reason.empty() ? std::wstring(L"当前槽位不可操作。")
                                      : first_reason));
        return;
    }

    const std::uint64_t menu_session_id =
        g_controller_context.agent.ActiveSessionId();
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) return;
    std::vector<std::wstring> labels;
    labels.reserve(option_count);
    for (int i = 0; i < option_count; ++i) {
        labels.emplace_back(options[i].label);
        MENUITEMINFOW item{sizeof(item)};
        item.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_DATA;
        item.fType = MFT_OWNERDRAW;
        item.fState = options[i].enabled ? MFS_ENABLED : MFS_DISABLED;
        item.wID = options[i].id;
        item.dwItemData = reinterpret_cast<ULONG_PTR>(labels.back().c_str());
        InsertMenuItemW(menu, static_cast<UINT>(i), TRUE, &item);
    }
    MENUINFO menu_info{sizeof(menu_info)};
    menu_info.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    menu_info.hbrBack = CreateSolidBrush(kColorPanel);
    SetMenuInfo(menu, &menu_info);
    RECT rect{};
    GetWindowRect(g_controller_context.app.modifier_rows[index].pin, &rect);
    const int selected = static_cast<int>(TrackPopupMenuEx(menu,
        TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, rect.left, rect.bottom,
        g_controller_context.app.window, nullptr));
    DeleteObject(menu_info.hbrBack);
    DestroyMenu(menu);
    if (selected == 0) return;
    const auto chosen = std::find_if(options.begin(), options.begin() + option_count,
        [selected](const MenuOption& value) { return static_cast<int>(value.id) == selected; });
    if (chosen == options.begin() + option_count || !chosen->enabled) return;
    RequestEquipmentAction(row, chosen->id, menu_session_id, &chosen->packet);
}

void ApplyModifierCategory() {
    modifier_ui::ApplyCategory(g_controller_context.app, g_controller_context.ui_runtime.modifier_category, g_controller_context.layout_batch_active,
        [](HWND window) { LayoutControls(window); });
}

void RequestQuickResourceChange(std::size_t index, int delta) {
    if (index >= g_controller_context.app.quick_resource_edits.size()) return;
    // Relative intent, evaluated against the next confirmed snapshot. Do not
    // submit stale absolute targets for all three resources on every click.
    RequestModifierRowAction(index == 0 ? ModifierRow::coins :
        index == 1 ? ModifierRow::bombs : ModifierRow::keys, delta, false);
}

void RequestQuickResourceTargets() {
    std::array<int, 3> values{};
    for (std::size_t index = 0; index < values.size(); ++index) {
        wchar_t buffer[16]{};
        GetWindowTextW(g_controller_context.app.quick_resource_edits[index], buffer, static_cast<int>(std::size(buffer)));
        wchar_t* end = nullptr;
        const long parsed = wcstol(buffer, &end, 10);
        if (end == buffer || *end != L'\0') {
            PostLog(L"资源快捷输入未应用：请填写硬币、炸弹、钥匙三个整数。");
            return;
        }
        values[index] = std::clamp(static_cast<int>(parsed), 0, index == 0 ? 999 : 99);
    }
    SetText(g_controller_context.app.resource_edit, std::to_wstring(values[0]) + L", " +
        std::to_wstring(values[1]) + L", " + std::to_wstring(values[2]));
    RequestResourceTargets();
}

void RefreshEnemyResults() {
    g_controller_context.encyclopedia.RefreshEnemies(MakeEncyclopediaViewContext());
}

void ShowEnemyDetails(std::size_t index) {
    g_controller_context.encyclopedia.ShowEnemyDetails(index, MakeEncyclopediaViewContext());
    const auto& entries = g_controller_context.encyclopedia.Enemies();
    if (index < entries.size()) RecordLibraryVisit({library_collection::Kind::enemy,
        entries[index].type, entries[index].variant, entries[index].subtype});
}

void OpenSelectedEnemyWiki() {
    g_controller_context.encyclopedia.OpenSelectedEnemyWiki(MakeEncyclopediaViewContext());
}

void RequestSpawnSelectedEnemy() {
    g_encyclopedia_status[0] = {};
    g_controller_context.encyclopedia.RequestSpawnSelectedEnemy(
        MakeEncyclopediaActionContext(), false);
}

void RequestSpawnSelectedEnemyFriendly() {
    g_encyclopedia_status[0] = {};
    g_controller_context.encyclopedia.RequestSpawnSelectedEnemy(
        MakeEncyclopediaActionContext(), true);
}

void RequestSpawnRandomEnemy() {
    const auto& results = g_controller_context.encyclopedia.EnemyResults();
    const auto& all_enemies = g_controller_context.encyclopedia.Enemies();
    if (results.empty() || all_enemies.empty()) {
        PostLog(L"随机刷怪未开始：当前筛选结果为空，请放宽筛选条件。");
        SetText(g_controller_context.app.enemy_status, L"当前列表为空 · 无法随机刷怪");
        return;
    }
    static std::mt19937 rng{static_cast<std::uint32_t>(GetTickCount64() ^ 0x5A3C9E1Du)};
    std::uniform_int_distribution<std::size_t> dist(0, results.size() - 1);
    const std::size_t row = dist(rng);
    const std::size_t enemy_index = results[row];
    if (enemy_index >= all_enemies.size()) return;
    if (g_controller_context.app.enemy_list != nullptr) {
        SendMessageW(g_controller_context.app.enemy_list, LB_SETCURSEL,
                     static_cast<WPARAM>(row), 0);
    }
    ShowEnemyDetails(enemy_index);
    RequestSpawnSelectedEnemy();
}

const ItemMetadata* FindItemMetadata(int item_id) {
    return g_controller_context.item_library.FindMetadata(item_id);
}

void InitializeSearchFilters(HWND window) {
    item_library_controls::CreateSearchFilterControls(
        g_controller_context.app, window, g_controller_context.dpi, g_controller_context.ui_runtime.body_font, g_controller_context.ui_runtime.small_font);
}

void RebuildSearchIndex() {
    g_controller_context.item_library.RebuildSearchIndex();
    g_controller_context.ui_runtime.icon_warmup_cursor = 0;
    if (g_controller_context.app.window != nullptr && !g_controller_context.item_library.SearchIndex().empty()) {
        SetTimer(g_controller_context.app.window, kTimerIconWarmup, 80, nullptr);
    }
}

int SelectedListItemId(HWND list) {
    return item_library_controls::SelectedItemId(g_controller_context.app, g_controller_context.item_library.SearchResultIds(), list);
}

std::wstring ControlText(HWND control) {
    if (control == nullptr) return L"";
    if (g_operation_inputs != nullptr) {
        const auto captured = g_operation_inputs->texts.find(control);
        if (captured != g_operation_inputs->texts.end()) return captured->second;
    }
    const int length = GetWindowTextLengthW(control);
    if (length <= 0) return L"";
    std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(length));
    return value;
}

OperationInputs CaptureOperationInputs(std::initializer_list<HWND> controls) {
    OperationInputs captured;
    for (HWND control : controls) if (control) captured.texts.emplace(control, ControlText(control));
    captured.pocket_feedback = g_pocket_feedback_requested;
    return captured;
}

std::uint64_t OperationInputRevision(ModifierRow row) {
    if (g_operation_inputs && g_operation_inputs->row == static_cast<int>(row))
        return g_operation_inputs->revision;
    return g_controller_context.modifier_drafts.entries[static_cast<std::size_t>(row)].revision;
}

void SetOperationText(HWND control, const std::wstring& text) {
    if (g_operation_inputs) {
        g_operation_inputs->texts[control] = text;
        const int row = g_operation_inputs->row;
        if (row >= 0 && control == g_controller_context.app.modifier_rows[row].edit &&
            g_controller_context.modifier_drafts.entries[row].revision != g_operation_inputs->revision)
            return; // Never replace a newer edit while an older intent starts.
    }
    SetText(control, text);
}

user_operations::Identity CurrentOperationIdentity(bool room_bound) {
    const auto& c = g_controller_context;
    return {c.agent.ActiveSessionId(), c.run_generation, c.selected_player_index,
        c.game_state.stage, c.game_state.stage_type, c.game_state.room_index, room_bound};
}

void SetQueuedRowFeedback(int row, const std::wstring& text) {
    if (row < 0 || row >= static_cast<int>(kModifierRowCount)) return;
    // Do not rebind the single in-flight feedback request to a waiting row.
    std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
    g_controller_context.modifier_row_feedback[row] = text;
    g_controller_context.modifier_row_feedback_until[row] = GetTickCount64() + 20000;
    RequestUiRefresh(UiDirty::mutation_controls);
    EnsureMutationWatchTimer();
}

bool QueueUserOperation(user_operations::Operation operation) {
    auto gate = CurrentWriteGateContext();
    gate.state_refresh_pending = false;
    gate.snapshot_usable = true; // Acceptance only. Pump rechecks the strict gate.
    WriteGateRequirement requirement;
    requirement.require_inventory = true;
    requirement.require_player = true;
    const auto acceptance = EvaluateWriteGate(gate, requirement);
    if (!acceptance.allowed || !gate.inventory_active ||
        g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers) {
        const auto reason = !acceptance.allowed ? acceptance.reason : L"等待当前玩家同步";
        if (operation.cancel) operation.cancel(reason);
        return false;
    }
    operation.queued_at = GetTickCount64();
    const auto row = operation.row;
    const auto label = operation.label;
    const auto receipt = g_user_operations.Push(std::move(operation));
    if (receipt == user_operations::Receipt::full) {
        SetQueuedRowFeedback(row, L"未执行 · 待处理操作已满");
        SetStateSurfaceText(label + L" · 未接收：待处理操作已满，请稍后操作");
        PostLog(label + L"未接收：已有 32 项待处理，请稍后操作。");
        return false;
    }
    SetQueuedRowFeedback(row, receipt == user_operations::Receipt::replaced
        ? L"已排队 · 按最新输入修改" : L"已排队");
    SetStateSurfaceText(label + L" · 已接收，等待执行 · 待处理 " +
        std::to_wstring(g_user_operations.Size()) + L" 项");
    SetTimer(g_controller_context.app.window, kTimerUserOperations, 50, nullptr);
    PostMessageW(g_controller_context.app.window, kMessageUserOperations, 0, 0);
    return true;
}

void CancelQueuedUserOperations(const std::wstring& reason) {
    g_user_operations.CancelAll(reason);
    g_operation_snapshot_barrier = 0;
    g_operation_refresh_due = 0;
    g_deferred_state_refresh = false;
    KillTimer(g_controller_context.app.window, kTimerUserOperations);
}

void PumpUserOperations() {
    if (g_dispatching_user_operation) return;
    if (g_controller_context.mutation.CommandsStopped()) {
        CancelQueuedUserOperations(L"修改已停止，未发送后续操作");
        return;
    }
    const auto identity = CurrentOperationIdentity();
    while (!g_user_operations.Empty()) {
        const auto& front = g_user_operations.Front();
        const bool changed = !front.identity.Matches(identity) ||
            !g_controller_context.game_state.active ||
            g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers;
        const bool expired = user_operations::Queue::Expired(front.queued_at, GetTickCount64());
        if (!changed && !expired) break;
        auto cancelled = g_user_operations.Take();
        if (cancelled.cancel) cancelled.cancel(changed
            ? L"局次、玩家或房间已变化，本次未发送" : L"等待超过 15 秒，本次未发送；输入仍保留");
    }
    if (g_user_operations.Empty()) {
        // Both an initially empty queue and a drained/cancelled queue must
        // deliver the manual refresh accepted while a write was in flight.
        if (g_controller_context.mutation.IsBusy() ||
            g_controller_context.mutation.CollectibleCommandPending()) return;
        if (g_deferred_state_refresh) {
            g_deferred_state_refresh = false;
            std::wstring error;
            if (!SendStateRefreshRequest(error))
                PostLog(L"排队的状态同步未发送：" + error);
            if (g_deferred_state_refresh) return;
        }
        // A finished mutation may precede its inventory snapshot. Retain the
        // barrier until a newer snapshot, so the next delta never uses old data.
        if (g_controller_context.game_state.snapshot_sequence > g_operation_snapshot_barrier) {
            g_operation_snapshot_barrier = 0;
            g_operation_refresh_due = 0;
        }
        KillTimer(g_controller_context.app.window, kTimerUserOperations);
        return;
    }
    if (g_controller_context.mutation.IsBusy() ||
        g_controller_context.mutation.CollectibleCommandPending()) return;
    const auto gate = CurrentWriteGateContext();
    WriteGateRequirement requirement;
    requirement.require_inventory = true;
    requirement.require_player = true;
    const auto write = EvaluateWriteGate(gate, requirement);
    if (!write.allowed || (g_operation_snapshot_barrier != 0 &&
            g_controller_context.game_state.snapshot_sequence <= g_operation_snapshot_barrier)) {
        auto readiness = gate;
        readiness.state_refresh_pending = false;
        readiness.snapshot_usable = true;
        const auto ready = EvaluateWriteGate(readiness, requirement);
        if (!ready.allowed) { CancelQueuedUserOperations(ready.reason); return; }
        // A short readback wait is recoverable. One refresh at most per second,
        // and never interleave it with a transaction-owned mutation.
        if (!gate.state_refresh_pending && GetTickCount64() >= g_operation_refresh_due) {
            std::wstring error;
            static_cast<void>(SendStateRefreshRequest(error));
            g_operation_refresh_due = GetTickCount64() + 1000;
        }
        return;
    }
    auto operation = g_user_operations.Take();
    const auto sequence = g_controller_context.game_state.snapshot_sequence;
    struct DispatchScope {
        DispatchScope() { g_dispatching_user_operation = true; }
        ~DispatchScope() { g_dispatching_user_operation = false; }
    } scope;
    if (operation.execute) operation.execute(operation.amount);
    // Subsequent relative edits use the new snapshot, not the pre-click value.
    if (g_controller_context.mutation.IsBusy()) {
        g_operation_snapshot_barrier = sequence;
        g_operation_refresh_due = GetTickCount64() + 200;
        SetStateSurfaceText(operation.label + L" · 等待游戏确认" +
            (g_user_operations.Empty() ? L"" : L" · 待处理 " + std::to_wstring(g_user_operations.Size()) + L" 项"));
    }
    if (!g_user_operations.Empty())
        PostMessageW(g_controller_context.app.window, kMessageUserOperations, 0, 0);
}

ItemLibraryViewContext MakeItemLibraryViewContext() {
    ItemLibraryViewContext context;
    context.app = &g_controller_context.app;
    context.collectibles = &g_controller_context.game_state.collectibles;
    context.trinkets = &g_controller_context.trinket_catalog;
    context.player = (g_controller_context.game_state.active &&
                      g_controller_context.game_state.selected_player < g_controller_context.game_state.player_count &&
                      g_controller_context.game_state.selected_player < isaac_lens::kMaxPlayers)
        ? &g_controller_context.game_state.player_states[g_controller_context.game_state.selected_player] : nullptr;
    context.search_filters = item_library_controls::ReadFilterOptions(g_controller_context.app);
    context.search_sort_mode = item_library_controls::ReadSortMode(g_controller_context.app);
    context.inventory_active = g_controller_context.game_state.active;
    context.game_context_available = g_controller_context.game_state.active;
    context.collectibles_available = g_controller_context.game_state.collectibles_available;
    context.stage = g_controller_context.game_state.stage;
    context.stage_type = g_controller_context.game_state.stage_type;
    context.room_type = g_controller_context.game_state.room_type;
    context.difficulty = g_controller_context.game_state.difficulty;
    context.detail_tab = g_controller_context.detail_tab;
    context.selected_item_id = &g_controller_context.selected_item_id;
    context.rich_edit_module = g_controller_context.rich_edit_module;
    for (const auto& fav : g_library_collection.Favorites()) {
        if (fav.kind == library_collection::Kind::item && fav.id > 0) {
            context.favorite_item_ids.insert(fav.id);
        }
    }
    for (int id : g_controller_context.app.batch_basket_items) {
        if (id > 0) context.basket_item_ids.insert(id);
    }
    context.field_color = kColorField;
    context.text_color = kColorText;
    context.post_log = [](const std::wstring& message) { PostLog(message); };
    context.copy_to_clipboard = [](const std::wstring& text, std::wstring& error) {
        return CopyUnicodeTextToClipboard(text, error);
    };
    context.range_display = [](float value) { return TearRangeDisplayValue(value); };
    context.detail_presence_changed = [] {
        RequestUiRefresh(UiDirty::visibility | UiDirty::layout);
    };
    return context;
}

void ShowItemDetails(int item_id) {
    g_controller_context.item_library.ShowItemDetails(item_id, MakeItemLibraryViewContext());
    SetControlEnabled(g_controller_context.app.detail_back, g_item_navigation.CanGoBack());
    if (item_id > 0) RecordLibraryVisit({library_collection::Kind::item, item_id});
}

void RecordLibraryVisit(const library_collection::Key& key) {
    static library_collection::VisitRetryGate retry;
    static std::wstring last_error;
    const auto now = GetTickCount64();
    if (!retry.ShouldAttempt(key, g_library_collection.Path(), now)) return;
    std::wstring error;
    const bool saved = g_library_collection.RecordVisit(key, error);
    retry.Complete(saved, now);
    if (!saved) {
        if (!error.empty() && error != last_error) PostLog(L"最近浏览未保存：" + error);
        last_error = std::move(error);
    } else last_error.clear();
}

void SetEncyclopediaFeedbackStatus(HWND control, const std::wstring& text, bool final) {
    const std::size_t index = control == g_controller_context.app.enemy_status ? 0 : 1;
    g_encyclopedia_status[index] = {control, text, GetTickCount64() + (final ? 10000 : 30000)};
    SetText(control, text);
    EnsureMutationWatchTimer();
}

void NavigateBackItem() {
    const auto location = g_item_navigation.Pop();
    if (!location) return;
    g_controller_context.detail_tab = location->tab;
    g_item_navigation_updating = true;
    SetText(g_controller_context.app.detail_search, location->detail_search);
    g_item_navigation_updating = false;
    ShowItemDetails(location->item_id);
    item_navigation::Restore(g_controller_context.app.item_details, *location);
}

void CopySelectedSourceUrl() {
    g_controller_context.item_library.CopySelectedSourceUrl(MakeItemLibraryViewContext());
}

void UpdateQuickCollectionFilterButtons() {
    const HWND window = g_controller_context.app.window;
    if (window == nullptr) return;
    std::size_t fav_count = 0;
    for (const auto& fav : g_library_collection.Favorites()) {
        if (fav.kind == library_collection::Kind::item && fav.id > 0) ++fav_count;
    }
    const std::size_t basket_count = g_controller_context.app.batch_basket_items.size();
    if (const HWND fav_btn = GetDlgItem(window, id_quick_fav_filter)) {
        SetText(fav_btn, L"★ 收藏(" + std::to_wstring(fav_count) + L")");
        InvalidateRect(fav_btn, nullptr, FALSE);
    }
    if (const HWND basket_btn = GetDlgItem(window, id_quick_basket_filter)) {
        SetText(basket_btn, L"🛒 清单(" + std::to_wstring(basket_count) + L")");
        InvalidateRect(basket_btn, nullptr, FALSE);
    }
}

void ToggleQuickCollectionFilter(int owned_target) {
    auto& app = g_controller_context.app;
    const HWND owned_combo = app.search_filters[4];
    const HWND quality_combo = app.search_filters[0];
    if (owned_combo == nullptr) return;
    const LRESULT current_owned = SendMessageW(owned_combo, CB_GETCURSEL, 0, 0);
    const LRESULT current_quality = quality_combo != nullptr
        ? SendMessageW(quality_combo, CB_GETCURSEL, 0, 0) : 0;
    const bool already_active =
        (owned_target == 3 && (current_owned == 3 || current_quality == 7)) ||
        (owned_target == 4 && (current_owned == 4 || current_quality == 8));
    if (already_active) {
        SendMessageW(owned_combo, CB_SETCURSEL, 0, 0);
        if (quality_combo != nullptr && (current_quality == 7 || current_quality == 8)) {
            SendMessageW(quality_combo, CB_SETCURSEL, 0, 0);
        }
        SetStateSurfaceText(L"已取消快捷筛选，恢复显示全部道具");
    } else {
        SendMessageW(owned_combo, CB_SETCURSEL, static_cast<WPARAM>(owned_target), 0);
        if (quality_combo != nullptr && (current_quality == 7 || current_quality == 8)) {
            SendMessageW(quality_combo, CB_SETCURSEL, 0, 0);
        }
        SetStateSurfaceText(owned_target == 3
            ? L"当前仅显示「★ 已收藏」道具（再次点击可取消）"
            : L"当前仅显示「🛒 批量清单」道具（再次点击可取消）");
    }
    UpdateQuickCollectionFilterButtons();
    RequestUiRefresh(UiDirty::search_results);
}

void RefreshSearchResults() {
    g_controller_context.item_library.RefreshSearchResults(MakeItemLibraryViewContext());
    UpdateQuickCollectionFilterButtons();
}

void ShowLibraryTools() {
    g_library_fit_dialog.Show(g_controller_context.app.window,
        &g_controller_context.item_library, [] {
            auto context = MakeItemLibraryViewContext();
            context.inventory_active = context.inventory_active && CurrentWriteGateContext().snapshot_usable;
            context.game_context_available = context.inventory_active && context.game_context_available;
            if (!context.inventory_active) context.player = nullptr;
            return context;
        },
        g_controller_context.selected_item_id, g_controller_context.ui_runtime.body_font,
        g_controller_context.ui_runtime.small_font, g_controller_context.dpi,
        [] { RequestUiRefresh(UiDirty::search_results); },
        [](int item_id) { ShowItemDetails(item_id); });
}

void RefreshHistoryView() {
    if (g_controller_context.app.history_list == nullptr) return;
    const isaac_lens::controller::history::HistoryEntries entries =
        g_controller_context.mutation.HistorySnapshot();
    const isaac_lens::controller::history::FormatCallbacks callbacks{
        [](int item_id) { return ItemDisplayName(item_id); },
        [](int value) { return TrinketDisplayLabel(value); },
        [](int kind) { return MutationValueLabel(kind); },
    };
    const auto lines = isaac_lens::controller::history::FormatEntries(entries, callbacks);
    std::vector<isaac_lens::controller::ui::StableListRow> rows;
    rows.reserve(lines.size());
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const LPARAM identity = entries.empty() || index >= entries.size()
            ? LB_ERR
            : static_cast<LPARAM>(
                entries[entries.size() - index - 1].request_id);
        rows.push_back({lines[index], identity});
    }
    if (isaac_lens::controller::ui::ApplyStableListRowsChecked(
        g_controller_context.app.history_list, rows) ==
        isaac_lens::controller::ui::StableListUpdate::failed) {
        SetControlEnabled(g_controller_context.app.history_undo, false);
        return;
    }
    UpdateHistoryUndoControl();
}

void RefreshGameEvents() {
    AppState& app = g_controller_context.app;
    if (app.game_event_list == nullptr) return;

    auto next_results =
        g_controller_context.game_event_tracker.Filtered(
            g_controller_context.game_event_filter);
    const auto& events = g_controller_context.game_event_tracker.Events();
    std::vector<isaac_lens::controller::ui::StableListRow> rows;
    rows.reserve(next_results.size());
    for (std::size_t index : next_results) {
        if (index >= events.size()) continue;
        rows.push_back({game_events::FormatEventLine(events[index]),
                        static_cast<LPARAM>(events[index].id)});
    }
    if (isaac_lens::controller::ui::ApplyStableListRowsChecked(app.game_event_list, rows) ==
        isaac_lens::controller::ui::StableListUpdate::failed) {
        SetText(app.game_event_status, L"事件列表未更新，请重新切换筛选。");
        return;
    }
    g_controller_context.game_event_results = std::move(next_results);

    std::wstring status;
    if (events.empty()) {
        status = L"等待真实状态变化；首次连接只建立基线。";
    } else {
        status = L"本局事件 " + std::to_wstring(events.size()) +
            L" 条 · 当前显示 " + std::to_wstring(rows.size()) +
            L" 条 · 双击道具事件查看资料";
    }
    SetText(app.game_event_status, status);
    SetControlEnabled(app.game_event_clear, !events.empty());
}

void ShowGameEvent(std::uint32_t event_id, bool open_details) {
    const auto* found = g_controller_context.game_event_tracker.FindById(event_id);
    if (found == nullptr) {
        SetText(g_controller_context.app.game_event_status,
                L"这条事件已移出记录范围，请重新选择当前列表中的事件。");
        return;
    }
    const auto event = *found;
    SetText(g_controller_context.app.game_event_status,
            L"选中：" + game_events::FormatEventLine(event));
    if (!open_details) return;
    if (event.item_id <= 0) {
        SetText(g_controller_context.app.game_event_status,
                L"选中：" + game_events::FormatEventLine(event) +
                L" · 此事件没有可打开的道具资料");
        return;
    }
    ActivatePage(g_controller_context.app.window, PageId::library);
    ShowItemDetails(event.item_id);
}

void ClearGameEvents() {
    g_controller_context.game_event_tracker.Clear();
    g_controller_context.game_event_results.clear();
    g_controller_context.selected_game_event_id = 0;
    RefreshGameEvents();
}


void RefreshRecommendations() {
    g_controller_context.item_library.RefreshRecommendations(MakeItemLibraryViewContext());
}

void RefreshOwnedItems() {
    const auto view = MakeItemLibraryViewContext();
    if (view.player != nullptr) for (const auto& entry : g_controller_context.trinket_catalog.Entries()) {
        if (!entry.image.empty() && !isaac_lens::trinket_inventory::Description(*view.player, entry.id).empty())
            static_cast<void>(PickupImage(entry.image));
    }
    g_controller_context.item_library.RefreshOwnedItems(MakeItemLibraryViewContext());
}

void ClearPendingPlayerSelection() {
    g_controller_context.pending_player_selection = isaac_lens::kMaxPlayers;
    g_controller_context.pending_player_session = 0;
    g_controller_context.pending_player_request = 0;
    g_controller_context.pending_player_sequence = 0;
    g_controller_context.pending_player_accepted = false;
    g_controller_context.pending_player_snapshot.reset();
}

void StopUnconfirmedMutationWorkflow(const std::wstring& reason) {
    CancelQueuedUserOperations(L"结果无法确认，已取消未发送操作");
    // A mismatched result (or a changed run during restoration) is not a
    // normal command failure: neither its success nor a rollback is trusted.
    g_controller_context.mutation.SetCommandsStopped(true);
    static_cast<void>(g_controller_context.mutation.CancelActiveOperations());
    g_controller_context.mutation.ClearUndoState();
    g_controller_context.reported_progress_request = 0;
    if (g_controller_context.modifier_drafts.batch_active) FinishModifierDrafts(false);
    for (auto& draft : g_controller_context.modifier_drafts.entries)
        draft.submitted_revision = 0;
    if (g_controller_context.test_checkpoint_state.restore_phase != test_checkpoint::RestorePhase::idle)
        FinishTestCheckpointRestore(false, reason);
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        const int row = g_controller_context.modifier_feedback_row;
        if (row >= 0 && row < static_cast<int>(kModifierRowCount)) {
            g_controller_context.modifier_row_feedback[row] = L"结果未确认 · 已停止后续操作";
            g_controller_context.modifier_row_feedback_until[row] = GetTickCount64() + 30000;
        }
        g_controller_context.modifier_feedback_request_id = 0;
        g_controller_context.modifier_feedback_transaction_active = false;
    }
    if (g_encyclopedia_feedback.request != 0) {
        SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status,
            L"结果未确认，已停止后续操作；请核对游戏并重新连接。");
        g_encyclopedia_feedback = {};
    }
    SetText(g_controller_context.app.loadout_status,
        reason + L"\r\n未继续发送或自动回滚；已执行部分不会自动撤销，请核对游戏后重新连接。");
    PostResultLog(reason + L"；已停止后续修改与自动回滚，请核对游戏后重新连接。",
                  LogSeverity::warning);
    RequestUiRefresh(UiDirty::history | UiDirty::mutation_controls);
}

void RetireRunDependentPages() {
    // A pipe can survive a restart. Modal loadout previews must bind to this
    // explicit run boundary as well as the connection/player identity.
    ++g_controller_context.run_generation;
    CancelQueuedUserOperations(L"局次已变化，已取消未发送操作");
    SetStateSurfaceText(L"局次或连接已变化 · 未发送操作已停止，请重新选择目标");
    // These pages own queues between mutation requests. An idle mutation
    // service therefore does not mean that their old run has no pending work.
    boss_practice_live_panel::NotifyRunBoundary();
    teleport_panel::NotifyRunBoundary(g_controller_context.app.teleport_panel);
}

void ApplyInventorySnapshot(const InventorySnapshot& snapshot) {
    const auto active_session = g_controller_context.agent.ActiveSessionId();
    const bool last_closed = active_session == 0 && !snapshot.active &&
        snapshot.session_id != 0 &&
        snapshot.session_id == g_controller_context.agent.LastClosedSessionId();
    if (snapshot.session_id != 0 && snapshot.session_id != active_session && !last_closed)
        return;
    const auto& previous = g_controller_context.game_state;
    if (snapshot.snapshot_sequence != 0 && previous.snapshot_sequence != 0 &&
        snapshot.session_id == previous.session_id &&
        snapshot.snapshot_sequence <= previous.snapshot_sequence) return;
    const bool run_time_rewound = snapshot.run_time_rewound ||
        (snapshot.active && previous.active && snapshot.session_id == previous.session_id &&
         (snapshot.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
         (previous.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
         snapshot.frame_count < previous.frame_count);
    if (run_time_rewound || (previous.active && !snapshot.active) ||
        (previous.session_id != 0 && snapshot.session_id != previous.session_id))
        RetireRunDependentPages();
    if (run_time_rewound && g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers) {
        StopUnconfirmedMutationWorkflow(L"切换玩家期间游戏时间已回退，请重新确认当前局");
        ClearPendingPlayerSelection();
    }
    if (g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers) {
        if (!snapshot.active || active_session != g_controller_context.pending_player_session) {
            ClearPendingPlayerSelection();
        } else if (snapshot.session_id == g_controller_context.pending_player_session &&
                   snapshot.snapshot_sequence > g_controller_context.pending_player_sequence &&
                   snapshot.selected_player_index == g_controller_context.pending_player_selection) {
            ClearPendingPlayerSelection();
            PostLog(L"游戏已确认切换到玩家 " +
                std::to_wstring(snapshot.selected_player_index + 1) + L"。");
            RequestUiRefresh(UiDirty::mutation_controls);
        } else if (g_controller_context.pending_player_accepted &&
                   snapshot.session_id == g_controller_context.pending_player_session &&
                   snapshot.snapshot_sequence > g_controller_context.pending_player_sequence &&
                   g_controller_context.pending_player_selection >= snapshot.player_count) {
            ClearPendingPlayerSelection();
            PostLog(L"目标玩家已离场，已同步游戏实际选中的玩家；请重新选择目标。");
            RequestUiRefresh(UiDirty::mutation_controls);
        } else {
            // Already-queued snapshots still describe the old target. Do not
            // roll back the selector or unlock commands against its inventory.
            if (snapshot.session_id == g_controller_context.pending_player_session &&
                snapshot.snapshot_sequence > g_controller_context.pending_player_sequence &&
                (!g_controller_context.pending_player_snapshot || snapshot.snapshot_sequence >
                    g_controller_context.pending_player_snapshot->snapshot_sequence))
                g_controller_context.pending_player_snapshot = std::make_unique<InventorySnapshot>(snapshot);
            return;
        }
    }
    const bool had_checkpoint = g_controller_context.test_checkpoint_state.valid;
    const bool checkpoint_was_restoring =
        g_controller_context.test_checkpoint_state.restore_phase != test_checkpoint::RestorePhase::idle;
    if (run_time_rewound || !snapshot.active) {
        g_controller_context.mutation.ExpireHistoryUndo();
        RequestUiRefresh(UiDirty::history | UiDirty::mutation_controls);
    }
    if (run_time_rewound) test_checkpoint::Clear(g_controller_context.test_checkpoint_state);
    test_checkpoint::SynchronizeSession(
        g_controller_context.test_checkpoint_state,
        snapshot.session_id, snapshot.active, snapshot.context_flags, snapshot.frame_count);
    if (run_time_rewound && g_controller_context.mutation.IsBusy()) {
        StopUnconfirmedMutationWorkflow(L"游戏时间已回退，旧局未完成的修改流程已终止");
    } else if (had_checkpoint && !g_controller_context.test_checkpoint_state.valid) {
        if (checkpoint_was_restoring)
            StopUnconfirmedMutationWorkflow(L"恢复点所属局内状态已失效，旧恢复流程已终止");
        else
            PostLog(L"恢复点所属局内状态已变化，已清除旧恢复点。");
        RequestUiRefresh(UiDirty::mutation_controls);
    }
    InventoryPresentationContext context;
    context.game_state = &g_controller_context.game_state;
    context.agent = &g_controller_context.agent;
    context.synchronize_pins = [&snapshot](std::uint64_t session_id, bool active) {
        if (session_id != 0 && session_id != g_controller_context.property_pin_session_id) {
            g_controller_context.property_pins = {};
            g_controller_context.speed_pins = {};
            g_controller_context.property_pin_session_id = session_id;
        }
        if (!active) {
            g_controller_context.property_pins = {};
            g_controller_context.speed_pins = {};
        }
        if (active) {
            for (std::size_t i = 0; i < isaac_lens::kMaxPlayers; ++i) {
                const auto mask = i < snapshot.player_count ? snapshot.players[i].property_pin_mask : 0u;
                for (std::size_t bit = 0; bit < kPinnedDirectPropertyCount; ++bit)
                    g_controller_context.property_pins[i][bit] = (mask & (1u << bit)) != 0;
                g_controller_context.speed_pins[i] = (mask & (1u << 5)) != 0;
            }
        }
    };
    context.record_game_events = [](const GameStateStore& previous,
                                    const InventorySnapshot& next) {
        const game_events::Formatters formatters{
            [](int item_id) { return ItemDisplayName(item_id); },
            [](int room_type) { return RoomTypeLabel(room_type); },
            [](float value) { return TearRangeDisplayValue(value); },
        };
        return g_controller_context.game_event_tracker.Observe(
            previous, next, formatters);
    };
    context.apply_player_selector = ApplyPlayerSelector;
    context.request_refresh = RequestUiRefresh;
    isaac_lens::controller::ApplyInventorySnapshot(snapshot, context);
    // Rejected/stale snapshots must not replace a newer deferred presentation.
    if ((snapshot.session_id != 0 &&
         snapshot.session_id != g_controller_context.game_state.session_id) ||
        (snapshot.snapshot_sequence != 0 &&
         snapshot.snapshot_sequence != g_controller_context.game_state.snapshot_sequence))
        return;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        g_controller_context.pending_visual_inventory =
            std::make_unique<InventorySnapshot>(snapshot);
        g_controller_context.ui_refresh.Hold(UiDirty::player_selector);
        return;
    }
    g_controller_context.room_entity_inspector.Update(
        snapshot, g_controller_context.item_library,
        g_controller_context.encyclopedia,
        g_controller_context.pickup_catalog, g_controller_context.trinket_catalog);
}

void ApplyDeferredInventoryIfVisible(HWND window) {
    if (window == nullptr || IsIconic(window) || !g_controller_context.game_state.deferred_inventory) return;
    std::unique_ptr<InventorySnapshot> snapshot = std::move(g_controller_context.game_state.deferred_inventory);
    ApplyInventorySnapshot(*snapshot);
    RequestUiRefresh(UiDirty::mutation_controls);
}

DWORD FindTargetProcess() {
    if (g_controller_context.preferred_process_id != 0) {
        for (const auto& target : process::ListTargetProcesses(kTargetProcess))
            if (target.process_id == g_controller_context.preferred_process_id)
                return target.process_id;
        return 0; // Never silently switch a selected target to another game.
    }
    return isaac_lens::controller::process::FindTargetProcess(kTargetProcess);
}

bool GetProcessPath(DWORD process_id, std::wstring& path, std::wstring& error) {
    return isaac_lens::controller::process::GetProcessPath(process_id, path, error);
}

std::uintptr_t FindRemoteModuleBase(DWORD process_id, const wchar_t* module_name) {
    return isaac_lens::controller::process::FindRemoteModuleBase(process_id, module_name);
}

bool InjectLibrary(DWORD process_id, const std::wstring& dll_path, std::wstring& error) {
    return isaac_lens::controller::process::InjectLibrary(process_id, dll_path, error);
}

void ResetPlayerSelector() {
    ClearPendingPlayerSelection();
    g_controller_context.player_count = 0;
    g_controller_context.selected_player_index = 0;
    g_controller_context.property_pins = {};
    g_controller_context.speed_pins = {};
    g_controller_context.property_pin_session_id = 0;
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        g_controller_context.modifier_row_feedback = {};
        g_controller_context.modifier_row_feedback_until = {};
        g_controller_context.modifier_feedback_row = -1;
        g_controller_context.modifier_feedback_request_id = 0;
        g_controller_context.modifier_feedback_transaction_active = false;
    }
    test_checkpoint::Clear(g_controller_context.test_checkpoint_state);
    // A new pipe session starts its snapshot sequence from zero. Clear the
    // previous session's ordering watermark so its first valid snapshot is
    // never mistaken for a stale packet.
    g_controller_context.game_state.Reset();
    if (!g_controller_context.floating_strip.VisualsDeferred())
        g_controller_context.room_entity_inspector.Reset();
    g_controller_context.game_state.active = false;
    g_controller_context.game_state.alive_enemies = -1;
    g_controller_context.game_state.previous_room_index = -1;
    g_controller_context.god_mode_active = false;
    g_controller_context.god_mode_player = isaac_lens::kMaxPlayers;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        g_controller_context.pending_visual_inventory =
            std::make_unique<InventorySnapshot>();
        g_controller_context.ui_refresh.Hold(UiDirty::player_selector);
    } else {
        g_controller_context.pending_visual_inventory.reset();
        ApplyPlayerSelectorVisuals(InventorySnapshot{});
    }
    RequestUiRefresh(UiDirty::layout | UiDirty::mutation_controls);
}

std::wstring PlayerTypeLabel(std::int32_t player_type) {
    return isaac_lens::controller::labels::PlayerType(player_type);
}

std::wstring DifficultyLabel(std::int32_t difficulty) {
    return isaac_lens::controller::labels::Difficulty(difficulty);
}

std::wstring RoomTypeLabel(std::int32_t room_type) {
    return isaac_lens::controller::room::RoomTypeLabel(room_type);
}

std::wstring PreviousRoomLabel() {
    return isaac_lens::controller::room::PreviousRoomLabel(
        g_controller_context.game_state.context_flags, g_controller_context.game_state.previous_room_index);
}

const wchar_t* WeaponTypeLabel(int weapon_type) {
    return isaac_lens::controller::labels::WeaponType(weapon_type);
}

std::wstring WeaponMaskLabel(std::uint32_t mask) {
    return isaac_lens::controller::labels::WeaponMask(mask);
}

std::wstring FormatRunTime(std::uint32_t frame_count) {
    return isaac_lens::controller::labels::RunTime(frame_count);
}

void ApplyPlayerSelector(const InventorySnapshot& snapshot) {
    const std::uint32_t player_count = snapshot.active && snapshot.player_count <= isaac_lens::kMaxPlayers
        ? snapshot.player_count : 0;
    if (player_count == 0) {
        ResetPlayerSelector();
        return;
    }
    const std::uint32_t selected = snapshot.selected_player_index < player_count
        ? snapshot.selected_player_index : 0;
    g_controller_context.player_count = player_count;
    g_controller_context.selected_player_index = selected;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        // The inventory wrapper keeps the accepted snapshot after its model
        // update; do not copy the same payload twice on the UI thread.
        g_controller_context.ui_refresh.Hold(UiDirty::player_selector);
        return;
    }
    g_controller_context.pending_visual_inventory.reset();
    ApplyPlayerSelectorVisuals(snapshot);
}

void ApplyPlayerSelectorVisuals(const InventorySnapshot& snapshot) {
    const std::uint32_t player_count = snapshot.active &&
        snapshot.player_count <= isaac_lens::kMaxPlayers ? snapshot.player_count : 0;
    if (player_count == 0) {
        SetText(g_controller_context.app.role_text, L"角色 · 未进入游戏");
        if (g_controller_context.app.player_selector == nullptr) return;
        SendMessageW(g_controller_context.app.player_selector, CB_RESETCONTENT, 0, 0);
        SendMessageW(g_controller_context.app.player_selector, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"空闲"));
        SendMessageW(g_controller_context.app.player_selector, CB_SETCURSEL, 0, 0);
        EnableWindow(g_controller_context.app.player_selector, FALSE);
        const bool was_visible = ui::IsControlShown(g_controller_context.app.player_selector);
        ui::ShowControl(g_controller_context.app.player_selector, false);
        if (was_visible) RequestUiRefresh(UiDirty::layout);
        return;
    }
    const std::uint32_t selected = snapshot.selected_player_index < player_count
        ? snapshot.selected_player_index : 0;
    const LRESULT current_count = g_controller_context.app.player_selector == nullptr
        ? 0 : SendMessageW(g_controller_context.app.player_selector, CB_GETCOUNT, 0, 0);
    bool labels_changed = current_count != static_cast<LRESULT>(player_count);
    if (g_controller_context.app.player_selector != nullptr && !labels_changed) {
        for (std::uint32_t index = 0; index < player_count; ++index) {
            const auto& player = snapshot.players[index];
            const std::wstring expected =
                L"P" + std::to_wstring(index + 1) + L" · " +
                ((player.flags & isaac_lens::player_state_type) != 0
                    ? PlayerTypeLabel(player.player_type) : L"待识别");
            const LRESULT length = SendMessageW(g_controller_context.app.player_selector, CB_GETLBTEXTLEN,
                                                static_cast<WPARAM>(index), 0);
            if (length == CB_ERR) { labels_changed = true; break; }
            std::wstring current(static_cast<std::size_t>(length) + 1, L'\0');
            SendMessageW(g_controller_context.app.player_selector, CB_GETLBTEXT, static_cast<WPARAM>(index),
                         reinterpret_cast<LPARAM>(current.data()));
            current.resize(wcslen(current.c_str()));
            if (current != expected) { labels_changed = true; break; }
        }
    }
    if (g_controller_context.app.player_selector != nullptr &&
        labels_changed) {
        SendMessageW(g_controller_context.app.player_selector, CB_RESETCONTENT, 0, 0);
        for (std::uint32_t index = 0; index < player_count; ++index) {
            const auto& player = snapshot.players[index];
            const std::wstring label =
                L"P" + std::to_wstring(index + 1) + L" · " +
                ((player.flags & isaac_lens::player_state_type) != 0
                    ? PlayerTypeLabel(player.player_type) : L"待识别");
            SendMessageW(g_controller_context.app.player_selector, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(label.c_str()));
        }
    }
    const auto& role_state = snapshot.players[selected];
    if ((role_state.flags & isaac_lens::player_state_type) != 0) {
        SetText(g_controller_context.app.role_text, L"角色 · P" + std::to_wstring(selected + 1) + L" · " +
                PlayerTypeLabel(role_state.player_type));
    } else {
        SetText(g_controller_context.app.role_text, L"角色 · 玩家 " + std::to_wstring(selected + 1) + L"（待识别）");
    }
    if (g_controller_context.app.player_selector != nullptr) {
        if (SendMessageW(g_controller_context.app.player_selector,
                         CB_GETCURSEL, 0, 0) != static_cast<LRESULT>(selected)) {
            SendMessageW(g_controller_context.app.player_selector,
                         CB_SETCURSEL, selected, 0);
        }
        isaac_lens::controller::ui::SetControlEnabled(
            g_controller_context.app.player_selector,
            player_count > 1 && g_controller_context.agent.HasPipe());
        const bool visible = player_count > 1;
        if (ui::IsControlShown(g_controller_context.app.player_selector) != visible) {
            ui::ShowControl(g_controller_context.app.player_selector, visible);
            RequestUiRefresh(UiDirty::layout);
        }
    }
}

void PostAgentStatus(std::uint32_t status, std::uint64_t session_id = 0,
                     ULONGLONG heartbeat_milliseconds = 0) {
    g_controller_context.agent_messages.PostStatus(status, session_id, heartbeat_milliseconds);
}

void PostInactiveInventory(std::uint64_t session_id = 0) {
    g_controller_context.agent_messages.PostInactiveInventory(session_id);
}


void DispatchCommandResultOnUi(
    const isaac_lens::CommandResultPacket& packet,
    const isaac_lens::controller::agent_result::Route& result_route) {
        if (g_controller_context.pending_player_request != 0 &&
            packet.request_id == g_controller_context.pending_player_request &&
            g_controller_context.pending_player_session == g_controller_context.agent.ActiveSessionId()) {
            const bool matches = packet.command == isaac_lens::CommandType::select_player &&
                packet.player_index == static_cast<std::int32_t>(g_controller_context.pending_player_selection) &&
                packet.item_id == 0 && packet.value == 0 && packet.slot == 0 && packet.aux == 0 &&
                packet.flags == isaac_lens::command_flag_none;
            if (!matches) {
                PostLog(L"玩家切换结果与请求不一致，仍等待玩家状态确认；可断开重连后重新选择。");
            } else if (packet.status == ERROR_SUCCESS) {
                g_controller_context.pending_player_accepted = true;
                if (g_controller_context.pending_player_snapshot &&
                    g_controller_context.pending_player_selection >=
                        g_controller_context.pending_player_snapshot->player_count) {
                    auto snapshot = std::move(g_controller_context.pending_player_snapshot);
                    ApplyInventorySnapshot(*snapshot);
                }
            } else if (packet.status != ERROR_SUCCESS && packet.status != ERROR_IO_PENDING) {
                auto snapshot = std::move(g_controller_context.pending_player_snapshot);
                ClearPendingPlayerSelection();
                if (snapshot) ApplyInventorySnapshot(*snapshot);
                SendMessageW(g_controller_context.app.player_selector, CB_SETCURSEL,
                    g_controller_context.selected_player_index, 0);
                PostLog(L"玩家切换未完成：" + FormatWindowsError(packet.status) + L"；保留原目标。");
                RequestUiRefresh(UiDirty::mutation_controls);
            }
            // Success confirms execution, not inventory ownership. Only a
            // subsequent matching snapshot can release the write gate.
        }
        if (result_route.disposition.matched && !result_route.disposition.payload_matches) {
            StopUnconfirmedMutationWorkflow(L"命令返回参数与原请求不一致，无法确认执行结果");
            teleport_panel::HandleCommandResult(g_controller_context.app.teleport_panel, packet, false);
            trinket_panel::HandleCommandResult(g_controller_context.app.trinket_panel, packet, false);
            boss_practice_live_panel::HandleCommandResult(packet, false);
            return;
        }
        auto& feedback = g_encyclopedia_feedback;
        if (feedback.request != 0 && feedback.request == packet.request_id &&
            feedback.session == g_controller_context.agent.ActiveSessionId() &&
            result_route.disposition.matched) {
            if (!result_route.disposition.payload_matches || packet.command != feedback.command ||
                packet.player_index != static_cast<std::int32_t>(feedback.player)) {
                SetEncyclopediaFeedbackStatus(feedback.status, L"结果与请求不一致，未确认成功；请重新同步状态。");
                feedback = {};
            } else if (result_route.in_progress) {
                SetEncyclopediaFeedbackStatus(feedback.status, feedback.name + L" · 游戏正在执行，等待最终确认。", false);
            } else {
                const bool pocket_readback = packet.command != isaac_lens::CommandType::set_card ||
                    (packet.before_count >= 0 && packet.after_count == packet.value &&
                     packet.after_aux == 0 && packet.after_aux2 == packet.aux);
                SetEncyclopediaFeedbackStatus(feedback.status, packet.status == ERROR_SUCCESS && pocket_readback
                    ? feedback.name + L" · 游戏已确认执行完成。"
                    : packet.status == ERROR_SUCCESS
                    ? feedback.name + L" · 回读与目标不一致，未确认成功，请重新同步。"
                    : feedback.name + L" · 执行失败：" + FormatWindowsError(packet.status) +
                        L"（状态码 " + std::to_wstring(packet.status) + L"）。");
                feedback = {};
            }
        }
        if (result_route.in_progress) {
            if (g_controller_context.reported_progress_request == packet.request_id) return;
            g_controller_context.reported_progress_request = packet.request_id;
            int row = -1;
            {
                std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
                if (g_controller_context.modifier_feedback_request_id == packet.request_id)
                    row = g_controller_context.modifier_feedback_row;
            }
            if (row >= 0 && row < static_cast<int>(kModifierRowCount))
                SetModifierRowFeedback(static_cast<ModifierRow>(row),
                    L"处理中 · 已开始执行，等待结果确认", packet.request_id, 30000);
            PostLog(L"命令已在游戏线程开始执行，等待最终结果；请勿重复操作。");
            RequestUiRefresh(UiDirty::mutation_controls);
            return;
        }
        if (g_controller_context.reported_progress_request == packet.request_id)
            g_controller_context.reported_progress_request = 0;
        const bool payload_matches = result_route.disposition.matched &&
            result_route.disposition.payload_matches;
        teleport_panel::HandleCommandResult(g_controller_context.app.teleport_panel, packet, payload_matches);
        if (result_route.disposition.matched && result_route.disposition.payload_matches)
            trinket_panel::HandleCommandResult(g_controller_context.app.trinket_panel, packet);
        boss_practice_live_panel::HandleCommandResult(packet, payload_matches);
        const CommandResultDisposition& disposition = result_route.disposition;
        const bool mutation_result = disposition.matched && disposition.payload_matches;
        const bool grouped_value_result = mutation_result &&
            (disposition.pending.purpose == MutationPurpose::value_apply ||
             disposition.pending.purpose == MutationPurpose::value_rollback ||
             disposition.pending.purpose == MutationPurpose::value_undo);
        if (mutation_result) {
            if (!grouped_value_result) HandleModifierRowFeedbackResult(packet, true);
            HandleValueTransactionResult(packet, disposition);
            HandlePinMutationResult(packet, disposition);
            if (!g_controller_context.mutation.IsValueTransactionActive()) {
                std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
                g_controller_context.modifier_feedback_transaction_active = false;
            }
        }
        if (mutation_result && packet.command == isaac_lens::CommandType::run_set_god_mode &&
            packet.status == ERROR_SUCCESS && packet.player_index < isaac_lens::kMaxPlayers) {
            // Keep the UI's toggle state in sync with the confirmed command
            // result.  Previously the agent could enable immunity successfully
            // while the controller kept displaying the old state, causing the
            // next click to send the wrong transition.
            const bool enabled = packet.value != 0;
            g_controller_context.god_mode_active = enabled;
            g_controller_context.god_mode_player = isaac_lens::kMaxPlayers;
            RequestUiRefresh(UiDirty::mutation_controls);
        }
        const bool was_undo_request = IsPendingUndoRequest(packet.request_id);
        const bool undo_completed = mutation_result && !grouped_value_result
            ? RecordCommandResult(packet) : false;
        const auto batch_transition = mutation_result ? HandleBatchCommandResult(packet)
            : batch_commands::ResultTransition{};
        const bool batch_failed = batch_transition.matched && !batch_transition.failure.empty();
        const bool collectible_result = packet.command == isaac_lens::CommandType::add_collectible ||
            packet.command == isaac_lens::CommandType::remove_collectible;
        const bool collectible_verified = !collectible_result ||
            (packet.before_count >= 0 && packet.after_count >= 0 &&
                static_cast<std::int64_t>(packet.after_count) == static_cast<std::int64_t>(packet.before_count) +
                (packet.command == isaac_lens::CommandType::add_collectible ? 1 : -1));
        const bool verification_failed = packet.status == ERROR_SUCCESS &&
            ((grouped_value_result && !g_last_value_result_verified) ||
             (mutation_result && !collectible_verified));
        auto result_message =
            isaac_lens::controller::command_messages::FormatResult(packet, mutation_result);
        if (verification_failed)
            result_message.detail = L"：回读未达到目标，未确认完成；请核对游戏状态（游戏返回状态码 0）。";
        if (batch_failed)
            result_message.detail = L"：本项结果已处理，但批量事务未完成；已确认 " +
                std::to_wstring(batch_transition.completed_steps) + L" / " +
                std::to_wstring(batch_transition.total_steps) + L" 项，请查看中断原因。";
        PostResultLog(result_message.action + result_message.detail,
            packet.status == ERROR_SUCCESS && !verification_failed && !batch_failed ? LogSeverity::success :
            (packet.status == ERROR_PARTIAL_COPY || packet.status == ERROR_CANCELLED)
                ? LogSeverity::warning : LogSeverity::error);
        if (was_undo_request) {
            if (undo_completed) {
                PostResultLog(L"撤销验证成功：当前数量已恢复到命令执行前的值。", LogSeverity::success);
            } else if (packet.status == ERROR_SUCCESS) {
                PostResultLog(L"撤销未完成：执行结果与原始回读不匹配，未标记为已撤销。", LogSeverity::warning);
            } else {
                PostResultLog(L"撤销失败：原命令仍保留在历史中，可在状态稳定后重试。", LogSeverity::error);
            }
        }
        if (result_route.consumes_pending) {
            // Results precede the Agent's post-command snapshot on the pipe.
            // Rebase after every transaction step, not just the first one.
            if (mutation_result && !g_user_operations.Empty()) {
                g_operation_snapshot_barrier = g_controller_context.game_state.snapshot_sequence;
                g_operation_refresh_due = GetTickCount64() + 200;
            }
            if (packet.status != ERROR_SUCCESS ||
                !collectible_verified || (grouped_value_result && !g_last_value_result_verified) || batch_failed)
                CancelQueuedUserOperations(L"前项未完成，后续操作未发送；请核对游戏后再操作");
            const auto activity = g_controller_context.mutation.Activity();
            SetStateSurfaceText(activity.Busy()
                ? std::wstring(L"执行中 · 已确认 ") + std::to_wstring(activity.completed_steps) + L" / " +
                    std::to_wstring(activity.total_steps) + L" 步"
                : batch_failed ? std::wstring(L"批量操作未完成 · 已确认 ") +
                    std::to_wstring(batch_transition.completed_steps) + L" / " +
                    std::to_wstring(batch_transition.total_steps) + L" 项，请查看中断原因"
                : result_message.action + (packet.status == ERROR_SUCCESS && !verification_failed ? L" · 已完成" : L" · 未完成，请查看历史记录") +
                    (g_user_operations.Empty() ? L"" : L" · 待处理 " + std::to_wstring(g_user_operations.Size()) + L" 项"));
            RequestUiRefresh(UiDirty::mutation_controls);
        }
}

void ConfigureAgentServiceCallbacks() {
    isaac_lens::controller::AgentService::Callbacks callbacks;
    callbacks.post_log = [](const std::wstring& message) { PostLog(message); };
    callbacks.post_status = [](std::uint32_t status, std::uint64_t session_id,
                               ULONGLONG heartbeat_milliseconds) {
        PostAgentStatus(status, session_id, heartbeat_milliseconds);
    };
    callbacks.post_inactive_inventory = [](std::uint64_t session_id) {
        PostInactiveInventory(session_id);
    };
    callbacks.dispatch_command_result =
        [](const isaac_lens::CommandResultPacket& packet,
           const isaac_lens::controller::agent_result::Route&) {
        std::lock_guard lock(g_controller_context.command_result_mutex);
        g_controller_context.command_results.push_back(
            {packet, g_controller_context.agent.ActiveSessionId()});
        if (!PostMessageW(g_controller_context.app.window, kMessageCommandResult, 0, 0)) {
            g_controller_context.command_results.clear();
            g_controller_context.mutation.SetCommandsStopped(true);
        }
    };
    callbacks.game_state_packet_received = [](
        const isaac_lens::GameStatePacket&) {
        g_controller_context.last_usable_snapshot_milliseconds = GetTickCount64();
        g_controller_context.usable_snapshot_session =
            g_controller_context.agent.ActiveSessionId();
        if (!g_controller_context.snapshot_read_usable.exchange(true))
            RequestUiRefresh(UiDirty::mutation_controls);
    };
    callbacks.state_validation_failed = [](isaac_lens::controller::agent_protocol::SnapshotValidationError error) {
        g_controller_context.snapshot_read_usable = false;
        RequestUiRefresh(UiDirty::mutation_controls);
        PostLog(isaac_lens::controller::agent_protocol::ValidationErrorMessage(error));
    };
    callbacks.game_state = [](const isaac_lens::GameStatePacket& packet,
                               const isaac_lens::controller::agent_state::Decision& decision,
                               std::uint64_t session_id) {
        const bool native_god_mode_active = packet.god_mode_override_active != 0;
        if (g_controller_context.god_mode_active.exchange(native_god_mode_active) !=
            native_god_mode_active) {
            g_controller_context.god_mode_player = isaac_lens::kMaxPlayers;
            RequestUiRefresh(UiDirty::mutation_controls);
        }
        if (decision.game_inactive) {
            g_controller_context.speed_override_active = false;
            g_controller_context.speed_original_centi = -1;
            g_controller_context.speed_override_player = isaac_lens::kMaxPlayers;
        }
        if (decision.same_visible) return;
        const std::wstring summary_text =
            isaac_lens::controller::agent_protocol::BuildGameStateSummary(
                packet, [](int item_id) { return ItemDisplayName(item_id); });
        auto text = std::make_unique<GameStateMessage>();
        text->session_id = session_id;
        text->snapshot_sequence = packet.snapshot_sequence;
        text->text = summary_text;
        PostMessageW(g_controller_context.app.window, kMessageGameState, 0,
                     reinterpret_cast<LPARAM>(text.release()));
        if (!decision.same_inventory) {
            auto inventory = std::make_unique<InventorySnapshot>(
                isaac_lens::controller::agent_protocol::MakeInventorySnapshot(
                    packet, session_id));
            inventory->run_time_rewound = decision.run_time_rewound;
            PostMessageW(g_controller_context.app.window, kMessageInventory, 0,
                         reinterpret_cast<LPARAM>(inventory.release()));
        }
    };
    callbacks.resolver_report = [](const isaac_lens::ResolverReportPacket& packet) {
        std::wostringstream message;
        message << L"解析器自检：标志 0x" << std::hex << std::uppercase << packet.resolved_flags
                << L"，写入能力 0x" << packet.mutation_capabilities
                << L"，基础回读缺失位 0x"
                << isaac_lens::runtime_resolver::MissingSnapshotResolvers(packet.resolved_flags)
                << L"，映像基址 0x" << packet.image_base << L"。";
        g_controller_context.resolver_flags.store(packet.resolved_flags);
        g_controller_context.last_resolver_flags.store(packet.resolved_flags);
        g_controller_context.mutation_capabilities.store(packet.mutation_capabilities);
        g_controller_context.runtime_disabled_capabilities.store(
            isaac_lens::mutation_capability_none);
        g_controller_context.resolver_report_received.store(true);
        g_controller_context.capability_state.store(AgentCapabilityState::resolver_ready);
        g_controller_context.capability_generation.fetch_add(1);
        g_controller_context.god_mode_active = false;
        g_controller_context.god_mode_player = isaac_lens::kMaxPlayers;
        PostLog(message.str());
        if (!isaac_lens::agent_handshake::HasRequiredDispatcherResolvers(
                packet.resolved_flags)) {
            PostLog(L"当前游戏构建尚未解析出安全的原生接口；局内读取和修改不可用，离线资料仍可浏览。");
        }
        RequestUiRefresh(UiDirty::mutation_controls);
    };
    callbacks.dispatcher_report = [](const isaac_lens::DispatcherReportPacket& packet) {
        g_controller_context.dispatcher_status = packet.status;
        g_controller_context.dispatcher_window_thread = packet.window_thread_id;
        g_controller_context.dispatcher_thread = packet.dispatch_thread_id;
        const bool ready = packet.installed != 0 &&
            packet.status == ERROR_SUCCESS &&
            packet.window_thread_id == packet.dispatch_thread_id;
        g_controller_context.dispatcher_ready.store(ready);
        if (ready && g_controller_context.resolver_report_received.load()) {
            g_controller_context.capability_state.store(AgentCapabilityState::writable);
        }
        g_controller_context.capability_generation.fetch_add(1);
        if (ready) {
            PostLog(L"写入调度器就绪：游戏线程 " +
                    std::to_wstring(packet.dispatch_thread_id) + L"。");
        } else {
            PostLog(L"写入调度器不可用：状态码 " +
                    std::to_wstring(packet.status) + L"，写入按钮保持禁用。");
        }
        RequestUiRefresh(UiDirty::mutation_controls);
    };
    callbacks.runtime_read_report = [](const isaac_lens::RuntimeReadReportPacket& packet) {
        const auto previous_status = g_controller_context.runtime_read_status.exchange(packet.status);
        const auto previous_failed = g_controller_context.runtime_failed_groups.exchange(packet.failed_groups);
        g_controller_context.runtime_read_groups = packet.available_groups;
        g_controller_context.runtime_exception_code = packet.exception_code;
        if (packet.status != ERROR_SUCCESS &&
            ((packet.available_groups & isaac_lens::runtime_read_players) == 0 ||
             (packet.failed_groups & isaac_lens::runtime_read_players) != 0)) {
            if (g_controller_context.snapshot_read_usable.exchange(false))
                RequestUiRefresh(UiDirty::mutation_controls);
        }
        if (packet.status != ERROR_SUCCESS &&
            (previous_status != packet.status || previous_failed != packet.failed_groups)) {
            std::wostringstream message;
            message << L"游戏回读异常：状态码 " << packet.status
                    << L"，可用组 0x" << std::hex << packet.available_groups
                    << L"，失败组 0x" << packet.failed_groups
                    << L"，异常码 0x" << packet.exception_code
                    << L"。已保留其他成功读取的数据，可导出诊断报告反馈。";
            PostLog(message.str());
        }
    };
    // Do not repaint the whole modification surface into a temporary disabled
    // state for a command that normally finishes within one readback cycle.
    // MutationService remains the authority that rejects overlapping writes.
    callbacks.mutation_sent = [] { EnsureMutationWatchTimer(); };
    g_controller_context.agent.SetCallbacks(std::move(callbacks));
}

void CloseWorkerPipe(HANDLE pipe, bool post_status) {
    g_controller_context.agent.CloseWorkerPipe(pipe, post_status);
}

bool PreparePipe(std::wstring& error) {
    ConfigureAgentServiceCallbacks();
    ResetAgentCapabilityState(true);
    g_controller_context.dispatcher_status = ERROR_NOT_READY;
    g_controller_context.dispatcher_window_thread = 0;
    g_controller_context.dispatcher_thread = 0;
    g_controller_context.runtime_read_status = ERROR_NOT_READY;
    g_controller_context.runtime_read_groups = 0;
    g_controller_context.runtime_failed_groups = 0;
    g_controller_context.runtime_exception_code = 0;
    g_controller_context.last_resolver_flags = 0;
    if (!g_controller_context.agent.PreparePipe(g_controller_context.app.process_id, error)) {
        ResetAgentCapabilityState(false);
        return false;
    }
    return true;
}

bool SendStateRefreshRequest(std::wstring& error) {
    if (g_controller_context.mutation.IsBusy() || g_controller_context.mutation.CollectibleCommandPending()) {
        g_deferred_state_refresh = true;
        SetTimer(g_controller_context.app.window, kTimerUserOperations, 50, nullptr);
        return true; // Accepted for idle-time sending, not interleaved with writes.
    }
    const bool sent = g_controller_context.agent.SendStateRefreshRequest(
        g_controller_context.app.process_id, g_controller_context.app.supported_build, error);
    if (sent) EnsureMutationWatchTimer();
    return sent;
}

bool SendMutationCommand(isaac_lens::CommandType type, std::uint32_t player_index,
                         int item_id, int value, int slot, int aux, std::uint32_t flags,
                         MutationPurpose purpose, std::uint64_t undo_target_request_id,
                         std::wstring& error, std::uint64_t* request_id_out,
                         std::uint64_t reserved_request_id) {
    if (request_id_out) *request_id_out = 0;
    if (type == isaac_lens::CommandType::run_trinket_action &&
        !isaac_lens::trinket_actions::Validate(item_id, value, slot, aux, flags)) {
        error = L"饰品编号或操作参数无效";
        return false;
    }
    if (!isaac_lens::health_layout::Validate(type, item_id, value, slot, aux, flags)) {
        error = L"心量布局参数无效：请核对半心数、腐心数量及黑心/骨心位图";
        return false;
    }
    const auto resource_error = isaac_lens::resource_commands::Validate(
        type, item_id, value, slot, aux, flags);
    if (resource_error != isaac_lens::resource_commands::Error::none) {
        error = isaac_lens::resource_commands::Message(resource_error);
        return false;
    }
    const auto parameter_error = isaac_lens::equipment_commands::Validate(
        type, item_id, value, slot, aux, flags);
    if (parameter_error != isaac_lens::equipment_commands::Error::none) {
        error = isaac_lens::equipment_commands::Message(parameter_error);
        return false;
    }
    const bool queue_direct = type == isaac_lens::CommandType::run_trinket_action ||
        type == isaac_lens::CommandType::room_spawn_enemy ||
        type == isaac_lens::CommandType::room_spawn_basic_pickup ||
        type == isaac_lens::CommandType::room_spawn_player_pickup;
    if (queue_direct && purpose == MutationPurpose::normal && !g_dispatching_user_operation) {
        if (player_index != g_controller_context.selected_player_index) {
            error = L"目标玩家已变化"; return false;
        }
        const auto request = g_controller_context.agent.NextRequestId();
        user_operations::Operation operation;
        operation.identity = CurrentOperationIdentity(user_operations::DirectCommandIsRoomBound(type, value));
        operation.label = type == isaac_lens::CommandType::run_trinket_action ? L"饰品操作" : L"生成实体";
        operation.execute = [=](int) {
            std::wstring send_error;
            if (!SendMutationCommand(type, player_index, item_id, value, slot, aux,
                    flags, purpose, undo_target_request_id, send_error, nullptr, request)) {
                trinket_panel::OperationCancelled(g_controller_context.app.trinket_panel, request, send_error);
                if (g_encyclopedia_feedback.request == request) {
                    SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status, L"未执行 · " + send_error);
                    g_encyclopedia_feedback = {};
                }
                PostLog(L"操作未发送：" + send_error);
                SetStateSurfaceText(L"操作未发送 · " + send_error);
            }
        };
        operation.cancel = [request](const std::wstring& reason) {
            SetStateSurfaceText(L"操作未执行 · " + reason);
            trinket_panel::OperationCancelled(g_controller_context.app.trinket_panel, request, reason);
            if (g_encyclopedia_feedback.request == request) {
                SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status, L"未执行 · " + reason);
                g_encyclopedia_feedback = {};
            }
            PostLog(L"操作未发送：" + reason);
        };
        if (!QueueUserOperation(std::move(operation))) { error = L"当前操作未接收，请查看状态提示"; return false; }
        if (request_id_out) *request_id_out = request;
        return true;
    }
    if (!ValidateWriteSession(type, error)) return false;
    // Recovery and transaction-owned commands retain their existing paths;
    // their lifecycle checks must not be replaced by a UI busy-state gate.
    if (purpose == MutationPurpose::normal &&
        isaac_lens::controller::commands::Find(type) != nullptr) {
        const isaac_lens::controller::commands::Context context{
            g_controller_context.game_state.active,
            g_controller_context.advanced_mode,
            g_controller_context.mutation_capabilities.load(),
            g_controller_context.game_state.context_flags,
            g_controller_context.game_state.alive_enemies,
            g_controller_context.game_state.room_index,
            g_controller_context.game_state.previous_room_index};
        const auto availability = isaac_lens::controller::commands::Evaluate(type, context);
        if (!availability.allowed) { error = availability.reason; return false; }
    }
    return g_controller_context.agent.SendMutationCommand(
        type, player_index, item_id, value, slot, aux, flags, purpose,
        undo_target_request_id, g_controller_context.app.process_id, g_controller_context.app.supported_build,
        g_controller_context.player_count, error, request_id_out, reserved_request_id);
}

bool SendShutdown(std::wstring& error) {
    return g_controller_context.agent.SendShutdown(error);
}

bool SendPlayerSelection(std::uint32_t player_index, std::wstring& error) {
    if (g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers) {
        error = L"正在等待上次玩家切换的状态确认；若游戏暂停，请先恢复游戏";
        return false;
    }
    if (!g_controller_context.game_state.active ||
        g_controller_context.agent.ActiveSessionId() == 0 ||
        !CurrentWriteGateContext().snapshot_usable) {
        error = L"当前连接的玩家状态尚未同步，请等待新回读后再切换";
        return false;
    }
    std::uint64_t request_id = 0;
    if (!g_controller_context.agent.SendPlayerSelection(player_index,
            g_controller_context.player_count, error, &request_id)) return false;
    g_controller_context.pending_player_selection = player_index;
    g_controller_context.pending_player_session = g_controller_context.agent.ActiveSessionId();
    g_controller_context.pending_player_request = request_id;
    g_controller_context.pending_player_sequence = g_controller_context.game_state.snapshot_sequence;
    // Keep the visible selection and all inventory-based operations on the
    // confirmed player until the new player's snapshot has arrived.
    SendMessageW(g_controller_context.app.player_selector, CB_SETCURSEL,
        g_controller_context.selected_player_index, 0);
    RequestUiRefresh(UiDirty::mutation_controls);
    return true;
}

bool SendCollectibleCommandForPlayer(isaac_lens::CommandType type, int item_id,
                                     std::uint32_t player_index, std::wstring& error,
                                     std::uint64_t* request_id_out,
                                     MutationPurpose purpose,
                                     std::uint64_t undo_target_request_id,
                                     std::uint32_t flags) {
    if (!ValidateCollectibleMutation(type, item_id, error)) return false;
    if (!g_controller_context.mutation.BeginCollectiblePending()) {
        error = L"已有收藏品命令正在等待游戏回读";
        return false;
    }
    const bool sent = SendMutationCommand(type, player_index, item_id, 0, 0, 0,
                                          flags, purpose, undo_target_request_id,
                                          error, request_id_out);
    if (!sent) g_controller_context.mutation.ClearCollectiblePending();
    return sent;
}

bool SendCollectibleCommand(isaac_lens::CommandType type, int item_id, std::wstring& error) {
    return SendCollectibleCommandForPlayer(
        type, item_id, g_controller_context.selected_player_index, error, nullptr,
        MutationPurpose::normal, 0, CollectibleCommandFlags(type, item_id));
}

bool SendValueCommand(isaac_lens::CommandType type, int kind, int value, int slot,
                      std::wstring& error, std::uint64_t* request_id_out = nullptr) {
    if (!g_controller_context.mutation.BeginCollectiblePending()) {
        error = L"已有修改命令正在等待游戏回读";
        return false;
    }
    const bool sent = SendMutationCommand(type, g_controller_context.selected_player_index, kind, value,
                                           slot, 0, isaac_lens::command_flag_none,
                                           MutationPurpose::normal, 0, error,
                                           request_id_out);
    if (!sent) g_controller_context.mutation.ClearCollectiblePending();
    return sent;
}

void SendNextValueTransactionStep() {
    for (int attempt = 0; attempt < 2; ++attempt) {
        value_transaction::SendStep pending;
        pending = g_controller_context.mutation.PrepareValueSendStep(
                [](isaac_lens::CommandType command, std::uint32_t player,
                   std::int32_t kind) {
                    if (command == isaac_lens::CommandType::run_set_property) {
                        const int index = PropertyPinIndexForMutationKind(kind);
                        return index >= 0 && index < static_cast<int>(kPinnedDirectPropertyCount) &&
                            player < isaac_lens::kMaxPlayers &&
                            g_controller_context.property_pins[player][static_cast<std::size_t>(index)];
                    }
                    return command == isaac_lens::CommandType::run_set_speed &&
                        player < isaac_lens::kMaxPlayers && g_controller_context.speed_pins[player];
                });
        if (!pending.available) return;
        std::wstring error;
        std::uint64_t request_id = 0;
        const bool writable = IsWritablePipeSession();
        if (!writable) error = L"当前连接或状态已失效，本步骤未发送";
        if (writable && SendMutationCommand(pending.command, pending.player_index,
                                pending.step.kind, pending.step.target,
                                pending.step.target_aux, pending.step.target_aux2,
                                pending.flags, pending.purpose, pending.history_id,
                                error, &request_id)) {
            if (g_pocket_feedback_requested && pending.command == isaac_lens::CommandType::set_card) {
                const auto* entry = g_controller_context.encyclopedia.SelectedPocket();
                g_encyclopedia_feedback = {request_id, g_controller_context.agent.ActiveSessionId(),
                    pending.command, pending.player_index, g_controller_context.app.pocket_status,
                    entry ? entry->name : L"所选卡牌", GetTickCount64()};
                SetEncyclopediaFeedbackStatus(g_controller_context.app.pocket_status,
                    L"口袋槽位指令已发送，等待游戏最终确认。", false);
            }
            BindModifierFeedbackRequest(request_id);
            PostLog(std::wstring(pending.purpose == MutationPurpose::value_rollback ? L"正在恢复" :
                                 pending.purpose == MutationPurpose::value_undo ? L"正在撤销" : L"正在设置") +
                    history::ValueLabel(pending.command, pending.step.kind) + L" → " +
                    history::FormatValue(pending.command, pending.step.kind, pending.step.target,
                        {[](int id) { return ItemDisplayName(id); },
                         [](int id) { return TrinketDisplayLabel(id); },
                         [](int kind) { return MutationValueLabel(kind); }}) + L"。 ");
            return;
        }

        const value_transaction::SendFailureOutcome failure =
            g_controller_context.mutation.ApplyValueSendFailure(error);
        if (!failure.handled) return;
        PostLog(failure.message);
        if (failure.critical) g_controller_context.mutation.SetCommandsStopped(true);
        RequestUiRefresh(UiDirty::mutation_controls);
        if (failure.failed_loadout_plan) {
            HandleLoadoutValuePlanFailure(failure.message);
            return;
        }
        if (!failure.retry_as_rollback) {
            if (!g_controller_context.modifier_drafts.batch_active)
                g_controller_context.modifier_drafts.Finish(false);
            return;
        }
    }
}

void HandleValueTransactionResult(const isaac_lens::CommandResultPacket& packet,
                                  const CommandResultDisposition& disposition) {
    const value_transaction::ResultOutcome outcome =
        g_controller_context.mutation.ApplyValueResult(
            packet, disposition,
            [&packet](std::int32_t kind) { return history::ValueLabel(packet.command, kind); });
    g_last_value_result_verified = outcome.handled && packet.status == ERROR_SUCCESS &&
        outcome.message.empty() && !outcome.critical_failure &&
        !outcome.failed_loadout_plan && !outcome.completed_rollback;
    if (!outcome.handled) return;
    const int feedback_row = g_controller_context.modifier_feedback_row;
    if (feedback_row >= 0 && feedback_row < static_cast<int>(kModifierRowCount) &&
        g_controller_context.modifier_feedback_request_id == packet.request_id) {
        const auto row = static_cast<ModifierRow>(feedback_row);
        if (outcome.completed_apply || outcome.completed_undo)
            SetModifierRowFeedback(row, L"已完成 · 游戏已确认");
        else if (!g_last_value_result_verified)
            SetModifierRowFeedback(row, L"未完成 · " + outcome.message);
        else SetModifierRowFeedback(row, L"执行中 · 等待回读", packet.request_id);
    }

    if (!outcome.diagnostic_message.empty()) PostLog(outcome.diagnostic_message);
    // Stop writes before loadout callbacks can enqueue recovery across groups.
    if (outcome.critical_failure) {
        g_controller_context.mutation.SetCommandsStopped(true);
        RequestUiRefresh(UiDirty::mutation_controls);
    }
    if (outcome.completed_loadout_apply) {
        HandleLoadoutValuePlanApplyCompleted(
            outcome.loadout_group_index, outcome.completed_steps);
        return;
    }
    if (outcome.completed_loadout_rollback) {
        HandleLoadoutValuePlanRollbackCompleted(outcome.loadout_group_index);
        return;
    }
    if (outcome.failed_loadout_plan) {
        HandleLoadoutValuePlanFailure(outcome.message);
        return;
    }
    if (outcome.completed_apply) {
        if (!g_controller_context.modifier_drafts.batch_active)
            g_controller_context.modifier_drafts.Finish(true);
        {
            std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
            g_controller_context.modifier_feedback_transaction_active = false;
        }
        CommandHistoryEntry history{};
        history.request_id = outcome.group_id;
        history.session_id = g_controller_context.agent.ActiveSessionId();
        history.command = outcome.completed_command;
        history.player_index = static_cast<std::int32_t>(outcome.player_index);
        history.status = ERROR_SUCCESS;
        for (const auto& step : outcome.completed_steps) {
            const bool pocket_layout = step.kind == isaac_lens::mutation_card_layout ||
                step.kind == isaac_lens::mutation_pill_layout;
            history.value_changes.push_back(CommandHistoryEntry::ValueChange{
                step.kind, step.before_value, step.after_value,
                step.before_aux, step.after_aux,
                pocket_layout ? step.target_aux : step.before_aux2,
                pocket_layout ? step.target_aux : step.after_aux2,
            });
        }
        g_controller_context.mutation.AppendHistory(std::move(history));
        PostLog(outcome.completed_command == isaac_lens::CommandType::run_add_life
            ? L"额外生命事务完成：目标已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::set_health
            ? L"心状态事务完成：所有目标均已精确回读，可在历史页整组撤销。"
            : outcome.completed_command == isaac_lens::CommandType::set_active_charge
            ? L"主动充能事务完成：目标槽位已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::set_trinket
            ? L"饰品布局事务完成：双槽与容量均已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::set_card
            ? L"卡牌槽位事务完成：目标槽位已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::set_pill
            ? L"胶囊槽位事务完成：目标槽位已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::run_set_property
            ? L"玩家属性事务完成：目标属性已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::run_set_max_hearts
            ? L"红心上限事务完成：目标值已精确回读，可在历史页撤销。"
            : outcome.completed_command == isaac_lens::CommandType::run_set_active_item
            ? L"主动道具槽事务完成：目标槽位已精确回读，可在历史页撤销。"
            : L"资源事务完成：所有目标均已精确回读，可在历史页整组撤销。");
    } else if (outcome.completed_undo) {
        bool marked = false;
        marked = g_controller_context.mutation.MarkHistoryUndone(outcome.source_history_id);
        PostLog(marked
            ? (outcome.completed_command == isaac_lens::CommandType::run_add_life
                ? L"额外生命撤销完成：目标值已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::set_health
                ? L"心状态撤销完成：整组数值与布局已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::set_active_charge
                ? L"主动充能撤销完成：目标槽位已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::set_trinket
                ? L"饰品布局撤销完成：两个槽位均已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::set_card
                ? L"卡牌槽位撤销完成：目标槽位已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::set_pill
                ? L"胶囊槽位撤销完成：目标槽位已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::run_set_property
                ? L"玩家属性撤销完成：目标属性已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::run_set_speed
                ? L"移动速度撤销完成：目标值已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::run_set_max_hearts
                ? L"红心上限撤销完成：目标值已恢复。"
                : outcome.completed_command == isaac_lens::CommandType::run_set_active_item
                ? L"主动道具槽撤销完成：目标槽位已恢复。"
                : L"资源撤销完成：整组数值已恢复。")
            : L"数值已恢复，但未找到对应历史记录，请核对历史页。");
    } else if (outcome.completed_rollback) {
        if (!g_controller_context.modifier_drafts.batch_active)
            g_controller_context.modifier_drafts.Finish(false);
        MarkModifierFeedbackTransaction(false);
        PostLog(outcome.message + (outcome.rollback_origin == ValueTransactionMode::undo
            ? L"；撤销未完成，已恢复到撤销前状态。"
            : L"；已修改的资源均恢复到事务前状态。"));
    } else if (!outcome.message.empty()) {
        MarkModifierFeedbackTransaction(false);
        PostLog(outcome.message);
    }
    if (!outcome.send_next && !g_controller_context.mutation.IsValueTransactionActive() &&
        !g_controller_context.modifier_drafts.batch_active)
        g_controller_context.modifier_drafts.Finish(false);
    RequestUiRefresh(UiDirty::history | UiDirty::mutation_controls);
    if (outcome.send_next) SendNextValueTransactionStep();
}

std::vector<int> ParseTargetValues(HWND edit, std::size_t expected, int minimum, int maximum,
                                   std::wstring& error) {
    if (edit == nullptr) { error = L"输入框不可用"; return {}; }
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0 || length > 256) { error = L"请输入目标数值"; return {}; }
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return isaac_lens::controller::mutation_input::ParseTargetValues(
        text, expected, minimum, maximum, error);
}

enum class MutationCommandRequestKind {
    resource,
    health,
    life,
    charge,
    trinket,
    card,
    pill,
    collectible_add,
    collectible_remove,
    batch_add,
    batch_remove,
};

bool HandleMutationCommandRequest(MutationCommandRequestKind kind,
                                  int fixed_item_id = 0,
                                  int fixed_quantity = 0,
                                  bool context_single = false) {
    if (!g_dispatching_user_operation) {
        const auto& app = g_controller_context.app;
        const bool life_spawn_fallback = kind == MutationCommandRequestKind::life &&
            user_operations::LifeUsesSpawnFallback(g_controller_context.mutation_capabilities.load());
        std::vector<int> validated_values;
        if (kind >= MutationCommandRequestKind::resource && kind <= MutationCommandRequestKind::pill) {
            constexpr std::array input_kinds{
                mutation_input::EditorTargetKind::resource, mutation_input::EditorTargetKind::health,
                mutation_input::EditorTargetKind::life, mutation_input::EditorTargetKind::charge,
                mutation_input::EditorTargetKind::trinket, mutation_input::EditorTargetKind::card,
                mutation_input::EditorTargetKind::pill};
            const std::array edits{app.resource_edit, app.health_edit, app.life_edit,
                app.charge_edit, app.trinket_edit, app.card_edit, app.pill_edit};
            const auto index = static_cast<std::size_t>(kind);
            std::wstring error;
            validated_values = mutation_input::ParseEditorTarget(input_kinds[index],
                ControlText(edits[index]), life_spawn_fallback, error);
            if (validated_values.empty()) {
                SetStateSurfaceText(L"未接收 · " + error + L"；原输入与已有待处理操作保留");
                PostLog(L"修改未接收：" + error + L"；没有替换或发送任何操作。");
                return false;
            }
        }
        auto inputs = CaptureOperationInputs({app.item_id_edit, app.quantity_edit,
            app.batch_edit, app.resource_edit, app.health_edit, app.life_edit,
            app.charge_edit, app.trinket_edit, app.card_edit, app.pill_edit});
        user_operations::Operation operation;
        operation.identity = CurrentOperationIdentity(life_spawn_fallback);
        const bool adding = kind == MutationCommandRequestKind::collectible_add;
        const bool removing = kind == MutationCommandRequestKind::collectible_remove;
        operation.label = adding ? L"添加道具" : removing ? L"删除道具" : L"修改数值";
        if (fixed_item_id > 0) operation.label += L" · " + ItemDisplayName(fixed_item_id);
        // Resources/health editors have one target group. Item additions and
        // batches are non-idempotent intents and must never be deduplicated.
        if (kind <= MutationCommandRequestKind::pill && !life_spawn_fallback)
            operation.replace_key = 1000 + static_cast<int>(kind);
        if (kind == MutationCommandRequestKind::charge || kind == MutationCommandRequestKind::card ||
            kind == MutationCommandRequestKind::pill) {
            const auto command = kind == MutationCommandRequestKind::charge
                ? isaac_lens::CommandType::set_active_charge
                : kind == MutationCommandRequestKind::card ? isaac_lens::CommandType::set_card
                                                          : isaac_lens::CommandType::set_pill;
            operation.replace_key = user_operations::SlotTargetReplaceKey(command,
                validated_values[0], validated_values[1]);
        }
        operation.execute = [kind, fixed_item_id, fixed_quantity, context_single, life_spawn_fallback,
                             inputs = std::move(inputs)](int) {
            if (kind == MutationCommandRequestKind::life && life_spawn_fallback !=
                    user_operations::LifeUsesSpawnFallback(g_controller_context.mutation_capabilities.load())) {
                SetStateSurfaceText(L"生命操作未执行 · 操作方式已变化，请重新操作");
                PostLog(L"生命操作未发送：直接修改与 1UP 底座替代的方式已变化，未重新解释原输入。");
                return;
            }
            OperationInputScope scope(inputs);
            HandleMutationCommandRequest(kind, fixed_item_id, fixed_quantity, context_single);
        };
        operation.cancel = [label = operation.label](const std::wstring& reason) {
            SetStateSurfaceText(label + L" · 未执行：" + reason);
            PostLog(label + L"：" + reason);
        };
        return QueueUserOperation(std::move(operation));
    }
    isaac_lens::controller::mutation_commands::Context context;
    mutation_commands::BindController(context, g_controller_context);
    context.read_text = ControlText;
    context.set_text = [](HWND control, const std::wstring& text) {
        SetOperationText(control, text);
    };
    context.post_log = [](const std::wstring& message) {
        PostLog(message);
        if (g_pocket_feedback_requested && g_encyclopedia_feedback.request == 0)
            SetText(g_controller_context.app.pocket_status, message);
        SetStateSurfaceText(message);
    };
    context.confirm = [](const std::wstring& text, const std::wstring& title) {
        return IsaacLensMessageBox(g_controller_context.app.window, text.c_str(), title.c_str(),
                                   MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    };
    context.confirm_with_type = [](const std::wstring& text,
                                   const std::wstring& title, UINT type) {
        return IsaacLensMessageBox(g_controller_context.app.window, text.c_str(), title.c_str(), type) == IDYES;
    };
    context.item_display_name = ItemDisplayName;
    context.find_item_metadata = FindItemMetadata;
    context.validate_collectible = ValidateCollectibleMutation;
    context.collectible_flags = CollectibleCommandFlags;
    context.collectible_protection = CollectibleProtectionForMutation;
    context.protection_reason = CollectibleProtectionReason;
    context.current_collectible_count = [](std::int32_t item_id) {
        return CurrentCollectibleCount(item_id);
    };
    context.current_resource_value = CurrentResourceValue;
    context.read_mutation = [](std::int32_t player, std::int32_t mutation,
                               std::int32_t& value, std::int32_t& aux,
                               std::int32_t& aux2, int slot) {
        return CurrentMutationValue(player, mutation, value, aux, aux2, slot);
    };
    context.send_mutation = [](isaac_lens::CommandType command,
                               std::uint32_t player, int item_id, int value,
                               int slot, int aux, std::uint32_t flags,
                               MutationPurpose purpose, std::wstring& error) {
        std::uint64_t request_id = 0;
        const bool sent = SendMutationCommand(command, player, item_id, value, slot, aux,
            flags, purpose, 0, error, &request_id);
        if (sent) BindModifierFeedbackRequest(request_id);
        else if (request_id == 0) MarkModifierFeedbackTransaction(false);
        return sent;
    };
    context.send_value = [](isaac_lens::CommandType command, int kind,
                            int value, int slot, std::wstring& error) {
        return SendValueCommand(command, kind, value, slot, error);
    };
    context.send_collectible = [](isaac_lens::CommandType command, int item_id,
                                  std::uint32_t player, std::wstring& error,
                                  std::uint64_t* request_id,
                                  MutationPurpose purpose,
                                  std::uint64_t undo_target,
                                  std::uint32_t flags) {
        return SendCollectibleCommandForPlayer(command, item_id, player, error,
                                                request_id, purpose,
                                                undo_target, flags);
    };
    context.begin_value_transaction = [](isaac_lens::CommandType command,
                                         std::uint32_t player,
                                         std::vector<ValueMutationStep> steps,
                                         const std::wstring& busy,
                                         const std::wstring& start) {
        if (!g_controller_context.mutation.BeginValueTransaction(
                command, player, std::move(steps),
                [&] { return g_controller_context.agent.NextRequestId(); },
                busy, start)) {
            PostLog(busy);
            MarkModifierFeedbackTransaction(false);
            return false;
        }
        PostLog(start);
        SendNextValueTransactionStep();
        return true;
    };
    context.send_next_value_step = SendNextValueTransactionStep;
    context.cancel_batch = [](const std::wstring& reason) { CancelBatchCommand(reason); };
    context.begin_batch = [](isaac_lens::CommandType command,
                             std::vector<isaac_lens::CommandType> commands,
                             std::uint32_t player,
                             std::vector<int> item_ids,
                             std::vector<std::uint32_t> flags,
                             bool loadout_apply) {
        MaybeCaptureAutomaticTestCheckpoint();
        return g_controller_context.mutation.BeginBatchPlan(
            command, std::move(commands), player, std::move(item_ids),
            std::move(flags), loadout_apply,
            L"已有批量事务正在执行，请等待当前事务结束。");
    };
    context.set_batch_pending = [](std::uint64_t request_id) {
        g_controller_context.mutation.SetBatchPendingRequest(request_id);
    };
    context.apply_batch_result = [](const isaac_lens::CommandResultPacket& packet) {
        return g_controller_context.mutation.ApplyBatchResult(packet, CollectibleCommandFlags);
    };
    switch (kind) {
    case MutationCommandRequestKind::resource:
        mutation_commands::RequestResourceTargets(context); return true;
    case MutationCommandRequestKind::health:
        mutation_commands::RequestHealthTargets(context); return true;
    case MutationCommandRequestKind::life:
        mutation_commands::RequestLifeTarget(context); return true;
    case MutationCommandRequestKind::charge:
        mutation_commands::RequestChargeTarget(context); return true;
    case MutationCommandRequestKind::trinket:
        mutation_commands::RequestTrinketTarget(context); return true;
    case MutationCommandRequestKind::card:
        mutation_commands::RequestPocketTarget(context, true); return true;
    case MutationCommandRequestKind::pill:
        mutation_commands::RequestPocketTarget(context, false); return true;
    case MutationCommandRequestKind::collectible_add:
        if (context_single) {
            mutation_commands::RequestCollectibleSingleCommand(
                context, isaac_lens::CommandType::add_collectible, fixed_item_id);
            return true;
        }
        if (fixed_item_id > 0 && fixed_quantity > 0) {
            mutation_commands::RequestCollectibleQuantityCommand(
                context, isaac_lens::CommandType::add_collectible,
                fixed_item_id, fixed_quantity);
            return true;
        }
        mutation_commands::RequestCollectibleCommand(
            context, isaac_lens::CommandType::add_collectible); return true;
    case MutationCommandRequestKind::collectible_remove:
        if (context_single) {
            mutation_commands::RequestCollectibleSingleCommand(
                context, isaac_lens::CommandType::remove_collectible, fixed_item_id);
            return true;
        }
        if (fixed_item_id > 0 && fixed_quantity > 0) {
            mutation_commands::RequestCollectibleQuantityCommand(
                context, isaac_lens::CommandType::remove_collectible,
                fixed_item_id, fixed_quantity);
            return true;
        }
        mutation_commands::RequestCollectibleCommand(
            context, isaac_lens::CommandType::remove_collectible); return true;
    case MutationCommandRequestKind::batch_add:
        mutation_commands::RequestBatchCollectibleCommand(
            context, isaac_lens::CommandType::add_collectible); return true;
    case MutationCommandRequestKind::batch_remove:
        mutation_commands::RequestBatchCollectibleCommand(
            context, isaac_lens::CommandType::remove_collectible); return true;
    }
    return false;
}

void RequestResourceTargets() {
    HandleMutationCommandRequest(MutationCommandRequestKind::resource);
}
void RequestHealthTargets() {
    HandleMutationCommandRequest(MutationCommandRequestKind::health);
}
void RequestLifeTarget() {
    HandleMutationCommandRequest(MutationCommandRequestKind::life);
}
void RequestChargeTarget() {
    HandleMutationCommandRequest(MutationCommandRequestKind::charge);
}
void RequestTrinketTarget() {
    HandleMutationCommandRequest(MutationCommandRequestKind::trinket);
}
void RequestPocketTarget(bool card) {
    HandleMutationCommandRequest(card ? MutationCommandRequestKind::card
                                         : MutationCommandRequestKind::pill);
}
void RequestCollectibleCommand(isaac_lens::CommandType type) {
    HandleMutationCommandRequest(type == isaac_lens::CommandType::add_collectible
            ? MutationCommandRequestKind::collectible_add
            : MutationCommandRequestKind::collectible_remove);
}

void RequestCollectibleQuantityCommand(isaac_lens::CommandType type,
                                       int item_id, int quantity) {
    HandleMutationCommandRequest(type == isaac_lens::CommandType::add_collectible
            ? MutationCommandRequestKind::collectible_add
            : MutationCommandRequestKind::collectible_remove,
        item_id, quantity);
}

enum class RoomCommandRequestKind {
    spawn_collectible, spawn_basic_pickup, clear_room, previous_room,
    open_doors, reroll_room, reset_room, teleport_room, spawn_enemy,
    speed, restore_speed, god_mode,
};

bool HandleRoomCommandRequest(RoomCommandRequestKind kind, bool fixed = false,
                              int value_1 = 0, int value_2 = 0,
                              int value_3 = 0, int value_4 = 0,
                              const pickups::SpawnRequest* pickup = nullptr) {
    if (!g_dispatching_user_operation) {
        const auto& app = g_controller_context.app;
        auto inputs = CaptureOperationInputs({app.item_id_edit, app.quantity_edit,
            app.room_target_edit, app.room_enemy_edit, app.room_pickup_edit, app.speed_edit});
        inputs.manual_pickup = g_controller_context.pickup_catalog_state.manual_override;
        std::optional<pickups::SpawnRequest> selected;
        if (pickup) selected = *pickup;
        else if (kind == RoomCommandRequestKind::spawn_basic_pickup && !inputs.manual_pickup) {
            selected = pickup_catalog_ui::CurrentRequest(app, g_controller_context.pickup_catalog,
                g_controller_context.pickup_catalog_state);
            if (!selected) { PostLog(L"请选择可生成的掉落及有效数量。"); return false; }
        }
        user_operations::Operation operation;
        const bool room_bound = kind != RoomCommandRequestKind::speed &&
            kind != RoomCommandRequestKind::restore_speed && kind != RoomCommandRequestKind::god_mode &&
            !(selected && selected->method == pickups::SpawnMethod::resource);
        operation.identity = CurrentOperationIdentity(room_bound);
        operation.label = kind == RoomCommandRequestKind::spawn_collectible ? L"生成道具底座" :
            kind == RoomCommandRequestKind::spawn_basic_pickup ? L"生成掉落" : L"游戏操作";
        if (selected) operation.label += L" · " + selected->name;
        operation.execute = [kind, fixed, value_1, value_2, value_3, value_4,
                             selected, inputs = std::move(inputs)](int) {
            OperationInputScope scope(inputs);
            HandleRoomCommandRequest(kind, fixed, value_1, value_2, value_3, value_4,
                selected ? &*selected : nullptr);
        };
        operation.cancel = [label = operation.label](const std::wstring& reason) {
            SetStateSurfaceText(label + L" · 未执行：" + reason);
            PostLog(label + L"：" + reason);
        };
        return QueueUserOperation(std::move(operation));
    }
    isaac_lens::controller::room_commands::Context context;
    room_commands::BindController(context, g_controller_context);
    context.read_text = ControlText;
    context.post_log = [](const std::wstring& message) {
        PostLog(message);
        SetStateSurfaceText(message);
    };
    context.confirm = [](const std::wstring& text, const std::wstring& title) {
        return IsaacLensMessageBox(g_controller_context.app.window, text.c_str(), title.c_str(),
                                   MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
    };
    context.item_display_name = ItemDisplayName;
    context.basic_pickup_label = [](int variant) {
        return std::wstring(items::BasicPickupVariantLabel(variant));
    };
    context.room_type_label = RoomTypeLabel;
    const auto request_session = context.active_session_id;
    const auto request_player = context.selected_player_index;
    context.send_mutation = [request_session, request_player](isaac_lens::CommandType command,
                               std::uint32_t player, int item_id, int value,
                               int slot, int aux, std::uint32_t flags,
                               MutationPurpose purpose, std::wstring& error) {
        if (request_session == 0 || request_session != g_controller_context.agent.ActiveSessionId() ||
            request_player != g_controller_context.selected_player_index ||
            player != request_player) {
            error = L"连接或目标玩家已变化，请重新操作";
            return false;
        }
        return SendMutationCommand(command, player, item_id, value, slot, aux,
                                   flags, purpose, 0, error, nullptr);
    };
    context.send_value = [](isaac_lens::CommandType command, int kind,
                            int value, int slot, std::wstring& error) {
        return SendValueCommand(command, kind, value, slot, error);
    };
    context.read_current_resource = [](std::uint64_t session, std::uint32_t player,
                                       int resource_kind, int& value, std::wstring& error) {
        if (session == 0 || session != g_controller_context.agent.ActiveSessionId() ||
            !g_controller_context.advanced_mode || !IsWritablePipeSession() ||
            player >= g_controller_context.game_state.player_count) {
            error = L"连接或玩家状态已变化，请同步后重新操作";
            return false;
        }
        const auto capability = MutationCapabilityForKind(resource_kind);
        value = ResourceValue(g_controller_context.game_state, static_cast<int>(player), resource_kind);
        if (capability == 0 || value < 0 ||
            (g_controller_context.mutation_capabilities.load() & capability) != capability) {
            error = L"原玩家的资源尚未回读或该资源暂不可修改";
            return false;
        }
        return true;
    };
    context.add_resource_for_player = [](isaac_lens::CommandType command, std::uint64_t session,
                                       std::uint32_t player, int resource_kind, int delta,
                                       int slot, std::wstring& error) {
        if (session != g_controller_context.agent.ActiveSessionId() ||
            !g_controller_context.advanced_mode || !IsWritablePipeSession()) {
            error = L"确认后连接状态已变化，未发送修改";
            return false;
        }
        if (!g_controller_context.mutation.BeginCollectiblePending()) {
            error = L"已有修改命令正在等待结果";
            return false;
        }
        const bool sent = SendMutationCommand(command, player, resource_kind, delta,
            slot, 0, isaac_lens::command_flag_resource_delta, MutationPurpose::normal,
            0, error, nullptr);
        if (!sent) g_controller_context.mutation.ClearCollectiblePending();
        return sent;
    };
    context.pickup_catalog_mode = [] {
        if (g_operation_inputs && g_operation_inputs->manual_pickup) return false;
        return !g_controller_context.pickup_catalog_state.manual_override;
    };
    context.pickup_request = [] {
        return pickup_catalog_ui::CurrentRequest(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
    };
    context.selected_player_properties_available = [] {
        return g_controller_context.selected_player_index < g_controller_context.game_state.player_count &&
            g_controller_context.selected_player_index < isaac_lens::kMaxPlayers &&
            (g_controller_context.game_state.player_states[g_controller_context.selected_player_index].flags &
             isaac_lens::player_state_properties) != 0;
    };
    context.speed_pinned = [] {
        return ModifierRowIsPinned(ModifierRow::move_speed, g_controller_context.selected_player_index);
    };
    switch (kind) {
    case RoomCommandRequestKind::spawn_collectible:
        if (fixed) room_commands::RequestSpawnCollectible(
            context, value_1, value_2);
        else room_commands::RequestSpawnCollectible(context);
        return true;
    case RoomCommandRequestKind::spawn_basic_pickup:
        if (pickup != nullptr) room_commands::RequestSpawnBasicPickup(context, *pickup);
        else room_commands::RequestSpawnBasicPickup(context);
        return true;
    case RoomCommandRequestKind::clear_room:
        room_commands::RequestClearRoom(context); return true;
    case RoomCommandRequestKind::previous_room:
        room_commands::RequestPreviousRoom(context); return true;
    case RoomCommandRequestKind::open_doors:
        room_commands::RequestOpenDoors(context); return true;
    case RoomCommandRequestKind::reroll_room:
        room_commands::RequestRerollRoom(context); return true;
    case RoomCommandRequestKind::reset_room:
        room_commands::RequestResetRoom(context); return true;
    case RoomCommandRequestKind::teleport_room:
        if (fixed) room_commands::RequestTeleportRoom(context, value_1);
        else room_commands::RequestTeleportRoom(context);
        return true;
    case RoomCommandRequestKind::spawn_enemy:
        if (fixed) room_commands::RequestSpawnEnemy(
            context, value_1, value_2, value_3, value_4);
        else room_commands::RequestSpawnEnemy(context);
        return true;
    case RoomCommandRequestKind::speed:
        room_commands::RequestSpeedTarget(context); return true;
    case RoomCommandRequestKind::restore_speed:
        room_commands::RequestRestoreSpeed(context); return true;
    case RoomCommandRequestKind::god_mode:
        room_commands::RequestToggleGodMode(context); return true;
    }
    return false;
}

void RequestSpawnCollectible() {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_collectible);
}
void RequestSpawnCollectible(int item_id, int count) {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_collectible,
                             true, item_id, count);
}
const wchar_t* BasicPickupVariantLabel(int variant) {
    return items::BasicPickupVariantLabel(variant);
}

void RequestSpawnBasicPickup() {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_basic_pickup);
}
void RequestSpawnBasicPickup(const pickups::SpawnRequest& request) {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_basic_pickup,
                             true, 0, 0, 0, 0, &request);
}
void RequestClearRoom() {
    HandleRoomCommandRequest(RoomCommandRequestKind::clear_room);
}
void RequestPreviousRoom() {
    HandleRoomCommandRequest(RoomCommandRequestKind::previous_room);
}
void RequestOpenDoors() {
    HandleRoomCommandRequest(RoomCommandRequestKind::open_doors);
}
void RequestRerollRoom() {
    HandleRoomCommandRequest(RoomCommandRequestKind::reroll_room);
}
void RequestResetRoom() {
    HandleRoomCommandRequest(RoomCommandRequestKind::reset_room);
}
void RequestTeleportRoom() {
    HandleRoomCommandRequest(RoomCommandRequestKind::teleport_room);
}
void RequestTeleportRoom(int target) {
    HandleRoomCommandRequest(RoomCommandRequestKind::teleport_room,
                             true, target);
}
void RequestSpawnEnemy() {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_enemy);
}
void RequestSpawnEnemy(int type, int variant, int subtype, int count) {
    HandleRoomCommandRequest(RoomCommandRequestKind::spawn_enemy,
                             true, type, variant, subtype, count);
}
void RequestSpeedTarget() {
    HandleRoomCommandRequest(RoomCommandRequestKind::speed);
}
void RequestRestoreSpeed() {
    HandleRoomCommandRequest(RoomCommandRequestKind::restore_speed);
}
void RequestToggleGodMode() {
    HandleRoomCommandRequest(RoomCommandRequestKind::god_mode);
}

void UpdateCheckpointControls() {
    auto& state = g_controller_context.test_checkpoint_state;
    SetText(g_controller_context.app.checkpoint_auto,
            state.automatic_capture ? L"自动保护：开"
                                    : L"自动保护：关");
    SetText(g_controller_context.app.checkpoint_status,
            test_checkpoint::StatusText(state));

    const auto activity = g_controller_context.mutation.Activity();
    const bool writable = IsWritablePipeSession() &&
        g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped() && !activity.Busy() &&
        !g_controller_context.mutation.CollectibleCommandPending();
    std::wstring restore_error;
    const bool valid_target = test_checkpoint::ValidateRestoreTarget(
        state, g_controller_context.game_state,
        g_controller_context.selected_player_index, restore_error);
    SetControlEnabled(g_controller_context.app.checkpoint_create, writable);
    SetControlEnabled(g_controller_context.app.checkpoint_restore,
                      writable && valid_target &&
                          state.restore_phase == test_checkpoint::RestorePhase::idle);
    SetControlEnabled(g_controller_context.app.checkpoint_auto,
                      state.restore_phase == test_checkpoint::RestorePhase::idle);
}

void FinishTestCheckpointRestore(bool success, const std::wstring& detail) {
    auto& state = g_controller_context.test_checkpoint_state;
    std::wstring skipped;
    for (const auto& item : state.pending_skipped) {
        if (!skipped.empty()) skipped += L"、";
        skipped += item;
    }
    state.restore_phase = test_checkpoint::RestorePhase::idle;
    state.pending_value_groups.clear();
    state.pending_skipped.clear();
    const std::wstring status = success && skipped.empty()
        ? L"测试前状态恢复完成：可恢复部分均已逐项回读验证。"
        : success
        ? L"测试前状态已恢复可执行部分；本次未恢复：" + skipped + L"。"
        : L"测试前状态恢复未完成：" + detail;
    SetText(g_controller_context.app.loadout_status, status);
    PostResultLog(status, !success ? LogSeverity::error :
        skipped.empty() ? LogSeverity::success : LogSeverity::warning);
    UpdateCheckpointControls();
    RequestUiRefresh(UiDirty::history | UiDirty::mutation_controls);
}

void StartTestCheckpointValueRestore() {
    auto& state = g_controller_context.test_checkpoint_state;
    if (state.restore_phase != test_checkpoint::RestorePhase::collectibles &&
        state.restore_phase != test_checkpoint::RestorePhase::values) {
        return;
    }
    if (state.pending_value_groups.empty()) {
        FinishTestCheckpointRestore(true, L"");
        return;
    }
    state.restore_phase = test_checkpoint::RestorePhase::values;
    std::vector<LoadoutValuePlanGroup> groups =
        std::move(state.pending_value_groups);
    if (!g_controller_context.mutation.BeginLoadoutPlan(
            std::move(groups), g_controller_context.selected_player_index,
            state.snapshot.metadata.name)) {
        FinishTestCheckpointRestore(false, L"无法取得数值事务队列");
        return;
    }
    SetText(g_controller_context.app.loadout_status,
            L"正在恢复测试前的资源、心状态、属性与装备槽；失败会逆序恢复本次步骤。");
    UpdateCheckpointControls();
    StartLoadoutValuePlanGroup(0, false);
}

void HandleCheckpointValuePlanFinished(bool success) {
    if (g_controller_context.test_checkpoint_state.restore_phase !=
        test_checkpoint::RestorePhase::values) {
        return;
    }
    FinishTestCheckpointRestore(success,
        success ? L"" : L"数值或槽位组未通过回读，已执行事务级自动恢复");
}

void MaybeCaptureAutomaticTestCheckpoint() {
    auto& state = g_controller_context.test_checkpoint_state;
    if (!state.automatic_capture ||
        g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers ||
        state.restore_phase != test_checkpoint::RestorePhase::idle) {
        return;
    }
    const auto result = test_checkpoint::Capture(
        state, g_controller_context.game_state,
        g_controller_context.selected_player_index,
        L"",
        test_checkpoint::Origin::automatic);
    if (result.captured || result.preserved_manual) PostLog(result.message);
    UpdateCheckpointControls();
}

void RequestCreateTestCheckpoint() {
    if (g_controller_context.pending_player_selection != isaac_lens::kMaxPlayers) {
        SetText(g_controller_context.app.loadout_status,
                L"临时恢复点未创建：请等待玩家切换确认。");
        return;
    }
    if (g_controller_context.mutation.IsBusy() ||
        g_controller_context.mutation.CollectibleCommandPending()) {
        SetText(g_controller_context.app.loadout_status,
                L"临时恢复点未创建：请等待当前修改完成并刷新状态。");
        return;
    }
    const auto result = test_checkpoint::Capture(
        g_controller_context.test_checkpoint_state,
        g_controller_context.game_state,
        g_controller_context.selected_player_index,
        L"",
        test_checkpoint::Origin::manual);
    SetText(g_controller_context.app.loadout_status, result.message +
        (result.captured ? L"\r\n" + test_checkpoint::CoverageText(
            g_controller_context.test_checkpoint_state) : L""));
    PostLog(result.message);
    UpdateCheckpointControls();
}

void ToggleAutomaticTestCheckpoint() {
    auto& state = g_controller_context.test_checkpoint_state;
    state.automatic_capture = !state.automatic_capture;
    PostLog(state.automatic_capture
        ? L"已开启批量修改前自动创建临时恢复点。"
        : L"已关闭批量修改前自动创建；手动恢复点仍会保留到本次连接结束。");
    UpdateCheckpointControls();
}

void FinishModifierDrafts(bool success) {
    auto& drafts = g_controller_context.modifier_drafts;
    drafts.Finish(success);
    PostResultLog(success ? L"数值草稿应用完成：游戏已回读确认；提交后继续编辑的内容仍保留。"
                         : L"数值草稿应用未完成：请查看事务结果；未应用内容已保留，不会自动重试。",
                  success ? LogSeverity::success : LogSeverity::warning);
    RequestUiRefresh(UiDirty::mutation_controls);
}


void RequestRestoreTestCheckpoint() {
    auto& state = g_controller_context.test_checkpoint_state;
    std::wstring error;
    if (!test_checkpoint::ValidateRestoreTarget(
            state, g_controller_context.game_state,
            g_controller_context.selected_player_index, error)) {
        SetText(g_controller_context.app.loadout_status,
                L"测试前状态恢复未开始：" + error + L"。");
        PostLog(L"测试前状态恢复已拦截：" + error + L"。");
        return;
    }
    if (g_controller_context.mutation.IsBusy() ||
        g_controller_context.mutation.CollectibleCommandPending()) {
        SetText(g_controller_context.app.loadout_status,
                L"测试前状态恢复未开始：已有修改事务正在等待回读。");
        return;
    }

    const auto original_session = g_controller_context.game_state.session_id;
    const auto original_player = g_controller_context.selected_player_index;
    const auto saved_snapshot = state.snapshot;
    auto scope = loadout::RecordedRestoreScope(saved_snapshot);
    auto allowed = scope;
    allowed.collectibles = allowed.collectibles &&
        g_controller_context.game_state.collectibles_available &&
        g_controller_context.game_state.selected_player == original_player &&
        g_controller_context.pending_player_selection == isaac_lens::kMaxPlayers;
    if (scope.collectibles && !allowed.collectibles)
        PostLog(L"当前玩家道具尚未回读，本次不提供道具恢复；其他已记录范围仍可选择。");
    scope = loadout::IntersectRestoreScope(scope, allowed);
    if (!scope.Any()) {
        SetText(g_controller_context.app.loadout_status,
                L"恢复未开始：所选玩家的道具尚未回读，请同步后重试。");
        return;
    }
    if (!loadout::SelectRestoreScope(g_controller_context.app.window, saved_snapshot,
            scope, L"恢复测试前状态 · 选择范围", allowed)) return;
    const auto target_valid = [&] {
        return IsWritablePipeSession() && g_controller_context.advanced_mode &&
            !g_controller_context.mutation.CommandsStopped() &&
            original_session == g_controller_context.game_state.session_id &&
            original_player == g_controller_context.selected_player_index &&
            (!scope.collectibles || g_controller_context.game_state.collectibles_available) &&
            !g_controller_context.mutation.IsBusy() &&
            !g_controller_context.mutation.CollectibleCommandPending() &&
            test_checkpoint::ValidateRestoreTarget(state, g_controller_context.game_state,
                original_player, error);
    };
    if (!target_valid()) {
        PostLog(L"选择范围期间目标或连接已变化：测试前状态未恢复。");
        return;
    }

    const auto make_item_plan = [&] { return loadout::BuildCollectibleApplyPlan(
        saved_snapshot, g_controller_context.game_state.collectibles,
        g_controller_context.selected_player_index, ItemDisplayName,
        ValidateCollectibleMutation, CollectibleCommandFlags,
        [](isaac_lens::CommandType command, int item_id, bool metadata_missing) {
            return CollectibleProtectionReason(
                CollectibleProtectionForMutation(command, item_id),
                metadata_missing);
        },
        [](int item_id) { return FindItemMetadata(item_id) != nullptr; }, scope); };
    auto item_plan = make_item_plan();
    if (!item_plan.ready && !item_plan.no_change) {
        const std::wstring reason = !item_plan.status.empty()
            ? item_plan.status : item_plan.log;
        SetText(g_controller_context.app.loadout_status,
                L"测试前状态恢复未开始：" + reason);
        PostLog(L"测试前状态恢复已拦截：" + reason);
        return;
    }

    const auto make_value_plan = [&] { return loadout::BuildLoadoutValuePlan(
        saved_snapshot, g_controller_context.game_state.player_states[original_player],
        g_controller_context.mutation_capabilities.load(),
        [](std::int32_t kind) {
            return ResourceValue(g_controller_context.game_state,
                static_cast<std::int32_t>(g_controller_context.selected_player_index),
                kind);
        },
        [](std::int32_t kind, std::int32_t& value, std::int32_t& aux,
           std::int32_t& aux2, std::int32_t slot) {
            return ReadMutationValue(g_controller_context.game_state,
                static_cast<std::int32_t>(g_controller_context.selected_player_index),
                kind, value, aux, aux2, slot);
        }, true, true, scope); };
    auto value_plan = make_value_plan();

    const auto preview = loadout::RestoreScopeText(scope) + L"\r\n\r\n" + item_plan.preview +
        L"\r\n" + loadout::BuildLoadoutValuePlanPreview(saved_snapshot, value_plan);
    if (MessageBoxW(g_controller_context.app.window, preview.c_str(),
            L"恢复测试前状态 · 变化预览", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    if (!target_valid()) {
        PostLog(L"预览期间目标或连接已变化：恢复未开始。");
        return;
    }

    const auto latest_items = make_item_plan();
    const auto latest_values = make_value_plan();
    if ((!latest_items.ready && !latest_items.no_change) ||
        latest_items.preview != item_plan.preview ||
        loadout::BuildLoadoutValuePlanPreview(saved_snapshot, latest_values) !=
            loadout::BuildLoadoutValuePlanPreview(saved_snapshot, value_plan)) {
        PostLog(L"预览期间道具或数值已变化：恢复未开始，请重新预览。");
        return;
    }
    item_plan = latest_items;
    value_plan = latest_values;

    state.pending_value_groups = value_plan.groups;
    state.pending_skipped = value_plan.skipped;
    state.restore_phase = test_checkpoint::RestorePhase::collectibles;
    SetText(g_controller_context.app.loadout_status,
            L"测试前状态恢复已开始：仅恢复已选择范围，逐项等待回读。");
    PostLog(L"测试前状态恢复开始；" + test_checkpoint::CoverageText(state) + L"。");
    UpdateCheckpointControls();

    if (!item_plan.ready) {
        StartTestCheckpointValueRestore();
        return;
    }
    if (!g_controller_context.mutation.BeginBatchPlan(
            item_plan.commands.front(), item_plan.commands,
            g_controller_context.selected_player_index, item_plan.item_ids,
            item_plan.command_flags, true,
            L"测试前状态恢复未开始：已有修改事务正在等待回读。")) {
        FinishTestCheckpointRestore(false, L"无法取得收藏品事务队列");
        return;
    }
    std::uint64_t request_id = 0;
    if (!SendCollectibleCommandForPlayer(
            item_plan.commands.front(), item_plan.item_ids.front(),
            g_controller_context.selected_player_index, error, &request_id,
            MutationPurpose::batch, 0, item_plan.command_flags.front())) {
        g_controller_context.mutation.CancelBatch();
        FinishTestCheckpointRestore(false, L"第一项收藏品恢复无法发送：" + error);
        return;
    }
    g_controller_context.mutation.SetBatchPendingRequest(request_id);
}

void RequestBatchCollectibleCommand(isaac_lens::CommandType type) {
    HandleMutationCommandRequest(type == isaac_lens::CommandType::add_collectible
            ? MutationCommandRequestKind::batch_add
            : MutationCommandRequestKind::batch_remove);
}
batch_commands::ResultTransition HandleBatchCommandResult(const isaac_lens::CommandResultPacket& packet) {
    isaac_lens::controller::mutation_commands::Context context;
    mutation_commands::BindController(context, g_controller_context);
    context.item_display_name = ItemDisplayName;
    context.validate_collectible = ValidateCollectibleMutation;
    context.collectible_flags = CollectibleCommandFlags;
    context.current_collectible_count = [](std::int32_t item_id) {
        return CurrentCollectibleCount(item_id);
    };
    context.post_log = PostLog;
    context.send_collectible = [](isaac_lens::CommandType command, int item_id,
                                  std::uint32_t player, std::wstring& error,
                                  std::uint64_t* request_id,
                                  MutationPurpose purpose,
                                  std::uint64_t undo_target,
                                  std::uint32_t flags) {
        return SendCollectibleCommandForPlayer(command, item_id, player, error,
                                                request_id, purpose,
                                                undo_target, flags);
    };
    context.cancel_batch = [](const std::wstring& reason) {
        CancelBatchCommand(reason);
        if (g_controller_context.test_checkpoint_state.restore_phase ==
            test_checkpoint::RestorePhase::collectibles) {
            FinishTestCheckpointRestore(false, reason);
        }
    };
    context.apply_batch_result = [](const isaac_lens::CommandResultPacket& value) {
        return g_controller_context.mutation.ApplyBatchResult(value, CollectibleCommandFlags);
    };
    context.set_batch_pending = [](std::uint64_t request_id) {
        g_controller_context.mutation.SetBatchPendingRequest(request_id);
    };
    const auto transition =
        mutation_commands::HandleBatchCommandResult(context, packet);
    if (g_controller_context.test_checkpoint_state.restore_phase ==
        test_checkpoint::RestorePhase::collectibles) {
        if (!transition.failure.empty()) {
            FinishTestCheckpointRestore(false, transition.failure);
        } else if (transition.completed) {
            if (transition.rollback_completed) {
                FinishTestCheckpointRestore(false,
                    L"收藏品恢复未通过回读，已逆序恢复本次收藏品步骤");
            } else if (transition.loadout_completed) {
                StartTestCheckpointValueRestore();
            }
        }
    }
    return transition;

}
bool FindLatestUndoableHistoryEntry(CommandHistoryEntry& result) {
    const auto session = g_controller_context.agent.ActiveSessionId();
    if (session == 0 || !g_controller_context.game_state.active ||
        !CurrentWriteGateContext().snapshot_usable) return false;
    const auto entries = g_controller_context.mutation.HistorySnapshot();
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (history::MatchesCurrentState(*it, session,
            static_cast<int>(g_controller_context.selected_player_index),
            g_controller_context.mutation_capabilities.load(),
            [](int id) { return CurrentCollectibleCount(id); },
            [](int player, int kind, int slot, int& value, int& aux, int& aux2) {
                return CurrentMutationValue(player, kind, value, aux, aux2, slot);
            }, [](int player, int& encoded_speed) {
                const auto& game = g_controller_context.game_state;
                if (player < 0 || static_cast<std::uint32_t>(player) >= game.player_count ||
                    static_cast<std::uint32_t>(player) >= isaac_lens::kMaxPlayers) return false;
                const auto& state = game.player_states[player];
                if ((state.flags & isaac_lens::player_state_properties) == 0 ||
                    !std::isfinite(state.move_speed) || state.move_speed < 0.10f || state.move_speed > 5.00f)
                    return false;
                encoded_speed = static_cast<int>(std::lround(state.move_speed * 100.0f));
                return true;
            })) { result = *it; return true; }
    }
    return false;
}


void RequestUndoLast() {
    CommandHistoryEntry latest{};
    if (!FindLatestUndoableHistoryEntry(latest)) {
        PostLog(L"当前会话没有状态仍匹配的可撤销操作。");
        UpdateHistoryUndoControl();
        return;
    }
    if (latest.player_index != static_cast<std::int32_t>(g_controller_context.selected_player_index)) {
        PostLog(L"撤销已暂停：请先切换到命令执行时的目标玩家。");
        return;
    }
    if ((latest.command == isaac_lens::CommandType::add_collectible ||
         latest.command == isaac_lens::CommandType::remove_collectible) &&
        CurrentCollectibleCount(latest.item_id) != latest.after_count) {
        PostLog(L"撤销已暂停：道具数量已发生其他变化，未强行覆盖当前状态。");
        UpdateHistoryUndoControl();
        return;
    }

    if (latest.command == isaac_lens::CommandType::run_add_life) {
        int current = -1, aux = -1, aux2 = -1;
        if (latest.value_changes.size() != 1 ||
            !ReadMutationValue(g_controller_context.game_state, latest.player_index,
                isaac_lens::mutation_extra_lives, current, aux, aux2, 0) ||
            current != latest.value_changes.front().after_value) {
            PostLog(L"撤销已暂停：额外生命已变化或快照不可用，未覆盖当前状态。");
            return;
        }
    }
    const auto undo_plan = g_controller_context.mutation.BuildUndoValuePlan(
            latest, g_controller_context.mutation_capabilities.load(), g_controller_context.selected_player_index,
            g_controller_context.selected_player_index < g_controller_context.game_state.player_count
                ? g_controller_context.game_state.player_states[g_controller_context.selected_player_index].max_pocket_items : 0,
            [](std::int32_t kind) { return MutationCapabilityForKind(kind); });
    const bool value_history_command =
        latest.command == isaac_lens::CommandType::set_resource ||
        latest.command == isaac_lens::CommandType::set_health ||
        latest.command == isaac_lens::CommandType::set_active_charge ||
        latest.command == isaac_lens::CommandType::set_trinket ||
        latest.command == isaac_lens::CommandType::set_card ||
        latest.command == isaac_lens::CommandType::set_pill ||
        latest.command == isaac_lens::CommandType::run_set_property ||
        latest.command == isaac_lens::CommandType::run_set_speed ||
        latest.command == isaac_lens::CommandType::run_set_max_hearts ||
        latest.command == isaac_lens::CommandType::run_set_active_item ||
        latest.command == isaac_lens::CommandType::run_add_life;
    if (undo_plan.valid) {
        if (!g_controller_context.mutation.BeginValueTransaction(
                latest.command, static_cast<std::uint32_t>(latest.player_index),
                undo_plan.steps, [] { return g_controller_context.agent.NextRequestId(); },
                L"撤销未开始：已有修改事务正在等待回读。", L"",
                latest.request_id, undo_plan.recovery_steps, ValueTransactionMode::undo)) {
            PostLog(L"撤销未开始：已有修改事务正在等待回读。");
            return;
        }
        EnableWindow(g_controller_context.app.history_undo, FALSE);
        const bool health = latest.command == isaac_lens::CommandType::set_health;
        const bool charge = latest.command == isaac_lens::CommandType::set_active_charge;
        const bool trinket = latest.command == isaac_lens::CommandType::set_trinket;
        const bool card = latest.command == isaac_lens::CommandType::set_card;
        const bool pill = latest.command == isaac_lens::CommandType::set_pill;
        const bool property = latest.command == isaac_lens::CommandType::run_set_property;
        const bool max_hearts = latest.command == isaac_lens::CommandType::run_set_max_hearts;
        const bool active_item = latest.command == isaac_lens::CommandType::run_set_active_item;
        PostLog(latest.command == isaac_lens::CommandType::run_add_life
                       ? L"正在撤销最近一次额外生命事务。"
                       : health ? L"正在整组撤销最近一次心状态事务。"
                       : charge ? L"正在撤销最近一次主动充能事务。"
                       : trinket ? L"正在撤销最近一次饰品双槽事务。"
                       : card ? L"正在撤销最近一次卡牌槽位事务。"
                       : pill ? L"正在撤销最近一次胶囊槽位事务。"
                       : property ? L"正在撤销最近一次玩家属性事务。"
                       : latest.command == isaac_lens::CommandType::run_set_speed
                           ? L"正在撤销最近一次移动速度事务。"
                       : max_hearts ? L"正在撤销最近一次红心上限事务。"
                       : active_item ? L"正在撤销最近一次主动道具槽事务。"
                       : L"正在整组撤销最近一次资源事务。");
        RequestUiRefresh(UiDirty::mutation_controls);
        SendNextValueTransactionStep();
        return;
    }
    if (value_history_command) {
        PostLog(L"撤销不可用：" + undo_plan.error + L"。");
        return;
    }

    const isaac_lens::CommandType inverse =
        latest.command == isaac_lens::CommandType::add_collectible
            ? isaac_lens::CommandType::remove_collectible
            : isaac_lens::CommandType::add_collectible;
    std::wstring error;
    std::uint64_t request_id = 0;
    if (!SendCollectibleCommandForPlayer(inverse, latest.item_id,
                                         static_cast<std::uint32_t>(latest.player_index), error,
                                         &request_id, MutationPurpose::normal, 0,
                                         CollectibleCommandFlags(inverse, latest.item_id))) {
        PostLog(L"撤销命令发送失败：" + error);
        return;
    }
    g_controller_context.mutation.TrackUndoRequest(request_id, latest.request_id);
    EnableWindow(g_controller_context.app.history_undo, FALSE);
    PostLog(L"正在撤销最近一次命令：" + ItemDisplayName(latest.item_id) + L"。");
}
std::wstring ExecutableDirectory() {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path().wstring();
}

std::string WideToUtf8(const std::wstring& input) {
    return isaac_lens::controller::text::WideToUtf8(input);
}

std::filesystem::path NewReportPath(const wchar_t* prefix) {
    const std::filesystem::path directory = std::filesystem::path(ExecutableDirectory()) / L"reports";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    SYSTEMTIME time{};
    GetLocalTime(&time);
    std::wostringstream name;
    name << prefix << L"_" << std::setfill(L'0') << std::setw(4) << time.wYear
         << std::setw(2) << time.wMonth << std::setw(2) << time.wDay << L"_"
         << std::setw(2) << time.wHour << std::setw(2) << time.wMinute
         << std::setw(2) << time.wSecond << L".txt";
    return directory / name.str();
}

void ExportRuntimeLog() {
    if (g_controller_context.app.log_list == nullptr) return;
    const std::filesystem::path path = NewReportPath(L"isaac_lens_records");
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        PostLog(L"全部记录导出失败：无法创建 reports 文件。");
        return;
    }
    const auto redact_path = [](std::wstring line) {
        constexpr wchar_t replacement[] = L"<游戏路径已隐藏>";
        if (!g_controller_context.app.process_path.empty()) {
            std::size_t offset = 0;
            while ((offset = line.find(g_controller_context.app.process_path, offset)) !=
                   std::wstring::npos) {
                line.replace(offset, g_controller_context.app.process_path.size(), replacement);
                offset += std::size(replacement) - 1;
            }
        }
        return line;
    };

    file << "Isaac Lens session records\n\n[Game events]\n";
    for (const auto& event : g_controller_context.game_event_tracker.Events())
        file << WideToUtf8(redact_path(game_events::FormatEventLine(event))) << "\n";

    file << "\n[Mutation history]\n";
    const auto history_entries = g_controller_context.mutation.HistorySnapshot();
    const isaac_lens::controller::history::FormatCallbacks history_callbacks{
        [](int item_id) { return ItemDisplayName(item_id); },
        [](int value) { return TrinketDisplayLabel(value); },
        [](int kind) { return MutationValueLabel(kind); },
    };
    for (const auto& line : isaac_lens::controller::history::FormatEntries(
             history_entries, history_callbacks))
        file << WideToUtf8(redact_path(line)) << "\n";

    file << "\n[Runtime log]\n";
    const LRESULT count = SendMessageW(g_controller_context.app.log_list, LB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        const LRESULT length = SendMessageW(g_controller_context.app.log_list, LB_GETTEXTLEN, index, 0);
        std::wstring line(length > 0 ? static_cast<std::size_t>(length) + 1 : 1, L'\0');
        SendMessageW(g_controller_context.app.log_list, LB_GETTEXT, index, reinterpret_cast<LPARAM>(line.data()));
        line.resize(wcslen(line.c_str()));
        file << WideToUtf8(redact_path(std::move(line))) << "\n";
    }
    file.close();
    PostLog(L"本局事件、修改历史和运行日志已全部导出（已隐藏游戏路径）：" +
            path.filename().wstring());
}

void ExportDiagnosticsReport() {
    const std::filesystem::path path = NewReportPath(L"isaac_lens_diagnostic");
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        PostLog(L"诊断报告导出失败：无法创建 reports 文件。");
        return;
    }
    const OfflineDatabaseInfo& offline_database =
        g_controller_context.item_library.OfflineDatabase();
    const auto mutation_activity = g_controller_context.mutation.Activity();
    file << "Isaac Lens diagnostic report\n"
         << "controller_version=Antigravity_MultiVer_20261118\n"
         << "protocol_version=" << isaac_lens::kProtocolVersion << "\n"
         << "agent_version=" << isaac_lens::kAgentVersion << "\n"
         << "process_id=" << g_controller_context.app.process_id << "\n"
         << "game_path=<hidden>\n"
         << "game_compatibility=" << WideToUtf8(g_controller_context.game_compatibility_diagnostic) << "\n"
         << "supported_build=" << (g_controller_context.app.supported_build ? "true" : "false") << "\n"
         << "connection_phase=" << WideToUtf8(AgentConnectionPhaseLabel(
                g_controller_context.agent.ConnectionPhase())) << "\n"
         << "active_session_id=" << g_controller_context.agent.ActiveSessionId() << "\n"
         << "last_closed_session_id=" << g_controller_context.agent.LastClosedSessionId() << "\n"
         << "pipe_connected=" << (g_controller_context.agent.PipeConnected() ? "true" : "false") << "\n"
         << "connection_ui_status=" << g_controller_context.agent.connection.ui_status.load() << "\n"
         << "connection_started_ms=" << g_controller_context.agent.connection.connection_started_milliseconds.load() << "\n"
         << "last_packet_ms=" << g_controller_context.agent.connection.last_packet_milliseconds.load() << "\n"
         << "last_heartbeat_ms=" << g_controller_context.agent.connection.last_heartbeat_milliseconds.load() << "\n"
         << "last_snapshot_ms=" << g_controller_context.agent.connection.last_snapshot_milliseconds.load() << "\n"
         << "resolver_flags=" << g_controller_context.resolver_flags.load() << "\n"
         << "last_resolver_flags=" << g_controller_context.last_resolver_flags.load() << "\n"
         << "missing_snapshot_resolvers=" << isaac_lens::runtime_resolver::MissingSnapshotResolvers(g_controller_context.last_resolver_flags.load()) << "\n"
         << "dispatcher_status=" << g_controller_context.dispatcher_status.load() << "\n"
         << "dispatcher_window_thread=" << g_controller_context.dispatcher_window_thread.load() << "\n"
         << "dispatcher_thread=" << g_controller_context.dispatcher_thread.load() << "\n"
         << "runtime_read_status=" << g_controller_context.runtime_read_status.load() << "\n"
         << "runtime_read_groups=" << g_controller_context.runtime_read_groups.load() << "\n"
         << "runtime_failed_groups=" << g_controller_context.runtime_failed_groups.load() << "\n"
         << "runtime_exception_code=" << g_controller_context.runtime_exception_code.load() << "\n"
         << "state_refresh_pending=" << (g_controller_context.agent.IsStateRefreshPending() ? "true" : "false") << "\n"
         << "commands_stopped=" << (g_controller_context.mutation.CommandsStopped() ? "true" : "false") << "\n"
         << "mutation_phase=" << WideToUtf8(
                isaac_lens::controller::MutationService::ActivityPhaseLabel(
                    mutation_activity.phase)) << "\n"
         << "mutation_request_id=" << mutation_activity.request_id << "\n"
         << "mutation_session_id=" << mutation_activity.session_id << "\n"
         << "mutation_player_index=" << mutation_activity.player_index << "\n"
         << "mutation_progress=" << mutation_activity.completed_steps << "/"
         << mutation_activity.total_steps << "\n"
         << "mutation_capabilities=" << g_controller_context.mutation_capabilities.load() << "\n"
         << "inventory_active=" << (g_controller_context.game_state.active ? "true" : "false") << "\n"
         << "player_count=" << g_controller_context.game_state.player_count << "\n"
         << "stage=" << g_controller_context.game_state.stage << "\n"
         << "room=" << g_controller_context.game_state.room_index << "\n"
         << "offline_data_ready=" << (g_controller_context.item_library.OfflineDataReadyRef() ? "true" : "false") << "\n"
         << "offline_data_status="
         << WideToUtf8(OfflineDataStatusLabel(offline_database.status)) << "\n"
         << "offline_manifest_schema=" << offline_database.schema_version << "\n"
         << "offline_manifest_verified="
         << (offline_database.manifest_verified ? "true" : "false") << "\n"
         << "offline_required_files=" << offline_database.required_files_present
         << "/" << offline_database.required_files_total << "\n"
         << "offline_database_verified="
         << (offline_database.database_verified ? "true" : "false") << "\n"
         << "offline_database_sha256_expected="
         << WideToUtf8(offline_database.database_sha256) << "\n"
         << "offline_database_sha256_actual="
         << WideToUtf8(offline_database.actual_database_sha256) << "\n"
         << "wiki_items=" << g_controller_context.item_library.WikiItems().size() << "\n"
         << "chinese_wiki_items=" << g_controller_context.item_library.ChineseWikiCount() << "\n"
         << "search_entries=" << g_controller_context.item_library.SearchIndex().size() << "\n"
         << "privacy_note=game paths and machine-specific paths are intentionally omitted\n";
    file.close();
    PostLog(L"诊断报告已导出（未包含游戏路径）：" + path.filename().wstring());
}

loadout_ui::Context MakeLoadoutCoordinatorContext() {
    loadout_ui::Context context;
    context.controller = &g_controller_context;
    context.item_display_name = ItemDisplayName;
    context.validate_collectible = ValidateCollectibleMutation;
    context.collectible_flags = CollectibleCommandFlags;
    context.protection_reason = [](
        isaac_lens::CommandType command, int item_id, bool metadata_missing) {
        return CollectibleProtectionReason(
            CollectibleProtectionForMutation(command, item_id), metadata_missing);
    };
    context.metadata_exists = [](int item_id) {
        return FindItemMetadata(item_id) != nullptr;
    };
    context.trinket_label = TrinketDisplayLabel;
    context.player_type_label = PlayerTypeLabel;
    context.select_scope = [](const LoadoutSnapshotData& snapshot, loadout::RestoreScope& scope,
                              const std::wstring& title, const loadout::RestoreScope& allowed) {
        return loadout::SelectRestoreScope(g_controller_context.app.window, snapshot, scope, title, allowed);
    };
    context.confirm = [](const std::wstring& text, const std::wstring& title,
                         UINT type) {
        return IsaacLensMessageBox(g_controller_context.app.window, text.c_str(), title.c_str(), type) == IDYES;
    };
    context.send_collectible = [](
        isaac_lens::CommandType command, int item_id, std::uint32_t flags,
        std::wstring& error) {
        return SendCollectibleCommandForPlayer(
            command, item_id, g_controller_context.selected_player_index, error, nullptr,
            MutationPurpose::batch, 0, flags);
    };
    context.cancel_batch = CancelBatchCommand;
    context.post_mutation_refresh = [] {
        RequestUiRefresh(UiDirty::mutation_controls);
    };
    context.post_history_refresh = [] {
        RequestUiRefresh(UiDirty::history);
    };
    context.send_next_value_step = SendNextValueTransactionStep;
    context.value_plan_finished = [](bool success) {
        if (g_controller_context.modifier_drafts.batch_active) FinishModifierDrafts(success);
        HandleCheckpointValuePlanFinished(success);
    };
    context.before_batch_mutation = MaybeCaptureAutomaticTestCheckpoint;
    context.before_value_plan = MaybeCaptureAutomaticTestCheckpoint;
    context.post_log = PostLog;
    return context;
}

void RefreshLoadoutList() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RefreshList(context);
    UpdateMutationControls();
}
void LoadSelectedLoadoutMetadata() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::LoadSelectedMetadata(context);
    UpdateMutationControls();
}
void RequestLoadoutDiffPreview() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestDiffPreview(context);
}
void RequestLoadoutApplyItems() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyItems(context);
}
void RequestLoadoutApplyResources() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyResources(context);
}
void RequestLoadoutApplyHealth() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyHealth(context);
}

bool StartLoadoutValueTransaction(isaac_lens::CommandType command,
                                  std::vector<ValueMutationStep> steps,
                                  const std::wstring& status,
                                  const std::wstring& log_message) {
    auto context = MakeLoadoutCoordinatorContext();
    return loadout_ui::StartValueTransaction(
        context, command, std::move(steps), status, log_message);
}

void StartLoadoutValuePlanGroup(std::size_t group_index, bool rollback) {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::StartValuePlanGroup(context, group_index, rollback);
}

void HandleLoadoutValuePlanApplyCompleted(
    std::size_t group_index, const std::vector<ValueMutationStep>& steps) {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::HandleValuePlanApplyCompleted(context, group_index, steps);
}

void HandleLoadoutValuePlanRollbackCompleted(std::size_t group_index) {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::HandleValuePlanRollbackCompleted(context, group_index);
}

void HandleLoadoutValuePlanFailure(const std::wstring& reason) {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::HandleValuePlanFailure(context, reason);
}



void RequestLoadoutApplyCharge() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyCharge(context);
}


void RequestLoadoutApplyTrinkets() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyTrinkets(context);
}


void RequestLoadoutApplyPocket(bool card) {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyPocket(card, context);
}

void RequestLoadoutApplyCards() { RequestLoadoutApplyPocket(true); }
void RequestLoadoutApplyPills() { RequestLoadoutApplyPocket(false); }

void RequestLoadoutApplyValues() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestApplyValues(context);
}

void RequestSaveLoadout() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestSave(context);
    UpdateMutationControls();
}

void RequestDeleteLoadout() {
    auto context = MakeLoadoutCoordinatorContext();
    loadout_ui::RequestDelete(context);
    UpdateMutationControls();
}

bool RequestPresetLoadout(const std::wstring& file_name, bool values) {
    auto context = MakeLoadoutCoordinatorContext();
    if (!loadout_ui::SelectFileName(context, file_name)) return false;
    if (values) loadout_ui::RequestApplyValues(context);
    else loadout_ui::RequestApplyItems(context);
    return true;
}

void ExecuteHotkeyPreset(HotkeyAction action) {
    const auto preset = g_controller_context.hotkeys.PresetForAction(action);
    if (!preset) {
        PostLog(L"快捷操作未执行：找不到预设。");
        return;
    }
    std::wstring validation;
    if (!ValidateHotkeyPreset(*preset, validation)) {
        PostLog(L"快捷操作“" + preset->name + L"”未执行：" + validation);
        return;
    }
    switch (preset->type) {
    case HotkeyPresetType::add_collectible:
        RequestCollectibleQuantityCommand(
            isaac_lens::CommandType::add_collectible,
            preset->values[0], preset->values[1]);
        return;
    case HotkeyPresetType::remove_collectible:
        RequestCollectibleQuantityCommand(
            isaac_lens::CommandType::remove_collectible,
            preset->values[0], preset->values[1]);
        return;
    case HotkeyPresetType::spawn_collectible:
        RequestSpawnCollectible(preset->values[0], preset->values[1]);
        return;
    case HotkeyPresetType::spawn_basic_pickup: {
        const pickups::Entry* entry = g_controller_context.pickup_catalog.Find(
            preset->values[0], preset->values[1]);
        if (entry == nullptr) {
            PostLog(L"快捷操作未执行：基础掉落中文目录中没有该实体编号。");
            return;
        }
        pickups::SpawnRequest request;
        request.method = preset->option ==
            static_cast<int>(HotkeyPresetOption::player)
            ? pickups::SpawnMethod::player : pickups::SpawnMethod::room;
        request.safety = entry->safety;
        request.variant = entry->variant;
        request.subtype = entry->subtype;
        request.count = preset->values[2];
        request.resource_kind = entry->resource_kind;
        request.resource_amount = entry->resource_amount;
        request.name = entry->name;
        request.warning = entry->warning;
        RequestSpawnBasicPickup(request);
        return;
    }
    case HotkeyPresetType::add_resource: {
        const int kind = preset->option == 0 ? isaac_lens::mutation_coins
            : preset->option == 1 ? isaac_lens::mutation_bombs
                                  : isaac_lens::mutation_keys;
        const wchar_t* label = kind == isaac_lens::mutation_coins ? L"硬币"
            : kind == isaac_lens::mutation_bombs ? L"炸弹" : L"钥匙";
        const int current = CurrentResourceValue(
            static_cast<std::int32_t>(g_controller_context.selected_player_index), kind);
        const int maximum = kind == isaac_lens::mutation_coins ? 999 : 99;
        if (current < 0 || preset->values[0] > maximum - current) {
            PostLog(L"快捷操作未执行：资源尚未回读或增加后会超过上限。");
            return;
        }
        pickups::SpawnRequest request;
        request.method = pickups::SpawnMethod::resource;
        request.safety = pickups::Safety::safe;
        request.count = 1;
        request.resource_kind = kind;
        request.resource_amount = preset->values[0];
        request.name = preset->name + L" · " + label + L"增加 " +
            std::to_wstring(preset->values[0]);
        // Reuse the fixed session/player, recheck and game-thread delta path.
        // Never turn an increment into an absolute value from an old snapshot.
        RequestSpawnBasicPickup(request);
        return;
    }
    case HotkeyPresetType::teleport_room:
        RequestTeleportRoom(preset->values[0]);
        return;
    case HotkeyPresetType::spawn_enemy:
        RequestSpawnEnemy(preset->values[0], preset->values[1],
                          preset->values[2], preset->values[3]);
        return;
    case HotkeyPresetType::use_active_slot:
    case HotkeyPresetType::full_charge_active_slot:
    case HotkeyPresetType::use_pocket_slot:
    case HotkeyPresetType::drop_pocket_slot:
    case HotkeyPresetType::drop_trinket_slot: {
        ModifierRow row = ModifierRow::active_slot_one;
        UINT equipment_action = 0;
        std::wstring reason;
        if (!ResolvePresetEquipmentAction(
                *preset, row, equipment_action, reason)) {
            PostLog(L"快捷操作“" + preset->name + L"”未执行：" + reason);
            return;
        }
        RequestEquipmentAction(row, equipment_action);
        return;
    }
    case HotkeyPresetType::apply_loadout_items:
        RequestPresetLoadout(preset->text, false);
        return;
    case HotkeyPresetType::apply_loadout_values:
        RequestPresetLoadout(preset->text, true);
        return;
    case HotkeyPresetType::none:
        break;
    }
    PostLog(L"快捷操作未执行：预设尚未配置。");
}

isaac_lens::controller::ProcessExitWatcher g_process_exit_watcher;
bool g_mutation_watch_active = false;

bool NeedsMutationWatchTimer() {
    if (g_offline_ready != nullptr || g_offline_loader.Busy()) return true;
    for (const auto& memo : g_encyclopedia_status) {
        if (memo.until != 0) return true;
    }
    if (g_encyclopedia_feedback.request != 0) return true;
    if (g_controller_context.agent.IsStateRefreshPending()) return true;
    if (g_controller_context.mutation.IsPendingMutationActive()) return true;
    std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
    for (std::size_t index = 0; index < kModifierRowCount; ++index) {
        if (g_controller_context.modifier_row_feedback_until[index] != 0) return true;
    }
    return false;
}

void EnsureMutationWatchTimer() {
    HWND window = g_controller_context.app.window;
    if (window == nullptr || g_mutation_watch_active) return;
    if (SetTimer(window, kTimerMutationWatch, 500, nullptr) != 0) {
        g_mutation_watch_active = true;
    }
}

void SyncMutationWatchTimer() {
    HWND window = g_controller_context.app.window;
    if (window == nullptr) return;
    if (NeedsMutationWatchTimer()) {
        EnsureMutationWatchTimer();
    } else if (g_mutation_watch_active) {
        KillTimer(window, kTimerMutationWatch);
        g_mutation_watch_active = false;
    }
}

void CheckTargetProcessWatch() {
    if (g_controller_context.app.process_id == 0 || g_controller_context.target_process_lost) return;
    if (IsTargetProcessAlive(g_controller_context.app.process_id)) return;
    g_process_exit_watcher.Reset();
    g_controller_context.target_process_lost = true;
    g_controller_context.app.supported_build = false;
    ResetAgentCapabilityState(false);
    EnableWindow(g_controller_context.app.inject_button, FALSE);
    SetText(g_controller_context.app.process_text, L"游戏进程：已退出");
    SetText(g_controller_context.app.build_text, L"游戏检测：游戏已关闭");
    SetStateSurfaceText(L"这一局 · 游戏已关闭，等待重新启动");
    // The pipe worker may be blocked in a synchronous read after the game has
    // exited. Tear it down now so a subsequent launch can create a fresh pipe
    // instead of being rejected as an already-connected session.
    g_controller_context.agent.Stop();
    PostInactiveInventory();
    PostLog(L"检测到游戏进程已退出；已停止新的写入并主动清理代理连接，等待重新启动。");
    RequestUiRefresh(UiDirty::mutation_controls);
}

void CheckMutationTimeout() {
    // A queued completion message can be lost during shutdown/modal traffic;
    // the existing UI timer also drains the delivery slot without blocking.
    if (auto result = g_offline_loader.TakeReady()) {
        if (g_offline_loader.IsCurrent(*result)) g_offline_ready = std::move(result);
        g_offline_loader.StartPending();
    }
    ApplyReadyOfflineData();
    const ULONGLONG now = GetTickCount64();
    for (std::size_t i = 0; i < g_encyclopedia_status.size(); ++i) {
        auto& memo = g_encyclopedia_status[i];
        if (memo.until != 0 && now >= memo.until) {
            memo = {};
            RequestUiRefresh(i == 0 ? UiDirty::enemy_results : UiDirty::pocket_results);
        }
    }
    if (g_encyclopedia_feedback.request != 0 &&
        g_encyclopedia_feedback.session != g_controller_context.agent.ActiveSessionId()) {
        SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status,
            L"尚未收到游戏最终确认；结果未知，请同步状态后查看，不要重复生成。");
        g_encyclopedia_feedback = {};
    }
    bool feedback_expired = false;
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        for (std::size_t index = 0; index < kModifierRowCount; ++index) {
            if (modifier_feedback::CanExpire(index, now,
                    g_controller_context.modifier_row_feedback_until[index],
                    g_controller_context.modifier_feedback_row,
                    g_controller_context.modifier_feedback_request_id,
                    g_controller_context.modifier_feedback_transaction_active)) {
                g_controller_context.modifier_row_feedback[index].clear();
                g_controller_context.modifier_row_feedback_until[index] = 0;
                feedback_expired = true;
                if (g_controller_context.modifier_feedback_row == static_cast<int>(index))
                    g_controller_context.modifier_feedback_row = -1;
            }
        }
    }
    if (feedback_expired) RequestUiRefresh(UiDirty::mutation_controls);
    std::uint64_t refresh_request_id = 0;
    if (g_controller_context.agent.ExpireStateRefresh(
            now, kMutationTimeoutMilliseconds, refresh_request_id)) {
        PostLog(L"状态刷新超时（request_id " +
            std::to_wstring(refresh_request_id) +
            L"，5 秒未收到有效回包）；旧数值仅供查看，请刷新后再修改。");
        g_controller_context.snapshot_read_usable = false;
        RequestUiRefresh(UiDirty::mutation_controls);
    }
    const auto timeout = g_controller_context.mutation.ExpirePendingMutation(
        now, kMutationTimeoutMilliseconds);
    if (!timeout.expired) {
        SyncMutationWatchTimer();
        return;
    }
    {
        std::lock_guard lock(g_controller_context.modifier_feedback_mutex);
        const int row = g_controller_context.modifier_feedback_row;
        if (row >= 0 && row < static_cast<int>(kModifierRowCount) &&
            g_controller_context.modifier_feedback_request_id == timeout.pending.request_id) {
            g_controller_context.modifier_row_feedback[row] = L"结果未知 · 请求超时，请先同步";
            g_controller_context.modifier_row_feedback_until[row] = now + 7000;
            g_controller_context.modifier_feedback_request_id = 0;
            g_controller_context.modifier_feedback_transaction_active = false;
        }
    }
    CancelQueuedUserOperations(L"前项结果超时，后续操作未发送；请核对游戏");
    if (g_controller_context.test_checkpoint_state.restore_phase != test_checkpoint::RestorePhase::idle)
        FinishTestCheckpointRestore(false, L"请求确认超时，结果未知；后续恢复项目已取消");
    g_controller_context.mutation.ClearUndoState();
    if (g_encyclopedia_feedback.request == timeout.pending.request_id) {
        SetEncyclopediaFeedbackStatus(g_encyclopedia_feedback.status,
            L"游戏确认超时，结果未知；请同步状态后查看，不要重复生成。");
        g_encyclopedia_feedback = {};
    }
    if (g_controller_context.modifier_drafts.batch_active) FinishModifierDrafts(false);
    for (auto& draft : g_controller_context.modifier_drafts.entries) draft.submitted_revision = 0;
    const PendingMutationState& expired = timeout.pending;
    std::wstring detail = L"修改命令超时（" + std::wstring(
        isaac_lens::controller::MutationService::ActivityPhaseLabel(
            timeout.activity.phase)) + L"，玩家 " +
        std::to_wstring(timeout.activity.player_index + 1) + L"，request_id " +
        std::to_wstring(expired.request_id) + L"，5 秒未收到游戏回读）";
    if (timeout.activity.total_steps != 0) {
        detail += L"，已确认 " +
            std::to_wstring(timeout.activity.completed_steps) + L" / " +
            std::to_wstring(timeout.activity.total_steps) + L" 步";
    }
    if (timeout.batch_expired) detail += L"，批量事务已完整释放";
    if (timeout.value_transaction_expired) detail += L"，数值事务已完整释放";
    if (timeout.loadout_plan_expired) detail += L"，配装计划已同步取消";
    std::wstring refresh_error;
    if (SendStateRefreshRequest(refresh_error)) {
        detail += L"，已自动请求重新同步当前局";
    } else if (!refresh_error.empty()) {
        detail += L"，重新同步失败：" + refresh_error;
    }
    PostLog(detail + L"。");
    RequestUiRefresh(UiDirty::mutation_controls);
    SyncMutationWatchTimer();
}

offline_data::Context MakeOfflineDataContext() {
    offline_data::Context context;
    context.controller = &g_controller_context;
    context.post_log = PostLog;
    context.request_refresh = RequestUiRefresh;
    context.rebuild_search_index = RebuildSearchIndex;
    return context;
}

target_refresh::OfflineSummary LoadOfflineDataForTarget(
    const std::filesystem::path& offline_root,
    const std::filesystem::path& game_root) {
    if (g_offline_loader.Request(offline_root, game_root))
        SetText(g_controller_context.app.data_text, L"资料 · 后台读取中");
    const auto& library = g_controller_context.item_library;
    target_refresh::OfflineSummary summary;
    summary.database_count = library.OfflineDatabase().item_count;
    summary.name_count = library.ItemNames().size();
    summary.description_count = library.LocalDescriptionCount();
    summary.wiki_count = library.WikiItems().size();
    summary.metadata_count = library.Metadata().size();
    summary.pool_count = library.PoolMemberships().size();
    return summary;
}

void ReportOfflineData(const target_refresh::OfflineSummary& summary) {
    if (g_offline_loader.Busy() || g_offline_ready) return;
    if (summary.wiki_count != 0)
        PostLog(L"已复用本会话的离线资料；文件未变化，不重复整库校验和解析。");
}

void RefreshTarget() {
    target_refresh::Context context;
    context.controller = &g_controller_context;
    context.find_target_process = [] { return FindTargetProcess(); };
    context.get_process_path = [](DWORD process_id, std::wstring& path,
                                  std::wstring& error) {
        return GetProcessPath(process_id, path, error);
    };
    context.executable_directory = [] {
        return std::filesystem::path(ExecutableDirectory());
    };
    context.load_offline_data = LoadOfflineDataForTarget;
    context.report_offline_data = ReportOfflineData;
    context.match_version = [](const std::wstring& path) {
        const auto facts = isaac_lens::game_build::ReadImageFacts(path);
        const auto result = isaac_lens::game_build::Assess(facts);
        if (g_controller_context.item_library.SetActiveGameFamily(
                result.detected_family)) {
            RequestUiRefresh(UiDirty::search_results | UiDirty::recommendations |
                             UiDirty::details);
        }
        return target_refresh::VersionMatch{result.injection_allowed,
            result.summary,
            isaac_lens::game_build::DiagnosticWithEnvironment(path, facts)};
    };
    context.post_inactive_inventory = [] { PostInactiveInventory(); };
    context.update_mutation_controls = [] {
        RequestUiRefresh(UiDirty::mutation_controls);
    };
    context.post_log = [](const std::wstring& message) { PostLog(message); };
    target_refresh::Refresh(context);
    g_process_exit_watcher.Watch(g_controller_context.app.window,
                                 g_controller_context.app.process_id,
                                 kMessageTargetProcessExited,
                                 kTimerProcessWatch);
    if (g_controller_context.app.process_path.empty()) {
        // Offline reference data must be retryable even without a running
        // game (or when its process path cannot be read).
        static_cast<void>(LoadOfflineDataForTarget(std::filesystem::path(ExecutableDirectory()),
            g_controller_context.item_library.OfflineGameRootRef()));
    }
}



void ShowConnectionDiagnostics() {
    connection_diagnostics::Configure([] {
        connection_diagnostics::State state;
        state.targets = process::ListTargetProcesses(kTargetProcess);
        state.selected_pid = g_controller_context.app.process_id;
        state.selection_confirmed = g_controller_context.preferred_process_id != 0 || state.targets.size() <= 1;
        state.agent_matches = g_controller_context.agent.IsConnectedTo(state.selected_pid);
        state.communicating = g_controller_context.agent.PipeConnected();
        state.interface_known = g_controller_context.resolver_report_received.load() &&
            g_controller_context.dispatcher_ready.load();
        const auto gate = CurrentWriteGateContext();
        state.active_snapshot = gate.snapshot_usable && g_controller_context.game_state.active;
        state.busy = g_controller_context.injection_busy.load() ||
            g_controller_context.mutation.IsBusy() ||
            g_controller_context.mutation.CollectibleCommandPending();
        state.features_available = state.active_snapshot &&
            g_controller_context.mutation_capabilities.load() != isaac_lens::mutation_capability_none;
        state.agent_detail = state.agent_matches ? L"代理属于当前选择的游戏进程。"
            : L"未匹配当前游戏的代理。选择目标后，回主窗口点击连接代理；自检不会自动注入。";
        state.communication_detail = AgentConnectionPhaseLabel(g_controller_context.agent.ConnectionPhase());
        state.interface_detail = L"接口报告：" + std::wstring(
            g_controller_context.resolver_report_received.load() ? L"已收到" : L"未收到") +
            L"；执行分发：" + (g_controller_context.dispatcher_ready.load() ? L"就绪" : L"未就绪");
        state.snapshot_detail = state.active_snapshot
            ? L"已收到当前局次的有效状态，数值读取正常。"
            : state.communicating ? L"通信正常不等于读取正常：请进入一局。若已在局内，请导出报告查看缺失接口或读取失败组。"
                                  : L"尚未建立通信，当前不会有游戏状态。";
        state.feature_detail = state.features_available
            ? L"已发现可用功能；全功能修改默认已解锁，逐项遵循真实接口与 Lua 兜底能力。"
            : L"尚未获得有效状态或修改接口；请先进入一局游戏以同步实时数据。";
        if (g_controller_context.mutation.CommandsStopped()) state.feature_detail += L" 当前已停止命令。";
        return state;
    }, [](DWORD pid, std::wstring& error) {
        if (g_controller_context.injection_busy.load() || g_controller_context.mutation.IsBusy() ||
            g_controller_context.mutation.CollectibleCommandPending()) {
            error = L"已有连接或修改等待结果，请完成后再切换目标。";
            return false;
        }
        const auto targets = process::ListTargetProcesses(kTargetProcess);
        if (std::none_of(targets.begin(), targets.end(), [pid](const auto& target) {
                return target.process_id == pid;
            })) {
            error = L"此游戏进程已退出，请重新自检。";
            return false;
        }
        g_controller_context.preferred_process_id = pid;
        RefreshTarget();
        if (g_controller_context.app.process_id != pid) {
            error = L"目标读取失败，请重新自检。";
            return false;
        }
        PostLog(L"已选择游戏进程 " + std::to_wstring(pid) + L"；未自动连接，请点击连接代理。");
        return true;
    }, ExportDiagnosticsReport);
    connection_diagnostics::Show(g_controller_context.app.window);
}

void StartInjection() {
    if (g_controller_context.preferred_process_id == 0 &&
        process::ListTargetProcesses(kTargetProcess).size() > 1) {
        PostLog(L"检测到多个游戏进程：请在连接自检中先选择目标，再点击连接代理。");
        ShowConnectionDiagnostics();
        return;
    }
    const DWORD process_id = g_controller_context.app.process_id;
    if (!g_controller_context.app.supported_build || process_id == 0) {
        const auto targets = process::ListTargetProcesses(kTargetProcess);
        const bool denied_elevated = !process::IsCurrentProcessElevated() &&
            std::any_of(targets.begin(), targets.end(), [process_id](const auto& t) {
                return (process_id == 0 || t.process_id == process_id) && t.access_denied;
            });
        if (denied_elevated) {
            PostLog(L"目标游戏进程以管理员权限运行（学习版启动器常见），当前已打开连接自检，可点击“管理员重启”完成权限对齐。");
            ShowConnectionDiagnostics();
            return;
        }
        PostLog(L"连接已拒绝：无法读取有效的 32 位游戏文件。");
        return;
    }
    if (g_controller_context.injection_busy.load()) {
        PostLog(L"正在加载或重新接入代理，请等待本次连接结果。");
        return;
    }
    const auto status = g_controller_context.agent.connection.ui_status.load();
    if (g_controller_context.agent.IsConnectedTo(process_id) &&
        status != 4 && status != 7) {
        PostLog(L"已与当前游戏建立通信；具体回读状态请查看顶部连接提示。");
        return;
    }
    if (g_controller_context.injection_worker.joinable())
        g_controller_context.injection_worker.join();

    const auto dll_path = std::filesystem::path(ExecutableDirectory()) / L"IsaacLens.Agent.dll";
    if (!std::filesystem::exists(dll_path)) {
        PostLog(L"缺少代理文件 IsaacLens.Agent.dll：" + dll_path.wstring());
        return;
    }
    // Cancelling the failed/pending pipe lets a previous agent notice EOF and
    // restore itself. Never force-unload a live DLL or start duplicate agents.
    g_controller_context.agent.Stop();
    std::wstring error;
    if (!PreparePipe(error)) {
        PostLog(L"无法创建本地通信管道：" + error);
        return;
    }
    const auto session_id = g_controller_context.agent.ActiveSessionId();
    g_controller_context.injection_busy = true;
    g_controller_context.injection_cancelled = false;
    try {
        g_controller_context.injection_worker = std::thread(
            [process_id, path = dll_path.wstring(), session_id] {
                const auto still_current = [session_id] {
                    return !g_controller_context.injection_cancelled.load() &&
                        g_controller_context.agent.ActiveSessionId() == session_id;
                };
                bool connected_or_loaded = false;
                std::wstring failure;
                // A module can be present without a usable pipe. Allow a
                // connecting current agent to handshake, or wait for an orphan
                // to unload before loading the new DLL.
                const ULONGLONG wait_until = GetTickCount64() + 7000;
                while (still_current() &&
                       FindRemoteModuleBase(process_id, L"IsaacLens.Agent.dll") != 0) {
                    if (g_controller_context.agent.IsConnectedTo(process_id)) {
                        if (process::FindRemoteModuleBaseByPath(process_id, path) != 0)
                            connected_or_loaded = true;
                        else
                            failure = L"接入的是其他目录的旧代理，请完全退出游戏后，用本发布包重新连接。";
                        break;
                    }
                    if (GetTickCount64() >= wait_until) {
                        failure = L"游戏中仍驻留未接入本窗口的代理。请关闭其他修改器；若仍无法连接，重新启动游戏后再连接，避免重复加载旧代理。";
                        break;
                    }
                    Sleep(50);
                }
                if (still_current() && !connected_or_loaded && failure.empty())
                    connected_or_loaded = InjectLibrary(process_id, path, failure);
                if (still_current()) {
                    if (connected_or_loaded) {
                        PostLog(L"代理加载已确认；正在定位游戏接口并等待状态回读。");
                    } else {
                        PostLog(L"代理连接失败：" + failure);
                        const HANDLE pipe = g_controller_context.agent.PipeHandle();
                        if (pipe != INVALID_HANDLE_VALUE) CloseWorkerPipe(pipe, true);
                    }
                }
                g_controller_context.injection_busy = false;
            });
    } catch (...) {
        g_controller_context.injection_busy = false;
        g_controller_context.agent.Stop();
        std::lock_guard lock(g_controller_context.command_result_mutex);
        g_controller_context.command_results.clear();
        PostLog(L"无法启动后台代理加载任务，本次连接已取消。");
    }
}

void RequestUnload() {
    g_controller_context.mutation.SetCommandsStopped(true);
    CancelQueuedUserOperations(L"安全卸载，未发送后续操作");
    CancelBatchCommand(L"安全卸载：已停止尚未发送的批量项目。");
    RequestUiRefresh(UiDirty::mutation_controls);
    std::wstring error;
    if (!SendShutdown(error)) {
        PostLog(L"安全卸载请求失败：" + error);
        if (g_controller_context.app.close_after_agent_unload) {
            g_controller_context.app.close_after_agent_unload = false;
            g_controller_context.agent.Stop();
            if (g_controller_context.app.window != nullptr)
                DestroyWindow(g_controller_context.app.window);
        }
        return;
    }
    if (g_controller_context.app.close_after_agent_unload &&
        g_controller_context.app.window != nullptr) {
        SetTimer(g_controller_context.app.window, kTimerCloseAfterUnload, 2500, nullptr);
    }
    PostLog(L"已发送安全卸载请求。");
}

void RequestEmergencyStop() {
    g_controller_context.mutation.SetCommandsStopped(true);
    CancelQueuedUserOperations(L"紧急停止，未发送后续操作");
    CancelBatchCommand(L"紧急停止：批量事务的剩余项目已取消。");
    RequestUiRefresh(UiDirty::mutation_controls);
    std::wstring error;
    if (SendShutdown(error)) {
        PostLog(L"紧急停止已生效：禁止新命令，并已请求安全断开代理。");
    } else {
        PostLog(L"紧急停止已禁止新命令；代理断开请求失败：" + error + L"。");
    }
}

void UpdateSettingsControls() {
    SetText(g_controller_context.app.portrait_toggle,
            g_controller_context.portrait_mode ? L"返回横版" : L"打开快捷面板");
    SetText(g_controller_context.app.pin_toggle,
            g_controller_context.portrait_mode
                ? (g_controller_context.always_on_top ? L"取消固定" : L"固定窗口")
                : (g_controller_context.always_on_top ? L"取消窗口置顶" : L"窗口置顶"));
    SetText(g_controller_context.app.hotkey_toggle, g_controller_context.hotkeys_enabled ? L"关闭查看快捷键" : L"启用查看快捷键");
    std::wstring hotkey_status = g_controller_context.hotkeys_enabled
        ? L"快捷键：" + g_controller_context.hotkeys.BindingText(HotkeyAction::toggle_portrait) + L" 快捷面板 · " +
          g_controller_context.hotkeys.BindingText(HotkeyAction::focus_search) + L" 聚焦搜索 · " +
          g_controller_context.hotkeys.BindingText(HotkeyAction::toggle_god_mode) + L" 临时无敌 · " +
          g_controller_context.hotkeys.BindingText(HotkeyAction::previous_room) + L" 返回上一房间"
        : L"查看快捷键关闭";
    if (g_controller_context.hotkeys_enabled) {
        const std::wstring registration_summary =
            g_controller_context.hotkeys.RegistrationSummary();
        if (!registration_summary.empty()) {
            hotkey_status += L" · 注册问题：" + registration_summary;
        }
    }
    SetText(g_controller_context.app.settings_status, hotkey_status + L" · 全部修改功能直接可用");
}

void ToggleLibraryFilters() {
    AppState& app = g_controller_context.app;
    app.library_filters_expanded = !app.library_filters_expanded;
    SetText(app.library_filter_toggle,
            app.library_filters_expanded ? L"收起 ▴" : L"筛选 ▾");
    ApplyPageVisibility(app.window);
    LayoutControls(app.window);
    RequestUiRefresh(UiDirty::search_results);
}

void ToggleDetailHeaderCompact() {
    AppState& app = g_controller_context.app;
    app.detail_header_compact = !app.detail_header_compact;
    SetText(app.detail_compact_toggle,
            app.detail_header_compact ? L"完整资料头" : L"紧凑资料头");
    LayoutControls(app.window);
}

std::vector<HotkeyCatalogEntry> BuildHotkeyCatalog(int preset_type_value) {
    const auto type = static_cast<HotkeyPresetType>(preset_type_value);
    std::vector<HotkeyCatalogEntry> result;
    if (type == HotkeyPresetType::add_collectible ||
        type == HotkeyPresetType::remove_collectible ||
        type == HotkeyPresetType::spawn_collectible) {
        std::vector<int> ids;
        ids.reserve(g_controller_context.item_library.SearchIndex().size());
        for (const auto& entry : g_controller_context.item_library.SearchIndex()) {
            if (entry.id > 0 && entry.id <= isaac_lens::kMaxSupportedCollectibleId)
                ids.push_back(entry.id);
        }
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        result.reserve(ids.size());
        for (int id : ids) {
            const std::wstring name = g_controller_context.item_library.SortName(id);
            HotkeyCatalogEntry entry;
            entry.label = (name.empty() ? L"未命名道具" : name) +
                L" · #" + std::to_wstring(id);
            entry.detail = L"道具 #" + std::to_wstring(id) + L" · 品质 " +
                std::to_wstring(g_controller_context.item_library.Quality(id)) +
                L" · " + g_controller_context.item_library.PoolLabel(id);
            entry.values = {id, 0, 0, 0};
            result.push_back(std::move(entry));
        }
    } else if (type == HotkeyPresetType::spawn_enemy) {
        const auto& enemies = g_controller_context.encyclopedia.Enemies();
        result.reserve(enemies.size());
        for (const auto& enemy : enemies) {
            if (enemy.type <= 0) continue;
            HotkeyCatalogEntry entry;
            const std::wstring name = !enemy.name.empty() ? enemy.name
                : !enemy.english_name.empty() ? enemy.english_name : L"未命名怪物";
            const std::wstring entity = std::to_wstring(enemy.type) + L"." +
                std::to_wstring(enemy.variant) + L"." +
                std::to_wstring(enemy.subtype);
            entry.label = name + L" · " + entity;
            entry.detail = L"怪物实体 " + entity +
                (enemy.category.empty() ? L"" : L" · " + enemy.category) +
                (enemy.area_label.empty() ? L"" : L" · " + enemy.area_label);
            entry.values = {enemy.type, enemy.variant, enemy.subtype, 0};
            result.push_back(std::move(entry));
        }
    } else if (type == HotkeyPresetType::spawn_basic_pickup) {
        for (const auto& pickup : g_controller_context.pickup_catalog.Entries()) {
            if (pickup.safety == pickups::Safety::blocked ||
                (pickup.methods & (pickups::kSpawnRoom | pickups::kSpawnPlayer)) == 0) {
                continue;
            }
            HotkeyCatalogEntry entry;
            entry.label = pickup.name + L" · " + pickups::EntityNumber(pickup);
            entry.detail = pickups::CategoryLabel(pickup.category) +
                std::wstring(L" · ") + pickups::SafetyLabel(pickup.safety) +
                (pickup.source.empty() ? L"" : L" · " + pickup.source);
            entry.values = {pickup.variant, pickup.subtype, 0, 0};
            result.push_back(std::move(entry));
        }
    }
    return result;
}

void ShowHotkeySettings() {
    if (g_controller_context.app.window == nullptr) return;
    // 暂停已注册热键，避免录制时触发游戏动作；关闭设置窗口时恢复原状态。
    g_controller_context.hotkeys.Apply(g_controller_context.app.window, false);
    if (!g_hotkey_settings_dialog.Show(
            g_controller_context.app.window, &g_controller_context.hotkeys,
            [] {
                ApplyHotkeys();
                UpdateSettingsControls();
            }, [] {
                return g_controller_context.loadout.AvailableFileNames();
            }, [](int preset_type) {
                return BuildHotkeyCatalog(preset_type);
            })) {
        ApplyHotkeys();
        PostLog(L"无法打开快捷键设置窗口。");
    }
}

void OpenRoomEntityReference(
    const isaac_lens::controller::room_entity_inspector::Reference& reference) {
    using isaac_lens::controller::room_entity_inspector::ReferenceKind;
    switch (reference.kind) {
    case ReferenceKind::collectible:
        if (reference.id <= 0) return;
        g_controller_context.selected_item_id = reference.id;
        ActivatePage(g_controller_context.app.window, PageId::library);
        ShowItemDetails(reference.id);
        break;
    case ReferenceKind::enemy:
        if (reference.database_index >= g_controller_context.encyclopedia.Enemies().size()) return;
        SetText(g_controller_context.app.enemy_search, L"");
        for (HWND combo : {g_controller_context.app.enemy_variant,
                           g_controller_context.app.enemy_combat,
                           g_controller_context.app.enemy_family,
                           g_controller_context.app.enemy_area}) {
            if (combo != nullptr) SendMessageW(combo, CB_SETCURSEL, 0, 0);
        }
        g_controller_context.encyclopedia.EnemyFilterSelectionRef() = 0;
        g_controller_context.encyclopedia.EnemyCombatFilterSelectionRef() = 0;
        g_controller_context.encyclopedia.EnemyFamilyFilterSelectionRef() = 0;
        g_controller_context.encyclopedia.EnemyAreaFilterSelectionRef() = 0;
        g_controller_context.encyclopedia.SelectedEnemyIndexRef() = reference.database_index;
        ActivatePage(g_controller_context.app.window, PageId::enemies);
        ShowEnemyDetails(reference.database_index);
        break;
    case ReferenceKind::pocket:
        if (reference.database_index >= g_controller_context.encyclopedia.Pockets().size()) return;
        SetText(g_controller_context.app.pocket_search, L"");
        g_controller_context.encyclopedia.PocketKindRef() = reference.pocket_kind;
        g_controller_context.encyclopedia.PocketFilterSelectionRef() =
            static_cast<int>(reference.pocket_kind);
        g_controller_context.encyclopedia.SelectedPocketIndexRef() = reference.database_index;
        if (g_controller_context.app.pocket_type != nullptr)
            SendMessageW(g_controller_context.app.pocket_type, CB_SETCURSEL,
                         static_cast<WPARAM>(reference.pocket_kind), 0);
        ActivatePage(g_controller_context.app.window, PageId::pocket);
        ShowPocketDetails(reference.database_index);
        break;
    case ReferenceKind::trinket:
        if (!trinket_panel::SelectTrinket(g_controller_context.app.trinket_panel, reference.id)) {
            PostLog(L"当前离线资料没有这个饰品；请刷新资料后重试。");
            return;
        }
        ActivatePage(g_controller_context.app.window, PageId::trinkets);
        break;
    case ReferenceKind::pickup_catalog: {
        const pickups::Entry* entry = g_controller_context.pickup_catalog.Find(
            reference.variant, reference.subtype);
        if (entry == nullptr) return;
        RecordLibraryVisit({library_collection::Kind::pickup, 0,
                            reference.variant, reference.subtype});
        ActivatePage(g_controller_context.app.window, PageId::modifier);
        g_controller_context.ui_runtime.modifier_category = 4;
        ApplyModifierCategory();
        SetText(g_controller_context.app.pickup_search, L"");
        SendMessageW(g_controller_context.app.pickup_category, CB_SETCURSEL,
                     static_cast<WPARAM>(entry->category), 0);
        pickup_catalog_ui::CategoryChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        const LRESULT count = SendMessageW(g_controller_context.app.pickup_item,
                                           CB_GETCOUNT, 0, 0);
        for (LRESULT index = 0; index < count; ++index) {
            const LRESULT data = SendMessageW(g_controller_context.app.pickup_item,
                CB_GETITEMDATA, static_cast<WPARAM>(index), 0);
            if (data == CB_ERR || static_cast<std::size_t>(data) >=
                    g_controller_context.pickup_catalog.Entries().size()) continue;
            const auto& candidate = g_controller_context.pickup_catalog.Entries()[
                static_cast<std::size_t>(data)];
            if (candidate.variant == reference.variant &&
                candidate.subtype == reference.subtype) {
                SendMessageW(g_controller_context.app.pickup_item, CB_SETCURSEL,
                             static_cast<WPARAM>(index), 0);
                pickup_catalog_ui::EntryChanged(
                    g_controller_context.app, g_controller_context.pickup_catalog,
                    g_controller_context.pickup_catalog_state);
                break;
            }
        }
        UpdateMutationControls();
        break;
    }
    default:
        break;
    }
}

void ShowRoomEntityInspector() {
    if (g_controller_context.app.window == nullptr) return;
    const auto& state = g_controller_context.game_state;
    InventorySnapshot snapshot{};
    snapshot.active = state.active;
    snapshot.context_flags = state.context_flags;
    snapshot.total_room_entity_types = state.total_room_entity_types;
    snapshot.total_room_entities = state.total_room_entities;
    snapshot.room_entities = state.room_entities;
    if (!g_controller_context.room_entity_inspector.Show(
            g_controller_context.app.window, snapshot,
            g_controller_context.item_library, g_controller_context.encyclopedia,
            g_controller_context.pickup_catalog, g_controller_context.trinket_catalog,
            [] {
                if (g_controller_context.agent.IsStateRefreshPending()) return;
                std::wstring error;
                if (!SendStateRefreshRequest(error))
                    PostLog(L"房间实体刷新失败：" + error + L"。");
            },
            [](const auto& reference) { OpenRoomEntityReference(reference); })) {
        PostLog(L"无法打开当前房间实体检查器。 ");
        return;
    }
    if (!g_controller_context.agent.IsStateRefreshPending()) {
        std::wstring error;
        if (!SendStateRefreshRequest(error) && !error.empty())
            PostLog(L"房间实体检查器已打开，但刷新失败：" + error + L"。");
    }
}

std::vector<global_search::Entry> g_global_search_cache;
bool g_global_search_cache_valid = false;

const std::vector<global_search::Entry>& CachedGlobalSearchEntries() {
    if (!g_global_search_cache_valid) {
        g_global_search_cache = global_search::BuildEntries(
            g_controller_context.item_library.SearchIndex(),
            g_controller_context.encyclopedia.Enemies(),
            g_controller_context.encyclopedia.Pockets(),
            g_controller_context.pickup_catalog,
            g_controller_context.trinket_catalog);
        g_global_search_cache_valid = true;
    }
    return g_global_search_cache;
}

void ShowGlobalSearch() {
    if (g_controller_context.app.window == nullptr) return;
    using isaac_lens::controller::room_entity_inspector::ReferenceKind;
    global_search::QuickActionCallbacks quick_action;
    quick_action.label = [](const room_entity_inspector::Reference& ref) -> std::wstring {
        if (!g_controller_context.agent.PipeConnected() || !g_controller_context.game_state.active) {
            return L"";
        }
        switch (ref.kind) {
        case ReferenceKind::collectible: return ref.id > 0 ? L"立即给予道具" : L"";
        case ReferenceKind::trinket: return ref.id > 0 ? L"立即装备饰品" : L"";
        case ReferenceKind::enemy: return L"立即生成怪物";
        case ReferenceKind::pocket: return L"写入当前口袋";
        case ReferenceKind::pickup_catalog: return L"生成该掉落物";
        default: return L"";
        }
    };
    quick_action.execute = [](const room_entity_inspector::Reference& ref) {
        if (!g_controller_context.agent.PipeConnected() || !g_controller_context.game_state.active) {
            PostLog(L"请先连接代理并进入一局游戏后再直接执行。");
            return;
        }
        switch (ref.kind) {
        case ReferenceKind::collectible:
            if (ref.id > 0) {
                RequestCollectibleQuantityCommand(
                    isaac_lens::CommandType::add_collectible, ref.id, 1);
            }
            break;
        case ReferenceKind::trinket:
            if (ref.id > 0) {
                std::wstring error;
                if (!SendMutationCommand(
                        isaac_lens::CommandType::run_trinket_action,
                        g_controller_context.selected_player_index,
                        ref.id, static_cast<int>(isaac_lens::trinket_actions::Action::equip),
                        0, 0, 0, MutationPurpose::normal, 0, error, nullptr) && !error.empty()) {
                    PostLog(L"快捷装备饰品失败：" + error);
                }
            }
            break;
        case ReferenceKind::enemy:
            if (ref.database_index < g_controller_context.encyclopedia.Enemies().size()) {
                const auto& e = g_controller_context.encyclopedia.Enemies()[ref.database_index];
                RequestSpawnEnemy(e.type, e.variant, e.subtype, 1);
            }
            break;
        case ReferenceKind::pocket:
            if (ref.database_index < g_controller_context.encyclopedia.Pockets().size()) {
                g_controller_context.encyclopedia.SelectedPocketIndexRef() = ref.database_index;
                RequestPocketAssign(false);
            }
            break;
        case ReferenceKind::pickup_catalog:
            if (const auto* entry = g_controller_context.pickup_catalog.Find(ref.variant, ref.subtype)) {
                pickups::SpawnRequest req;
                req.method = (entry->methods & pickups::kSpawnRoom) != 0
                    ? pickups::SpawnMethod::room
                    : (entry->methods & pickups::kSpawnPlayer) != 0
                    ? pickups::SpawnMethod::player
                    : (entry->methods & pickups::kDirectResource) != 0
                    ? pickups::SpawnMethod::resource
                    : pickups::SpawnMethod::room;
                req.safety = entry->safety;
                req.variant = entry->variant;
                req.subtype = entry->subtype;
                req.count = 1;
                req.resource_kind = entry->resource_kind;
                req.resource_amount = entry->resource_amount;
                req.name = entry->name;
                req.warning = entry->warning;
                RequestSpawnBasicPickup(req);
            }
            break;
        default:
            break;
        }
    };
    if (!g_controller_context.global_search_dialog.Show(
            g_controller_context.app.window, CachedGlobalSearchEntries(),
            [](const auto& reference) { OpenRoomEntityReference(reference); },
            &g_library_collection, std::move(quick_action))) {
        PostLog(L"无法打开全局搜索窗口。");
    }
}

void ApplyHotkeys() {
    if (g_controller_context.app.window == nullptr) return;
    const bool applied = g_controller_context.hotkeys.Apply(g_controller_context.app.window, g_controller_context.hotkeys_enabled);
    if (!g_controller_context.hotkeys_enabled) return;
    if (!applied) {
        const std::wstring registration_summary =
            g_controller_context.hotkeys.RegistrationSummary();
        PostLog(registration_summary.empty()
            ? L"查看快捷键未能完成注册，请检查快捷键配置。"
            : L"快捷键部分未注册：" + registration_summary);
    } else {
        PostLog(L"已启用查看快捷键，当前配置已全部注册。 ");
    }
    UpdateSettingsControls();
}

void ApplyAlwaysOnTop() {
    if (g_controller_context.app.window == nullptr) return;
    HWND window = g_controller_context.app.window;
    SetWindowPos(window, g_controller_context.always_on_top ? HWND_TOPMOST : HWND_NOTOPMOST,
                 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (g_controller_context.always_on_top && g_controller_context.portrait_mode)
        g_controller_context.floating_strip.Enable(window, kTimerFloatingStrip);
    else
        g_controller_context.floating_strip.Disable(window, kTimerFloatingStrip);
    // Disable removes its timer, so it must wake held work here instead of
    // relying on a later floating-strip tick.
    WakeDeferredVisualRefresh();
}

void TogglePortraitMode() {
    if (g_controller_context.app.window == nullptr) return;
    HWND window = g_controller_context.app.window;
    if (g_controller_context.portrait_mode) {
        g_controller_context.floating_strip.Disable(window, kTimerFloatingStrip);
        if (g_controller_context.portrait_auto_pinned)
            g_controller_context.always_on_top = false;
        g_controller_context.portrait_auto_pinned = false;
    }
    if (!g_controller_context.portrait_mode) {
        if (!GetWindowRect(window, &g_controller_context.full_window_rect)) return;
        g_controller_context.full_window_rect_valid = true;
        g_controller_context.full_window_rect_dpi = g_controller_context.dpi;
        g_controller_context.portrait_auto_pinned =
            !g_controller_context.always_on_top;
        g_controller_context.always_on_top = true;
    }
    g_controller_context.portrait_mode = !g_controller_context.portrait_mode;
    g_controller_context.app.portrait_quick_mode = g_controller_context.portrait_mode;
    g_controller_context.app.portrait_scroll = 0;
    if (g_controller_context.portrait_mode && g_controller_context.app.portrait_nav)
        SendMessageW(g_controller_context.app.portrait_nav, CB_SETCURSEL, 0, 0);
    const LONG_PTR old_style = GetWindowLongPtrW(window, GWL_STYLE);
    SetWindowLongPtrW(window, GWL_STYLE, old_style & ~static_cast<LONG_PTR>(WS_VSCROLL));
    SetText(g_controller_context.app.page_title, g_controller_context.portrait_mode
        ? L"Isaac Lens" : isaac_lens::controller::ui::PageTitle(g_controller_context.app.active_page));
    if (g_controller_context.portrait_mode) {
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
            monitor.rcWork = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        }
        const RECT& work = monitor.rcWork;
        const int target_width = std::min(
            MulDiv(460, static_cast<int>(g_controller_context.dpi), 96),
            static_cast<int>(work.right - work.left) - 32);
        const int target_height = std::min(
            MulDiv(720, static_cast<int>(g_controller_context.dpi), 96),
            static_cast<int>(work.bottom - work.top) - 32);
        SetWindowPos(window, nullptr,
                     std::max(work.left, work.left + (work.right - work.left - target_width) / 2),
                     std::max(work.top, work.top + (work.bottom - work.top - target_height) / 2),
                     target_width, target_height,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        PostLog(L"已打开竖版：常用修改在快捷面板，图鉴、传送和详细修改可从下拉菜单进入。");
    } else if (g_controller_context.full_window_rect_valid) {
        SetWindowPos(window, nullptr, g_controller_context.full_window_rect.left, g_controller_context.full_window_rect.top,
                     g_controller_context.full_window_rect.right - g_controller_context.full_window_rect.left,
                     g_controller_context.full_window_rect.bottom - g_controller_context.full_window_rect.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        PostLog(L"已恢复横版布局。");
    }
    ApplyPageVisibility(window);
    // WM_SIZE may have requested this same layout. Coalesce the mode-specific
    // layout with it, including the equal-size case where WM_SIZE does not run.
    RequestUiRefresh(UiDirty::layout | UiDirty::settings);
    // A mode switch changes nearly every visible child. Commit that one frame
    // together (without erasing the background); ordinary tab and state
    // updates still use targeted invalidation.
    RedrawWindow(window, nullptr, nullptr,
                  RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
    ApplyAlwaysOnTop();
    WakeDeferredVisualRefresh();
}

const wchar_t* PageTitle(PageId page) {
    return isaac_lens::controller::ui::PageTitle(page);
}

void ApplyPageVisibility(HWND window) {
    const isaac_lens::controller::ui_visibility::Hooks hooks{
        UpdateMutationControls, ApplyModifierCategory, UpdateHistoryUndoControl,
    };
    isaac_lens::controller::ui_visibility::Apply(
        g_controller_context.app, window, g_controller_context.portrait_mode,
        g_controller_context.ui_runtime.modifier_category, hooks);
}

void LayoutControls(HWND window) {
    if (g_controller_context.layout_in_progress) return;
    struct LayoutGuard {
        bool& active;
        explicit LayoutGuard(bool& value) : active(value) { active = true; }
        ~LayoutGuard() { active = false; }
    } layout_guard(g_controller_context.layout_in_progress);
    if (!g_controller_context.portrait_mode || !g_controller_context.app.portrait_quick_mode)
        isaac_lens::controller::ui::ResetQuickPanelClipping(g_controller_context.app);
    const isaac_lens::controller::ui::LayoutHooks hooks{
        ModifierRowCategory, ModifierRowSupportsPin,
        mutation_rules::ModifierRowSupportsActions,
    };
    isaac_lens::controller::ui::LayoutControls(
        g_controller_context.app, window, g_controller_context.dpi, g_controller_context.portrait_mode, g_controller_context.ui_runtime.modifier_category, hooks);
}
void PrepareLoadoutsPage() {
    SetText(g_controller_context.app.page_message, L"离线配装快照\r\n"
            L"保存当前玩家的道具、资源、心状态与槽位；先预览差异，再选择整体或局部应用。快照只保存在本地。" );
    RefreshLoadoutList();
}

void PrepareDataPage() {
    auto context = MakeOfflineDataContext();
    offline_data::PreparePage(context);
}

void PrepareEnemiesPage() { RefreshEnemyResults(); }
void PreparePocketPage() { RefreshPocketResults(); }
void PrepareSettingsPage() {
    SetText(g_controller_context.app.page_message, L"显示与快捷设置\r\n"
            L"显示选项只改变控制器外观；全部修改功能在普通状态下均可直接使用，无需额外模式开关。");
    UpdateSettingsControls();
}

void ActivatePage(HWND window, PageId page) {
    const bool portrait_page_change = g_controller_context.portrait_mode &&
        (g_controller_context.app.portrait_quick_mode ||
         !g_controller_context.page_initialized ||
         g_controller_context.app.active_page != page);
    if (g_controller_context.portrait_mode &&
        (page == PageId::loadouts || page == PageId::history))
        TogglePortraitMode();
    else if (g_controller_context.portrait_mode &&
             g_controller_context.app.portrait_quick_mode) {
        g_controller_context.app.portrait_quick_mode = false;
        ShowScrollBar(window, SB_VERT, TRUE);
        // The page may already be selected behind the quick panel. Force one
        // visibility/layout pass without changing the underlying page state.
        g_controller_context.page_initialized = false;
    }
    if (g_controller_context.app.active_page != page)
        g_controller_context.app.portrait_scroll = 0;
    const isaac_lens::controller::ui_page::Hooks hooks{
        PageTitle, PrepareLoadoutsPage, PrepareDataPage, PrepareEnemiesPage,
        PreparePocketPage, PrepareSettingsPage, ApplyPageVisibility,
        // The page controller holds redraw while switching visibility. Finish
        // its geometry in that same transaction, not in a later visible frame.
        LayoutControls,
    };
    isaac_lens::controller::ui_page::Activate(
        g_controller_context.app, window, page, g_controller_context.page_initialized, g_controller_context.layout_batch_active,
        kTimerFocusSearch, hooks);
    if (page == PageId::library) RefreshSearchResults();
    if (portrait_page_change && g_controller_context.portrait_mode)
        RedrawWindow(window, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void ShowQuickPortrait() {
    auto& app = g_controller_context.app;
    if (!g_controller_context.portrait_mode || app.portrait_quick_mode ||
        app.window == nullptr) return;
    SendMessageW(app.window, WM_SETREDRAW, FALSE, 0);
    app.portrait_quick_mode = true;
    app.portrait_scroll = 0;
    ShowScrollBar(app.window, SB_VERT, FALSE);
    SendMessageW(app.portrait_nav, CB_SETCURSEL, 0, 0);
    SetText(app.page_title, L"Isaac Lens");
    ApplyPageVisibility(app.window);
    LayoutControls(app.window);
    SendMessageW(app.window, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(app.window, nullptr, nullptr,
        RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
}



bool NavPageForControl(UINT control_id, PageId& page) {
    return isaac_lens::controller::ui::NavPageForControl(control_id, page);
}

bool DetailTabForControl(UINT control_id, DetailTab& tab) {
    return isaac_lens::controller::ui::DetailTabForControl(control_id, tab);
}

bool EnemyDetailTabForControl(UINT control_id, EnemyDetailTab& tab) {
    return isaac_lens::controller::ui::EnemyDetailTabForControl(control_id, tab);
}

bool IsGroupControl(UINT control_id) {
    return isaac_lens::controller::ui::IsGroupControl(control_id);
}

bool IsStatusControl(UINT control_id) {
    return isaac_lens::controller::ui::IsStatusControl(control_id);
}

void DrawPaperBackground(HDC context, const RECT& area) {
    isaac_lens::controller::ui::BackgroundState state{
        g_controller_context.ui_runtime.background_image.get(), g_controller_context.ui_runtime.background_brush, g_controller_context.ui_runtime.background_cache, g_controller_context.ui_runtime.background_cache_size};
    isaac_lens::controller::ui::DrawPaperBackground(context, area, state);
}

void RebuildPaperBackgroundCache(HWND window) {
    isaac_lens::controller::ui::BackgroundState state{
        g_controller_context.ui_runtime.background_image.get(), g_controller_context.ui_runtime.background_brush, g_controller_context.ui_runtime.background_cache, g_controller_context.ui_runtime.background_cache_size};
    isaac_lens::controller::ui::RebuildPaperBackgroundCache(window, state);
    g_controller_context.ui_runtime.background_cache = state.cache;
    g_controller_context.ui_runtime.background_cache_size = state.cache_size;
}

void BlitPaperBackground(HWND window, HDC target) {
    isaac_lens::controller::ui::BackgroundState state{
        g_controller_context.ui_runtime.background_image.get(), g_controller_context.ui_runtime.background_brush, g_controller_context.ui_runtime.background_cache, g_controller_context.ui_runtime.background_cache_size};
    isaac_lens::controller::ui::BlitPaperBackground(window, target, state);
    g_controller_context.ui_runtime.background_cache = state.cache;
    g_controller_context.ui_runtime.background_cache_size = state.cache_size;
}

ui_drawing::Context MakeDrawingContext() {
    ui_drawing::Context context;
    context.controller = &g_controller_context;
    context.dpi = g_controller_context.dpi;
    context.body_font = g_controller_context.ui_runtime.body_font;
    context.heading_font = g_controller_context.ui_runtime.heading_font;
    context.title_font = g_controller_context.ui_runtime.title_font;
    context.small_font = g_controller_context.ui_runtime.small_font;
    context.modifier_category = g_controller_context.ui_runtime.modifier_category;
    context.surface_color = kColorSurface;
    context.border_color = kColorBorder;
    context.field_color = kColorField;
    context.text_color = kColorText;
    context.muted_color = kColorMuted;
    context.item_icon = ItemIcon;
    context.trinket_icon = [](int id) -> Gdiplus::Image* {
        const auto* entry = g_controller_context.trinket_catalog.Find(id);
        return entry && !entry->image.empty() ? PickupImage(entry->image) : nullptr;
    };
    context.enemy_icon = EnemyIcon;
    context.player_portrait = PlayerPortrait;
    context.ui_icon = UiIcon;
    context.draw_pocket_sprite = DrawPocketCardSprite;
    context.modifier_row_icon = ModifierRowDynamicIcon;
    context.draw_modifier_row_sprite = DrawModifierRowSprite;
    context.modifier_row_info = [](ModifierRow row) {
        const auto& info = ModifierRowInfo(row);
        return ui::ModifierLabelInfo{info.label, info.icon};
    };
    context.modifier_row_pin_for_control = ModifierRowPinForControl;
    context.modifier_row_pinned = ModifierRowIsPinned;
    context.player_type_label = [](int value) { return PlayerTypeLabel(value); };
    context.room_type_label = [](int value) { return RoomTypeLabel(value); };
    context.difficulty_label = [](int value) { return DifficultyLabel(value); };
    context.run_time_label = FormatRunTime;
    context.can_give_item = IsUiWritablePipeSession() &&
        g_controller_context.game_state.active &&
        !g_controller_context.mutation.CommandsStopped();
    context.is_item_favorite = [](int item_id) {
        return item_id > 0 &&
            g_library_collection.IsFavorite({library_collection::Kind::item, item_id});
    };
    return context;
}

void DrawStatusCard(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawStatusCard(item, context);
}
void DrawModifierRowLabel(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawModifierRowLabel(item, context);
}
void DrawPageTitle(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawPageTitle(item, context);
}
void DrawPageMessage(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawPageMessage(item, context);
}
void DrawLogItem(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawLogItem(item, context);
}
void DrawEnemyListItem(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawEnemyListItem(item, context);
}
void DrawPocketListItem(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawPocketListItem(item, context);
}
void DrawEnemyDetail(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawEnemyDetail(item, context);
}
void DrawThemedButton(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawThemedButton(item, context);
}
void DrawItemDetailHeader(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawItemDetailHeader(item, context);
}
void DrawThemedListItem(const DRAWITEMSTRUCT& item) {
    auto context = MakeDrawingContext();
    ui_drawing::DrawThemedListItem(item, context);
}




#include "main_media_preview.inl"

bool CreateUiFonts() {
    for (HFONT* font : {&g_controller_context.ui_runtime.body_font, &g_controller_context.ui_runtime.heading_font, &g_controller_context.ui_runtime.title_font, &g_controller_context.ui_runtime.small_font, &g_controller_context.ui_runtime.mono_font}) {
        if (*font != nullptr) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
    const auto px = [](int value) { return -MulDiv(value, static_cast<int>(g_controller_context.dpi), 96); };
    g_controller_context.ui_runtime.body_font = CreateFontW(px(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, GB2312_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_controller_context.ui_runtime.heading_font = CreateFontW(px(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, GB2312_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_controller_context.ui_runtime.title_font = CreateFontW(px(22), 0, 0, 0,
                               g_controller_context.ui_runtime.private_display_font_loaded ? FW_NORMAL : FW_SEMIBOLD,
                               FALSE, FALSE, FALSE, GB2312_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE,
                               g_controller_context.ui_runtime.private_display_font_loaded ? L"Smiley Sans Oblique" : L"Microsoft YaHei UI");
    g_controller_context.ui_runtime.small_font = CreateFontW(px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, GB2312_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    g_controller_context.ui_runtime.mono_font = CreateFontW(px(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, ANSI_CHARSET,
                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              FIXED_PITCH | FF_MODERN, L"Consolas");
    return g_controller_context.ui_runtime.body_font != nullptr && g_controller_context.ui_runtime.heading_font != nullptr && g_controller_context.ui_runtime.title_font != nullptr &&
           g_controller_context.ui_runtime.small_font != nullptr && g_controller_context.ui_runtime.mono_font != nullptr;
}

void ApplyUiFonts(HWND window) {
    EnumChildWindows(window, [](HWND child, LPARAM) -> BOOL {
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.body_font), TRUE);
        return TRUE;
    }, 0);
    for (HWND navigation : g_controller_context.app.nav_buttons)
        SendMessageW(navigation, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.heading_font), TRUE);
    for (int group_id : {id_nav_group, id_search_group, id_owned_group, id_info_group, id_rec_group, id_log_group,
                         id_modifier_items_group, id_modifier_values_group, id_room_group, id_enemy_group})
        SendMessageW(GetDlgItem(window, group_id), WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.heading_font), TRUE);
    SendMessageW(g_controller_context.app.page_title, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.title_font), TRUE);
    SendMessageW(g_controller_context.app.quick_hint, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.draft_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.item_id_edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.mono_font), TRUE);
    SendMessageW(g_controller_context.app.quantity_edit, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.mono_font), TRUE);
    SendMessageW(g_controller_context.app.player_selector, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    for (HWND combo : g_controller_context.app.search_filters)
        SendMessageW(combo, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.search_filter_reset, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.search_filter_status, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.search_sort, WM_SETFONT, reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    for (HWND combo : {g_controller_context.app.pickup_category,
                       g_controller_context.app.pickup_item,
                       g_controller_context.app.pickup_method}) {
        SendMessageW(combo, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    }
    SendMessageW(g_controller_context.app.room_preset_combo, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.room_reference, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.pickup_search, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.pickup_count, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.mono_font), TRUE);
    SendMessageW(g_controller_context.app.room_pickup_edit, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.mono_font), TRUE);
    SendMessageW(g_controller_context.app.pickup_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.game_event_filter, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.game_event_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    SendMessageW(g_controller_context.app.checkpoint_status, WM_SETFONT,
                 reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.small_font), TRUE);
    for (HWND label : {g_controller_context.app.game_event_label,
                       g_controller_context.app.mutation_history_label,
                       g_controller_context.app.runtime_log_label}) {
        SendMessageW(label, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_controller_context.ui_runtime.heading_font), TRUE);
    }
    const LPARAM item_height = MulDiv(38, static_cast<int>(g_controller_context.dpi), 96);
    SendMessageW(g_controller_context.app.search_results, LB_SETITEMHEIGHT, 0, item_height);
    SendMessageW(g_controller_context.app.owned_items, LB_SETITEMHEIGHT, 0, item_height);
    SendMessageW(g_controller_context.app.recommendations, LB_SETITEMHEIGHT, 0, MulDiv(62, static_cast<int>(g_controller_context.dpi), 96));
    SendMessageW(g_controller_context.app.history_list, LB_SETITEMHEIGHT, 0, MulDiv(42, static_cast<int>(g_controller_context.dpi), 96));
    SendMessageW(g_controller_context.app.game_event_list, LB_SETITEMHEIGHT, 0,
                 MulDiv(42, static_cast<int>(g_controller_context.dpi), 96));
    SendMessageW(g_controller_context.app.log_list, LB_SETITEMHEIGHT, 0, MulDiv(34, static_cast<int>(g_controller_context.dpi), 96));
    SendMessageW(g_controller_context.app.enemy_list, LB_SETITEMHEIGHT, 0, MulDiv(58, static_cast<int>(g_controller_context.dpi), 96));
    // 口袋条目包含像素图、中文名和 ID 两行信息，固定高度避免被系统默认行高裁切。
    SendMessageW(g_controller_context.app.pocket_list, LB_SETITEMHEIGHT, 0, MulDiv(58, static_cast<int>(g_controller_context.dpi), 96));
    if (g_controller_context.app.loadout_list != nullptr) {
        SendMessageW(g_controller_context.app.loadout_list, LB_SETITEMHEIGHT, 0,
                     MulDiv(30, static_cast<int>(g_controller_context.dpi), 96));
    }
    trinket_panel::RefreshDpi(g_controller_context.app.trinket_panel);
}

void SyncBatchBasketToEdit() {
    auto& app = g_controller_context.app;
    std::wstring joined;
    for (std::size_t i = 0; i < app.batch_basket_items.size(); ++i) {
        if (i != 0) joined += L", ";
        joined += std::to_wstring(app.batch_basket_items[i]);
    }
    if (app.batch_edit != nullptr) SetText(app.batch_edit, joined);
    if (app.window != nullptr) {
        const auto count = app.batch_basket_items.size();
        SetText(GetDlgItem(app.window, id_batch_add),
                count > 0 ? L"清单+" + std::to_wstring(count) : L"批量添加");
        SetText(GetDlgItem(app.window, id_batch_remove),
                count > 0 ? L"清单-" + std::to_wstring(count) : L"批量移除");
    }
    if (app.search_results != nullptr) InvalidateRect(app.search_results, nullptr, FALSE);
    UpdateQuickCollectionFilterButtons();
    RequestUiRefresh(UiDirty::search_results);
}

void ToggleBatchBasketItem(int item_id) {
    if (item_id <= 0 || item_id > isaac_lens::kMaxSupportedCollectibleId) return;
    auto& basket = g_controller_context.app.batch_basket_items;
    const auto existing = std::find(basket.begin(), basket.end(), item_id);
    bool added = false;
    if (existing != basket.end()) {
        basket.erase(existing);
    } else {
        if (basket.size() >= 64) {
            PostLog(L"批量清单最多暂存 64 件道具，请先执行或清空后再添加。");
            return;
        }
        basket.push_back(item_id);
        added = true;
    }
    SyncBatchBasketToEdit();
    if (g_controller_context.app.item_header != nullptr) {
        InvalidateRect(g_controller_context.app.item_header, nullptr, FALSE);
    }
    if (g_controller_context.app.search_results != nullptr) {
        InvalidateRect(g_controller_context.app.search_results, nullptr, FALSE);
    }
    const std::wstring summary = (added ? L"已加入批量清单：" : L"已移出批量清单：") +
        ItemDisplayName(item_id) + L" · 当前清单共 " +
        std::to_wstring(basket.size()) + L" 件";
    SetStateSurfaceText(summary);
    PostLog(summary + L"（空格键或右键菜单可增减、一键批量添加/移除）。");
}

#include "main_context_menus.inl"

LRESULT CALLBACK SearchGridProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    // The current controller uses the owner-drawn listbox path for the library.
    // Keep the registered grid class inert so older saved layouts can still
    // create it without taking over the existing interaction model.
    return DefWindowProcW(window, message, w_param, l_param);
}

bool HandleUiRefreshMessage(UINT message) {
    if (message != kMessageUiRefresh) return false;
    const UiDirty dirty = g_controller_context.ui_refresh.TakePending();
    if (dirty == UiDirty::none) return true;
    if (g_controller_context.floating_strip.VisualsDeferred()) {
        g_controller_context.ui_refresh.Hold(dirty);
        return true;
    }

    if (HasDirty(dirty, UiDirty::state_surface)) {
        SetText(g_controller_context.app.quick_hint, g_controller_context.app.operation_feedback);
        if (g_controller_context.pending_state_text_valid) {
            SetText(g_controller_context.app.state_text,
                    g_controller_context.pending_state_text);
            g_controller_context.pending_state_text_valid = false;
        }
        if (g_controller_context.pending_agent_text_valid) {
            SetText(g_controller_context.app.agent_text,
                    g_controller_context.pending_agent_text);
            g_controller_context.pending_agent_text_valid = false;
            InvalidateRect(g_controller_context.app.agent_text, nullptr, FALSE);
        }
        if (g_controller_context.app.state_text != nullptr)
            InvalidateRect(g_controller_context.app.state_text, nullptr, FALSE);
    }
    if (HasDirty(dirty, UiDirty::player_selector) &&
        g_controller_context.pending_visual_inventory) {
        const auto snapshot = std::move(g_controller_context.pending_visual_inventory);
        ApplyPlayerSelectorVisuals(*snapshot);
        g_controller_context.room_entity_inspector.Update(
            *snapshot, g_controller_context.item_library,
            g_controller_context.encyclopedia, g_controller_context.pickup_catalog,
            g_controller_context.trinket_catalog);
    }
    if (HasDirty(dirty, UiDirty::runtime_log)) {
        auto& backlog = g_controller_context.pending_visual_logs;
        const HWND list = g_controller_context.app.log_list;
        std::vector<ui::StableListRow> rows;
        rows.reserve(backlog.size());
        for (const auto& line : backlog) {
            rows.push_back({line.text, static_cast<LPARAM>(line.severity)});
        }
        ui::AppendBoundedListRows(list, rows);
        backlog.clear();
    }
    if (HasDirty(dirty, UiDirty::owned_items)) RefreshOwnedItems();

    // Search filtering can depend on the current recommendation set.
    if (HasDirty(dirty, UiDirty::recommendations)) RefreshRecommendations();
    if (HasDirty(dirty, UiDirty::search_results)) RefreshSearchResults();
    if (HasDirty(dirty, UiDirty::enemy_results)) RefreshEnemyResults();
    if (HasDirty(dirty, UiDirty::pocket_results)) RefreshPocketResults();
    if (HasDirty(dirty, UiDirty::history)) RefreshHistoryView();
    if (HasDirty(dirty, UiDirty::game_events)) RefreshGameEvents();
    if (HasDirty(dirty, UiDirty::mutation_controls)) UpdateMutationControls();
    if (HasDirty(dirty, UiDirty::details)) {
        if (g_controller_context.app.active_page == PageId::enemies) {
            ShowEnemyDetails(g_controller_context.encyclopedia.SelectedEnemyIndexRef());
        } else if (g_controller_context.app.active_page == PageId::pocket) {
            ShowPocketDetails(g_controller_context.encyclopedia.SelectedPocketIndexRef());
        } else {
            ShowItemDetails(g_controller_context.selected_item_id);
        }
    }
    if (HasDirty(dirty, UiDirty::settings)) UpdateSettingsControls();
    if (HasDirty(dirty, UiDirty::loadouts)) RefreshLoadoutList();
    if (HasDirty(dirty, UiDirty::visibility)) ApplyPageVisibility(g_controller_context.app.window);
    if (HasDirty(dirty, UiDirty::layout)) LayoutControls(g_controller_context.app.window);
    return true;
}

bool HandleAgentUiMessage(HWND window, UINT message, LPARAM l_param) {
    const isaac_lens::controller::agent_ui::MessageIds ids{
        kMessageLog, kMessageAgentStatus, kMessageGameState,
        kMessageInventory,
    };
    if (!isaac_lens::controller::agent_ui::IsMessage(message, ids)) return false;

    isaac_lens::controller::agent_ui::Context context;
    context.controller = &g_controller_context;
    context.on_agent_disconnected = [window](std::uint64_t session_id) {
        RetireRunDependentPages();
        if (g_controller_context.modifier_drafts.batch_active) FinishModifierDrafts(false);
        ResetAgentCapabilityState(false);
        const auto cancelled =
            g_controller_context.mutation.CancelActiveOperations();
        g_controller_context.mutation.ClearUndoState();
        if (cancelled.Any()) {
            PostLog(L"代理会话 " + std::to_wstring(session_id) +
                L" 已断开：未完成的修改、批量和配装事务均已取消。");
        }
        ResetPlayerSelector();
        RequestUiRefresh(UiDirty::history | UiDirty::mutation_controls);
        if (g_controller_context.app.close_after_agent_unload) {
            g_controller_context.app.close_after_agent_unload = false;
            if (window != nullptr) {
                KillTimer(window, kTimerCloseAfterUnload);
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
        }
    };
    context.apply_inventory = [](const InventorySnapshot& snapshot) {
        ApplyInventorySnapshot(snapshot);
    };
    context.defer_inventory = [](std::unique_ptr<InventorySnapshot> snapshot) {
        if (!snapshot) return;
        const auto active_session = g_controller_context.agent.ActiveSessionId();
        const bool last_closed = active_session == 0 && !snapshot->active &&
            snapshot->session_id != 0 && snapshot->session_id ==
                g_controller_context.agent.LastClosedSessionId();
        if (snapshot->session_id != 0 && snapshot->session_id != active_session && !last_closed)
            return;
        auto& previous = g_controller_context.game_state.deferred_inventory;
        const auto& game = g_controller_context.game_state;
        const auto previous_session = previous ? previous->session_id : game.session_id;
        const auto previous_sequence = previous ? previous->snapshot_sequence : game.snapshot_sequence;
        const bool was_active = previous ? previous->active : game.active;
        if (snapshot->session_id == previous_session && snapshot->snapshot_sequence != 0 &&
            previous_sequence != 0 && snapshot->snapshot_sequence <= previous_sequence) return;
        // Retire private page queues immediately even while the main window
        // defers painting/inventory presentation. Never let a timer resume an
        // old Boss queue against the new run before the window is restored.
        if (snapshot->run_time_rewound || (was_active && !snapshot->active) ||
            (previous_session != 0 && snapshot->session_id != previous_session))
            RetireRunDependentPages();
        if (previous && previous->session_id == snapshot->session_id) {
            if (snapshot->snapshot_sequence != 0 && previous->snapshot_sequence != 0 &&
                snapshot->snapshot_sequence <= previous->snapshot_sequence) return;
            // Coalescing minimized-window snapshots must not erase an
            // observed run boundary before the UI consumes it.
            snapshot->run_time_rewound = snapshot->run_time_rewound || previous->run_time_rewound;
        }
        g_controller_context.game_state.deferred_inventory = std::move(snapshot);
    };
    return isaac_lens::controller::agent_ui::Handle(
        window, message, l_param, ids, context);
}

bool HandleUiCommand(HWND window, WPARAM w_param, LPARAM l_param) {
    if (LOWORD(w_param) == id_global_search && HIWORD(w_param) == BN_CLICKED) {
        ShowGlobalSearch();
        return true;
    }
    ui_commands::Context context;
    context.app = &g_controller_context.app;
    context.context_item_id = &g_controller_context.context_item_id;
    context.enemy_filter_selection = &g_controller_context.encyclopedia.EnemyFilterSelectionRef();
    context.enemy_combat_filter_selection = &g_controller_context.encyclopedia.EnemyCombatFilterSelectionRef();
    context.enemy_family_filter_selection = &g_controller_context.encyclopedia.EnemyFamilyFilterSelectionRef();
    context.enemy_area_filter_selection = &g_controller_context.encyclopedia.EnemyAreaFilterSelectionRef();
    context.pocket_filter_selection = &g_controller_context.encyclopedia.PocketFilterSelectionRef();
    context.modifier_category = &g_controller_context.ui_runtime.modifier_category;
    context.enemy_detail_tab = &g_controller_context.enemy_detail_tab;
    context.selected_enemy_index = &g_controller_context.encyclopedia.SelectedEnemyIndexRef();
    context.selected_pocket_index = &g_controller_context.encyclopedia.SelectedPocketIndexRef();
    context.game_event_filter = &g_controller_context.game_event_filter;
    context.selected_game_event_id = &g_controller_context.selected_game_event_id;
    context.enemy_database_size = g_controller_context.encyclopedia.Enemies().size();
    context.pocket_database_size = g_controller_context.encyclopedia.Pockets().size();
    context.player_count = g_controller_context.player_count;
    context.confirmed_player_index = g_controller_context.game_state.selected_player;

    context.mutation.modifier_pin = [](ModifierRow row) { RequestModifierPinOrAction(row); };
    context.mutation.modifier_action = [](ModifierRow row, int direction) {
        const int scaled = direction == 0 ? 0 : direction * ModifierFastStepMultiplier(row);
        RequestModifierRowAction(row, scaled, false);
    };
    context.system.refresh_target = [] { RefreshTarget(); };
    context.system.start_injection = [] { StartInjection(); };
    context.system.request_unload = [] { RequestUnload(); };
    context.system.emergency_stop = [] { RequestEmergencyStop(); };
    context.mutation.collectible_command = [](isaac_lens::CommandType type) {
        RequestCollectibleCommand(type);
    };
    context.mutation.context_collectible_command = [](isaac_lens::CommandType type, int item_id) {
        HandleMutationCommandRequest(type == isaac_lens::CommandType::add_collectible
                ? MutationCommandRequestKind::collectible_add
                : MutationCommandRequestKind::collectible_remove,
            item_id, 1, true);
    };
    context.mutation.spawn_collectible = [] { RequestSpawnCollectible(); };
    context.room.clear_room = [] { RequestClearRoom(); };
    context.room.previous_room = [] { RequestPreviousRoom(); };
    context.room.open_doors = [] { RequestOpenDoors(); };
    context.room.reroll_room = [] { RequestRerollRoom(); };
    context.room.reset_room = [] { RequestResetRoom(); };
    context.room.teleport_room = [] { RequestTeleportRoom(); };
    context.room.spawn_enemy = [] { RequestSpawnEnemy(); };
    context.room.spawn_selected_enemy = [] { RequestSpawnSelectedEnemy(); };
    context.room.spawn_selected_enemy_friendly = [] { RequestSpawnSelectedEnemyFriendly(); };
    context.room.spawn_random_enemy = [] { RequestSpawnRandomEnemy(); };
    context.presentation.open_enemy_wiki = [] { OpenSelectedEnemyWiki(); };
    context.presentation.show_enemy_details = [](std::size_t index) { ShowEnemyDetails(index); };
    context.room.spawn_basic_pickup = [] { RequestSpawnBasicPickup(); };
    context.room.inspect_entities = [] { ShowRoomEntityInspector(); };
    context.mutation.apply_speed = [] { RequestSpeedTarget(); };
    context.mutation.restore_speed = [] { RequestRestoreSpeed(); };
    context.mutation.toggle_god_mode = [] { RequestToggleGodMode(); };
    context.loadout.save = [] { RequestSaveLoadout(); };
    context.loadout.refresh = [] { RefreshLoadoutList(); };
    context.loadout.remove = [] { RequestDeleteLoadout(); };
    context.loadout.preview_diff = [] { RequestLoadoutDiffPreview(); };
    context.loadout.apply_items = [] { RequestLoadoutApplyItems(); };
    context.loadout.apply_resources = [] { RequestLoadoutApplyResources(); };
    context.loadout.apply_health = [] { RequestLoadoutApplyHealth(); };
    context.loadout.apply_charge = [] { RequestLoadoutApplyCharge(); };
    context.loadout.apply_trinkets = [] { RequestLoadoutApplyTrinkets(); };
    context.loadout.apply_cards = [] { RequestLoadoutApplyCards(); };
    context.loadout.apply_pills = [] { RequestLoadoutApplyPills(); };
    context.loadout.apply_values = [] { RequestLoadoutApplyValues(); };
    context.loadout.create_checkpoint = [] { RequestCreateTestCheckpoint(); };
    context.loadout.restore_checkpoint = [] { RequestRestoreTestCheckpoint(); };
    context.loadout.toggle_auto_checkpoint = [] { ToggleAutomaticTestCheckpoint(); };
    context.mutation.batch_add = [] {
        RequestBatchCollectibleCommand(isaac_lens::CommandType::add_collectible);
    };
    context.mutation.batch_remove = [] {
        RequestBatchCollectibleCommand(isaac_lens::CommandType::remove_collectible);
    };
    context.mutation.apply_resources = [] { RequestResourceTargets(); };
    context.mutation.apply_health = [] { RequestHealthTargets(); };
    context.mutation.apply_life = [] { RequestLifeTarget(); };
    context.mutation.apply_charge = [] { RequestChargeTarget(); };
    context.mutation.apply_trinket = [] { RequestTrinketTarget(); };
    context.mutation.apply_card = [] { RequestPocketTarget(true); };
    context.mutation.apply_pill = [] { RequestPocketTarget(false); };
    context.presentation.show_context_details = [] {
        if (g_controller_context.context_item_id > 0) ShowItemDetails(g_controller_context.context_item_id);
        else ShowPocketDetails(g_controller_context.encyclopedia.SelectedPocketIndexRef());
    };
    context.system.undo_last = [] { RequestUndoLast(); };
    context.system.clear_game_events = [] { ClearGameEvents(); };
    context.system.export_log = [] { ExportRuntimeLog(); };
    context.system.export_diagnostics = [] { ExportDiagnosticsReport(); };
    context.presentation.activate_page = [window](PageId page) { ActivatePage(window, page); };
    context.presentation.show_quick_portrait = ShowQuickPortrait;
    context.presentation.select_quick_tab = [window](int tab) {
        auto& app = g_controller_context.app;
        if (!g_controller_context.portrait_mode || !app.portrait_quick_mode ||
            tab < 0 || tab >= 4 ||
            app.quick_tab == tab) return;
        const int previous_tab = app.quick_tab;
        const bool owns_batch = !g_controller_context.layout_batch_active;
        if (owns_batch) {
            g_controller_context.layout_batch_active = true;
            SendMessageW(window, WM_SETREDRAW, FALSE, 0);
        }
        app.quick_tab = tab;
        // Keep controls shared by both tabs visible. Full page visibility
        // would hide every modifier row and show it again on each click.
        UpdateMutationControls();
        LayoutControls(window);
        ui_visibility::ApplyQuickTab(app, window, previous_tab);
        if (owns_batch) {
            SendMessageW(window, WM_SETREDRAW, TRUE, 0);
            g_controller_context.layout_batch_active = false;
        }
        RECT body{};
        GetClientRect(window, &body);
        RECT tabs{};
        if (GetWindowRect(app.quick_tabs[0], &tabs)) {
            MapWindowPoints(HWND_DESKTOP, window,
                            reinterpret_cast<POINT*>(&tabs), 2);
            body.top = tabs.bottom;
        }
        RedrawWindow(window, &body, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
        InvalidateRect(app.quick_tabs[static_cast<std::size_t>(previous_tab)], nullptr, FALSE);
        InvalidateRect(app.quick_tabs[static_cast<std::size_t>(tab)], nullptr, FALSE);
    };
    context.mutation.pocket_assign = [](bool spawn_near_player) {
        RequestPocketAssign(spawn_near_player);
    };
    context.mutation.apply_modifier_category = [] { ApplyModifierCategory(); };
    context.mutation.quick_resource_change = [](std::size_t index, int delta) {
        const ModifierRow row = index == 0 ? ModifierRow::coins :
            index == 1 ? ModifierRow::bombs : ModifierRow::keys;
        RequestQuickResourceChange(index, delta * ModifierFastStepMultiplier(row));
    };
    context.mutation.quick_resource_targets = [] { RequestQuickResourceTargets(); };
    context.system.toggle_portrait = [] { TogglePortraitMode(); };
    context.system.toggle_always_on_top = [] {
        g_controller_context.always_on_top = !g_controller_context.always_on_top;
        g_controller_context.portrait_auto_pinned = false;
        ApplyAlwaysOnTop();
        UpdateSettingsControls();
        PostLog(g_controller_context.always_on_top ? L"已开启窗口置顶。" : L"已关闭窗口置顶。");
    };
    context.system.toggle_hotkeys = [] {
        g_controller_context.hotkeys_enabled = !g_controller_context.hotkeys_enabled;
        ApplyHotkeys();
        UpdateSettingsControls();
    };
    context.system.open_hotkey_settings = [] { ShowHotkeySettings(); };
    context.presentation.show_item_detail_tab = [](DetailTab tab) {
        g_controller_context.detail_tab = tab;
        ShowItemDetails(g_controller_context.selected_item_id);
    };
    context.presentation.detail_search_changed = [] { ShowItemDetails(g_controller_context.selected_item_id); };
    context.presentation.clear_detail_search = [] {
        SetText(g_controller_context.app.detail_search, L"");
        SetFocus(g_controller_context.app.detail_search);
    };
    context.presentation.copy_source = [] { CopySelectedSourceUrl(); };
    context.presentation.toggle_library_filters = [] { ToggleLibraryFilters(); };
    context.presentation.toggle_detail_compact = [] { ToggleDetailHeaderCompact(); };
    context.presentation.detail_header_give = [] {
        const int id = g_controller_context.selected_item_id;
        if (id <= 0 || id > isaac_lens::kMaxSupportedCollectibleId) return;
        if (!IsUiWritablePipeSession() || !g_controller_context.game_state.active) {
            SetStateSurfaceText(L"请先进入游戏一局并点击顶部「连接代理」；离线也可先点「+ 清单」暂存道具");
            return;
        }
        HandleMutationCommandRequest(MutationCommandRequestKind::collectible_add, id, 1, true);
    };
    context.presentation.detail_header_basket = [] {
        const int id = g_controller_context.selected_item_id;
        if (id <= 0 || id > isaac_lens::kMaxSupportedCollectibleId) return;
        ToggleBatchBasketItem(id);
    };
    context.presentation.detail_header_fav = [] {
        const int id = g_controller_context.selected_item_id;
        if (id <= 0 || id > isaac_lens::kMaxSupportedCollectibleId) return;
        const library_collection::Key key{library_collection::Kind::item, id};
        std::wstring error;
        if (!g_library_collection.ToggleFavorite(key, error)) {
            SetStateSurfaceText(L"更新收藏失败：" + error);
            return;
        }
        const bool favored = g_library_collection.IsFavorite(key);
        SetStateSurfaceText((favored ? L"已收藏道具：" : L"已取消收藏：") + ItemDisplayName(id));
        if (g_controller_context.app.item_header != nullptr) {
            InvalidateRect(g_controller_context.app.item_header, nullptr, FALSE);
        }
        if (g_controller_context.app.search_results != nullptr) {
            InvalidateRect(g_controller_context.app.search_results, nullptr, FALSE);
        }
        UpdateQuickCollectionFilterButtons();
        RequestUiRefresh(UiDirty::search_results);
    };
    context.presentation.toggle_quick_fav_filter = [] { ToggleQuickCollectionFilter(3); };
    context.presentation.toggle_quick_basket_filter = [] { ToggleQuickCollectionFilter(4); };
    context.presentation.refresh_search = [] { RequestUiRefresh(UiDirty::search_results); };
    context.presentation.refresh_enemy = [] { RequestUiRefresh(UiDirty::enemy_results); };
    context.presentation.refresh_pocket = [] { RequestUiRefresh(UiDirty::pocket_results); };
    context.presentation.refresh_game_events = [] { RefreshGameEvents(); };
    context.presentation.pickup_category_changed = [] {
        pickup_catalog_ui::CategoryChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        WarmPickupPreviewAssets();
        UpdateMutationControls();
    };
    context.presentation.pickup_search_changed = [] {
        if (!g_controller_context.pickup_catalog_state.syncing_search_text)
            SetTimer(g_controller_context.app.window, kTimerPickupSearch, 150, nullptr);
    };
    context.presentation.pickup_entry_changed = [] {
        pickup_catalog_ui::EntryChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        WarmPickupPreviewAssets();
        UpdateMutationControls();
    };
    context.presentation.pickup_method_changed = [] {
        pickup_catalog_ui::MethodChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        UpdateMutationControls();
    };
    context.presentation.pickup_count_changed = [] {
        pickup_catalog_ui::CountChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        UpdateMutationControls();
    };
    context.presentation.pickup_manual_text_changed = [] {
        pickup_catalog_ui::ManualTextChanged(
            g_controller_context.app, g_controller_context.pickup_catalog,
            g_controller_context.pickup_catalog_state);
        UpdateMutationControls();
    };
    context.presentation.show_selected_item_details = [](HWND source) {
        ShowItemDetails(SelectedListItemId(source));
    };
    context.presentation.show_selected_enemy = [](std::size_t index, bool open_wiki) {
        ShowEnemyDetails(index);
        if (open_wiki) OpenSelectedEnemyWiki();
    };
    context.presentation.show_selected_pocket = [](std::size_t index, bool assign) {
        ShowPocketDetails(index);
        if (assign) RequestPocketAssign(false);
    };
    context.presentation.show_game_event = [](std::uint32_t event_id, bool open_details) {
        ShowGameEvent(event_id, open_details);
    };
    context.loadout.load_selected = [] { LoadSelectedLoadoutMetadata(); };
    context.system.select_player = [](std::uint32_t index, std::wstring& error) {
        return SendPlayerSelection(index, error);
    };
    context.system.post_log = [](const std::wstring& message) { PostLog(message); };
    return ui_commands::Handle(w_param, l_param, context);
}

bool HandleDrawItem(LPARAM l_param) {
    const auto* menu_item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
    if (menu_item != nullptr && menu_item->CtlType == ODT_MENU) {
        item_library_controls::DrawDarkPopupMenuItem(*menu_item);
        return true;
    }
    ui_draw::Context context;
    context.prepare_background = [](const DRAWITEMSTRUCT& item) -> HBRUSH {
        // Match WM_CTLCOLORBTN/STATIC and WM_CTLCOLORLISTBOX. The buffer,
        // rather than a visible erase pass, owns this complete background.
        if (item.CtlType == ODT_LISTBOX) {
            return g_controller_context.ui_runtime.field_brush;
        }
        if (!ui::IsGroupControl(item.CtlID) &&
            ui::dark::IsControlInsideVisibleGroup(g_controller_context.app.window, item.hwndItem)) {
            return g_controller_context.ui_runtime.panel_brush;
        }
        return g_controller_context.ui_runtime.background_brush;
    };
    context.draw_button = [](const DRAWITEMSTRUCT& item) { DrawThemedButton(item); };
    context.is_status_control = [](UINT control_id) { return IsStatusControl(control_id); };
    context.draw_status_card = [](const DRAWITEMSTRUCT& item) { DrawStatusCard(item); };
    context.draw_modifier_row_label = [](const DRAWITEMSTRUCT& item) {
        DrawModifierRowLabel(item);
    };
    context.draw_item_detail_header = [](const DRAWITEMSTRUCT& item) {
        DrawItemDetailHeader(item);
    };
    context.draw_page_message = [](const DRAWITEMSTRUCT& item) { DrawPageMessage(item); };
    context.draw_themed_list_item = [](const DRAWITEMSTRUCT& item) {
        DrawThemedListItem(item);
    };
    context.draw_page_title = [](const DRAWITEMSTRUCT& item) { DrawPageTitle(item); };
    context.draw_enemy_detail = [](const DRAWITEMSTRUCT& item) { DrawEnemyDetail(item); };
    context.draw_enemy_list_item = [](const DRAWITEMSTRUCT& item) {
        DrawEnemyListItem(item);
    };
    context.draw_pocket_list_item = [](const DRAWITEMSTRUCT& item) {
        DrawPocketListItem(item);
    };
    context.draw_pickup_preview = [](const DRAWITEMSTRUCT& item) {
        DrawPickupPreview(item);
    };
    context.draw_log_item = [](const DRAWITEMSTRUCT& item) { DrawLogItem(item); };
    return ui_draw::Handle(l_param, context);
}

void InitializeOfflineData() {
    SetText(g_controller_context.app.data_text, L"资料 · 等待后台读取");
    pickup_catalog_ui::Initialize(
        g_controller_context.app, g_controller_context.pickup_catalog,
        g_controller_context.pickup_catalog_state);
    WarmPickupPreviewAssets();
}

void UpdatePracticeCatalog() {
    std::vector<boss_practice_live_panel::Item> items;
    {
        std::lock_guard lock(g_controller_context.item_library.NamesMutex());
        for (const auto& [id, name] : g_controller_context.item_library.ItemNames())
            if (id >= 1 && id <= isaac_lens::kMaxSupportedCollectibleId && !name.empty())
                items.push_back({id, name});
    }
    std::vector<boss_practice_live_panel::Enemy> enemies;
    for (const auto& enemy : g_controller_context.encyclopedia.Enemies()) {
        if (enemy.boss || enemy.name.empty() || enemy.type < 1 || enemy.type > 1000 ||
            enemy.variant < 0 || enemy.variant > 1000 || enemy.subtype < 0 ||
            enemy.subtype > 10000) continue;
        enemies.push_back({enemy.type, enemy.variant, enemy.subtype, enemy.name});
    }
    boss_practice_live_panel::UpdateCatalog(std::move(items), std::move(enemies));
}

void ApplyReadyOfflineData() {
    if (!g_offline_ready) return;
    if (!g_offline_loader.IsCurrent(*g_offline_ready)) {
        g_offline_ready.reset();
        return;
    }
    auto& controller = g_controller_context;
    auto& app = controller.app;
    // Do not replace objects while a modal callback, command transaction or
    // animation may still refer to the current projection.
    if (controller.mutation.IsBusy() || !IsWindowEnabled(app.window) ||
        controller.floating_strip.VisualsDeferred() || controller.in_size_move) return;
    auto result = std::move(g_offline_ready);
    if (!result->error.empty() || !result->data ||
        !result->data->item_library.OfflineDataReady()) {
        PostLog(result->error.empty() ? L"后台资料读取失败，已保留现有资料。" : result->error);
        SetText(app.data_text, controller.item_library.OfflineDataReady()
            ? L"资料 · 保留当前资料 / 读取失败" : L"资料 · 读取失败，请使用完整发布包");
        trinket_panel::DataLoadFailed(app.trinket_panel,
            !result->trinket_diagnostic.empty() ? result->trinket_diagnostic : result->error);
        return;
    }
    const auto* enemy = controller.encyclopedia.SelectedEnemy();
    const auto* pocket = controller.encyclopedia.SelectedPocket();
    const auto* pickup = pickup_catalog_ui::SelectedEntry(app, controller.pickup_catalog);
    const std::optional<EnemyEntry> old_enemy = enemy ? std::optional(*enemy) : std::nullopt;
    const std::optional<PocketEntry> old_pocket = pocket ? std::optional(*pocket) : std::nullopt;
    const std::optional<pickups::Entry> old_pickup = pickup ? std::optional(*pickup) : std::nullopt;
    const int enemy_filters[] = {controller.encyclopedia.EnemyFilterSelectionRef(),
        controller.encyclopedia.EnemyCombatFilterSelectionRef(),
        controller.encyclopedia.EnemyFamilyFilterSelectionRef(),
        controller.encyclopedia.EnemyAreaFilterSelectionRef()};
    const int pocket_filter = controller.encyclopedia.PocketFilterSelectionRef();
    const auto pocket_kind = controller.encyclopedia.PocketKindRef();
    const auto category = SendMessageW(app.pickup_category, CB_GETCURSEL, 0, 0);
    const auto method = pickup_catalog_ui::SelectedMethod(app);
    const auto query = controller.pickup_catalog_state.query;
    const auto count = ControlText(app.pickup_count);
    const auto manual = ControlText(app.room_pickup_edit);
    const bool manual_override = controller.pickup_catalog_state.manual_override;
    // Open tools are refreshed against the new projection below, preserving
    // their stable selections rather than closing a user's search mid-input.
    controller.item_library.AdoptOfflineData(result->data->item_library);
    controller.encyclopedia = std::move(result->data->encyclopedia);
    controller.encyclopedia.InvalidateViewCaches();
    controller.pickup_catalog = std::move(result->data->pickup_catalog);
    if (result->trinkets_loaded) {
        controller.trinket_catalog = std::move(result->data->trinket_catalog);
        trinket_panel::DataChanged(app.trinket_panel);
    } else {
        trinket_panel::DataLoadFailed(app.trinket_panel, result->trinket_diagnostic);
        PostLog(controller.trinket_catalog.Entries().empty()
            ? L"饰品资料本次未载入，请重新读取离线资料；其他已载入图鉴不受影响。"
            : L"饰品资料重载失败，继续保留已有饰品列表；其他图鉴已更新。");
    }
    controller.encyclopedia.EnemyFilterSelectionRef() = enemy_filters[0];
    controller.encyclopedia.EnemyCombatFilterSelectionRef() = enemy_filters[1];
    controller.encyclopedia.EnemyFamilyFilterSelectionRef() = enemy_filters[2];
    controller.encyclopedia.EnemyAreaFilterSelectionRef() = enemy_filters[3];
    controller.encyclopedia.PocketFilterSelectionRef() = pocket_filter;
    controller.encyclopedia.PocketKindRef() = pocket_kind;
    if (old_enemy) {
        const auto& entries = controller.encyclopedia.Enemies();
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (entries[i].type == old_enemy->type && entries[i].variant == old_enemy->variant &&
                entries[i].subtype == old_enemy->subtype) {
                controller.encyclopedia.SelectedEnemyIndexRef() = i; break;
            }
    }
    if (old_pocket) {
        const auto& entries = controller.encyclopedia.Pockets();
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (entries[i].id == old_pocket->id && entries[i].kind == old_pocket->kind) {
                controller.encyclopedia.SelectedPocketIndexRef() = i; break;
            }
    }
    pickup_catalog_ui::Initialize(app, controller.pickup_catalog, controller.pickup_catalog_state);
    if (category != CB_ERR) SendMessageW(app.pickup_category, CB_SETCURSEL, category, 0);
    SetText(app.pickup_search, query);
    pickup_catalog_ui::SearchChanged(app, controller.pickup_catalog, controller.pickup_catalog_state);
    if (old_pickup) {
        const auto rows = SendMessageW(app.pickup_item, CB_GETCOUNT, 0, 0);
        for (LRESULT i = 0; i < rows; ++i) {
            const auto index = SendMessageW(app.pickup_item, CB_GETITEMDATA, i, 0);
            if (index < 0 || static_cast<std::size_t>(index) >= controller.pickup_catalog.Entries().size()) continue;
            const auto& entry = controller.pickup_catalog.Entries()[static_cast<std::size_t>(index)];
            if (entry.variant == old_pickup->variant && entry.subtype == old_pickup->subtype) {
                SendMessageW(app.pickup_item, CB_SETCURSEL, i, 0); break;
            }
        }
    }
    pickup_catalog_ui::EntryChanged(app, controller.pickup_catalog, controller.pickup_catalog_state);
    for (LRESULT i = 0, rows = SendMessageW(app.pickup_method, CB_GETCOUNT, 0, 0); i < rows; ++i)
        if (SendMessageW(app.pickup_method, CB_GETITEMDATA, i, 0) == static_cast<LRESULT>(method)) {
            SendMessageW(app.pickup_method, CB_SETCURSEL, i, 0); break;
        }
    SetText(app.pickup_count, count);
    pickup_catalog_ui::MethodChanged(app, controller.pickup_catalog, controller.pickup_catalog_state);
    if (manual_override) {
        SetText(app.room_pickup_edit, manual);
        pickup_catalog_ui::ManualTextChanged(app, controller.pickup_catalog, controller.pickup_catalog_state);
    }
    g_offline_loader.MarkApplied(*result);
    g_global_search_cache_valid = false;
    if (controller.global_search_dialog.IsOpen()) {
        controller.global_search_dialog.UpdateEntries(CachedGlobalSearchEntries());
    }
    if (controller.room_entity_inspector.IsOpen()) {
        InventorySnapshot snapshot{};
        snapshot.active = controller.game_state.active;
        snapshot.context_flags = controller.game_state.context_flags;
        snapshot.total_room_entity_types = controller.game_state.total_room_entity_types;
        snapshot.total_room_entities = controller.game_state.total_room_entities;
        snapshot.room_entities = controller.game_state.room_entities;
        controller.room_entity_inspector.Update(snapshot, controller.item_library,
            controller.encyclopedia, controller.pickup_catalog, controller.trinket_catalog, true);
    }
    SetText(app.data_text, L"资料 · " + std::to_wstring(controller.item_library.WikiItems().size()) + L" 条中文记录");
    for (const auto& message : result->messages) PostLog(message);
    PostLog(L"后台资料已接入，读取耗时 " + std::to_wstring(result->elapsed_ms) +
            L" 毫秒；相同文件在本会话内复用，不重复整库解析。");
    UpdatePracticeCatalog();
    WarmPickupPreviewAssets();
    controller.ui_runtime.icon_warmup_cursor = 0;
    SetTimer(app.window, kTimerIconWarmup, 120, nullptr);
    RequestUiRefresh(UiDirty::owned_items | UiDirty::search_results | UiDirty::recommendations |
        UiDirty::enemy_results | UiDirty::pocket_results | UiDirty::details | UiDirty::mutation_controls);
    if (app.active_page == PageId::data) {
        auto context = MakeOfflineDataContext();
        offline_data::PreparePage(context);
    }
}

void InitializeWindowView(HWND window) {
    trinket_panel::Callbacks trinket_callbacks;
    trinket_callbacks.read = [] {
        trinket_panel::ViewState state;
        const auto& c = g_controller_context;
        const auto& game = c.game_state;
        auto gate_context = CurrentWriteGateContext();
        state.connected = gate_context.pipe_connected_to_target; state.active = game.active;
        state.advanced = c.advanced_mode;
        state.commands_stopped = c.mutation.CommandsStopped();
        state.queue_supported = true;
        state.run_generation = c.run_generation;
        state.player = c.selected_player_index; state.session = c.agent.ActiveSessionId();
        state.capabilities = c.mutation_capabilities.load() & ~c.runtime_disabled_capabilities.load();
        state.busy = c.mutation.IsBusy(); // Periodic readback is not a visual disable/enable transition.
        state.visuals_deferred = c.in_size_move || c.floating_strip.VisualsDeferred();
        // Match the send path: trinket actions need a current player/room, not
        // time/difficulty readback. Difficulty 2/3 are Greed/Greedier, not daily
        // or online play. Ignore only transient readback for stable presentation;
        // SendMutationCommand still uses the strict write gate before sending.
        gate_context.state_refresh_pending = false;
        WriteGateRequirement requirement;
        requirement.require_inventory = true;
        requirement.require_player = true;
        const auto write_gate = EvaluateWriteGate(gate_context, requirement);
        const auto availability = isaac_lens::controller::commands::Evaluate(
            isaac_lens::CommandType::run_trinket_action,
            {write_gate.allowed, state.advanced, state.capabilities, game.context_flags});
        state.writable = write_gate.allowed && availability.allowed;
        state.write_block_reason = write_gate.allowed ? availability.reason : write_gate.reason;
        if (state.player < game.player_count) {
            const auto& player = game.player_states[state.player];
            state.slots_valid = trinket_panel::HasTrinketLayout(player);
            state.slot_zero = player.trinkets[0]; state.slot_one = player.trinkets[1];
            state.capacity = player.max_trinkets;
        }
        return state;
    };
    trinket_callbacks.send = [](isaac_lens::trinket_actions::Action action, int id,
        std::uint32_t player, std::uint64_t session, std::wstring& error, std::uint64_t* request) {
        if (session != g_controller_context.agent.ActiveSessionId() ||
            player != g_controller_context.selected_player_index) {
            error = L"目标玩家或连接已变化"; return false;
        }
        return SendMutationCommand(isaac_lens::CommandType::run_trinket_action, player,
            id, static_cast<int>(action), 0, 0, 0, MutationPurpose::normal, 0, error, request);
    };
    trinket_callbacks.image = [](const trinkets::Entry& entry) { return PickupImage(entry.image); };
    trinket_callbacks.log = PostLog;
    trinket_callbacks.visit = [](int id) {
        RecordLibraryVisit({library_collection::Kind::pickup, 0, 350, id});
    };
    trinket_panel::Configure(g_controller_context.app.trinket_panel,
        &g_controller_context.trinket_catalog, std::move(trinket_callbacks));
    teleport_panel::Configure(g_controller_context.app.teleport_panel,
        std::filesystem::path(ExecutableDirectory()) / L"room_catalog.tsv",
        [] {
            teleport_panel::ViewState v;
            const auto& g=g_controller_context.game_state;
            v.connected=g_controller_context.agent.HasPipe();v.active=g.active;
            v.advanced=!g_controller_context.mutation.CommandsStopped();
            v.stage=g.stage;v.stage_type=g.stage_type;v.room=g.room_index;v.room_type=g.room_type;
            v.difficulty=g.difficulty;v.session=g_controller_context.agent.ActiveSessionId();
            v.context_flags=g.context_flags;v.sequence=g.snapshot_sequence;
            v.busy=g_controller_context.mutation.IsBusy() || g_controller_context.agent.IsStateRefreshPending();
            const auto required_context = isaac_lens::game_context_floor_room;
            v.ready=v.advanced && v.active &&
                (v.context_flags & required_context) == required_context && IsUiWritablePipeSession() &&
                (g_controller_context.mutation_capabilities.load() & isaac_lens::mutation_capability_room_teleport)!=0;
            return v;
        },
        [](int id,int mode,int type,int file,std::wstring& error,std::uint64_t* request_id_out) {
            const auto required_context = isaac_lens::game_context_floor_room;
            if((g_controller_context.game_state.context_flags & required_context) != required_context) {
                error=L"请等待当前楼层与房间信息同步后再执行传送";return false;
            }
            const auto& game = g_controller_context.game_state;
            const bool known_greed = (game.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
                (game.difficulty == 2 || game.difficulty == 3);
            if (known_greed && (mode == isaac_lens::teleport::layout || mode == isaac_lens::teleport::stage)) {
                error=L"当前为贪婪模式，不能使用普通布局或普通楼层；可按本层房间编号或房型传送";return false;
            }
            bool sent=SendMutationCommand(isaac_lens::CommandType::room_teleport,
                g_controller_context.selected_player_index,id,mode,type,file,0,
                MutationPurpose::normal,0,error,request_id_out);
            PostLog(sent?L"房间传送指令已发送，等待游戏内过渡。":L"房间传送未发送："+error);
            return sent;
        });
    std::vector<boss_practice_live_panel::Item> practice_items;
    {
        std::lock_guard lock(g_controller_context.item_library.NamesMutex());
        for (const auto& [id, name] : g_controller_context.item_library.ItemNames())
            if (id >= 1 && id <= isaac_lens::kMaxSupportedCollectibleId && !name.empty())
                practice_items.push_back({id, name});
    }
    std::vector<boss_practice_live_panel::Enemy> practice_enemies;
    for (const auto& enemy : g_controller_context.encyclopedia.Enemies()) {
        if (enemy.boss || enemy.name.empty() || enemy.type < 1 || enemy.type > 1000 ||
            enemy.variant < 0 || enemy.variant > 1000 || enemy.subtype < 0 ||
            enemy.subtype > 10000) continue;
        practice_enemies.push_back({enemy.type, enemy.variant, enemy.subtype, enemy.name});
    }
    boss_practice_live_panel::Configure(
        std::filesystem::path(ExecutableDirectory()) / L"room_catalog.tsv",
        [] {
            boss_practice_live_panel::ViewState state;
            const auto& game = g_controller_context.game_state;
            state.connected = g_controller_context.agent.HasPipe();
            state.active = game.active;
            state.advanced = !g_controller_context.mutation.CommandsStopped();
            state.stage = game.stage; state.stage_type = game.stage_type;
            state.room = game.room_index; state.difficulty = game.difficulty;
            state.room_type = game.room_type; state.context_flags = game.context_flags;
            state.player = g_controller_context.selected_player_index;
            state.sequence = game.snapshot_sequence;
            state.session = g_controller_context.agent.ActiveSessionId();
            state.busy = g_controller_context.mutation.IsBusy() ||
                g_controller_context.agent.IsStateRefreshPending();
            const bool known_greed = (game.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
                (game.difficulty == 2 || game.difficulty == 3);
            const bool writable = state.advanced && state.active &&
                !known_greed && IsUiWritablePipeSession();
            const auto capabilities = g_controller_context.mutation_capabilities.load();
            state.teleport_ready = writable &&
                (game.context_flags & isaac_lens::game_context_floor_room) != 0 &&
                (capabilities & isaac_lens::mutation_capability_room_teleport) != 0;
            state.spawn_ready = writable &&
                (game.context_flags & isaac_lens::game_context_floor_room) != 0 &&
                (capabilities & isaac_lens::mutation_capability_room_spawn) != 0;
            state.add_ready = writable &&
                (g_controller_context.resolver_flags.load() & isaac_lens::resolver_add_collectible) != 0 &&
                state.player < g_controller_context.player_count;
            return state;
        },
        [](int id, int mode, int type, int file, std::wstring& error, std::uint64_t* request_id_out) {
            const auto required_context = isaac_lens::game_context_floor_room;
            if ((g_controller_context.game_state.context_flags & required_context) != required_context) {
                error = L"楼层和房间尚未同步，请进入一局后重试";
                return false;
            }
            const auto& game = g_controller_context.game_state;
            if ((game.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
                (game.difficulty == 2 || game.difficulty == 3)) {
                error = L"Boss 练习使用普通模式房间布局，当前贪婪模式不适用";
                return false;
            }
            return SendMutationCommand(isaac_lens::CommandType::room_teleport,
                g_controller_context.selected_player_index, id, mode, type, file, 0,
                MutationPurpose::normal, 0, error, request_id_out);
        },
        [](int id, bool pedestal, std::wstring& error, std::uint64_t* request_id_out) {
            if (pedestal) return SendMutationCommand(
                isaac_lens::CommandType::room_spawn_pickup,
                g_controller_context.selected_player_index, id, 0, 0, 1, 0,
                MutationPurpose::normal, 0, error, request_id_out);
            return SendCollectibleCommandForPlayer(isaac_lens::CommandType::add_collectible,
                id, g_controller_context.selected_player_index, error, request_id_out,
                MutationPurpose::normal, 0,
                CollectibleCommandFlags(isaac_lens::CommandType::add_collectible, id));
        },
        [](int type, int variant, int subtype, int quantity, std::wstring& error) {
            return SendMutationCommand(isaac_lens::CommandType::room_spawn_enemy,
                g_controller_context.selected_player_index, type, variant, subtype,
                quantity, 0, MutationPurpose::normal, 0, error, nullptr);
        }, std::move(practice_items), std::move(practice_enemies),
        [](std::uint64_t session, std::uint32_t player, int id, int& count) {
            if (session != g_controller_context.agent.ActiveSessionId() ||
                !CurrentWriteGateContext().snapshot_usable ||
                !g_controller_context.game_state.active ||
                player != g_controller_context.game_state.selected_player ||
                player >= g_controller_context.game_state.player_count) return false;
            count = CurrentCollectibleCount(id);
            return count >= 0;
        });
    RefreshEnemyResults();
    ShowItemDetails(0);
    RefreshHistoryView();
    RefreshGameEvents();
    ActivatePage(window, PageId::overview);
    UpdateSettingsControls();
    UpdateMutationControls();
}

void HandleWindowCreate(HWND window) {
    g_controller_context.app.window = window;
    static_cast<void>(ui_quick_panel::LoadCustomRows(
        std::filesystem::path(ExecutableDirectory()) / L"user_data" / L"quick_panel_rows.cfg",
        g_controller_context.app.custom_quick_rows));
    const bool image_pipeline_ready = g_controller_context.ui_runtime.images.Start(window,
        window_messages::kMessageImagesReady);
    g_offline_loader.Attach(window, kMessageOfflineStart, kMessageOfflineDone);
    g_controller_context.ui_refresh.Attach(window, kMessageUiRefresh);
    const isaac_lens::controller::ui_window_init::Hooks hooks{
        [](HWND created_window) {
            g_controller_context.logger.Attach(created_window, kMessageLog);
            g_controller_context.agent_messages.Attach(created_window, kMessageAgentStatus, kMessageInventory);
        },
        CreateUiFonts,
        {InitializeSearchFilters, ModifierRowIsGeneratedResource,
         RoomEditProc, ModifierRowEditProc, LibrarySplitterProc},
        ApplyUiFonts,
        g_controller_context.ui_runtime.body_font, g_controller_context.ui_runtime.heading_font, g_controller_context.ui_runtime.title_font, g_controller_context.ui_runtime.mono_font,
        InitializeOfflineData,
        InitializeWindowView,
    };
    const isaac_lens::controller::ui_window_init::TimerIds timers{
        kTimerIconWarmup, kTimerProcessWatch, kTimerMutationWatch, id_refresh,
    };
    isaac_lens::controller::ui_window_init::Initialize(
        g_controller_context.app, window, g_controller_context.dpi, &g_controller_context.rich_edit_module, hooks, timers);
    if (!image_pipeline_ready)
        PostLog(L"贴图后台加载未能启动；请关闭后重新打开程序。离线文字资料仍可浏览。");
    std::wstring collection_error;
    if (!g_library_collection.Load(std::filesystem::path(ExecutableDirectory()) /
            L"user_data" / L"library_collection.log", collection_error))
        PostLog(L"收藏与最近浏览未能载入：" + collection_error);
    g_offline_loader.Request(ExecutableDirectory(), {});
    ui_draw::InstallOwnerDrawBuffers(window);
    static_cast<void>(g_controller_context.hotkeys.LoadConfig(
        std::filesystem::path(ExecutableDirectory()) / L"hotkeys.ini"));
    const auto& hotkey_warning = g_controller_context.hotkeys.ConfigLoadWarnings();
    if (!hotkey_warning.empty()) PostLog(L"快捷键配置：" + hotkey_warning);
}

bool HandleWindowRouter(HWND window, UINT message, WPARAM w_param, LPARAM l_param,
                        LRESULT& result_value) {
    isaac_lens::controller::ui_window::Context context;
    context.app = &g_controller_context.app;
    context.in_size_move = &g_controller_context.in_size_move;
    context.portrait_mode = &g_controller_context.portrait_mode;
    context.full_window_rect_valid = &g_controller_context.full_window_rect_valid;
    context.full_window_rect = &g_controller_context.full_window_rect;
    context.full_window_rect_dpi = &g_controller_context.full_window_rect_dpi;
    context.dpi = &g_controller_context.dpi;
    context.background_cache = &g_controller_context.ui_runtime.background_cache;
    context.background_cache_size = &g_controller_context.ui_runtime.background_cache_size;
    context.hotkey_manager = &g_controller_context.hotkeys;
    context.timers = {kTimerFocusSearch, kTimerIconWarmup,
                      kTimerProcessWatch, kTimerMutationWatch,
                      kTimerFloatingStrip};
    context.focus_search_message = kMessageFocusSearch;
    context.colors = {kColorBackground, kColorPanel, kColorField, kColorText, kColorMuted,
                      kColorSuccess, kColorWarning, kColorDanger,
                      g_controller_context.ui_runtime.background_brush,
                      g_controller_context.ui_runtime.panel_brush,
                      g_controller_context.ui_runtime.field_brush};
    context.enemy_count = g_controller_context.encyclopedia.Enemies().size();
    context.pocket_count = g_controller_context.encyclopedia.Pockets().size();
    context.search_result_count = g_controller_context.item_library.SearchResultIds().size();
    context.selected_enemy_index = &g_controller_context.encyclopedia.SelectedEnemyIndexRef();
    context.selected_pocket_index = &g_controller_context.encyclopedia.SelectedPocketIndexRef();
    context.context_item_id = &g_controller_context.context_item_id;
    context.rebuild_background = RebuildPaperBackgroundCache;
    context.blit_background = BlitPaperBackground;
    context.create_fonts = [] { static_cast<void>(CreateUiFonts()); };
    context.apply_fonts = ApplyUiFonts;
    context.layout = LayoutControls;
    context.request_layout = [] { RequestUiRefresh(UiDirty::layout); };
    context.layout_in_progress = &g_controller_context.layout_in_progress;
    context.apply_deferred_inventory = ApplyDeferredInventoryIfVisible;
    context.warm_icons = WarmItemIconCache;
    context.check_target_process = CheckTargetProcessWatch;
    context.check_mutation_timeout = CheckMutationTimeout;
    context.tick_floating_strip = [window] {
        g_controller_context.floating_strip.Tick(
            window, g_controller_context.dpi,
            g_controller_context.in_size_move);
        WakeDeferredVisualRefresh();
    };
    context.toggle_portrait = TogglePortraitMode;
    context.toggle_god_mode = RequestToggleGodMode;
    context.previous_room = RequestPreviousRoom;
    context.execute_hotkey_action = ExecuteHotkeyAction;
    context.can_execute_hotkey = CanExecuteHotkey;
    context.post_log = PostLog;
    context.activate_page = [](HWND target, PageId page) { ActivatePage(target, page); };
    context.search_result_id = [](std::size_t index) {
        return index < g_controller_context.item_library.SearchResultIds().size() ? g_controller_context.item_library.SearchResultIds()[index] : 0;
    };
    context.show_item_details = ShowItemDetails;
    context.show_item_context_menu = ShowItemContextMenuForItem;
    context.show_modifier_row_menu = ShowModifierRowQuickMenu;
    context.show_enemy_details = ShowEnemyDetails;
    context.spawn_selected_enemy = RequestSpawnSelectedEnemy;
    context.show_enemy_context_menu = ShowEnemyContextMenu;
    context.show_pocket_details = ShowPocketDetails;
    context.assign_pocket = [] { RequestPocketAssign(false); };
    context.show_pocket_context_menu = ShowPocketContextMenu;
    context.has_pipe = [] { return g_controller_context.agent.HasPipe(); };
    context.request_unload = RequestUnload;
    context.stop_agent = [] {
        g_controller_context.injection_cancelled = true;
        if (g_controller_context.injection_worker.joinable())
            g_controller_context.injection_worker.join();
        g_controller_context.agent.Stop();
    };
    context.shutdown_hotkeys = [] {
        g_hotkey_settings_dialog.Close();
        g_controller_context.room_entity_inspector.Close();
        g_controller_context.global_search_dialog.Close();
        g_controller_context.hotkeys.Shutdown();
    };
    context.detach_logger = [] { g_controller_context.logger.Detach(); };
    context.detach_agent_messages = [] { g_controller_context.agent_messages.Detach(); };
    context.detach_ui_refresh = [] { g_controller_context.ui_refresh.Detach(); };
    const auto result = isaac_lens::controller::ui_window::Handle(
        window, message, w_param, l_param, context);
    if (!result.handled) return false;
    result_value = result.value;
    return true;
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == window_messages::kMessageImagesReady) {
        g_controller_context.ui_runtime.images.Dispatch(w_param,
            !g_controller_context.floating_strip.VisualsDeferred());
        return 0;
    }
    if (message == kMessageUserOperations ||
        (message == WM_TIMER && w_param == kTimerUserOperations)) {
        PumpUserOperations();
        return 0;
    }
    if (message == WM_TIMER && w_param == kTimerCloseAfterUnload) {
        KillTimer(window, kTimerCloseAfterUnload);
        if (g_controller_context.app.close_after_agent_unload) {
            g_controller_context.app.close_after_agent_unload = false;
            g_controller_context.agent.Stop();
            DestroyWindow(window);
        }
        return 0;
    }
    if (message == WM_TIMER && w_param == kTimerPickupSearch) {
        if (ui::IsImeComposing(g_controller_context.app.pickup_search)) return 0;
        KillTimer(window, kTimerPickupSearch);
        pickup_catalog_ui::SearchChanged(g_controller_context.app,
            g_controller_context.pickup_catalog, g_controller_context.pickup_catalog_state);
        WarmPickupPreviewAssets();
        RequestUiRefresh(UiDirty::mutation_controls);
        return 0;
    }
    if (message == WM_NOTIFY && l_param != 0) {
        const auto* header = reinterpret_cast<const NMHDR*>(l_param);
        if (header->hwndFrom == g_controller_context.app.item_details && header->code == EN_LINK) {
            const auto* link = reinterpret_cast<const ENLINK*>(l_param);
            if (link->msg == WM_LBUTTONUP) {
                if (const auto id = detail::LinkItemId(header->hwndFrom, link->chrg)) {
                    PostMessageW(window, kMessageItemLink, static_cast<WPARAM>(*id),
                                 static_cast<LPARAM>(g_controller_context.selected_item_id));
                    return TRUE;
                }
            }
        }
    }
    if (message == kMessageItemLink) {
        if (g_controller_context.selected_item_id == static_cast<int>(l_param) &&
            static_cast<int>(w_param) != g_controller_context.selected_item_id &&
            std::any_of(g_controller_context.item_library.SearchIndex().begin(),
                g_controller_context.item_library.SearchIndex().end(),
                [w_param](const auto& entry) { return entry.id == static_cast<int>(w_param); })) {
            g_item_navigation.Push(item_navigation::Capture(g_controller_context.app.item_details,
                g_controller_context.selected_item_id, g_controller_context.detail_tab,
                ControlText(g_controller_context.app.detail_search)));
            g_controller_context.detail_tab = DetailTab::effects;
            g_item_navigation_updating = true;
            SetText(g_controller_context.app.detail_search, L"");
            g_item_navigation_updating = false;
            ShowItemDetails(static_cast<int>(w_param));
        }
        return 0;
    }
    if (message == kMessageTargetProcessExited) {
        CheckTargetProcessWatch();
        return 0;
    }
    if (message == kMessageOfflineStart) {
        g_offline_loader.StartPending();
        EnsureMutationWatchTimer();
        return 0;
    }
    if (message == kMessageOfflineDone) {
        auto result = g_offline_loader.TakeReady();
        if (result && g_offline_loader.IsCurrent(*result))
            g_offline_ready = std::move(result);
        g_offline_loader.StartPending();
        ApplyReadyOfflineData();
        SyncMutationWatchTimer();
        return 0;
    }
    if (message == kMessageCommandResult) {
        std::deque<ControllerContext::QueuedCommandResult> results;
        {
            std::lock_guard lock(g_controller_context.command_result_mutex);
            results.swap(g_controller_context.command_results);
        }
        for (const auto& result : results) {
            if (result.session_id == 0 || result.session_id !=
                g_controller_context.agent.ActiveSessionId()) continue;
            const auto route = g_controller_context.mutation.RouteCommandResult(
                result.packet, result.session_id);
            DispatchCommandResultOnUi(result.packet, route);
        }
        PostMessageW(window, kMessageUserOperations, 0, 0);
        return 0;
    }
    if (message == WM_DESTROY) {
        g_process_exit_watcher.Reset();
        g_mutation_watch_active = false;
        CancelQueuedUserOperations(L"程序已关闭，操作未发送");
        KillTimer(window, kTimerPickupSearch);
        KillTimer(window, kTimerCloseAfterUnload);
        g_offline_loader.Stop();
        g_offline_ready.reset();
        connection_diagnostics::Close();
        g_library_fit_dialog.Close();
        g_controller_context.floating_strip.Shutdown(window, kTimerFloatingStrip);
        g_controller_context.ui_runtime.images.Stop();
    }
    if (HandleAgentUiMessage(window, message, l_param)) return 0;
    if (HandleUiRefreshMessage(message)) return 0;
    if (message == WM_MEASUREITEM) {
        auto* measure = reinterpret_cast<MEASUREITEMSTRUCT*>(l_param);
        if (measure != nullptr && measure->CtlType == ODT_MENU) {
            item_library_controls::MeasureDarkPopupMenuItem(*measure);
            return TRUE;
        }
    }
    if (message != WM_CREATE && message != WM_DRAWITEM && message != WM_COMMAND &&
        message != kMessageFocusSearch) {
        LRESULT routed_result = 0;
        if (HandleWindowRouter(window, message, w_param, l_param, routed_result)) {
            return routed_result;
        }
    }
    switch (message) {
    case WM_CREATE:
        HandleWindowCreate(window);
        return 0;
    case WM_DRAWITEM:
        return HandleDrawItem(l_param) ? TRUE : FALSE;
    case WM_COMMAND:
        if (g_item_navigation_updating && LOWORD(w_param) == id_detail_search &&
            HIWORD(w_param) == EN_CHANGE) return 0;
        if (LOWORD(w_param) >= id_modifier_row_edit_base &&
            LOWORD(w_param) < id_modifier_row_edit_base + kModifierRowCount &&
            HIWORD(w_param) == EN_CHANGE &&
            GetFocus() == reinterpret_cast<HWND>(l_param)) {
            const auto row = static_cast<ModifierRow>(LOWORD(w_param) - id_modifier_row_edit_base);
            auto& drafts = g_controller_context.modifier_drafts;
            if (!drafts.updating_controls) {
                drafts.Bind(g_controller_context.game_state.session_id, g_controller_context.selected_player_index);
                const auto* player = g_controller_context.game_state.active &&
                    g_controller_context.selected_player_index < g_controller_context.game_state.player_count
                    ? &g_controller_context.game_state.player_states[g_controller_context.selected_player_index] : nullptr;
                drafts.Edit(row, ControlText(reinterpret_cast<HWND>(l_param)), ModifierRowDisplayValue(row, player));
                RequestUiRefresh(UiDirty::mutation_controls);
            }
            return 0;
        }
        if (HIWORD(w_param) == BN_CLICKED) {
            switch (LOWORD(w_param)) {
            case id_library_tools: ShowLibraryTools(); return 0;
            case id_detail_back: NavigateBackItem(); return 0;
            case id_connection_diagnostics: ShowConnectionDiagnostics(); return 0;
            }
        }
        if (LOWORD(w_param) == id_filter_reset && HIWORD(w_param) == BN_CLICKED)
            g_controller_context.item_library.SetAbilityFilter({});
        return HandleUiCommand(window, w_param, l_param) ? 0 :
            DefWindowProcW(window, message, w_param, l_param);
    case kMessageFocusSearch:
        if (g_controller_context.app.active_page == PageId::library && g_controller_context.app.search_edit != nullptr) {
            SetFocus(g_controller_context.app.search_edit);
            SendMessageW(g_controller_context.app.search_edit, EM_SETSEL, 0, -1);
        }
        return 0;
    default:
        return DefWindowProcW(window, message, w_param, l_param);
    }
}

} // namespace

void UnloadPrivateDisplayFont() {
    if (!g_controller_context.ui_runtime.private_display_font_loaded) return;
    RemoveFontResourceExW(g_controller_context.ui_runtime.private_display_font_path.c_str(), FR_PRIVATE, nullptr);
    g_controller_context.ui_runtime.private_display_font_loaded = false;
}

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int show_command) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ui::dark::EnableProcessDarkMode();
    INITCOMMONCONTROLSEX common_controls{
        sizeof(common_controls),
        ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&common_controls);

    Gdiplus::GdiplusStartupInput gdiplus_input;
    if (Gdiplus::GdiplusStartup(&g_controller_context.ui_runtime.gdiplus_token, &gdiplus_input, nullptr) != Gdiplus::Ok) {
        return ERROR_DLL_INIT_FAILED;
    }

    g_controller_context.ui_runtime.background_brush = CreateSolidBrush(kColorBackground);
    g_controller_context.ui_runtime.panel_brush = CreateSolidBrush(kColorPanel);
    g_controller_context.ui_runtime.field_brush = CreateSolidBrush(kColorField);
    g_controller_context.dpi = GetDpiForSystem();
    g_controller_context.ui_runtime.private_display_font_path = std::filesystem::path(ExecutableDirectory()) /
        L"fonts" / L"SmileySans-Oblique.otf";
    if (std::filesystem::exists(g_controller_context.ui_runtime.private_display_font_path)) {
        g_controller_context.ui_runtime.private_display_font_loaded = AddFontResourceExW(
            g_controller_context.ui_runtime.private_display_font_path.c_str(), FR_PRIVATE, nullptr) > 0;
    }
    if (g_controller_context.ui_runtime.background_brush == nullptr || g_controller_context.ui_runtime.panel_brush == nullptr || g_controller_context.ui_runtime.field_brush == nullptr ||
        !CreateUiFonts()) {
        g_controller_context.ui_runtime.ReleaseResources();
        UnloadPrivateDisplayFont();
        Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
        return static_cast<int>(GetLastError());
    }
    const std::filesystem::path texture_path = std::filesystem::path(ExecutableDirectory()) /
        L"basement_notebook_texture.png";
    if (std::filesystem::exists(texture_path)) {
        g_controller_context.ui_runtime.background_image = std::make_unique<Gdiplus::Image>(texture_path.c_str());
        if (g_controller_context.ui_runtime.background_image->GetLastStatus() != Gdiplus::Ok) g_controller_context.ui_runtime.background_image.reset();
    }

    WNDCLASSEXW search_grid_class{};
    search_grid_class.cbSize = sizeof(search_grid_class);
    search_grid_class.lpfnWndProc = SearchGridProc;
    search_grid_class.hInstance = instance;
    search_grid_class.hCursor = LoadCursorW(nullptr, IDC_HAND);
    search_grid_class.lpszClassName = kSearchGridClass;
    if (!RegisterClassExW(&search_grid_class)) {
        const int error = static_cast<int>(GetLastError());
        g_controller_context.ui_runtime.ReleaseResources();
        UnloadPrivateDisplayFont();
        Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
        return error;
    }

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = WindowProc;
    window_class.hInstance = instance;
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    window_class.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(IDI_APP_ICON));
    window_class.hbrBackground = g_controller_context.ui_runtime.background_brush;
    window_class.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&window_class)) {
        const int error = static_cast<int>(GetLastError());
        g_controller_context.ui_runtime.ReleaseResources();
        UnloadPrivateDisplayFont();
        Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
        return error;
    }

    HWND window = CreateWindowExW(
        0,  // 使用局部按需双缓冲与分组裁剪代替整窗 WS_EX_COMPOSITED 软件重绘，彻底消除悬停/滚动卡顿
        kWindowClass,
        kWindowTitle,
        // A background invalidation must never paint across live controls and
        // force every child to restore itself after an ordinary function click.
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        MulDiv(1180, static_cast<int>(g_controller_context.dpi), 96),
        MulDiv(760, static_cast<int>(g_controller_context.dpi), 96),
        nullptr,
        nullptr,
        instance,
        nullptr);
    if (window == nullptr) {
        const int error = static_cast<int>(GetLastError());
        if (g_controller_context.rich_edit_module != nullptr) {
            FreeLibrary(g_controller_context.rich_edit_module);
            g_controller_context.rich_edit_module = nullptr;
        }
        g_controller_context.ui_runtime.ReleaseResources();
        UnloadPrivateDisplayFont();
        Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
        return error;
    }

    ui::dark::ShowWindowZeroFlash(window, show_command);

    if (const wchar_t* cmd = GetCommandLineW(); cmd != nullptr && wcsstr(cmd, L"--capture-promo") != nullptr) {
        const auto pump = [](DWORD ms) {
            const ULONGLONG deadline = GetTickCount64() + ms;
            while (GetTickCount64() < deadline) {
                MSG m{};
                while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&m);
                    DispatchMessageW(&m);
                }
                Sleep(15);
            }
        };
        const auto save_png = [](HWND target, const std::filesystem::path& out_path) {
            RECT rc{};
            GetClientRect(target, &rc);
            const int w = std::max(1, static_cast<int>(rc.right - rc.left));
            const int h = std::max(1, static_cast<int>(rc.bottom - rc.top));
            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = w;
            bmi.bmiHeader.biHeight = -h;
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HDC screen_dc = GetDC(nullptr);
            HDC mem_dc = CreateCompatibleDC(screen_dc);
            HBITMAP dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (screen_dc != nullptr) ReleaseDC(nullptr, screen_dc);
            if (mem_dc != nullptr && dib != nullptr) {
                HGDIOBJ old = SelectObject(mem_dc, dib);
                // Pre-fill with opaque dark background & parent background
                HBRUSH bg = CreateSolidBrush(RGB(24, 21, 20));
                RECT fill{0, 0, w, h};
                FillRect(mem_dc, &fill, bg);
                DeleteObject(bg);
                SendMessageW(target, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(mem_dc), PRF_CLIENT);

                // Collect visible direct children in bottom-to-top order, painting GroupBoxes first
                std::vector<HWND> groups;
                std::vector<HWND> controls;
                for (HWND c = GetWindow(target, GW_CHILD); c != nullptr; c = GetWindow(c, GW_HWNDNEXT)) {
                    if (!IsWindowVisible(c)) continue;
                    if (ui::IsGroupControl(GetDlgCtrlID(c))) groups.push_back(c);
                    else controls.push_back(c);
                }
                const auto paint_child = [&](HWND child) {
                    RECT cr{};
                    GetWindowRect(child, &cr);
                    POINT tl{cr.left, cr.top};
                    ScreenToClient(target, &tl);
                    const int cw = std::max(0, static_cast<int>(cr.right - cr.left));
                    const int ch = std::max(0, static_cast<int>(cr.bottom - cr.top));
                    if (cw <= 0 || ch <= 0) return;
                    wchar_t cls[64]{};
                    GetClassNameW(child, cls, 64);
                    const bool is_edit_or_list = _wcsicmp(cls, L"Edit") == 0 ||
                                                 _wcsicmp(cls, L"ListBox") == 0 ||
                                                 _wcsicmp(cls, L"RICHEDIT50W") == 0;
                    const int saved = SaveDC(mem_dc);
                    IntersectClipRect(mem_dc, tl.x, tl.y, tl.x + cw, tl.y + ch);
                    SetViewportOrgEx(mem_dc, tl.x, tl.y, nullptr);
                    const LPARAM print_flags = is_edit_or_list
                        ? (PRF_CLIENT | PRF_ERASEBKGND | PRF_CHILDREN | PRF_CHECKVISIBLE)
                        : (PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CHILDREN | PRF_CHECKVISIBLE);
                    SendMessageW(child, WM_PRINT, reinterpret_cast<WPARAM>(mem_dc), print_flags);
                    if (is_edit_or_list) {
                        HBRUSH border = CreateSolidBrush(RGB(74, 58, 49));
                        RECT br{0, 0, cw, ch};
                        FrameRect(mem_dc, &br, border);
                        DeleteObject(border);
                    }
                    RestoreDC(mem_dc, saved);
                };
                for (auto it = groups.rbegin(); it != groups.rend(); ++it) paint_child(*it);
                for (auto it = controls.rbegin(); it != controls.rend(); ++it) paint_child(*it);
                // Force opaque alpha byte so GDI+ Bitmap::Save outputs solid RGB PNG
                if (bits != nullptr) {
                    auto* px = static_cast<std::uint8_t*>(bits);
                    const std::size_t total = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
                    for (std::size_t i = 0; i < total; ++i) px[i * 4 + 3] = 255;
                }
                SelectObject(mem_dc, old);
                Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, static_cast<BYTE*>(bits));
                static constexpr CLSID kPngClsid = {
                    0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
                std::error_code ec;
                std::filesystem::create_directories(out_path.parent_path(), ec);
                bmp.Save(out_path.c_str(), &kPngClsid, nullptr);
            }
            if (dib != nullptr) DeleteObject(dib);
            if (mem_dc != nullptr) DeleteDC(mem_dc);
        };
        const std::filesystem::path shots_dir =
            std::filesystem::path(ExecutableDirectory()).parent_path() / L"promo" / L"real_shots";
        MoveWindow(window, 40, 40, 1320, 820, TRUE);
        pump(1500);
        ActivatePage(window, PageId::library);
        ShowItemDetails(118);
        pump(1000);
        save_png(window, shots_dir / L"01_library.png");

        ActivatePage(window, PageId::modifier);
        g_controller_context.ui_runtime.modifier_category = 0;
        ApplyModifierCategory();
        pump(600);
        save_png(window, shots_dir / L"02_modifier.png");

        g_controller_context.ui_runtime.modifier_category = 4;
        ApplyModifierCategory();
        pump(600);
        save_png(window, shots_dir / L"03_room.png");

        ActivatePage(window, PageId::teleport);
        pump(600);
        save_png(window, shots_dir / L"04_teleport.png");

        ActivatePage(window, PageId::enemies);
        pump(1000);
        save_png(window, shots_dir / L"05_enemies.png");

        ActivatePage(window, PageId::pocket);
        pump(800);
        save_png(window, shots_dir / L"06_pocket.png");

        ActivatePage(window, PageId::loadouts);
        pump(600);
        save_png(window, shots_dir / L"07_loadouts.png");

        TogglePortraitMode();
        pump(800);
        save_png(window, shots_dir / L"08_portrait.png");
        TogglePortraitMode();
        pump(200);

        DestroyWindow(window);
        if (g_controller_context.rich_edit_module != nullptr) {
            FreeLibrary(g_controller_context.rich_edit_module);
            g_controller_context.rich_edit_module = nullptr;
        }
        g_controller_context.ui_runtime.ReleaseResources();
        UnloadPrivateDisplayFont();
        Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
        return 0;
    }

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        // IME owns its candidate keys before any tool can reinterpret them as
        // Tab navigation, Ctrl+D favorites, dialog confirmation, or shortcuts.
        if (ui::DispatchImeKeyboardMessage(message)) continue;
        if (g_controller_context.floating_strip.PrepareKeyboardInput(window, message))
            WakeDeferredVisualRefresh();
        if (connection_diagnostics::HandleMessage(message)) continue;
        if (g_library_fit_dialog.HandleDialogMessage(message)) continue;
        if (boss_practice_live_panel::HandleMessage(message)) {
            continue;
        }
        if (g_controller_context.room_entity_inspector.HandleDialogMessage(message)) {
            continue;
        }
        if (g_controller_context.global_search_dialog.HandleDialogMessage(message)) {
            continue;
        }
        if (g_hotkey_settings_dialog.IsRecording() &&
            (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN)) {
            if (g_hotkey_settings_dialog.HandleKeyMessage(message.message, message.wParam)) {
                continue;
            }
        }
        if (g_hotkey_settings_dialog.HandleDialogMessage(message)) continue;
        if (g_controller_context.app.active_page == PageId::teleport &&
            (message.hwnd == g_controller_context.app.teleport_panel ||
             IsChild(g_controller_context.app.teleport_panel, message.hwnd)) &&
            IsDialogMessageW(g_controller_context.app.teleport_panel, &message)) {
            continue;
        }
        // A modeless tool that did not consume a key still owns that key.
        // Never let Ctrl+1/Ctrl+F/Tab in it change the background main page.
        const bool main_input = message.hwnd == window || IsChild(window, message.hwnd);
        if (!main_input || (message.message == WM_KEYDOWN &&
                            ui::IsImeComposing(GetFocus()))) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_TAB) {
            const bool previous = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (HWND next = GetNextDlgTabItem(window, GetFocus(), previous ? TRUE : FALSE);
                next != nullptr) {
                SetFocus(next);
                if (g_controller_context.portrait_mode && g_controller_context.app.portrait_quick_mode)
                    isaac_lens::controller::ui::EnsureQuickPanelFocusVisible(
                        g_controller_context.app, next, g_controller_context.dpi);
                continue;
            }
        }
        if (message.message == WM_KEYDOWN && message.wParam >= L'1' && message.wParam <= L'5' &&
            (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            if (g_controller_context.app.active_page != PageId::modifier) ActivatePage(window, PageId::modifier);
            const int category = static_cast<int>(message.wParam - L'1');
            if (g_controller_context.ui_runtime.modifier_category != category) {
                g_controller_context.ui_runtime.modifier_category = category;
                ApplyModifierCategory();
            }
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == L'F' &&
            (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            HWND local_search = nullptr;
            switch (ui::SearchTargetForPage(g_controller_context.app.active_page,
                        g_controller_context.ui_runtime.modifier_category)) {
            case ui::SearchTarget::trinkets:
                trinket_panel::FocusSearch(g_controller_context.app.trinket_panel);
                continue;
            case ui::SearchTarget::teleport:
                if (teleport_panel::FocusSearch(g_controller_context.app.teleport_panel)) continue;
                break;
            case ui::SearchTarget::enemies: local_search = g_controller_context.app.enemy_search; break;
            case ui::SearchTarget::pocket: local_search = g_controller_context.app.pocket_search; break;
            case ui::SearchTarget::pickups: local_search = g_controller_context.app.pickup_search; break;
            default: break;
            }
            if (local_search != nullptr && IsWindowVisible(local_search) && IsWindowEnabled(local_search)) {
                SetFocus(local_search);
                SendMessageW(local_search, EM_SETSEL, 0, -1);
                continue;
            }
            ActivatePage(window, PageId::library);
            SetFocus(g_controller_context.app.search_edit);
            SendMessageW(g_controller_context.app.search_edit, EM_SETSEL, 0, -1);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == L'K' &&
            (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
            ShowGlobalSearch();
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_SPACE &&
            GetFocus() == g_controller_context.app.search_results) {
            const int selected_id = SelectedListItemId(g_controller_context.app.search_results);
            if (selected_id > 0) ToggleBatchBasketItem(selected_id);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
            const HWND focus = GetFocus();
            bool cleared = false;
            for (HWND search : {g_controller_context.app.search_edit, g_controller_context.app.enemy_search,
                                g_controller_context.app.pocket_search, g_controller_context.app.pickup_search}) {
                if (focus == search && search != nullptr && GetWindowTextLengthW(search) > 0) {
                    SetText(search, L"");
                    cleared = true;
                    break;
                }
            }
            if (cleared) continue;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    g_controller_context.ui_runtime.ReleaseResources();
    UnloadPrivateDisplayFont();
    if (g_controller_context.rich_edit_module != nullptr) {
        FreeLibrary(g_controller_context.rich_edit_module);
        g_controller_context.rich_edit_module = nullptr;
    }
    Gdiplus::GdiplusShutdown(g_controller_context.ui_runtime.gdiplus_token);
    return static_cast<int>(message.wParam);
}
