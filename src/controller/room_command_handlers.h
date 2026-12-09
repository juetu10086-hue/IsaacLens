#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "command_types.h"
#include "controller_context.h"
#include "ui_context.h"

namespace isaac_lens::controller::room_commands {

struct Context {
    AppState* app = nullptr;
    bool advanced_mode = false;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    bool inventory_active = false;
    std::uint32_t context_flags = 0;
    std::uint32_t selected_player_index = 0;
    std::uint64_t active_session_id = 0;
    std::int32_t room_index = 0;
    std::int32_t previous_room_index = -1;
    std::int32_t room_type = 0;
    std::int32_t alive_enemies = -1;
    bool god_mode_active = false;
    std::uint32_t god_mode_player = isaac_lens::kMaxPlayers;
    int current_coins = -1;
    int current_bombs = -1;
    int current_keys = -1;

    std::function<std::wstring(HWND)> read_text;
    std::function<void(const std::wstring&)> post_log;
    std::function<bool(const std::wstring&, const std::wstring&)> confirm;
    std::function<std::wstring(int)> item_display_name;
    std::function<std::wstring(int)> basic_pickup_label;
    std::function<std::wstring(std::int32_t)> room_type_label;
    std::function<bool(isaac_lens::CommandType, std::uint32_t, int, int, int, int,
                       std::uint32_t, MutationPurpose, std::wstring&)> send_mutation;
    std::function<bool(isaac_lens::CommandType, int, int, int, std::wstring&)> send_value;
    // Confirmation dialogs keep pumping messages. Re-read the original player
    // in the original session rather than applying an old absolute snapshot to
    // whichever player happens to be selected when the dialog closes.
    std::function<bool(std::uint64_t, std::uint32_t, int, int&, std::wstring&)>
        read_current_resource;
    // The value argument is an increment, resolved on the game thread. It is
    // deliberately not interchangeable with the absolute send_value callback.
    std::function<bool(isaac_lens::CommandType, std::uint64_t, std::uint32_t,
                       int, int, int, std::wstring&)> add_resource_for_player;
    std::function<bool()> pickup_catalog_mode;
    std::function<std::optional<pickups::SpawnRequest>()> pickup_request;
    std::function<bool()> selected_player_properties_available;
    std::function<bool()> speed_pinned;
};

void BindController(Context& context, ControllerContext& controller);

void RequestSpawnCollectible(Context& context);
void RequestSpawnCollectible(Context& context, int item_id, int count);
void RequestSpawnBasicPickup(Context& context);
void RequestSpawnBasicPickup(Context& context,
                             const pickups::SpawnRequest& request);
void RequestClearRoom(Context& context);
void RequestPreviousRoom(Context& context);
void RequestOpenDoors(Context& context);
void RequestRerollRoom(Context& context);
void RequestResetRoom(Context& context);
void RequestTeleportRoom(Context& context);
void RequestTeleportRoom(Context& context, int target);
void RequestSpawnEnemy(Context& context);
void RequestSpawnEnemy(Context& context, int type, int variant,
                       int subtype, int count);
void RequestSpeedTarget(Context& context);
void RequestRestoreSpeed(Context& context);
void RequestToggleGodMode(Context& context);

} // namespace isaac_lens::controller::room_commands
