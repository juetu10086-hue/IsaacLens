#include "loadout_ui_coordinator.h"

#include <mutex>
#include <utility>

#include "game_state.h"
#include "command_state.h"
#include "loadout_controller.h"
#include "ui_helpers.h"

namespace isaac_lens::controller::loadout_ui {
namespace {

loadout::LoadoutTransactionContext MakeTransactionContext(Context& context) {
    ControllerContext& controller = *context.controller;
    MutationService& mutation = controller.mutation;
    loadout::LoadoutTransactionContext result;
    mutation.PopulateLoadoutTransactionContext(result);
    result.selected_player_index = controller.selected_player_index;
    result.next_request_id = [&controller] {
        return controller.agent.NextRequestId();
    };
    result.active_session_id = [&controller] {
        return controller.agent.ActiveSessionId();
    };
    result.set_status = [&controller](const std::wstring& text) {
        ui::SetText(controller.app.loadout_status, text);
    };
    result.post_log = context.post_log;
    result.post_mutation_refresh = context.post_mutation_refresh;
    result.post_history_refresh = context.post_history_refresh;
    result.send_next_value_step = context.send_next_value_step;
    result.plan_finished = context.value_plan_finished;
    return result;
}

LoadoutViewContext MakeViewContext(Context& context) {
    ControllerContext& controller = *context.controller;
    GameStateStore& game = controller.game_state;
    MutationService& mutation = controller.mutation;
    LoadoutViewContext result;
    result.app = &controller.app;
    const bool target_synced =
        controller.pending_player_selection == isaac_lens::kMaxPlayers &&
        game.selected_player == controller.selected_player_index;
    result.collectibles = game.active && target_synced && game.collectibles_available
        ? &game.collectibles : nullptr;
    result.player = game.active && target_synced &&
        controller.selected_player_index < game.player_count &&
        controller.selected_player_index < isaac_lens::kMaxPlayers
        ? &game.player_states[controller.selected_player_index] : nullptr;
    result.selected_player_index = controller.selected_player_index;
    result.stage = game.stage;
    result.room_index = game.room_index;
    result.mutation_capabilities = controller.mutation_capabilities.load();
    result.inventory_active = game.active && target_synced;
    result.advanced_mode = controller.advanced_mode;
    result.item_display_name = context.item_display_name;
    result.validate_collectible = context.validate_collectible;
    result.collectible_flags = context.collectible_flags;
    result.protection_reason = context.protection_reason;
    result.metadata_exists = context.metadata_exists;
    result.read_resource = [&controller](std::int32_t kind) {
        return ResourceValue(controller.game_state,
            static_cast<std::int32_t>(controller.selected_player_index), kind);
    };
    result.read_mutation = [&controller](
        std::int32_t kind, std::int32_t& value, std::int32_t& aux,
        std::int32_t& aux2, std::int32_t slot) {
        return ReadMutationValue(
            controller.game_state,
            static_cast<std::int32_t>(controller.selected_player_index),
            kind, value, aux, aux2, slot);
    };
    result.trinket_label = context.trinket_label;
    result.player_type_label = context.player_type_label;
    result.confirm = context.confirm;
    result.select_scope = context.select_scope;
    result.current_mutation_capabilities = [&controller] {
        return controller.mutation_capabilities.load();
    };
    result.current_advanced_mode = [&controller] { return controller.advanced_mode; };
    const std::uint32_t captured_player_index = result.selected_player_index;
    const std::uint64_t captured_session_id = game.session_id;
    const std::uint64_t captured_agent_session_id = controller.agent.ActiveSessionId();
    const std::uint64_t captured_run_generation = controller.run_generation;
    result.current_collectibles_available = [&controller, captured_player_index,
        captured_session_id, captured_agent_session_id, captured_run_generation] {
        const auto& current = controller.game_state;
        return current.active && current.collectibles_available &&
            controller.run_generation == captured_run_generation &&
            captured_session_id != 0 && captured_session_id == captured_agent_session_id &&
            current.session_id == captured_session_id &&
            controller.agent.ActiveSessionId() == captured_agent_session_id &&
            controller.pending_player_selection == isaac_lens::kMaxPlayers &&
            controller.selected_player_index == captured_player_index &&
            current.selected_player == captured_player_index;
    };
    const std::int32_t captured_player_type = result.player != nullptr &&
        (result.player->flags & isaac_lens::player_state_type) != 0
        ? result.player->player_type : -1;
    result.validate_live_target = [&controller, captured_player_index,
        captured_session_id, captured_agent_session_id, captured_run_generation,
        captured_player_type](bool require_advanced, std::uint64_t required_capabilities,
                              std::wstring& error) {
        const auto& current = controller.game_state;
        if (controller.run_generation != captured_run_generation) {
            error = L"本局已变化，旧快照预览已失效，请重新预览";
            return false;
        }
        if (!current.active || captured_session_id == 0 ||
            current.session_id != captured_session_id ||
            controller.agent.ActiveSessionId() != captured_agent_session_id) {
            error = L"代理连接已变化，请重新预览快照";
            return false;
        }
        if (controller.selected_player_index != captured_player_index ||
            controller.pending_player_selection != isaac_lens::kMaxPlayers ||
            captured_player_index >= current.player_count ||
            captured_player_index >= isaac_lens::kMaxPlayers) {
            error = L"所选玩家已变化，请重新预览快照";
            return false;
        }
        if (current.selected_player != captured_player_index) {
            error = L"当前玩家回读尚未同步，请等待状态刷新";
            return false;
        }
        const auto& player = current.player_states[captured_player_index];
        if (captured_player_type >= 0 &&
            (player.flags & isaac_lens::player_state_type) != 0 &&
            player.player_type != captured_player_type) {
            error = L"当前角色已变化，请重新预览快照";
            return false;
        }
        WriteGateContext gate;
        gate.pipe_connected_to_target = controller.agent.IsConnectedTo(controller.app.process_id);
        gate.supported_build = controller.app.supported_build;
        gate.state_refresh_pending = controller.agent.IsStateRefreshPending();
        gate.resolver_report_received = controller.resolver_report_received.load();
        gate.dispatcher_ready = controller.dispatcher_ready.load();
        gate.commands_stopped = controller.mutation.CommandsStopped();
        gate.inventory_active = current.active;
        gate.selected_player_index = controller.selected_player_index;
        gate.player_count = current.player_count;
        gate.resolver_flags = controller.resolver_flags.load();
        gate.capabilities = controller.mutation_capabilities.load();
        const ULONGLONG now = GetTickCount64();
        const ULONGLONG last = controller.last_usable_snapshot_milliseconds.load();
        gate.snapshot_usable = controller.snapshot_read_usable.load() &&
            controller.usable_snapshot_session.load() == captured_agent_session_id &&
            captured_agent_session_id != 0 && current.session_id == captured_agent_session_id &&
            !current.deferred_inventory && last != 0 && now >= last && now - last < 5000;
        WriteGateRequirement requirement;
        requirement.require_inventory = true;
        requirement.require_player = true;
        requirement.capabilities = required_capabilities;
        const auto writable = EvaluateWriteGate(gate, requirement);
        if (!writable.allowed) {
            error = writable.reason;
            return false;
        }
        (void)require_advanced;
        if (controller.mutation.IsBusy() || controller.mutation.CollectibleCommandPending()) {
            error = L"已有修改事务正在等待回读，请稍后重新预览";
            return false;
        }
        error.clear();
        return true;
    };
    result.start_value_transaction = [&context](
        isaac_lens::CommandType command, std::vector<ValueMutationStep> steps,
        const std::wstring& status, const std::wstring& log_message) {
        return StartValueTransaction(
            context, command, std::move(steps), status, log_message);
    };
    result.begin_value_plan = [&controller, &context](
        std::vector<LoadoutValuePlanGroup> groups,
        const std::wstring& snapshot_name) {
        if (context.before_value_plan) context.before_value_plan();
        return controller.mutation.BeginLoadoutPlan(
            std::move(groups), controller.selected_player_index, snapshot_name);
    };
    result.start_value_plan_group = [&context] {
        StartValuePlanGroup(context, 0, false);
    };
    result.begin_batch = [&mutation, &context](
        isaac_lens::CommandType first_command,
        const std::vector<isaac_lens::CommandType>& commands,
        std::uint32_t player_index, const std::vector<int>& item_ids,
        const std::vector<std::uint32_t>& flags, bool rollback_on_failure,
        const std::wstring& busy_message) {
        if (context.before_batch_mutation) context.before_batch_mutation();
        return mutation.BeginBatchPlan(
            first_command, commands, player_index, item_ids, flags,
            rollback_on_failure, busy_message);
    };
    result.send_collectible = context.send_collectible;
    result.cancel_batch = context.cancel_batch;
    result.post_mutation_refresh = context.post_mutation_refresh;
    result.set_status = [&controller](const std::wstring& text) {
        ui::SetText(controller.app.loadout_status, text);
    };
    result.post_log = context.post_log;
    return result;
}

template <typename Action>
void WithView(Context& context, Action action) {
    if (context.controller == nullptr) return;
    LoadoutViewContext view = MakeViewContext(context);
    action(context.controller->loadout, view);
}

} // namespace

void RefreshList(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RefreshList(view);
    });
}

