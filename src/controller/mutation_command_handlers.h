#pragma once

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "batch_commands.h"
#include "command_types.h"
#include "controller_context.h"
#include "controller_types.h"
#include "mutation_rules.h"
#include "ui_context.h"
#include "value_transaction.h"

namespace isaac_lens::controller::mutation_commands {

struct Context {
    AppState* app = nullptr;
    std::uint32_t selected_player_index = 0;
    std::uint32_t state_player_count = 0;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    bool advanced_mode = false;
    bool inventory_active = false;
    std::uint32_t context_flags = 0;
    std::int32_t room_index = 0;
    std::int32_t previous_room_index = -1;
    std::int32_t room_type = 0;
    std::int32_t alive_enemies = -1;
    const std::array<isaac_lens::PlayerState, isaac_lens::kMaxPlayers>* player_states = nullptr;
    bool god_mode_active = false;
    std::uint32_t god_mode_player = isaac_lens::kMaxPlayers;

    std::function<std::wstring(HWND)> read_text;
    std::function<void(HWND, const std::wstring&)> set_text;
    std::function<void(const std::wstring&)> post_log;
    std::function<bool(const std::wstring&, const std::wstring&)> confirm;
    std::function<bool(const std::wstring&, const std::wstring&, UINT)> confirm_with_type;
    std::function<std::wstring(int)> item_display_name;
    std::function<const ItemMetadata*(int)> find_item_metadata;
    std::function<bool(isaac_lens::CommandType, int, std::wstring&)> validate_collectible;
    std::function<std::uint32_t(isaac_lens::CommandType, int)> collectible_flags;
    std::function<isaac_lens::CollectibleProtection(isaac_lens::CommandType, int)> collectible_protection;
    std::function<std::wstring(isaac_lens::CollectibleProtection, bool)> protection_reason;
    std::function<int(std::int32_t)> current_collectible_count;
    std::function<int(std::int32_t, std::int32_t)> current_resource_value;
    std::function<bool(std::int32_t, std::int32_t, std::int32_t&, std::int32_t&, std::int32_t&, int)> read_mutation;
    std::function<bool(isaac_lens::CommandType, std::uint32_t, int, int, int, int,
                       std::uint32_t, MutationPurpose, std::wstring&)> send_mutation;
    std::function<bool(isaac_lens::CommandType, int, int, int, std::wstring&)> send_value;
    std::function<bool(isaac_lens::CommandType, int, std::uint32_t, std::wstring&,
                       std::uint64_t*, MutationPurpose, std::uint64_t, std::uint32_t)> send_collectible;
    std::function<bool(isaac_lens::CommandType, std::uint32_t, std::vector<ValueMutationStep>,
                       const std::wstring&, const std::wstring&)> begin_value_transaction;
    std::function<void()> send_next_value_step;
    std::function<void(const std::wstring&)> cancel_batch;
    std::function<bool(isaac_lens::CommandType,
                       std::vector<isaac_lens::CommandType>, std::uint32_t,
                       std::vector<int>, std::vector<std::uint32_t>, bool)> begin_batch;
    std::function<void(std::uint64_t)> set_batch_pending;
    std::function<batch_commands::ResultTransition(
        const isaac_lens::CommandResultPacket&)> apply_batch_result;

    MutationService* mutation = nullptr;
};

void BindController(Context& context, ControllerContext& controller);

void RequestResourceTargets(Context& context);
void RequestHealthTargets(Context& context);
void RequestLifeTarget(Context& context);
void RequestChargeTarget(Context& context);
void RequestTrinketTarget(Context& context);
void RequestPocketTarget(Context& context, bool card);
void RequestCollectibleCommand(Context& context, isaac_lens::CommandType type);
// Explicit one-item actions must not depend on another page's hidden inputs.
void RequestCollectibleSingleCommand(Context& context, isaac_lens::CommandType type,
                                     int item_id);
void RequestCollectibleQuantityCommand(Context& context, isaac_lens::CommandType type,
                                       int item_id, int quantity);
void RequestBatchCollectibleCommand(Context& context, isaac_lens::CommandType type);
batch_commands::ResultTransition HandleBatchCommandResult(
    Context& context, const isaac_lens::CommandResultPacket& packet);

} // namespace isaac_lens::controller::mutation_commands
