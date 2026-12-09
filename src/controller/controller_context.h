#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "agent_messages.h"
#include "agent_service.h"
#include "encyclopedia_controller.h"
#include "game_state.h"
#include "global_search.h"
#include "game_event_tracker.h"
#include "hotkey_manager.h"
#include "item_library_controller.h"
#include "loadout_controller.h"
#include "logging.h"
#include "mutation_service.h"
#include "modifier_drafts.h"
#include "pickup_catalog.h"
#include "trinket_catalog.h"
#include "pickup_catalog_ui.h"
#include "room_entity_inspector.h"
#include "test_checkpoint.h"
#include "ui_context.h"
#include "ui_floating_strip.h"
#include "ui_refresh_scheduler.h"
#include "ui_runtime_state.h"

namespace isaac_lens::controller {

enum class AgentCapabilityState : std::uint8_t {
    disconnected = 0,
    connected,
    resolver_ready,
    writable,
};

// Owns the controller's cross-domain runtime state. Page-specific caches and
// database indexes remain in their feature modules; this object contains only
// state shared by the UI, Agent transport, and mutation orchestration.
struct ControllerContext {
    static constexpr std::size_t kPinnedDirectPropertyCount = 5;

    AppState app;
    GameStateStore game_state;
    // UI-thread-only generation. Advance at an explicit run/session boundary,
    // not on ordinary snapshots, so modal previews cannot cross a quick restart.
    std::uint64_t run_generation = 0;
    game_events::Tracker game_event_tracker;
    MutationService mutation;
    AgentService agent;
    HotkeyManager hotkeys;
    Logger logger;
    AgentMessageDispatcher agent_messages;
    UiRefreshScheduler ui_refresh;
    // UI-thread-only presentation backlog. Live game/transaction state keeps
    // advancing while the floating strip shows its cached animation frame.
    std::wstring pending_state_text;
    std::wstring pending_agent_text;
    bool pending_state_text_valid = false;
    bool pending_agent_text_valid = false;
    std::unique_ptr<InventorySnapshot> pending_visual_inventory;
    std::deque<LogEntry> pending_visual_logs;
    UiRuntimeState ui_runtime;
    EncyclopediaController encyclopedia;
    ItemLibraryController item_library;
    LoadoutController loadout;
    pickups::Catalog pickup_catalog;
    trinkets::Catalog trinket_catalog;
    pickup_catalog_ui::State pickup_catalog_state;
    room_entity_inspector::Dialog room_entity_inspector;
    global_search::Dialog global_search_dialog;
    test_checkpoint::State test_checkpoint_state;
    modifier_drafts::State modifier_drafts;
    DWORD preferred_process_id = 0;

    std::uint32_t player_count = 0;
    std::uint32_t selected_player_index = 0;
    // Keep the confirmed target until the agent returns its selected-player
    // snapshot; a successful pipe write alone does not confirm selection.
    std::uint32_t pending_player_selection = isaac_lens::kMaxPlayers;
    std::uint64_t pending_player_session = 0;
    std::uint64_t pending_player_request = 0;
    std::uint64_t pending_player_sequence = 0;
    bool pending_player_accepted = false;
    std::unique_ptr<InventorySnapshot> pending_player_snapshot;
    std::array<std::array<bool, kPinnedDirectPropertyCount>, isaac_lens::kMaxPlayers>
        property_pins{};
    std::array<bool, isaac_lens::kMaxPlayers> speed_pins{};
    std::uint64_t property_pin_session_id = 0;
    std::array<std::wstring, kModifierRowCount> modifier_row_feedback{};
    std::array<ULONGLONG, kModifierRowCount> modifier_row_feedback_until{};
    std::mutex modifier_feedback_mutex;
    int modifier_feedback_row = -1;
    std::uint64_t modifier_feedback_request_id = 0;
    bool modifier_feedback_transaction_active = false;

    std::atomic<std::uint64_t> mutation_capabilities{
        isaac_lens::mutation_capability_none};
    std::atomic<std::uint64_t> runtime_disabled_capabilities{
        isaac_lens::mutation_capability_none};
    std::atomic<std::uint32_t> resolver_flags{0};
    std::atomic<std::uint32_t> last_resolver_flags{0};
    std::atomic<bool> resolver_report_received{false};
    std::atomic<bool> dispatcher_ready{false};
    std::atomic<std::uint32_t> dispatcher_status{ERROR_NOT_READY};
    std::atomic<std::uint32_t> dispatcher_window_thread{0};
    std::atomic<std::uint32_t> dispatcher_thread{0};
    std::atomic<std::uint32_t> runtime_read_status{ERROR_NOT_READY};
    std::atomic<std::uint32_t> runtime_read_groups{0};
    std::atomic<std::uint32_t> runtime_failed_groups{0};
    std::atomic<std::uint32_t> runtime_exception_code{0};
    std::atomic<bool> snapshot_read_usable{false};
    std::atomic<ULONGLONG> last_usable_snapshot_milliseconds{0};
    std::atomic<std::uint64_t> usable_snapshot_session{0};
    struct QueuedCommandResult {
        isaac_lens::CommandResultPacket packet{};
        std::uint64_t session_id = 0;
    };
    std::mutex command_result_mutex;
    std::deque<QueuedCommandResult> command_results;
    std::uint64_t reported_progress_request = 0;
    std::thread injection_worker;
    std::atomic<bool> injection_busy{false};
    std::atomic<bool> injection_cancelled{false};
    std::atomic<AgentCapabilityState> capability_state{
        AgentCapabilityState::disconnected};
    std::atomic<std::uint64_t> capability_generation{0};
    bool advanced_mode = true;

    std::atomic<bool> speed_override_active = false;
    std::atomic<int> speed_original_centi{-1};
    std::atomic<std::uint32_t> speed_override_player{isaac_lens::kMaxPlayers};
    std::atomic<bool> god_mode_active = false;
    std::atomic<std::uint32_t> god_mode_player{isaac_lens::kMaxPlayers};

    std::wstring game_compatibility_diagnostic;
    bool target_process_lost = false;

    // Window lifecycle state shared by page routing, layout, and shutdown.
    RECT full_window_rect{};
    bool full_window_rect_valid = false;
    UINT full_window_rect_dpi = 96;
    bool in_size_move = false;
    bool layout_batch_active = false;
    bool layout_in_progress = false;
    UINT dpi = 96;
    bool page_initialized = false;
    bool portrait_mode = false;
    bool always_on_top = false;
    bool portrait_auto_pinned = false;
    ui_floating_strip::FloatingStrip floating_strip;
    bool hotkeys_enabled = false;
    HMODULE rich_edit_module = nullptr;
    DetailTab detail_tab = DetailTab::effects;
    EnemyDetailTab enemy_detail_tab = EnemyDetailTab::summary;
    int selected_item_id = 0;
    int context_item_id = 0;
    game_events::Filter game_event_filter = game_events::Filter::all;
    std::vector<std::size_t> game_event_results;
    std::uint32_t selected_game_event_id = 0;

    ControllerContext() noexcept : agent(mutation) {}

    ControllerContext(const ControllerContext&) = delete;
    ControllerContext& operator=(const ControllerContext&) = delete;
};

} // namespace isaac_lens::controller