void LoadSelectedMetadata(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.LoadSelectedMetadata(view);
    });
}

void RequestDiffPreview(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestDiffPreview(view);
    });
}

void RequestApplyItems(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyItems(view);
    });
}

void RequestApplyResources(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyResources(view);
    });
}

void RequestApplyHealth(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyHealth(view);
    });
}

void RequestApplyCharge(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyCharge(view);
    });
}

void RequestApplyTrinkets(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyTrinkets(view);
    });
}

void RequestApplyPocket(bool card, Context& context) {
    WithView(context, [card](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyPocket(card, view);
    });
}

void RequestApplyValues(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestApplyValues(view);
    });
}

void RequestSave(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestSave(view);
    });
}

void RequestDelete(Context& context) {
    WithView(context, [](LoadoutController& controller, LoadoutViewContext& view) {
        controller.RequestDelete(view);
    });
}

std::vector<std::wstring> AvailableFileNames(Context& context) {
    if (context.controller == nullptr) return {};
    return context.controller->loadout.AvailableFileNames();
}

bool SelectFileName(Context& context, const std::wstring& file_name) {
    if (context.controller == nullptr) return false;
    LoadoutViewContext view = MakeViewContext(context);
    return context.controller->loadout.SelectFileName(file_name, view);
}

bool StartValueTransaction(Context& context, isaac_lens::CommandType command,
                           std::vector<ValueMutationStep> steps,
                           const std::wstring& status,
                           const std::wstring& log_message) {
    if (context.controller == nullptr) return false;
    auto transaction = MakeTransactionContext(context);
    return loadout::StartLoadoutValueTransaction(
        transaction, command, std::move(steps), status, log_message);
}

void StartValuePlanGroup(Context& context, std::size_t group_index,
                         bool rollback) {
    if (context.controller == nullptr) return;
    auto transaction = MakeTransactionContext(context);
    loadout::StartLoadoutValuePlanGroup(transaction, group_index, rollback);
}

void HandleValuePlanApplyCompleted(
    Context& context, std::size_t group_index,
    const std::vector<ValueMutationStep>& steps) {
    if (context.controller == nullptr) return;
    auto transaction = MakeTransactionContext(context);
    loadout::HandleLoadoutValuePlanApplyCompleted(
        transaction, group_index, steps);
}

void HandleValuePlanRollbackCompleted(Context& context,
                                      std::size_t group_index) {
    if (context.controller == nullptr) return;
    auto transaction = MakeTransactionContext(context);
    loadout::HandleLoadoutValuePlanRollbackCompleted(transaction, group_index);
}

void HandleValuePlanFailure(Context& context, const std::wstring& reason) {
    if (context.controller == nullptr) return;
    auto transaction = MakeTransactionContext(context);
    loadout::HandleLoadoutValuePlanFailure(transaction, reason);
}

} // namespace isaac_lens::controller::loadout_ui
