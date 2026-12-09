#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cwchar>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "protocol.h"
#include "trinket_actions.h"
#include "trinket_inventory.h"
#include "teleport_rules.h"
#include "equipment_command_rules.h"
#include "resource_command_rules.h"
#include "health_layout_rules.h"
#include "scalar_readback.h"
#include "agent_transport.h"
#include "agent_handshake.h"
#include "agent_runtime_context.h"
#include "agent_build_profile.h"
#include "collectible_call_adapter.h"
#include "health_call_adapter.h"
#include "native_stat_gain_model.h"
#include "native_stat_bridge.h"
#include "../shared/game_build_probe.h"

namespace {

using isaac_lens::agent_transport::TryReadCommand;
using isaac_lens::agent_transport::WritePacket;

HMODULE g_module = nullptr;
HWND g_game_window = nullptr;
WNDPROC g_original_window_proc = nullptr;
UINT g_dispatch_message = 0;
// These slots are accessed exclusively through the Windows Interlocked API.
// Keep the volatile scalar representation required by those intrinsics; using
// std::atomic here would make every existing Interlocked* call ill-formed.
volatile LONG g_dispatch_thread_id = 0;
volatile LONG g_selected_player_index = 0;
volatile LONGLONG g_snapshot_sequence = 0;
// Accessed exclusively by the game-thread dispatcher.
std::uint64_t g_trinket_inventory_revision = 0;
std::uint64_t g_trinket_inventory_generation = 0;
std::uint64_t g_collectible_inventory_revision = 0;
std::uint64_t g_collectible_inventory_generation = 0;

enum class CommandDispatchState : LONG {
    queued = 0,
    executing = 1,
    completed = 2,
    cancelled = 3,
};

struct CommandDispatchTask {
    isaac_lens::CommandType command{};
    LONG player_index = 0;
    LONG item_id = 0;
    LONG value = 0;
    LONG slot = 0;
    LONG aux = 0;
    std::uint32_t flags = 0;
    std::uint64_t request_id = 0;
    ULONG generation = 0;
    volatile LONG references = 1; // The pipe worker owns the initial reference.
    volatile LONG state = static_cast<LONG>(CommandDispatchState::queued);
    volatile LONG cancel_requested = FALSE;
    HANDLE completed_event = nullptr;
    DWORD status = ERROR_IO_PENDING;
    std::int32_t before_count = -1;
    std::int32_t after_count = -1;
    std::int32_t before_aux = -1;
    std::int32_t after_aux = -1;
    std::int32_t before_aux2 = -1;
    std::int32_t after_aux2 = -1;
};

SRWLOCK g_command_dispatch_lock = SRWLOCK_INIT;
CommandDispatchTask* g_active_command_task = nullptr;
volatile LONG g_command_dispatch_generation = 0;

void ReleaseCommandTask(CommandDispatchTask* task) noexcept {
    if (task != nullptr && InterlockedDecrement(&task->references) == 0) {
        if (task->completed_event != nullptr) CloseHandle(task->completed_event);
        delete task;
    }
}

CommandDispatchTask* ClaimCommandTask(ULONG generation) noexcept {
    CommandDispatchTask* task = nullptr;
    AcquireSRWLockExclusive(&g_command_dispatch_lock);
    if (g_active_command_task != nullptr &&
        g_active_command_task->generation == generation &&
        InterlockedCompareExchange(&g_active_command_task->state, 0, 0) ==
            static_cast<LONG>(CommandDispatchState::queued)) {
        task = g_active_command_task;
        InterlockedIncrement(&task->references); // Kept until the callback returns.
        InterlockedExchange(&task->state, static_cast<LONG>(CommandDispatchState::executing));
    }
    ReleaseSRWLockExclusive(&g_command_dispatch_lock);
    return task;
}

bool CancelQueuedCommandTask(CommandDispatchTask* task) noexcept {
    bool cancelled = false;
    AcquireSRWLockExclusive(&g_command_dispatch_lock);
    if (g_active_command_task == task &&
        InterlockedCompareExchange(&task->state, 0, 0) ==
            static_cast<LONG>(CommandDispatchState::queued)) {
        InterlockedExchange(&task->cancel_requested, TRUE);
        InterlockedExchange(&task->state, static_cast<LONG>(CommandDispatchState::cancelled));
        g_active_command_task = nullptr;
        cancelled = true;
    }
    ReleaseSRWLockExclusive(&g_command_dispatch_lock);
    return cancelled;
}

void RetireCommandTask(CommandDispatchTask* task) noexcept {
    AcquireSRWLockExclusive(&g_command_dispatch_lock);
    if (g_active_command_task == task) g_active_command_task = nullptr;
    ReleaseSRWLockExclusive(&g_command_dispatch_lock);
    ReleaseCommandTask(task);
}

using AddCollectibleFunction = void(__thiscall*)(void*, int, int, bool, int, int, int);
using RemoveCollectibleFunction = void(__thiscall*)(void*, unsigned int, bool, unsigned int, bool);
using GetCollectibleNumFunction = int(__thiscall*)(void*, int, bool);
using GetPlayerTypeFunction = int(__thiscall*)(void*);
using GetPlayerValueFunction = int(__thiscall*)(void*);
using GetGameDebugFlagFunction = bool(__thiscall*)(void*, int);
using ToggleGameDebugFlagFunction = void(__thiscall*)(void*, int);
using GetPlayerSlotValueFunction = int(__thiscall*)(void*, int);
using GetObjectFunction = void*(__thiscall*)(void*);
using GetIntFunction = int(__thiscall*)(void*);
using GetBoolFunction = bool(__thiscall*)(void*);
using SetBoolFunction = void(__thiscall*)(void*, bool);
using GetPlayerIndexedBoolFunction = bool(__thiscall*)(void*, int);
using HasWeaponTypeFunction = bool(__thiscall*)(void*, int);
using AddPlayerValueFunction = void(__thiscall*)(void*, int);
using AddPlayerValueWithBooleanFunction = void(__thiscall*)(void*, int, bool);
using AddHeartsFunction = void(__thiscall*)(void*, int, bool, bool);
using SetPlayerSlotValueFunction = void(__thiscall*)(void*, int, int);
using AddTrinketFunction = void(__thiscall*)(void*, int, bool);
using TryRemoveTrinketFunction = bool(__thiscall*)(void*, int);
using AddPocketValueFunction = void(__thiscall*)(void*, int);
struct EntityDescNative {
    std::int32_t type;
    std::int32_t variant;
    std::int32_t sub_type;
    std::int32_t init_seed;
    float size;
    float size_mult;
    std::int32_t flags;
};
static_assert(sizeof(EntityDescNative) == 0x1C, "EntityDesc layout must match Repentance+ 1.9.7.17");
struct VectorNative {
    float x;
    float y;
};

// Repentance room coordinates use a 640x560 playfield; (320, 280) is the
// stable center used by the game's room scripts. Keep generated entities away
// from the HUD/top-left origin even when the player's Position binding is
// unavailable or stale during a room transition.
constexpr VectorNative kIsaacRoomCenter{320.0f, 280.0f};

VectorNative CenterSpawnPosition(int index) {
    if (index <= 0) return kIsaacRoomCenter;
    const int column = (index - 1) % 4;
    const int row = (index - 1) / 4;
    return VectorNative{
        kIsaacRoomCenter.x + (static_cast<float>(column) - 1.5f) * 28.0f,
        kIsaacRoomCenter.y + (static_cast<float>(row) - 1.0f) * 28.0f,
    };
}

VectorNative FeetSpawnPosition(VectorNative player_position, int index) {
    if (index <= 0) {
        player_position.y += 32.0f;
        return player_position;
    }
    const int column = (index - 1) % 4;
    const int row = (index - 1) / 4;
    player_position.x += (static_cast<float>(column) - 1.5f) * 24.0f;
    player_position.y += 32.0f + static_cast<float>(row) * 24.0f;
    return player_position;
}
// Game::SpawnEntityDesc(EntityDesc const&, Vector const&, Entity*) is a
// __thiscall member in the 1.9.7.17 binary.  It is NPC-oriented in this
// build, so it is kept for resolver diagnostics but is not used for pickup
// pedestals.
using SpawnEntityDescFunction = void*(__thiscall*)(void*, const EntityDescNative*,
                                                   const VectorNative*, void*);
// Game::Spawn(Type, Variant, Position, Velocity, Spawner, SubType, Seed).
// The native wrapper passes both Vector values by pointer and cleans seven
// explicit stack arguments (`ret 1Ch`); Game is carried in ECX.
using SpawnFunction = void*(__thiscall*)(void*, std::int32_t, std::int32_t,
                                         const VectorNative*, const VectorNative*, void*,
                                         std::int32_t, std::int32_t);
using GetRoomEntitiesFunction = void*(__thiscall*)(void*);
using IsActiveEnemyFunction = bool(__thiscall*)(void*, bool);
using KillEntityFunction = void(__thiscall*)(void*);
using GetDoorFunction = void*(__thiscall*)(void*, int);
// GridEntity_Door::TryBlowOpen(bool force, Entity* source) is registered with
// the x86 member ABI and cleans two explicit stack arguments (`ret 8`) in the
// supported Repentance+ build. The call is intentionally gated by the paired
// RoomDescriptor/GetDoor resolver rather than a bare address.
using TryBlowOpenFunction = bool(__thiscall*)(void*, bool, void*);
using RerollLevelCollectiblesFunction = void(__thiscall*)(void*);
using RerollLevelPickupsFunction = void(__thiscall*)(void*, std::int32_t);
// REPENTOGON binds the supported game build's real console path as
// Console::RunCommand(std::string&, std::string*, Entity_Player*).  Calling
// the higher-level Isaac.ExecuteCommand wrapper is unsafe here: it supplies a
// null player and bypasses the game's normal console/player setup.  The
// injected bridge therefore resolves RunCommand directly and always passes
// the concrete player object selected by the controller.
using ConsoleRunCommandFunction = void(__thiscall*)(void*, std::string&, std::string*, void*);
// Game::ChangeRoom(int room_index, int dimension) is the public Game wrapper
// registered beside StartRoomTransition in Repentance+ 1.9.7.17. The wrapper
// performs the run/player bookkeeping around Level::ChangeRoom and cleans two
// explicit stack arguments (`ret 8`).
using ChangeRoomFunction = void(__thiscall*)(void*, std::int32_t, std::int32_t);

struct EntityListNative {
    std::uint8_t borrowed;
    std::uint8_t reserved[3];
    std::uintptr_t data;
    std::uint32_t capacity;
    std::uint32_t size;
};
static_assert(sizeof(EntityListNative) == 0x10, "EntityList layout must match Repentance+ 1.9.7.17");
// DropPocketItem is registered with the game's x86 ABI as
//   Player::DropPocketItem(int slot, Vector const& position)
// The Vector is passed as one pointer-sized stack argument (the native
// callers push the address returned by the Vector constructor), and the
// function cleans exactly 8 bytes with `ret 8`.  Treating the two Vector
// components as separate float arguments leaves an extra dword on the
// caller's stack and makes the subsequent pocket readback unreliable.
using DropPocketItemFunction = void(__thiscall*)(void*, int, const void*);

struct ResolvedGameApi {
    bool repentance_basic = false;
    bool fixed_plus_layout = false;
    std::int32_t max_collectible_id = isaac_lens::kMaxSupportedCollectibleId;
    std::uint32_t players_offset = 0;
    std::uintptr_t* game_global = nullptr;
    isaac_lens::agent_build::CollectibleCallAdapter add_collectible;
    RemoveCollectibleFunction remove_collectible = nullptr;
    GetCollectibleNumFunction get_collectible_num = nullptr;
    GetPlayerTypeFunction get_player_type = nullptr;
    GetGameDebugFlagFunction get_game_debug_flag = nullptr;
    ToggleGameDebugFlagFunction toggle_game_debug_flag = nullptr;
    std::int32_t game_debug_flags_offset = -1;
    GetPlayerValueFunction get_hearts = nullptr;
    GetPlayerValueFunction get_max_hearts = nullptr;
    GetPlayerValueFunction get_soul_hearts = nullptr;
    GetPlayerValueFunction get_black_hearts = nullptr;
    GetPlayerValueFunction get_bone_hearts = nullptr;
    GetPlayerValueFunction get_rotten_hearts = nullptr;
    GetPlayerValueFunction get_num_coins = nullptr;
    GetPlayerValueFunction get_num_bombs = nullptr;
    GetPlayerValueFunction get_num_keys = nullptr;
    GetPlayerSlotValueFunction get_active_item = nullptr;
    GetPlayerSlotValueFunction get_active_charge = nullptr;
    GetPlayerSlotValueFunction get_battery_charge = nullptr;
    GetPlayerSlotValueFunction get_card = nullptr;
    GetPlayerSlotValueFunction get_pill = nullptr;
    GetPlayerSlotValueFunction get_trinket = nullptr;
    GetObjectFunction get_level = nullptr;
    GetObjectFunction get_sub_player = nullptr;
    GetObjectFunction get_other_twin = nullptr;
    void (__thiscall* add_cache_flags)(void*, int) = nullptr;
    void (__thiscall* evaluate_items)(void*) = nullptr;
    GetObjectFunction get_room = nullptr;
    GetObjectFunction get_current_room_desc = nullptr;
    GetIntFunction get_stage = nullptr;
    GetIntFunction get_stage_type = nullptr;
    GetIntFunction get_current_room_index = nullptr;
    GetIntFunction get_previous_room_index = nullptr;
    ChangeRoomFunction change_room = nullptr;
    // Level::ChangeRoom is kept as a validated fallback when the public Game
    // wrapper cannot be resolved. Calls prefer `change_room` so player/run
    // bookkeeping stays in the same path as the game's own Lua bridge.
    ChangeRoomFunction change_room_level = nullptr;
    GetIntFunction get_room_type = nullptr;
    GetIntFunction get_game_frame_count = nullptr;
    GetIntFunction get_difficulty = nullptr;
    HasWeaponTypeFunction has_weapon_type = nullptr;
    GetBoolFunction is_sub_player = nullptr;
    GetBoolFunction is_coop_ghost = nullptr;
    GetPlayerIndexedBoolFunction is_bone_heart = nullptr;
    GetIntFunction get_extra_lives = nullptr;
    AddPlayerValueFunction add_coins = nullptr;
    AddPlayerValueFunction add_bombs = nullptr;
    AddPlayerValueFunction add_keys = nullptr;
    isaac_lens::agent_build::RedHeartCall add_hearts;
    isaac_lens::agent_build::SoulHeartCall add_soul_hearts;
    AddPlayerValueFunction add_black_hearts = nullptr;
    AddPlayerValueFunction add_bone_hearts = nullptr;
    AddPlayerValueWithBooleanFunction add_rotten_hearts = nullptr;
    AddPlayerValueFunction add_extra_lives = nullptr;
    SetPlayerSlotValueFunction set_active_charge = nullptr;
    AddTrinketFunction add_trinket = nullptr;
    TryRemoveTrinketFunction try_remove_trinket = nullptr;
    GetIntFunction get_max_trinkets = nullptr;
    AddPocketValueFunction add_card = nullptr;
    AddPocketValueFunction add_pill = nullptr;
    DropPocketItemFunction drop_pocket_item = nullptr;
    SpawnEntityDescFunction spawn_entity_desc = nullptr;
    SpawnFunction spawn = nullptr;
    GetRoomEntitiesFunction get_room_entities = nullptr;
    GetIntFunction get_entity_type = nullptr;
    GetIntFunction get_entity_variant = nullptr;
    GetIntFunction get_entity_subtype = nullptr;
    GetIntFunction get_alive_enemies_count = nullptr;
    SetBoolFunction set_room_clear = nullptr;
    IsActiveEnemyFunction is_active_enemy = nullptr;
    KillEntityFunction kill_entity = nullptr;
    GetDoorFunction get_door = nullptr;
    TryBlowOpenFunction try_blow_open = nullptr;
    RerollLevelCollectiblesFunction reroll_level_collectibles = nullptr;
    RerollLevelPickupsFunction reroll_level_pickups = nullptr;
    ConsoleRunCommandFunction console_run_command = nullptr;
    std::int32_t console_offset = -1;
    GetIntFunction get_max_pocket_items = nullptr;
    std::int32_t can_fly_offset = -1;
    std::int32_t position_offset = -1;
    struct PlayerPropertyOffsets {
        std::int32_t damage = -1;
        std::int32_t move_speed = -1;
        std::int32_t tear_range = -1;
        std::int32_t tear_height = -1;
        std::int32_t shot_speed = -1;
        std::int32_t max_fire_delay = -1;
        std::int32_t tear_falling_speed = -1;
        std::int32_t luck = -1;

        [[nodiscard]] bool complete() const {
            // These are the fields exposed in the controller's property rows.
            // TearHeight/TearFallingSpeed are optional diagnostic fields and
            // must not hide otherwise valid in-game damage/range/rate values.
            return damage >= 0 && move_speed >= 0 && tear_range >= 0 &&
                   shot_speed >= 0 && max_fire_delay >= 0 && luck >= 0;
        }
    } player_properties;
    std::uint32_t flags = 0;
    std::uint64_t mutation_capabilities = isaac_lens::mutation_capability_none;
};
ResolvedGameApi* g_game_api_for_dispatch = nullptr;
isaac_lens::GameStatePacket g_main_thread_state{};


// Debug flag 3 is a run-wide damage bypass, not a per-player damage cooldown.
// Keep the pre-existing bit so turning our override off never undoes a debug
// mode that the game or another tool had already enabled.
struct GodModeOverrideRecord {
    std::uintptr_t game = 0;
    bool original_enabled = false;
    bool active = false;
};

GodModeOverrideRecord g_god_mode_override{};
constexpr int kGodModeDebugFlagIndex = 2; // Console's `debug 3` is zero-based bit 2.

enum class DirectPropertyKind : std::size_t {
    damage = 0,
    fire_rate,
    range,
    shot_speed,
    luck,
    move_speed,
    count,
};


bool InvokeInvisibleConsoleCommand(const ResolvedGameApi& api,
                                   void* game,
                                   void* player,
                                   const char* command,
                                   std::string& output);
DWORD InvokeTeleport(const ResolvedGameApi& api, void* game, void* player,
                     int target, int mode, int type, int file) {
    using namespace isaac_lens::teleport;
    std::string command;
    if (mode == index) {
        if (target < -20 || target > 168 || type != 0 || file != 0)
            return ERROR_INVALID_PARAMETER;
        const std::string t = std::to_string(target);
        if (target >= 0) {
            command = "l local g=Game(); local r=g:GetLevel():GetRoomByIdx(" + t +
                ",-1); if r and r.Data then g:ChangeRoom(" + t +
                ",-1) else error('ILTP_NO_ROOM') end";
        } else if (target == -1) {
            // 恶魔/天使房在未开启前可能尚未初始化，先按原生规则尝试初始化再校验
            command = "l local g=Game(); local l=g:GetLevel(); local r=l:GetRoomByIdx(-1,-1); "
                "if not (r and r.Data) and l.InitializeDevilAngelRoom then "
                "pcall(function() l:InitializeDevilAngelRoom(true,true) end); r=l:GetRoomByIdx(-1,-1) end; "
                "if r and r.Data then g:ChangeRoom(-1,-1) else error('ILTP_NO_ROOM') end";
        } else if (target == -3) {
            // 错误房（-3）由引擎在 ChangeRoom(-3, -1) 时按需实例化
            command = "l Game():ChangeRoom(-3,-1)";
        } else {
            command = "l local g=Game(); local r=g:GetLevel():GetRoomByIdx(" + t +
                ",-1); if r and r.Data then g:ChangeRoom(" + t +
                ",-1) else error('ILTP_NO_ROOM') end";
        }
    } else if (mode == room_type) {
        if (target < 1 || target > 29 || type != 0 || file != 0)
            return ERROR_INVALID_PARAMETER;
        // 从当前房间之后环形扫描，优先切到非当前房间的下一个同类型房间（支持多同型房轮换）
        command = "l local g=Game();local l=g:GetLevel();local cur=l:GetCurrentRoomIndex();"
            "local first=nil;local other=nil;local base=(cur>=-20 and cur<=168) and (cur+20) or 0;"
            "for step=1,189 do local idx=((base+step)%189)-20;local r=l:GetRoomByIdx(idx,-1);"
            "if r and r.Data and r.Data.Type==" + std::to_string(target) + " then "
            "local safe=r.SafeGridIndex;if not first then first=safe end;"
            "if safe~=cur then other=safe;break end end end;"
            "local dst=other or first;if dst then g:ChangeRoom(dst,-1) else error('ILTP_NO_ROOM') end";
    } else if (mode == layout) {
        command = LayoutCommand(target,type,file);
        if(command.empty()) return ERROR_INVALID_PARAMETER;
        if(file!=0) {
            if(!api.get_level || !api.get_stage || !api.get_stage_type) return ERROR_NOT_READY;
            void* level=api.get_level(game);
            if(!level || !MatchesFile(file,api.get_stage(level),api.get_stage_type(level)))
                return ERROR_INVALID_STATE;
        }
    } else if (mode == stage) {
        auto dest=GetStage(target);
        if(!dest || type!=0 || file!=0) return ERROR_INVALID_PARAMETER;
        command=std::string("stage ")+dest->command;
    } else return ERROR_INVALID_PARAMETER;
    if (mode == layout || mode == stage) {
        // The shipped layout/stage catalog is for standard runs. Legacy
        // adapters need not expose a native Difficulty getter: ask the game
        // on its own thread immediately before the command, and require an
        // explicit non-Greed answer. Failure of this read never runs goto.
        std::string mode_output;
        constexpr const char* mode_probe =
            "l local m=Game():IsGreedMode();if type(m)=='boolean' then "
            "print('ILTP_MODE:'..(m and 'GREED' or 'STANDARD')..':END') end";
        if (!InvokeInvisibleConsoleCommand(api, game, player, mode_probe, mode_output))
            return ERROR_NOT_READY;
        const bool standard = mode_output.find("ILTP_MODE:STANDARD:END") != std::string::npos;
        const bool greed = mode_output.find("ILTP_MODE:GREED:END") != std::string::npos;
        if (greed && !standard) return ERROR_INVALID_STATE;
        if (!standard || greed) return ERROR_NOT_READY;
    }
    std::string output;
    const bool invoked = InvokeInvisibleConsoleCommand(api,game,player,command.c_str(),output);
    // The legacy console helper rejects Lua error output. Preserve this
    // expected missing-room result before translating a failed invocation.
    if(output.find("ILTP_NO_ROOM")!=std::string::npos) return ERROR_NOT_FOUND;
    if(!invoked) return ERROR_EXCEPTION_IN_SERVICE;
    if(output.find("Error")!=std::string::npos || output.find("error:")!=std::string::npos)
        return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}

bool InvokeInvisibleConsoleCommandNoOutput(const ResolvedGameApi& api,
                                           void* game,
                                           void* player,
                                           const char* command);
DWORD InvokeTrinketAction(const ResolvedGameApi& api, void* game, void* player,
                         std::uint32_t player_index, int id, int action,
                         int& before, int& after) {
    const auto script = isaac_lens::trinket_actions::BuildLua(player_index, id, action);
    if (script.empty()) return ERROR_INVALID_PARAMETER;
    // The script reads and verifies trinket state through the game's public Lua
    // methods. Native slot getters are optional snapshot readers, not writers.
    if (!api.console_run_command || api.console_offset < 0) return ERROR_NOT_SUPPORTED;
    std::string output;
    if (!InvokeInvisibleConsoleCommand(api, game, player, script.c_str(), output))
        return ERROR_EXCEPTION_IN_SERVICE;
    ++g_trinket_inventory_revision;
    const auto marker = output.rfind(isaac_lens::trinket_actions::kResultMarker);
    int code = -1, first = -1, last = -1;
    if (marker == std::string::npos ||
        sscanf_s(output.c_str() + marker, "ILTR:%d:%d:%d", &code, &first, &last) != 3 ||
        code < 0 || code > 5 || first < -1 || last < -1 || first > 100000 || last > 100000)
        return ERROR_INVALID_DATA;
    before = first; after = last;
    if (code == 0) {
        const bool verified = action == 1 ? first >= 0 && last > first :
            action == 0 ? first >= 0 && last == first + 1 : first == 0 && last == 1;
        return verified ? ERROR_SUCCESS : ERROR_INVALID_DATA;
    }
    constexpr DWORD statuses[] = {ERROR_SUCCESS, ERROR_INSUFFICIENT_BUFFER,
        ERROR_NOT_SUPPORTED, ERROR_NOT_READY, ERROR_PARTIAL_COPY, ERROR_INVALID_PARAMETER};
    return statuses[code];
}
DWORD InvokeTeleport(const ResolvedGameApi& api, void* game, void* player,
                     int target, int mode, int type, int file);
bool InvokeInvisibleConsoleChangeRoom(const ResolvedGameApi& api,
                                      void* game,
                                      void* player,
                                      std::int32_t room_index);
bool InvokeInvisibleConsoleReroll(const ResolvedGameApi& api,
                                  void* game,
                                  void* player,
                                  std::int32_t mode);
bool InvokeInvisibleConsoleSetMaxHearts(const ResolvedGameApi& api,
                                        void* game,
                                        void* player,
                                        std::int32_t player_index,
                                        std::int32_t delta);
bool InvokeInvisibleConsoleSetActiveItem(const ResolvedGameApi& api,
                                         void* game,
                                         void* player,
                                         std::int32_t player_index,
                                         std::int32_t item_id,
                                         std::int32_t slot);
bool InvokeInvisibleConsoleAddBrokenHearts(const ResolvedGameApi& api,
                                           void* game,
                                           void* player,
                                           std::int32_t player_index,
                                           std::int32_t quantity);
bool InvokeInvisibleConsoleSpawnPlayerPickup(const ResolvedGameApi& api,
                                              void* game,
                                              void* player,
                                              std::int32_t player_index,
                                              std::int32_t variant,
                                              std::int32_t subtype,
                                              std::int32_t quantity);
bool InvokeInvisibleConsoleSetPillEffect(const ResolvedGameApi& api,
                                         void* game,
                                         void* player,
                                         std::int32_t player_index,
                                         std::int32_t effect,
                                         std::int32_t slot,
                                         std::int32_t capacity);
bool ReadPlayerPosition(const ResolvedGameApi& api, void* player, VectorNative& position);
bool InvokeInvisibleConsoleUseActive(const ResolvedGameApi& api, void* game, void* player,
                                     int player_index, int item_id, int slot);
bool InvokeInvisibleConsoleFullCharge(const ResolvedGameApi& api, void* game, void* player,
                                      int player_index, int slot);
bool InvokeInvisibleConsoleUseCard(const ResolvedGameApi& api, void* game, void* player,
                                   int player_index, int card, int slot);
bool InvokeInvisibleConsoleUsePill(const ResolvedGameApi& api, void* game, void* player,
                                   int player_index, int pill, int slot);
int InvokeInvisibleConsoleSpawnFreePickup(const ResolvedGameApi& api, void* game, void* player,
                                          std::int32_t player_index, std::int32_t variant,
                                          std::int32_t subtype, std::int32_t quantity);
int InvokeInvisibleConsoleSpawnSafeEnemy(const ResolvedGameApi& api, void* game, void* player,
                                         std::int32_t player_index, std::int32_t type,
                                         std::int32_t variant, std::int32_t subtype,
                                         std::int32_t quantity, bool friendly);

volatile LONG g_spawn_seed_counter = 1;

std::int32_t NextUniqueSpawnSeed(int index) noexcept {
    const LONG seq = InterlockedIncrement(&g_spawn_seed_counter);
    const DWORD mixed = GetTickCount() ^ (static_cast<DWORD>(seq) * 2654435761u) ^
                        (static_cast<DWORD>(index + 1) * 2246822519u);
    return static_cast<std::int32_t>((mixed % 0x7FFFFFFFu) | 1u);
}

VectorNative CompactSpiralOffset(int index, float step) noexcept {
    // 紧凑二维螺旋偏移，避免纯原生降级路径下一路向右累加冲出房间
    static constexpr int kDx[] = { 1, 0, -1, 0, 1, -1, -1, 1, 2, 0, -2, 0, 2, -2, -2, 2 };
    static constexpr int kDy[] = { 0, 1, 0, -1, 1, 1, -1, -1, 0, 2, 0, -2, 1, 1, -1, -1 };
    const int slot = index >= 0 ? (index % 16) : 0;
    return VectorNative{static_cast<float>(kDx[slot]) * step,
                        static_cast<float>(kDy[slot]) * step};
}

int CountBlackHeartHalfUnits(std::uint32_t mask, int total_soul_half_units) {
    if (total_soul_half_units < 0 || total_soul_half_units > 64) return -1;
    const int heart_slots = (total_soul_half_units + 1) / 2;
    if (heart_slots < 32) {
        const std::uint32_t valid_mask = heart_slots == 0
            ? 0u
            : (static_cast<std::uint32_t>(1u) << heart_slots) - 1u;
        if ((mask & ~valid_mask) != 0) return -1;
    }
    int result = 0;
    for (int slot = 0; slot < heart_slots; ++slot) {
        if ((mask & (static_cast<std::uint32_t>(1u) << slot)) == 0) continue;
        const bool final_half_heart = slot == heart_slots - 1 &&
            (total_soul_half_units % 2) != 0;
        result += final_half_heart ? 1 : 2;
    }
    return result;
}

bool ReadBoneHeartMask(void* player, const ResolvedGameApi& api,
                       int soul_half_units, int bone_hearts,
                       std::uint32_t& mask) {
    mask = 0;
    if (player == nullptr || api.is_bone_heart == nullptr || soul_half_units < 0 ||
        soul_half_units > 64 || bone_hearts < 0 || bone_hearts > 32) return false;
    const int combined_slots = (soul_half_units + 1) / 2 + bone_hearts;
    if (combined_slots < 0 || combined_slots > 32) return false;
    int detected = 0;
    for (int slot = 0; slot < combined_slots; ++slot) {
        if (!api.is_bone_heart(player, slot)) continue;
        mask |= static_cast<std::uint32_t>(1u) << slot;
        ++detected;
    }
    return detected == bone_hearts;
}

int CountMaskBits(std::uint32_t mask) {
    int count = 0;
    while (mask != 0) {
        mask &= mask - 1u;
        ++count;
    }
    return count;
}

bool ValidateNonRedHeartLayout(int soul_half_units, std::uint32_t black_mask,
                               std::uint32_t bone_mask, int& bone_hearts) {
    bone_hearts = CountMaskBits(bone_mask);
    if (soul_half_units < 0 || soul_half_units > 64 || bone_hearts > 32 ||
        CountBlackHeartHalfUnits(black_mask, soul_half_units) < 0) return false;
    const int soul_slots = (soul_half_units + 1) / 2;
    const int combined_slots = soul_slots + bone_hearts;
    if (combined_slots > 32) return false;
    const std::uint32_t combined_mask = combined_slots == 32
        ? 0xFFFFFFFFu
        : combined_slots == 0 ? 0u
        : (static_cast<std::uint32_t>(1u) << combined_slots) - 1u;
    return (bone_mask & ~combined_mask) == 0;
}

bool IsReadableRange(const void* address, std::size_t size);

bool HasLuaConsole(const ResolvedGameApi& api) noexcept {
    return api.console_run_command != nullptr && api.console_offset >= 0;
}

int FindPlayerIndexInGame(const ResolvedGameApi& api, void* player, void*& out_game) {
    out_game = nullptr;
    if (!player || !api.game_global || !IsReadableRange(api.game_global, sizeof(std::uintptr_t))) {
        return -1;
    }
    const std::uintptr_t game = *api.game_global;
    if (!game || !api.players_offset ||
        !IsReadableRange(reinterpret_cast<void*>(game + api.players_offset), 8)) {
        return -1;
    }
    const std::uintptr_t first = *reinterpret_cast<const std::uintptr_t*>(game + api.players_offset);
    const std::uintptr_t last = *reinterpret_cast<const std::uintptr_t*>(game + api.players_offset + 4);
    if (last < first || (last - first) % sizeof(std::uintptr_t) != 0) return -1;
    const std::size_t count = (last - first) / sizeof(std::uintptr_t);
    if (count == 0 || count > isaac_lens::kMaxPlayers ||
        !IsReadableRange(reinterpret_cast<void*>(first), count * sizeof(std::uintptr_t))) {
        return -1;
    }
    for (std::size_t idx = 0; idx < count; ++idx) {
        if (*reinterpret_cast<void* const*>(first + idx * sizeof(std::uintptr_t)) == player) {
            out_game = reinterpret_cast<void*>(game);
            return static_cast<int>(idx);
        }
    }
    return -1;
}

bool InvokePlayerLuaMethodDelta(const ResolvedGameApi& api, void* player,
                                const char* method_name, int delta, const char* extra_args = "") {
    if (!HasLuaConsole(api) || !method_name) return false;
    void* game = nullptr;
    const int idx = FindPlayerIndexInGame(api, player, game);
    if (idx < 0 || !game) return false;
    const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(idx) +
        "); if p then p:" + method_name + "(" + std::to_string(delta) + extra_args + ") end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, cmd.c_str());
}

bool InvokePlayerAddHearts(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_hearts != nullptr) {
        api.add_hearts(player, delta, false, false);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddHearts", delta);
}

bool InvokePlayerAddSoulHearts(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_soul_hearts != nullptr) {
        api.add_soul_hearts(player, delta, false);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddSoulHearts", delta);
}

bool InvokePlayerAddBlackHearts(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_black_hearts != nullptr) {
        api.add_black_hearts(player, delta);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddBlackHearts", delta);
}

bool InvokePlayerAddBoneHearts(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_bone_hearts != nullptr) {
        api.add_bone_hearts(player, delta);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddBoneHearts", delta);
}

bool InvokePlayerAddRottenHearts(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_rotten_hearts != nullptr) {
        api.add_rotten_hearts(player, delta, false);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddRottenHearts", delta);
}

bool InvokePlayerAddExtraLives(const ResolvedGameApi& api, void* player, int delta) {
    if (api.add_extra_lives != nullptr) {
        api.add_extra_lives(player, delta);
        return true;
    }
    return InvokePlayerLuaMethodDelta(api, player, "AddExtraLives", delta);
}

int ReadPlayerCollectibleCount(const ResolvedGameApi& api, void* game, void* player,
                               int player_index, int item_id) {
    if (player == nullptr || item_id <= 0) return -1;
    if (api.get_collectible_num != nullptr) {
        return api.get_collectible_num(player, item_id, true);
    }
    if (!HasLuaConsole(api) || game == nullptr || player_index < 0 ||
        player_index >= static_cast<int>(isaac_lens::kMaxPlayers)) {
        return -1;
    }
    const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then print('ILCN:'..tostring(p:GetCollectibleNum(" +
        std::to_string(item_id) + ",true))) end";
    std::string out;
    if (!InvokeInvisibleConsoleCommand(api, game, player, cmd.c_str(), out)) return -1;
    const auto pos = out.rfind("ILCN:");
    int count = -1;
    if (pos == std::string::npos || sscanf_s(out.c_str() + pos, "ILCN:%d", &count) != 1) return -1;
    return count;
}

bool InvokeLuaMutateCollectible(const ResolvedGameApi& api, void* game, void* player,
                                int player_index, int item_id, bool removing) {
    if (!HasLuaConsole(api) || game == nullptr || player == nullptr ||
        player_index < 0 || player_index >= static_cast<int>(isaac_lens::kMaxPlayers)) {
        return false;
    }
    const std::string cmd = removing
        ? ("l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
           "); if p then p:RemoveCollectible(" + std::to_string(item_id) + ",false,0,true) end")
        : ("l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
           "); if p then p:AddCollectible(" + std::to_string(item_id) + ",0,true) end");
    const bool ok = InvokeInvisibleConsoleCommandNoOutput(api, game, player, cmd.c_str());
    if (ok) ++g_collectible_inventory_revision;
    return ok;
}

int ReadPlayerIntOrLua(const ResolvedGameApi& api, void* game, void* player, int player_index,
                       GetIntFunction native_getter, const char* lua_method) {
    if (player == nullptr) return -1;
    if (native_getter != nullptr) return native_getter(player);
    if (!HasLuaConsole(api) || game == nullptr || lua_method == nullptr ||
        player_index < 0 || player_index >= static_cast<int>(isaac_lens::kMaxPlayers)) {
        return -1;
    }
    const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p and p." + lua_method + " then print('ILPI:'..tostring(p:" + lua_method + "())) end";
    std::string out;
    if (!InvokeInvisibleConsoleCommand(api, game, player, cmd.c_str(), out)) return -1;
    const auto pos = out.rfind("ILPI:");
    int val = -1;
    if (pos == std::string::npos || sscanf_s(out.c_str() + pos, "ILPI:%d", &val) != 1) return -1;
    return val;
}

int ReadPlayerSlotIntOrLua(const ResolvedGameApi& api, void* game, void* player, int player_index,
                           GetPlayerSlotValueFunction native_getter, const char* lua_method, int slot) {
    if (player == nullptr) return -1;
    if (native_getter != nullptr) {
        const int v = native_getter(player, slot);
        return v == -1 ? 0 : v;
    }
    if (!HasLuaConsole(api) || game == nullptr || lua_method == nullptr ||
        player_index < 0 || player_index >= static_cast<int>(isaac_lens::kMaxPlayers)) {
        return -1;
    }
    const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p and p." + lua_method + " then print('ILPS:'..tostring(p:" + lua_method + "(" +
        std::to_string(slot) + "))) end";
    std::string out;
    if (!InvokeInvisibleConsoleCommand(api, game, player, cmd.c_str(), out)) return -1;
    const auto pos = out.rfind("ILPS:");
    int val = -1;
    if (pos == std::string::npos || sscanf_s(out.c_str() + pos, "ILPS:%d", &val) != 1) return -1;
    return val == -1 ? 0 : val;
}

bool ReadRoomIndicesOrLua(const ResolvedGameApi& api, void* game, void* player,
                          int& current_out, int& previous_out, bool need_previous) {
    current_out = -1000;
    previous_out = -1000;
    if (game != nullptr && api.get_level != nullptr) {
        void* level = api.get_level(game);
        if (level != nullptr) {
            if (api.get_current_room_index != nullptr) {
                current_out = api.get_current_room_index(level);
            }
            if (api.get_previous_room_index != nullptr) {
                previous_out = api.get_previous_room_index(level);
            }
        }
    }
    if (current_out >= -20 && current_out <= 168 &&
        (!need_previous || (previous_out >= -20 && previous_out <= 168))) {
        return true;
    }
    if (!HasLuaConsole(api) || game == nullptr || player == nullptr) return false;
    std::string out;
    if (!InvokeInvisibleConsoleCommand(
            api, game, player,
            "l local lv=Game():GetLevel(); if lv then print(string.format('ILRM:%d:%d', "
            "lv:GetCurrentRoomIndex(), lv.GetPreviousRoomIndex and lv:GetPreviousRoomIndex() or -1000)) end",
            out)) {
        return false;
    }
    const auto pos = out.rfind("ILRM:");
    int cur = -1000, prev = -1000;
    if (pos == std::string::npos || sscanf_s(out.c_str() + pos, "ILRM:%d:%d", &cur, &prev) != 2) {
        return false;
    }
    if (current_out < -20 || current_out > 168) current_out = cur;
    if (previous_out < -20 || previous_out > 168) previous_out = prev;
    return current_out >= -20 && current_out <= 168 &&
           (!need_previous || (previous_out >= -20 && previous_out <= 168));
}

bool HasActiveRoomOrLua(const ResolvedGameApi& api, void* game, void* player, int& alive_enemies_out) {
    alive_enemies_out = -1;
    if (game != nullptr && api.get_room != nullptr) {
        void* room = api.get_room(game);
        if (room == nullptr) return false;
        if (api.get_alive_enemies_count != nullptr) {
            alive_enemies_out = api.get_alive_enemies_count(room);
        }
        return true;
    }
    if (!HasLuaConsole(api) || game == nullptr || player == nullptr) return false;
    std::string out;
    if (!InvokeInvisibleConsoleCommand(
            api, game, player,
            "l local r=Game():GetRoom(); if r then print('ILRO:'..tostring(r.GetAliveEnemiesCount and r:GetAliveEnemiesCount() or -1)) end",
            out)) {
        return false;
    }
    const auto pos = out.rfind("ILRO:");
    if (pos == std::string::npos) return false;
    int alive = -1;
    if (sscanf_s(out.c_str() + pos, "ILRO:%d", &alive) == 1) alive_enemies_out = alive;
    return true;
}

bool SetConsoleGodModeFlag(const ResolvedGameApi& api, void* game, void* player,
                           bool desired, bool& observed) {
    observed = false;
    if (!HasLuaConsole(api) || !game || !player) return false;
    std::string out;
    if (!InvokeInvisibleConsoleCommand(api, game, player, "debug 3", out)) return false;
    auto parse_state = [](const std::string& text, bool& state_out) -> bool {
        if (text.find("Enabled") != std::string::npos || text.find("enabled") != std::string::npos) {
            state_out = true;
            return true;
        }
        if (text.find("Disabled") != std::string::npos || text.find("disabled") != std::string::npos) {
            state_out = false;
            return true;
        }
        return false;
    };
    bool first_state = false;
    if (!parse_state(out, first_state)) return false;
    if (first_state == desired) {
        observed = first_state;
        return true;
    }
    out.clear();
    if (!InvokeInvisibleConsoleCommand(api, game, player, "debug 3", out)) return false;
    return parse_state(out, observed) && observed == desired;
}

bool RebuildNonRedHeartLayout(void* player, const ResolvedGameApi& api,
                               int target_soul_half_units,
                               std::uint32_t target_black_mask,
                               std::uint32_t target_bone_mask) {
    int target_bone_hearts = 0;
    const bool has_lua = HasLuaConsole(api);
    if (player == nullptr || api.get_soul_hearts == nullptr ||
        api.get_black_hearts == nullptr || api.get_bone_hearts == nullptr ||
        api.is_bone_heart == nullptr ||
        (!api.add_soul_hearts && !has_lua) ||
        (!api.add_black_hearts && !has_lua) ||
        (!api.add_bone_hearts && !has_lua) ||
        !ValidateNonRedHeartLayout(target_soul_half_units, target_black_mask,
                                   target_bone_mask, target_bone_hearts)) return false;

    const int current_soul = api.get_soul_hearts(player);
    const int current_bones = api.get_bone_hearts(player);
    if (current_soul < 0 || current_soul > 64 || current_bones < 0 || current_bones > 32) {
        return false;
    }
    const std::uint32_t current_black_mask = static_cast<std::uint32_t>(
        api.get_black_hearts(player));
    const int current_black_half_units = CountBlackHeartHalfUnits(
        current_black_mask, current_soul);
    if (current_black_half_units < 0) return false;
    if (current_bones != 0 && !InvokePlayerAddBoneHearts(api, player, -current_bones)) return false;
    if (current_black_half_units > 0 &&
        !InvokePlayerAddBlackHearts(api, player, -current_black_half_units)) {
        return false;
    }
    const int remaining_soul = api.get_soul_hearts(player);
    if (remaining_soul != 0 && !InvokePlayerAddSoulHearts(api, player, -remaining_soul)) return false;
    if (api.get_soul_hearts(player) != 0 || api.get_bone_hearts(player) != 0) return false;

    const int soul_slots = (target_soul_half_units + 1) / 2;
    const int combined_slots = soul_slots + target_bone_hearts;
    int soul_slot = 0;
    for (int combined_slot = 0; combined_slot < combined_slots; ++combined_slot) {
        if ((target_bone_mask & (static_cast<std::uint32_t>(1u) << combined_slot)) != 0) {
            if (!InvokePlayerAddBoneHearts(api, player, 1)) return false;
            continue;
        }
        if (soul_slot >= soul_slots) return false;
        const bool final_half = soul_slot == soul_slots - 1 &&
            (target_soul_half_units % 2) != 0;
        const int units = final_half ? 1 : 2;
        if ((target_black_mask & (static_cast<std::uint32_t>(1u) << soul_slot)) != 0) {
            if (!InvokePlayerAddBlackHearts(api, player, units)) return false;
        } else {
            if (!InvokePlayerAddSoulHearts(api, player, units)) return false;
        }
        ++soul_slot;
    }

    const int after_soul = api.get_soul_hearts(player);
    const std::uint32_t after_black = static_cast<std::uint32_t>(api.get_black_hearts(player));
    const int after_bones = api.get_bone_hearts(player);
    std::uint32_t after_bone_mask = 0;
    return after_soul == target_soul_half_units && after_black == target_black_mask &&
        after_bones == target_bone_hearts &&
        ReadBoneHeartMask(player, api, after_soul, after_bones, after_bone_mask) &&
        after_bone_mask == target_bone_mask;
}

#include "health_transactions.inl"

bool ReadTrinketLayout(void* player, const ResolvedGameApi& api,
                       int& slot_zero, int& slot_one, int& capacity) {
    slot_zero = -1;
    slot_one = -1;
    capacity = -1;
    if (player == nullptr || api.get_trinket == nullptr || api.get_max_trinkets == nullptr) {
        return false;
    }
    capacity = api.get_max_trinkets(player);
    slot_zero = api.get_trinket(player, 0);
    slot_one = api.get_trinket(player, 1);
    // Match the snapshot slot reader: some bindings return -1 for an empty
    // slot. Without normalization the capacity flag never reaches the UI.
    if (slot_zero == -1) slot_zero = 0;
    if (slot_one == -1) slot_one = 0;
    return capacity >= 1 && capacity <= static_cast<int>(isaac_lens::kTrinketSlotCount) &&
        isaac_lens::IsValidTrinketValue(slot_zero) &&
        isaac_lens::IsValidTrinketValue(slot_one) &&
        !(capacity < 2 && slot_one != 0) && !(slot_zero == 0 && slot_one != 0);
}

bool RebuildTrinketLayout(void* player, const ResolvedGameApi& api,
                          int target_slot_zero, int target_slot_one,
                          int expected_capacity) {
    const bool has_native = api.add_trinket != nullptr && api.try_remove_trinket != nullptr;
    const bool has_lua = HasLuaConsole(api);
    if (player == nullptr || (!has_native && !has_lua) ||
        !isaac_lens::IsValidTrinketValue(target_slot_zero) ||
        !isaac_lens::IsValidTrinketValue(target_slot_one) ||
        (target_slot_zero == 0 && target_slot_one != 0)) {
        return false;
    }

    int current_slot_zero = -1;
    int current_slot_one = -1;
    int capacity = -1;
    if (!ReadTrinketLayout(player, api, current_slot_zero, current_slot_one, capacity) ||
        capacity != expected_capacity || (capacity < 2 && target_slot_one != 0)) {
        return false;
    }

    if (has_native) {
        if (current_slot_zero != 0 && !api.try_remove_trinket(player, current_slot_zero)) {
            return false;
        }
        if (current_slot_one != 0 && !api.try_remove_trinket(player, current_slot_one)) {
            return false;
        }

        int empty_slot_zero = -1;
        int empty_slot_one = -1;
        int empty_capacity = -1;
        if (!ReadTrinketLayout(player, api, empty_slot_zero, empty_slot_one, empty_capacity) ||
            empty_capacity != expected_capacity || empty_slot_zero != 0 || empty_slot_one != 0) {
            return false;
        }

        // AddTrinket inserts into slot 0 and pushes the existing trinket to slot 1.
        // Rebuild in reverse slot order and suppress first-pickup/transform side effects.
        if (target_slot_one != 0) api.add_trinket(player, target_slot_one, false);
        if (target_slot_zero != 0) api.add_trinket(player, target_slot_zero, false);
    } else {
        void* game = nullptr;
        const int idx = FindPlayerIndexInGame(api, player, game);
        if (idx < 0 || !game) return false;
        const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(idx) +
            "); if p then "
            "if " + std::to_string(current_slot_zero) + "~=0 then p:TryRemoveTrinket(" + std::to_string(current_slot_zero) + ") end; "
            "if " + std::to_string(current_slot_one) + "~=0 then p:TryRemoveTrinket(" + std::to_string(current_slot_one) + ") end; "
            "if " + std::to_string(target_slot_one) + "~=0 then p:AddTrinket(" + std::to_string(target_slot_one) + ",false) end; "
            "if " + std::to_string(target_slot_zero) + "~=0 then p:AddTrinket(" + std::to_string(target_slot_zero) + ",false) end end";
        if (!InvokeInvisibleConsoleCommandNoOutput(api, game, player, cmd.c_str())) return false;
    }

    int after_slot_zero = -1;
    int after_slot_one = -1;
    int after_capacity = -1;
    return ReadTrinketLayout(player, api, after_slot_zero, after_slot_one, after_capacity) &&
        after_capacity == expected_capacity && after_slot_zero == target_slot_zero &&
        after_slot_one == target_slot_one;
}

bool ReadPocketLayout(void* player, const ResolvedGameApi& api,
                      int* cards, int* pills, int& capacity) {
    capacity = -1;
    if (player == nullptr || cards == nullptr || pills == nullptr ||
        api.get_card == nullptr || api.get_pill == nullptr ||
        api.get_max_pocket_items == nullptr) return false;
    capacity = api.get_max_pocket_items(player);
    if (capacity < 1 || capacity > static_cast<int>(isaac_lens::kPocketSlotCount)) return false;
    for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
        cards[slot] = api.get_card(player, static_cast<int>(slot));
        pills[slot] = api.get_pill(player, static_cast<int>(slot));
        if (!isaac_lens::IsValidCardValue(cards[slot]) ||
            !isaac_lens::IsValidPillValue(pills[slot]) ||
            (cards[slot] != 0 && pills[slot] != 0)) return false;
    }
    return true;
}

bool RebuildPocketLayout(void* player, const ResolvedGameApi& api,
                         const int* target_cards, const int* target_pills,
                         int expected_capacity) {
    const bool has_native = api.add_card != nullptr && api.add_pill != nullptr &&
                            api.drop_pocket_item != nullptr;
    const bool has_lua = HasLuaConsole(api);
    if (player == nullptr || target_cards == nullptr || target_pills == nullptr ||
        (!has_native && !has_lua)) return false;
    int current_cards[isaac_lens::kPocketSlotCount]{};
    int current_pills[isaac_lens::kPocketSlotCount]{};
    int current_capacity = -1;
    if (!ReadPocketLayout(player, api, current_cards, current_pills, current_capacity) ||
        current_capacity != expected_capacity) return false;
    for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
        if (!isaac_lens::IsValidCardValue(target_cards[slot]) ||
            !isaac_lens::IsValidPillValue(target_pills[slot]) ||
            (target_cards[slot] != 0 && target_pills[slot] != 0)) return false;
    }
    if (has_native) {
        struct DropPosition {
            float x;
            float y;
        } drop_position{0.0f, 0.0f};
        for (int slot = static_cast<int>(isaac_lens::kPocketSlotCount) - 1; slot >= 0; --slot) {
            if (current_cards[slot] != 0 || current_pills[slot] != 0) {
                api.drop_pocket_item(player, slot, &drop_position);
            }
        }
        int empty_cards[isaac_lens::kPocketSlotCount]{};
        int empty_pills[isaac_lens::kPocketSlotCount]{};
        int after_drop_capacity = -1;
        if (!ReadPocketLayout(player, api, empty_cards, empty_pills, after_drop_capacity) ||
            after_drop_capacity != expected_capacity) return false;
        for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
            if (empty_cards[slot] != 0 || empty_pills[slot] != 0) return false;
        }
        for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
            if (target_cards[slot] != 0) {
                api.add_card(player, target_cards[slot]);
            } else if (target_pills[slot] != 0) {
                api.add_pill(player, target_pills[slot]);
            }
        }
    } else {
        void* game = nullptr;
        const int idx = FindPlayerIndexInGame(api, player, game);
        if (idx < 0 || !game) return false;
        std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(idx) + "); if p then ";
        for (int slot = expected_capacity - 1; slot >= 0; --slot) {
            if (current_cards[slot] != 0 || current_pills[slot] != 0) {
                cmd += "p:SetCard(" + std::to_string(slot) + ",0); p:SetPill(" + std::to_string(slot) + ",0); ";
            }
        }
        for (int slot = 0; slot < expected_capacity; ++slot) {
            if (target_cards[slot] != 0) {
                cmd += "p:AddCard(" + std::to_string(target_cards[slot]) + "); ";
            } else if (target_pills[slot] != 0) {
                cmd += "p:AddPill(" + std::to_string(target_pills[slot]) + "); ";
            }
        }
        cmd += "end";
        if (!InvokeInvisibleConsoleCommandNoOutput(api, game, player, cmd.c_str())) return false;
    }
    int after_cards[isaac_lens::kPocketSlotCount]{};
    int after_pills[isaac_lens::kPocketSlotCount]{};
    int after_capacity = -1;
    if (!ReadPocketLayout(player, api, after_cards, after_pills, after_capacity) ||
        after_capacity != expected_capacity) return false;
    for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
        if (after_cards[slot] != target_cards[slot] || after_pills[slot] != target_pills[slot]) {
            return false;
        }
    }
    return true;
}

void CapturePlayerTypes(isaac_lens::GameStatePacket& state, const ResolvedGameApi& api,
                        std::uintptr_t players_begin, std::size_t player_count);
void CaptureGameContext(isaac_lens::GameStatePacket& state, const ResolvedGameApi& api, void* game);
isaac_lens::GameStatePacket CaptureGameState(const ResolvedGameApi& api, bool include_optional_inventory = true);
isaac_lens::RuntimeReadReportPacket g_runtime_read_report{};

void RecordReadFailure(std::uint32_t group, std::uint32_t exception_code) {
    g_runtime_read_report.failed_groups |= group;
    g_runtime_read_report.status = ERROR_PARTIAL_COPY;
    g_runtime_read_report.exception_code = exception_code;
}
bool IsReadableRange(const void* address, std::size_t size);
bool ReadPlayerFloat(void* player, std::int32_t field_offset, float& value);
bool WritePlayerFloat(void* player, std::int32_t field_offset, float value);
void ClearSpeedOverrideRecords();
void UpdateSpeedOverrideContext(const ResolvedGameApi& api, std::uintptr_t game,
                                 std::uintptr_t players_begin, std::size_t player_count);
void RestoreAllSpeedOverrides(const ResolvedGameApi& api);
bool ReadPlayerInt(void* player, std::int32_t field_offset, std::int32_t& value);
bool WritePlayerInt(void* player, std::int32_t field_offset, std::int32_t value);
void ClearGodModeOverrideRecords();
void UpdateGodModeOverrideContext(const ResolvedGameApi& api, std::uintptr_t game,
                                   std::uintptr_t players_begin, std::size_t player_count);
bool RestoreAllGodModeOverrides(const ResolvedGameApi& api);
bool ReadNativeGodModeFlag(const ResolvedGameApi& api, void* game, bool& enabled);
bool SetNativeGodModeFlag(const ResolvedGameApi& api, void* game,
                          bool desired, bool& observed);
void ClearPropertyOverrideRecords();
void UpdatePropertyOverrideContext(const ResolvedGameApi& api, std::uintptr_t game,
                                   std::uintptr_t players_begin, std::size_t player_count);
void RestoreAllPropertyOverrides(const ResolvedGameApi& api);
bool PropertyKindForMutation(std::int32_t mutation, DirectPropertyKind& kind);
std::int32_t PropertyOffset(const ResolvedGameApi& api, DirectPropertyKind kind);
bool PropertyInternalFromDisplay(DirectPropertyKind kind, std::int32_t display,
                                 float& internal);
bool PropertyDisplayFromInternal(DirectPropertyKind kind, float internal,
                                 std::int32_t& display);
DWORD EditRelatedProperties(const ResolvedGameApi& api, void* player,
    DirectPropertyKind kind, int value, bool pinned, bool restore,
    int& before, int& after);
bool HasActivePropertyOverrides() noexcept;
bool RemoveNativeStatHooks();
bool TryRestoreNativePropertyOverrides(const ResolvedGameApi& api);
bool ReadRoomEntityPointers(void* room, const ResolvedGameApi& api,
                            void** entities, std::size_t capacity, std::size_t& count);
bool InvokeChangeRoom(const ResolvedGameApi& api, void* game, void* level,
                      std::int32_t room_index, std::int32_t dimension);
void* TryGetCurrentRoomDesc(const ResolvedGameApi& api, void* level, void* game);
void* TryGetDoor(const ResolvedGameApi& api, void* descriptor, int slot);
bool TryBlowOpenDoor(const ResolvedGameApi& api, void* door, void* source);
std::uintptr_t FindUniqueRegisteredMethod(HMODULE image, const char* method_name);
std::uintptr_t FindUniqueRegisteredMethodNear(HMODULE image, const char* method_name,
                                              const char* neighbor_name, std::size_t distance);
std::int32_t FindUniqueRegisteredPropertyOffset(HMODULE image, const char* property_name);
std::int32_t FindUniqueRegisteredPropertyOffsetNear(HMODULE image, const char* property_name,
                                                    const char* neighbor_name, std::size_t distance);
std::uintptr_t ResolveDynamicGameSpawn(HMODULE image);
bool HasX86StackCleanupReturn(std::uintptr_t candidate, std::uint16_t bytes,
                              std::size_t scan_bytes = 512);
bool ResolveNativeGodModeFlag(HMODULE image, ResolvedGameApi& result);

enum class WindowDispatchOperation : WPARAM {
    probe = 1,
    restore = 2,
    execute = 3,
    snapshot = 4,
    snapshot_fast = 5,
};

#include "repentance_basic.inl"

constexpr UINT_PTR kAgentPinSyncTimerId = 0x494C504Eu;

LRESULT CALLBACK AgentWindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == WM_TIMER && w_param == kAgentPinSyncTimerId) {
        if (!HasActivePropertyOverrides() || g_game_api_for_dispatch == nullptr ||
            g_game_api_for_dispatch->game_global == nullptr) {
            KillTimer(window, kAgentPinSyncTimerId);
            return 0;
        }
        __try {
            if (IsReadableRange(g_game_api_for_dispatch->game_global, sizeof(std::uintptr_t))) {
                const std::uintptr_t game = *g_game_api_for_dispatch->game_global;
                UpdatePropertyOverrideContext(*g_game_api_for_dispatch, game, 0, 0);
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        if (!HasActivePropertyOverrides()) {
            KillTimer(window, kAgentPinSyncTimerId);
        }
        return 0;
    }
    if (message == g_dispatch_message) {
        const auto operation = static_cast<WindowDispatchOperation>(w_param);
        if (operation == WindowDispatchOperation::probe) {
            InterlockedExchange(&g_dispatch_thread_id, static_cast<LONG>(GetCurrentThreadId()));
            return 0;
        }
        if (operation == WindowDispatchOperation::restore) {
            KillTimer(window, kAgentPinSyncTimerId);
            // Restore temporary player changes on the game thread before
            // removing the dispatcher and unloading the agent.
            if (g_game_api_for_dispatch != nullptr) {
                __try {
                    RestoreAllSpeedOverrides(*g_game_api_for_dispatch);
                    if (!RestoreAllGodModeOverrides(*g_game_api_for_dispatch)) return ERROR_BUSY;
                    if (!TryRestoreNativePropertyOverrides(*g_game_api_for_dispatch)) return ERROR_BUSY;
                } __except (EXCEPTION_EXECUTE_HANDLER) {
                    // Preserve context for the synchronous worker's retry.
                    // An exception is not evidence that removal completed.
                    return ERROR_BUSY;
                }
            }
            // Do not detach/unload until every native jump was restored.
            // On a busy game thread the worker will retry synchronously.
            if (!RemoveNativeStatHooks()) return ERROR_BUSY;
            const WNDPROC original = g_original_window_proc;
            SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(original));
            g_original_window_proc = nullptr;
            return 0;
        }
        if (operation == WindowDispatchOperation::execute) {
            // Messages carry only an opaque generation, never a pointer that
            // could dangle after an unclaimed command has been cancelled.
            CommandDispatchTask* task = ClaimCommandTask(static_cast<ULONG>(l_param));
            if (task == nullptr) return 0;
            DWORD status = ERROR_NOT_SUPPORTED;
            int before_count = -1;
            int after_count = -1;
            int before_aux = -1;
            int after_aux = -1;
            int before_aux2 = -1;
            int after_aux2 = -1;
            __try {
                if (g_game_api_for_dispatch != nullptr && g_game_api_for_dispatch->game_global != nullptr) {
                    const std::uintptr_t game = *g_game_api_for_dispatch->game_global;
                    const std::uintptr_t players_begin = game != 0 ? *reinterpret_cast<std::uintptr_t*>(game + g_game_api_for_dispatch->players_offset) : 0;
                    const std::uintptr_t players_end = game != 0 ? *reinterpret_cast<std::uintptr_t*>(game + g_game_api_for_dispatch->players_offset + 4) : 0;
                    const LONG player_index = task->player_index;
                    const LONG item_id = task->item_id;
                    const LONG value = task->value;
                    const LONG slot = task->slot;
                    const LONG aux = task->aux;
                    const std::uint32_t flags = task->flags;
                    const std::size_t player_count = players_end >= players_begin ?
                        (players_end - players_begin) / sizeof(std::uintptr_t) : 0;
                    const auto command = task->command;
                    if (game == 0 || players_begin == 0 || player_count == 0 || player_count > isaac_lens::kMaxPlayers ||
                        players_end < players_begin ||
                        ((players_end - players_begin) % sizeof(std::uintptr_t)) != 0) {
                        status = ERROR_NOT_READY;
                    } else if (command == isaac_lens::CommandType::select_player) {
                        if (player_index < 0 || static_cast<std::size_t>(player_index) >= player_count) {
                            status = ERROR_INVALID_PARAMETER;
                        } else {
                            InterlockedExchange(&g_selected_player_index, player_index);
                            status = ERROR_SUCCESS;
                        }
                    } else if (player_index < 0 || static_cast<std::size_t>(player_index) >= player_count) {
                        status = ERROR_INVALID_PARAMETER;
                    } else {
                        void* player = reinterpret_cast<void*>(
                            *reinterpret_cast<std::uintptr_t*>(players_begin + player_index * sizeof(std::uintptr_t)));
                        if (isaac_lens::resource_commands::Validate(command, item_id,
                                value, slot, aux, flags) != isaac_lens::resource_commands::Error::none) {
                            status = ERROR_INVALID_PARAMETER;
                        } else if (g_game_api_for_dispatch->repentance_basic &&
                            (!RepentanceCommandAllowed(*g_game_api_for_dispatch, command) ||
                            ((command == isaac_lens::CommandType::add_collectible || command == isaac_lens::CommandType::remove_collectible) &&
                             (item_id < 1 || item_id > g_game_api_for_dispatch->max_collectible_id)))) {
                            status = ERROR_NOT_SUPPORTED;
                        } else if (player == nullptr) {
                            status = ERROR_NOT_READY;
                        } else if (isaac_lens::health_layout::Handles(command, item_id)) {
                            if (!isaac_lens::health_layout::Validate(command, item_id, value, slot, aux, flags)) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                status = ExecuteHealthLayout(player, *g_game_api_for_dispatch,
                                    item_id, value, slot, aux, before_count, after_count,
                                    before_aux, after_aux, before_aux2, after_aux2);
                            }
                        } else if (task->command == isaac_lens::CommandType::run_trinket_action) {
                            if (!isaac_lens::trinket_actions::Validate(item_id, value, slot, aux, flags))
                                status = ERROR_INVALID_PARAMETER;
                            else if (InterlockedCompareExchange(&task->cancel_requested, FALSE, FALSE) != FALSE)
                                status = ERROR_CANCELLED;
                            else status = InvokeTrinketAction(*g_game_api_for_dispatch,
                                reinterpret_cast<void*>(game), player, player_index,
                                item_id, value, before_count, after_count);
                        } else if (task->command == isaac_lens::CommandType::room_spawn_player_pickup) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (api.console_run_command == nullptr || api.console_offset < 0) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       !isaac_lens::IsSupportedPlayerPickupVariant(task->item_id) ||
                                       task->value < 0 || task->value > 10000 ||
                                       task->slot != 0 || task->aux < 1 || task->aux > 16) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else if (InvokeInvisibleConsoleSpawnPlayerPickup(
                                           api, reinterpret_cast<void*>(game), player,
                                           task->player_index, task->item_id,
                                           task->value, task->aux)) {
                                before_count = task->aux;
                                after_count = task->aux;
                                before_aux = task->value;
                                after_aux = task->value;
                                status = ERROR_SUCCESS;
                            } else {
                                status = ERROR_EXCEPTION_IN_SERVICE;
                            }
                        } else if (task->command == isaac_lens::CommandType::run_add_broken_hearts) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (api.console_run_command == nullptr || api.console_offset < 0) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != isaac_lens::mutation_broken_hearts ||
                                       task->value < 1 || task->value > 16 ||
                                       task->slot != 0 || task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else if (InvokeInvisibleConsoleAddBrokenHearts(
                                           api, reinterpret_cast<void*>(game), player,
                                           task->player_index, task->value)) {
                                // There is no safe native getter/remover for broken hearts;
                                // the requested quantity is retained as an action counter.
                                before_count = -1;
                                after_count = task->value;
                                before_aux = 1;
                                after_aux = 1;
                                status = ERROR_SUCCESS;
                            } else {
                                status = ERROR_EXCEPTION_IN_SERVICE;
                            }

                        } else if (task->command == isaac_lens::CommandType::room_previous) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (HasLuaConsole(api)) {
                                if (task->flags != isaac_lens::command_flag_none ||
                                    task->item_id != 0 || task->value != 0 ||
                                    task->slot != 0 || task->aux != 0) {
                                    status = ERROR_INVALID_PARAMETER;
                                } else {
                                    int current = -1000, previous = -1000;
                                    const bool have_indices = ReadRoomIndicesOrLua(
                                        api, reinterpret_cast<void*>(game), player, current, previous, true);
                                    before_count = current;
                                    before_aux = previous;
                                    if (!have_indices || previous == current) {
                                        status = ERROR_INVALID_DATA;
                                    } else if (InterlockedCompareExchange(
                                                   &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                        status = ERROR_CANCELLED;
                                    } else if (InvokeInvisibleConsoleCommandNoOutput(
                                                   api, reinterpret_cast<void*>(game), player,
                                                   "rewind")) {
                                        after_count = -1;
                                        after_aux = previous;
                                        status = ERROR_SUCCESS;
                                    } else {
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    }
                                }
                            } else if (api.get_level == nullptr || api.get_current_room_index == nullptr ||
                                api.get_previous_room_index == nullptr ||
                                (api.change_room == nullptr && api.change_room_level == nullptr)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != 0 || task->value != 0 ||
                                       task->slot != 0 || task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                void* level = api.get_level(reinterpret_cast<void*>(game));
                                const int current = level != nullptr
                                    ? api.get_current_room_index(level) : -1;
                                const int previous = level != nullptr
                                    ? api.get_previous_room_index(level) : -1;
                                before_count = current;
                                before_aux = previous;
                                if (level == nullptr || current < -20 || current > 168 ||
                                    previous < -20 || previous > 168 || previous == current) {
                                    after_count = current;
                                    after_aux = previous;
                                    status = ERROR_INVALID_DATA;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    after_count = current;
                                    after_aux = previous;
                                    status = ERROR_CANCELLED;
                                } else {
                                    if (!InvokeChangeRoom(api, reinterpret_cast<void*>(game), level,
                                                           previous, -1)) {
                                        after_count = current;
                                        after_aux = previous;
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    } else {
                                        void* changed_level = api.get_level(reinterpret_cast<void*>(game));
                                        after_count = changed_level != nullptr
                                            ? api.get_current_room_index(changed_level) : -1;
                                        after_aux = previous;
                                        status = after_count == previous
                                            ? ERROR_SUCCESS : ERROR_NOT_READY;
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::run_set_active_item) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool kind_valid =
                                task->item_id == isaac_lens::mutation_active_item_one ||
                                task->item_id == isaac_lens::mutation_active_item_two ||
                                task->item_id == isaac_lens::mutation_active_item_three;
                            const int expected_slot = task->item_id -
                                isaac_lens::mutation_active_item_one;
                            if (!HasLuaConsole(api)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (!kind_valid || task->slot != expected_slot ||
                                       task->flags != isaac_lens::command_flag_none ||
                                       task->value < 0 ||
                                       task->value > api.max_collectible_id ||
                                       task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                const int before = ReadPlayerSlotIntOrLua(
                                    api, reinterpret_cast<void*>(game), player, task->player_index,
                                    api.get_active_item, "GetActiveItem", expected_slot);
                                before_count = before;
                                before_aux = expected_slot;
                                before_aux2 = 0;
                                if (before < 0 || before > api.max_collectible_id) {
                                    status = ERROR_INVALID_DATA;
                                } else if (before == task->value) {
                                    after_count = before;
                                    after_aux = expected_slot;
                                    after_aux2 = 0;
                                    status = ERROR_SUCCESS;
                                } else if (!InvokeInvisibleConsoleSetActiveItem(
                                               api, reinterpret_cast<void*>(game), player,
                                               task->player_index, task->value, expected_slot)) {
                                    status = ERROR_EXCEPTION_IN_SERVICE;
                                } else {
                                    const int after = ReadPlayerSlotIntOrLua(
                                        api, reinterpret_cast<void*>(game), player, task->player_index,
                                        api.get_active_item, "GetActiveItem", expected_slot);
                                    after_count = after;
                                    after_aux = expected_slot;
                                    after_aux2 = 0;
                                    status = after == task->value
                                        ? ERROR_SUCCESS : ERROR_NOT_READY;
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_open_doors) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (HasLuaConsole(api)) {
                                int dummy_alive = -1;
                                if (task->flags != isaac_lens::command_flag_none ||
                                    task->item_id != 0 || task->value != 0 ||
                                    task->slot != 0 || task->aux != 0) {
                                    status = ERROR_INVALID_PARAMETER;
                                } else if (!HasActiveRoomOrLua(api, reinterpret_cast<void*>(game), player, dummy_alive)) {
                                    status = ERROR_NOT_READY;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    status = ERROR_CANCELLED;
                                } else if (InvokeInvisibleConsoleCommandNoOutput(
                                               api, reinterpret_cast<void*>(game), player,
                                               "l local r=Game():GetRoom(); local p=Isaac.GetPlayer(0); "
                                               "for i=0,7 do local d=r:GetDoor(i); if d then "
                                               "if d:IsLocked() then d:TryUnlock(p,true) end; "
                                               "d:TryBlowOpen(true,p); d:Open() end end")) {
                                    status = ERROR_SUCCESS;
                                } else {
                                    status = ERROR_EXCEPTION_IN_SERVICE;
                                }
                            } else if (api.get_level == nullptr || api.get_current_room_desc == nullptr ||
                                api.get_door == nullptr || api.try_blow_open == nullptr) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != 0 || task->value != 0 ||
                                       task->slot != 0 || task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                void* level = api.get_level(reinterpret_cast<void*>(game));
                                void* descriptor = TryGetCurrentRoomDesc(
                                    api, level, reinterpret_cast<void*>(game));
                                if (level == nullptr || descriptor == nullptr) {
                                    status = ERROR_NOT_READY;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    status = ERROR_CANCELLED;
                                } else {
                                    // The descriptor owns eight door slots. We count only
                                    // actual door objects and let the native door method
                                    // decide whether a locked/secret door can be opened.
                                    int door_count = 0;
                                    int opened_count = 0;
                                    for (int door_slot = 0; door_slot < 8; ++door_slot) {
                                        if (InterlockedCompareExchange(
                                                &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                            status = ERROR_CANCELLED;
                                            break;
                                        }
                                        void* door = TryGetDoor(api, descriptor, door_slot);
                                        if (door == nullptr) continue;
                                        ++door_count;
                                        if (TryBlowOpenDoor(api, door, player)) {
                                            ++opened_count;
                                        }
                                    }
                                    before_count = door_count;
                                    after_count = opened_count;
                                    before_aux = 8;
                                    after_aux = opened_count;
                                    if (status == ERROR_CANCELLED) {
                                        // Preserve the partial counters for the UI.
                                    } else if (door_count == 0) {
                                        status = ERROR_NOT_FOUND;
                                    } else if (opened_count == door_count) {
                                        status = ERROR_SUCCESS;
                                    } else {
                                        status = ERROR_PARTIAL_COPY;
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_spawn_basic_pickup) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool can_lua = api.console_run_command != nullptr && api.console_offset >= 0;
                            if (!can_lua && (api.spawn == nullptr || api.position_offset < 0)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       !isaac_lens::IsSupportedBasicPickupVariant(task->item_id) ||
                                       task->value < 0 || task->value > 10000 ||
                                       task->slot != 0 || task->aux < 1 || task->aux > 16) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                int spawned_count = -1;
                                if (can_lua) {
                                    spawned_count = InvokeInvisibleConsoleSpawnFreePickup(
                                        api, reinterpret_cast<void*>(game), player,
                                        task->player_index, task->item_id, task->value, task->aux);
                                }
                                if (spawned_count < 0 && api.spawn != nullptr && api.position_offset >= 0) {
                                    const auto position_address = reinterpret_cast<std::uintptr_t>(player) +
                                        static_cast<std::uintptr_t>(api.position_offset);
                                    if (!IsReadableRange(reinterpret_cast<void*>(position_address),
                                                         sizeof(VectorNative))) {
                                        status = ERROR_INVALID_DATA;
                                    } else {
                                        const VectorNative position = *reinterpret_cast<const VectorNative*>(
                                            position_address);
                                        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                                            position.x < -10000.0f || position.x > 10000.0f ||
                                            position.y < -10000.0f || position.y > 10000.0f) {
                                            status = ERROR_INVALID_DATA;
                                        } else {
                                            const VectorNative velocity{0.0f, 0.0f};
                                            spawned_count = 0;
                                            for (int index = 0; index < task->aux; ++index) {
                                                if (InterlockedCompareExchange(
                                                        &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                                    status = ERROR_CANCELLED;
                                                    break;
                                                }
                                                const VectorNative offset = CompactSpiralOffset(index, 40.0f);
                                                VectorNative spawn_position{position.x + offset.x, position.y + offset.y};
                                                void* spawned = api.spawn(
                                                    reinterpret_cast<void*>(game),
                                                    5, // ENTITY_PICKUP
                                                    task->item_id,
                                                    &spawn_position,
                                                    &velocity,
                                                    nullptr,
                                                    task->value,
                                                    NextUniqueSpawnSeed(index));
                                                if (spawned != nullptr) ++spawned_count;
                                            }
                                        }
                                    }
                                }
                                if (status != ERROR_INVALID_DATA) {
                                    before_count = task->aux;
                                    after_count = spawned_count > 0 ? spawned_count : 0;
                                    if (status == ERROR_CANCELLED) {
                                        // Preserve partial count for the controller log.
                                    } else if (spawned_count == task->aux) {
                                        status = ERROR_SUCCESS;
                                    } else if (spawned_count > 0) {
                                        status = ERROR_PARTIAL_COPY;
                                    } else {
                                        status = ERROR_NOT_FOUND;
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_spawn_enemy) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool can_lua = api.console_run_command != nullptr && api.console_offset >= 0;
                            const bool friendly = (task->flags & isaac_lens::command_flag_spawn_friendly) != 0;
                            const bool valid_flags = (task->flags & ~isaac_lens::command_flag_spawn_friendly) == 0;
                            if ((friendly && !can_lua) ||
                                (!can_lua && (api.spawn == nullptr || api.position_offset < 0))) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (!valid_flags ||
                                       task->item_id <= 0 || task->item_id > 1000 ||
                                       task->value < 0 || task->value > 1000 ||
                                       task->slot < 0 || task->slot > 10000 ||
                                       task->aux < 1 || task->aux > 16) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                int spawned_count = -1;
                                if (can_lua) {
                                    spawned_count = InvokeInvisibleConsoleSpawnSafeEnemy(
                                        api, reinterpret_cast<void*>(game), player,
                                        task->player_index, task->item_id, task->value,
                                        task->slot, task->aux, friendly);
                                }
                                if (spawned_count < 0 && !friendly && api.spawn != nullptr && api.position_offset >= 0) {
                                    const auto position_address = reinterpret_cast<std::uintptr_t>(player) +
                                        static_cast<std::uintptr_t>(api.position_offset);
                                    if (!IsReadableRange(reinterpret_cast<void*>(position_address),
                                                         sizeof(VectorNative))) {
                                        status = ERROR_INVALID_DATA;
                                    } else {
                                        const VectorNative position = *reinterpret_cast<const VectorNative*>(position_address);
                                        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                                            position.x < -10000.0f || position.x > 10000.0f ||
                                            position.y < -10000.0f || position.y > 10000.0f) {
                                            status = ERROR_INVALID_DATA;
                                        } else {
                                            const VectorNative velocity{0.0f, 0.0f};
                                            spawned_count = 0;
                                            for (int index = 0; index < task->aux; ++index) {
                                                if (InterlockedCompareExchange(
                                                        &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                                    status = ERROR_CANCELLED;
                                                    break;
                                                }
                                                const VectorNative offset = CompactSpiralOffset(index, 120.0f);
                                                VectorNative spawn_position{position.x + offset.x, position.y + offset.y};
                                                void* spawned = api.spawn(reinterpret_cast<void*>(game),
                                                    task->item_id, task->value, &spawn_position, &velocity,
                                                    nullptr, task->slot, NextUniqueSpawnSeed(index));
                                                if (spawned != nullptr) ++spawned_count;
                                            }
                                        }
                                    }
                                }
                                if (status != ERROR_INVALID_DATA) {
                                    before_count = task->aux;
                                    after_count = spawned_count > 0 ? spawned_count : 0;
                                    if (status == ERROR_CANCELLED) {
                                        // Preserve partial count for the controller log.
                                    } else if (spawned_count == task->aux) {
                                        status = ERROR_SUCCESS;
                                    } else if (spawned_count > 0) {
                                        status = ERROR_PARTIAL_COPY;
                                    } else {
                                        status = ERROR_NOT_FOUND;
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_reset) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (!HasLuaConsole(api)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != 0 || task->value != 0 ||
                                       task->slot != 0 || task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                int current = -1000, previous = -1000;
                                const bool have_idx = ReadRoomIndicesOrLua(
                                    api, reinterpret_cast<void*>(game), player, current, previous, false);
                                before_count = current;
                                if (!have_idx) {
                                    status = ERROR_INVALID_DATA;
                                    after_count = current;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    after_count = current;
                                    status = ERROR_CANCELLED;
                                } else {
                                    if (!InvokeInvisibleConsoleChangeRoom(
                                            api, reinterpret_cast<void*>(game), player, current)) {
                                        after_count = current;
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    } else {
                                        after_count = -1;
                                        status = ERROR_SUCCESS;
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_teleport) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (!HasLuaConsole(api)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->value < 0 || task->value > 3) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                int current = -1000, previous = -1000;
                                const bool have_idx = ReadRoomIndicesOrLua(
                                    api, reinterpret_cast<void*>(game), player, current, previous, false);
                                before_count = current;
                                if (!have_idx) {
                                    status = ERROR_INVALID_DATA;
                                    after_count = current;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    after_count = current;
                                    status = ERROR_CANCELLED;
                                } else {
                                    status = InvokeTeleport(api, reinterpret_cast<void*>(game),
                                        player, task->item_id, task->value, task->slot, task->aux);
                                    after_count = status == ERROR_SUCCESS ? -1000 : current;
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_reroll) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (!HasLuaConsole(api)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != 0 || task->slot != 0 || task->aux != 0 ||
                                       task->value < 0 || task->value > 2) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                if (!InvokeInvisibleConsoleReroll(
                                        api, reinterpret_cast<void*>(game), player, task->value)) {
                                    status = ERROR_EXCEPTION_IN_SERVICE;
                                } else {
                                    before_count = task->value;
                                    after_count = task->value;
                                    before_aux = 1;
                                    after_aux = 1;
                                    status = ERROR_SUCCESS;
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_clear) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (HasLuaConsole(api)) {
                                if (task->flags != isaac_lens::command_flag_none ||
                                    task->item_id != 0 || task->value != 0 ||
                                    task->slot != 0 || task->aux != 0) {
                                    status = ERROR_INVALID_PARAMETER;
                                } else {
                                    int before = -1;
                                    const bool have_room = HasActiveRoomOrLua(
                                        api, reinterpret_cast<void*>(game), player, before);
                                    before_count = before;
                                    if (!have_room) {
                                        status = ERROR_INVALID_DATA;
                                    } else if (InterlockedCompareExchange(
                                                   &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                        after_count = before;
                                        status = ERROR_CANCELLED;
                                    } else if (InvokeInvisibleConsoleCommandNoOutput(
                                                   api, reinterpret_cast<void*>(game), player,
                                                   "l for pass=1,3 do local any=false; "
                                                   "for _,e in pairs(Isaac.GetRoomEntities()) do "
                                                   "if e:IsActiveEnemy(false) then e:Kill(); any=true end end; "
                                                   "if not any then break end end; Game():GetRoom():SetClear(true)")) {
                                        before_aux = before;
                                        int after = -1;
                                        HasActiveRoomOrLua(api, reinterpret_cast<void*>(game), player, after);
                                        after_count = after;
                                        status = after_count < 0 || after_count == 0
                                            ? ERROR_SUCCESS : ERROR_PARTIAL_COPY;
                                    } else {
                                        status = ERROR_PARTIAL_COPY;
                                    }
                                }
                            } else if (api.get_room == nullptr || api.get_room_entities == nullptr ||
                                api.get_alive_enemies_count == nullptr || api.is_active_enemy == nullptr ||
                                api.kill_entity == nullptr || api.set_room_clear == nullptr) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id != 0 || task->value != 0 ||
                                       task->slot != 0 || task->aux != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                void* room = api.get_room(reinterpret_cast<void*>(game));
                                const int before = room != nullptr ? api.get_alive_enemies_count(room) : -1;
                                if (room == nullptr || before < 0 || before > 2048) {
                                    status = ERROR_INVALID_DATA;
                                } else if (InterlockedCompareExchange(
                                               &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                    before_count = before;
                                    after_count = before;
                                    status = ERROR_CANCELLED;
                                } else if (before == 0) {
                                    before_count = 0;
                                    after_count = 0;
                                    before_aux = 0;
                                    after_aux = 0;
                                    status = ERROR_SUCCESS;
                                } else {
                                    void* entities[2048]{};
                                    std::size_t entity_count = 0;
                                    if (!ReadRoomEntityPointers(room, api, entities,
                                                                 std::size(entities), entity_count)) {
                                        status = ERROR_INVALID_DATA;
                                    } else {
                                        before_count = before;
                                        int killed = 0;
                                        for (std::size_t entity_index = 0;
                                             entity_index < entity_count; ++entity_index) {
                                            void* entity = entities[entity_index];
                                            if (entity == nullptr ||
                                                !api.is_active_enemy(entity, false)) {
                                                continue;
                                            }
                                            if (InterlockedCompareExchange(
                                                    &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                                status = ERROR_CANCELLED;
                                                break;
                                            }
                                            api.kill_entity(entity);
                                            ++killed;
                                        }
                                        before_aux = killed;
                                        after_count = api.get_alive_enemies_count(room);
                                        after_aux = static_cast<int>(entity_count);
                                        if (status == ERROR_CANCELLED) {
                                            // Keep the observed readback for a cancelled operation.
                                        } else if (after_count == 0) {
                                            api.set_room_clear(room, true);
                                            status = ERROR_SUCCESS;
                                        } else if (after_count > 0 && after_count <= 2048) {
                                            status = ERROR_PARTIAL_COPY;
                                        } else {
                                            status = ERROR_INVALID_DATA;
                                        }
                                    }
                                }
                            }
                        } else if (task->command == isaac_lens::CommandType::room_spawn_pickup) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool can_lua = api.console_run_command != nullptr && api.console_offset >= 0;
                            const int max_item_id = api.max_collectible_id > 0
                                ? (std::min)(api.max_collectible_id, isaac_lens::kMaxSupportedCollectibleId)
                                : isaac_lens::kMaxSupportedCollectibleId;
                            if (!can_lua && (api.spawn == nullptr || api.position_offset < 0)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (task->flags != isaac_lens::command_flag_none ||
                                       task->item_id <= 0 ||
                                       task->item_id > max_item_id ||
                                       task->value != 0 || task->slot != 0 ||
                                       task->aux < 0 || task->aux > 16) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(
                                           &task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                const int requested = task->aux == 0 ? 1 : task->aux;
                                int spawned_count = -1;
                                if (can_lua) {
                                    spawned_count = InvokeInvisibleConsoleSpawnFreePickup(
                                        api, reinterpret_cast<void*>(game), player,
                                        task->player_index, 100 /*PICKUP_COLLECTIBLE*/,
                                        task->item_id, requested);
                                }
                                if (spawned_count < 0 && api.spawn != nullptr && api.position_offset >= 0) {
                                    const auto position_address = reinterpret_cast<std::uintptr_t>(player) +
                                        static_cast<std::uintptr_t>(api.position_offset);
                                    if (!IsReadableRange(reinterpret_cast<void*>(position_address),
                                                         sizeof(VectorNative))) {
                                        status = ERROR_INVALID_DATA;
                                    } else {
                                        const VectorNative position = *reinterpret_cast<const VectorNative*>(
                                            position_address);
                                        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
                                            position.x < -10000.0f || position.x > 10000.0f ||
                                            position.y < -10000.0f || position.y > 10000.0f) {
                                            status = ERROR_INVALID_DATA;
                                        } else {
                                            const VectorNative velocity{0.0f, 0.0f};
                                            spawned_count = 0;
                                            for (int index = 0; index < requested; ++index) {
                                                const VectorNative offset = CompactSpiralOffset(index, 48.0f);
                                                VectorNative spawn_position{position.x + offset.x, position.y + offset.y};
                                                void* spawned = api.spawn(
                                                    reinterpret_cast<void*>(game),
                                                    5,       // ENTITY_PICKUP
                                                    100,     // PICKUP_COLLECTIBLE
                                                    &spawn_position,
                                                    &velocity,
                                                    nullptr,
                                                    task->item_id,
                                                    NextUniqueSpawnSeed(index));
                                                if (spawned != nullptr) ++spawned_count;
                                            }
                                        }
                                    }
                                }
                                if (status != ERROR_INVALID_DATA) {
                                    before_count = requested;
                                    after_count = spawned_count > 0 ? spawned_count : 0;
                                    if (spawned_count == requested) {
                                        status = ERROR_SUCCESS;
                                    } else if (spawned_count > 0) {
                                        status = ERROR_PARTIAL_COPY;
                                    } else {
                                        status = ERROR_NOT_FOUND;
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_use_active_item ||
                                   command == isaac_lens::CommandType::run_full_charge_active) {
                            const auto& api = *g_game_api_for_dispatch;
                            const int expected_slot = task->item_id - isaac_lens::mutation_active_item_one;
                            if (api.console_run_command == nullptr || api.console_offset < 0 ||
                                api.get_active_item == nullptr || api.get_active_charge == nullptr ||
                                api.get_battery_charge == nullptr || expected_slot < 0 ||
                                expected_slot >= static_cast<int>(isaac_lens::kActiveSlotCount)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (isaac_lens::equipment_commands::Validate(
                                    command, task->item_id, task->value, task->slot, task->aux, task->flags) !=
                                    isaac_lens::equipment_commands::Error::none) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(&task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                const int before_item = api.get_active_item(player, expected_slot);
                                const int before_charge = api.get_active_charge(player, expected_slot);
                                const int before_battery = api.get_battery_charge(player, expected_slot);
                                before_count = before_item;
                                before_aux = before_charge;
                                before_aux2 = before_battery;
                                if (before_item != task->value || before_charge != task->aux) {
                                    status = ERROR_INVALID_DATA;
                                } else {
                                    const bool invoked = command == isaac_lens::CommandType::run_use_active_item
                                        ? InvokeInvisibleConsoleUseActive(api, reinterpret_cast<void*>(game), player,
                                            task->player_index, before_item, expected_slot)
                                        : InvokeInvisibleConsoleFullCharge(api, reinterpret_cast<void*>(game), player,
                                            task->player_index, expected_slot);
                                    if (!invoked) {
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    } else {
                                        after_count = api.get_active_item(player, expected_slot);
                                        after_aux = api.get_active_charge(player, expected_slot);
                                        after_aux2 = api.get_battery_charge(player, expected_slot);
                                        if (command == isaac_lens::CommandType::run_full_charge_active) {
                                            status = after_count == before_count &&
                                                after_aux >= before_aux && after_aux2 >= 0
                                                ? ERROR_SUCCESS : ERROR_NOT_READY;
                                        } else {
                                            const int before_total_charge = before_aux + before_aux2;
                                            const int after_total_charge = after_aux + after_aux2;
                                            const bool one_use_item_changed = after_count != before_count;
                                            const bool no_charge_item = before_total_charge == 0;
                                            const bool charge_consumed = after_total_charge < before_total_charge;
                                            status = after_count >= 0 && after_aux >= 0 && after_aux2 >= 0 &&
                                                (one_use_item_changed || no_charge_item || charge_consumed)
                                                ? ERROR_SUCCESS : ERROR_NOT_READY;
                                        }
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_use_card ||
                                   command == isaac_lens::CommandType::run_use_pill) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (api.console_run_command == nullptr || api.console_offset < 0 ||
                                api.get_card == nullptr || api.get_pill == nullptr ||
                                api.get_max_pocket_items == nullptr) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (isaac_lens::equipment_commands::Validate(
                                    command, task->item_id, task->value, task->slot, task->aux, task->flags) !=
                                    isaac_lens::equipment_commands::Error::none) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(&task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                int before_cards[isaac_lens::kPocketSlotCount]{};
                                int before_pills[isaac_lens::kPocketSlotCount]{};
                                int capacity = -1;
                                const bool before_valid = ReadPocketLayout(
                                    player, api, before_cards, before_pills, capacity);
                                const int current = !before_valid ? -1
                                    : command == isaac_lens::CommandType::run_use_card
                                        ? before_cards[task->slot] : before_pills[task->slot];
                                before_count = current;
                                before_aux = task->slot;
                                before_aux2 = capacity;
                                if (!before_valid || capacity != task->aux ||
                                    current != task->item_id) {
                                    status = ERROR_INVALID_DATA;
                                } else {
                                    const bool invoked = command == isaac_lens::CommandType::run_use_card
                                        ? InvokeInvisibleConsoleUseCard(api, reinterpret_cast<void*>(game), player,
                                            task->player_index, current, task->slot)
                                        : InvokeInvisibleConsoleUsePill(api, reinterpret_cast<void*>(game), player,
                                            task->player_index, current, task->slot);
                                    if (!invoked) {
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    } else {
                                        int after_cards[isaac_lens::kPocketSlotCount]{};
                                        int after_pills[isaac_lens::kPocketSlotCount]{};
                                        int after_capacity = -1;
                                        const bool after_valid = ReadPocketLayout(
                                            player, api, after_cards, after_pills,
                                            after_capacity);
                                        after_count = !after_valid ? -1
                                            : command == isaac_lens::CommandType::run_use_card
                                                ? after_cards[task->slot]
                                                : after_pills[task->slot];
                                        after_aux = task->slot;
                                        after_aux2 = after_capacity;
                                        bool layout_changed = false;
                                        for (std::size_t pocket_slot = 0;
                                             after_valid && pocket_slot <
                                                 isaac_lens::kPocketSlotCount;
                                             ++pocket_slot) {
                                            if (before_cards[pocket_slot] != after_cards[pocket_slot] ||
                                                before_pills[pocket_slot] != after_pills[pocket_slot]) {
                                                layout_changed = true;
                                                break;
                                            }
                                        }
                                        status = after_valid && after_capacity == task->aux &&
                                            layout_changed ? ERROR_SUCCESS : ERROR_NOT_READY;
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_drop_pocket_item) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool has_native_drop = api.drop_pocket_item != nullptr && api.position_offset >= 0;
                            const bool has_lua = HasLuaConsole(api);
                            if (api.get_card == nullptr || api.get_pill == nullptr ||
                                api.get_max_pocket_items == nullptr || (!has_native_drop && !has_lua)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (isaac_lens::equipment_commands::Validate(
                                    command, task->item_id, task->value, task->slot, task->aux, task->flags) !=
                                    isaac_lens::equipment_commands::Error::none) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(&task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                const int capacity = api.get_max_pocket_items(player);
                                const int current = task->value == 0 ? api.get_card(player, task->slot) : api.get_pill(player, task->slot);
                                before_count = current;
                                before_aux = task->value;
                                before_aux2 = capacity;
                                VectorNative position{};
                                const bool pos_ok = has_native_drop && ReadPlayerPosition(api, player, position);
                                if (capacity != task->aux || current != task->item_id || (!pos_ok && !has_lua)) {
                                    status = ERROR_INVALID_DATA;
                                } else {
                                    bool invoked = false;
                                    if (pos_ok) {
                                        position.y += 32.0f;
                                        api.drop_pocket_item(player, task->slot, &position);
                                        invoked = true;
                                    } else if (has_lua) {
                                        char cmd[128]{};
                                        std::snprintf(cmd, sizeof(cmd),
                                            "l local p=Isaac.GetPlayer(%ld); if p then p:DropPocketItem(%ld, p.Position+Vector(0,32)) end",
                                            task->player_index, task->slot);
                                        invoked = InvokeInvisibleConsoleCommandNoOutput(
                                            api, reinterpret_cast<void*>(game), player, cmd);
                                    }
                                    after_count = task->value == 0 ? api.get_card(player, task->slot) : api.get_pill(player, task->slot);
                                    after_aux = task->value;
                                    after_aux2 = api.get_max_pocket_items(player);
                                    status = invoked && after_aux2 == task->aux && after_count != task->item_id
                                        ? ERROR_SUCCESS : ERROR_NOT_READY;
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_drop_trinket) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool has_lua = HasLuaConsole(api);
                            const bool has_native_trinket = api.add_trinket != nullptr && api.try_remove_trinket != nullptr;
                            const bool has_native_spawn = api.spawn != nullptr && api.position_offset >= 0;
                            if (api.get_trinket == nullptr || api.get_max_trinkets == nullptr ||
                                (!has_native_trinket && !has_lua) || (!has_native_spawn && !has_lua)) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (isaac_lens::equipment_commands::Validate(
                                    command, task->item_id, task->value, task->slot, task->aux, task->flags) !=
                                    isaac_lens::equipment_commands::Error::none) {
                                status = ERROR_INVALID_PARAMETER;
                            } else if (InterlockedCompareExchange(&task->cancel_requested, FALSE, FALSE) != FALSE) {
                                status = ERROR_CANCELLED;
                            } else {
                                int current_zero = api.get_trinket(player, 0);
                                int current_one = api.get_trinket(player, 1);
                                const int capacity = api.get_max_trinkets(player);
                                before_count = task->item_id;
                                before_aux = current_zero;
                                before_aux2 = current_one;
                                VectorNative position{};
                                const bool pos_ok = has_native_spawn && ReadPlayerPosition(api, player, position);
                                if (capacity != task->aux || current_zero < 0 || current_one < 0 ||
                                    current_zero != (task->slot == 0 ? task->item_id : task->value) ||
                                    current_one != (task->slot == 1 ? task->item_id : task->value) ||
                                    (!pos_ok && !has_lua)) {
                                    status = ERROR_INVALID_DATA;
                                } else {
                                    int target_zero = current_zero;
                                    int target_one = current_one;
                                    if (task->slot == 0) { target_zero = current_one; target_one = 0; }
                                    else { target_one = 0; }
                                    if (!RebuildTrinketLayout(player, api, target_zero, target_one, capacity)) {
                                        status = ERROR_PARTIAL_COPY;
                                    } else {
                                        bool dropped = false;
                                        if (has_lua) {
                                            dropped = InvokeInvisibleConsoleSpawnFreePickup(
                                                api, reinterpret_cast<void*>(game), player,
                                                task->player_index, 350, task->item_id, 1) == 1;
                                        }
                                        if (!dropped && pos_ok) {
                                            position.y += 32.0f;
                                            const VectorNative velocity{0.0f, 0.0f};
                                            void* spawned = api.spawn(reinterpret_cast<void*>(game), 5, 350,
                                                &position, &velocity, nullptr, task->item_id,
                                                NextUniqueSpawnSeed(0));
                                            dropped = spawned != nullptr;
                                        }
                                        after_count = api.get_trinket(player, 0);
                                        after_aux = api.get_trinket(player, 1);
                                        after_aux2 = capacity;
                                        if (dropped) {
                                            status = ERROR_SUCCESS;
                                        } else {
                                            RebuildTrinketLayout(player, api, current_zero, current_one, capacity);
                                            after_count = api.get_trinket(player, 0);
                                            after_aux = api.get_trinket(player, 1);
                                            status = ERROR_NOT_FOUND;
                                        }
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::set_trinket &&
                                   item_id == isaac_lens::mutation_trinket_layout) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool can_mutate_trinket =
                                (api.add_trinket != nullptr && api.try_remove_trinket != nullptr) ||
                                HasLuaConsole(api);
                            if (isaac_lens::equipment_commands::Validate(
                                    command, item_id, value, slot, aux, flags) !=
                                    isaac_lens::equipment_commands::Error::none ||
                                api.get_trinket == nullptr || api.get_max_trinkets == nullptr ||
                                !can_mutate_trinket) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                int current_zero = -1, current_one = -1, capacity = -1;
                                if (!ReadTrinketLayout(player, api, current_zero, current_one, capacity) ||
                                    capacity != aux || (capacity < 2 && slot != 0)) {
                                    status = ERROR_INVALID_DATA;
                                } else {
                                    before_count = current_zero;
                                    before_aux = current_one;
                                    before_aux2 = capacity;
                                    if (current_zero == value && current_one == slot) {
                                        after_count = current_zero;
                                        after_aux = current_one;
                                        after_aux2 = capacity;
                                        status = ERROR_SUCCESS;
                                    } else if (RebuildTrinketLayout(player, api, value, slot, capacity)) {
                                        int after_capacity = -1;
                                        if (ReadTrinketLayout(player, api, after_count, after_aux, after_capacity) &&
                                            after_capacity == capacity && after_count == value &&
                                            after_aux == slot) {
                                            after_aux2 = after_capacity;
                                            status = ERROR_SUCCESS;
                                        } else {
                                            status = ERROR_PARTIAL_COPY;
                                        }
                                    } else {
                                        status = ERROR_PARTIAL_COPY;
                                    }
                                }
                            }
                        } else if ((command == isaac_lens::CommandType::set_card ||
                                    command == isaac_lens::CommandType::set_pill) &&
                                   (item_id == isaac_lens::mutation_card_layout ||
                                    item_id == isaac_lens::mutation_pill_layout)) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool card_command =
                                command == isaac_lens::CommandType::set_card &&
                                item_id == isaac_lens::mutation_card_layout;
                            const bool pill_command =
                                command == isaac_lens::CommandType::set_pill &&
                                item_id == isaac_lens::mutation_pill_layout;
                            const bool pill_effect_command = pill_command &&
                                (flags & isaac_lens::command_flag_pill_effect) != 0;
                            const bool can_mutate_pocket =
                                (api.add_card != nullptr && api.add_pill != nullptr &&
                                 api.drop_pocket_item != nullptr) || HasLuaConsole(api);
                            if (isaac_lens::equipment_commands::Validate(
                                    command, item_id, value, slot, aux, flags) !=
                                    isaac_lens::equipment_commands::Error::none ||
                                api.get_card == nullptr || api.get_pill == nullptr ||
                                api.get_max_pocket_items == nullptr || !can_mutate_pocket) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                int before_cards[isaac_lens::kPocketSlotCount]{};
                                int before_pills[isaac_lens::kPocketSlotCount]{};
                                int capacity = -1;
                                if (!ReadPocketLayout(player, api, before_cards, before_pills, capacity) ||
                                    capacity != aux || slot >= capacity) {
                                    status = ERROR_INVALID_DATA;
                                } else if (pill_effect_command) {
                                    before_count = before_pills[slot];
                                    before_aux = before_cards[slot];
                                    before_aux2 = capacity;
                                    if (!InvokeInvisibleConsoleSetPillEffect(
                                            api, reinterpret_cast<void*>(game), player,
                                            task->player_index, value, slot, capacity)) {
                                        status = ERROR_EXCEPTION_IN_SERVICE;
                                    } else {
                                        int after_cards[isaac_lens::kPocketSlotCount]{};
                                        int after_pills[isaac_lens::kPocketSlotCount]{};
                                        int after_capacity = -1;
                                        const bool after_valid = ReadPocketLayout(
                                            player, api, after_cards, after_pills, after_capacity);
                                        bool preserved = after_valid && after_capacity == capacity &&
                                            after_cards[slot] == 0 &&
                                            isaac_lens::IsValidPillValue(after_pills[slot]) &&
                                            after_pills[slot] != 0;
                                        for (std::size_t pocket_slot = 0;
                                             preserved && pocket_slot < isaac_lens::kPocketSlotCount;
                                             ++pocket_slot) {
                                            if (pocket_slot == static_cast<std::size_t>(slot)) continue;
                                            if (after_cards[pocket_slot] != before_cards[pocket_slot] ||
                                                after_pills[pocket_slot] != before_pills[pocket_slot]) {
                                                preserved = false;
                                            }
                                        }
                                        after_count = after_valid ? after_pills[slot] : -1;
                                        after_aux = after_valid ? after_cards[slot] : -1;
                                        after_aux2 = after_capacity;
                                        status = preserved ? ERROR_SUCCESS : ERROR_PARTIAL_COPY;
                                        if (!preserved) {
                                            RebuildPocketLayout(player, api, before_cards, before_pills, capacity);
                                        }
                                    }
                                } else {
                                    before_count = card_command ? before_cards[slot] : before_pills[slot];
                                    before_aux = card_command ? before_pills[slot] : before_cards[slot];
                                    before_aux2 = capacity;
                                    int target_cards[isaac_lens::kPocketSlotCount]{};
                                    int target_pills[isaac_lens::kPocketSlotCount]{};
                                    std::copy(std::begin(before_cards), std::end(before_cards), target_cards);
                                    std::copy(std::begin(before_pills), std::end(before_pills), target_pills);
                                    if (card_command) {
                                        target_cards[slot] = value;
                                        target_pills[slot] = 0;
                                    } else {
                                        target_pills[slot] = value;
                                        target_cards[slot] = 0;
                                    }
                                    if (before_count == value && before_aux == 0) {
                                        after_count = before_count;
                                        after_aux = before_aux;
                                        after_aux2 = capacity;
                                        status = ERROR_SUCCESS;
                                    } else {
                                        const bool rebuilt = RebuildPocketLayout(
                                            player, api, target_cards, target_pills, capacity);
                                        int after_cards[isaac_lens::kPocketSlotCount]{};
                                        int after_pills[isaac_lens::kPocketSlotCount]{};
                                        int after_capacity = -1;
                                        const bool after_valid = ReadPocketLayout(
                                            player, api, after_cards, after_pills, after_capacity);
                                        after_count = after_valid
                                            ? (card_command ? after_cards[slot] : after_pills[slot]) : -1;
                                        after_aux = after_valid
                                            ? (card_command ? after_pills[slot] : after_cards[slot]) : -1;
                                        after_aux2 = after_capacity;
                                        if (rebuilt && after_valid && after_capacity == capacity &&
                                            after_count == value && after_aux == 0) {
                                            status = ERROR_SUCCESS;
                                        } else {
                                            RebuildPocketLayout(player, api, before_cards, before_pills, capacity);
                                            status = ERROR_INVALID_DATA;
                                        }
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_set_speed ||
                                   command == isaac_lens::CommandType::run_restore_speed) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool pinned = (flags & isaac_lens::command_flag_pin_property) != 0;
                            const bool restore = command == isaac_lens::CommandType::run_restore_speed;
                            if ((flags & ~isaac_lens::command_flag_pin_property) != 0 ||
                                (restore && (pinned || value != 0)) || item_id != 0 ||
                                slot != 0 || aux != 0 || (!restore && (value < 10 || value > 500))) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                status = EditRelatedProperties(api, player, DirectPropertyKind::move_speed,
                                    value, pinned, restore, before_count, after_count);
                            }
                        } else if (command == isaac_lens::CommandType::run_set_god_mode) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool has_native_god = api.get_game_debug_flag != nullptr &&
                                                        api.toggle_game_debug_flag != nullptr;
                            const bool has_lua_god = HasLuaConsole(api);
                            if (flags != isaac_lens::command_flag_none || item_id != 0 ||
                                slot != 0 || aux != 0 || (value != 0 && value != 1) ||
                                (!has_native_god && !has_lua_god)) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                const bool enable = value != 0;
                                before_aux = after_aux = 3;
                                if (has_native_god) {
                                    bool current = false;
                                    if (!ReadNativeGodModeFlag(api,
                                            reinterpret_cast<void*>(game), current)) {
                                        status = ERROR_INVALID_DATA;
                                    } else {
                                        before_count = current ? 1 : 0;
                                        status = ERROR_SUCCESS;
                                        if (enable) {
                                            if (g_god_mode_override.active &&
                                                g_god_mode_override.game != game) {
                                                ClearGodModeOverrideRecords();
                                            }
                                            const bool original = g_god_mode_override.active
                                                ? g_god_mode_override.original_enabled : current;
                                            bool observed = false;
                                            status = SetNativeGodModeFlag(api,
                                                reinterpret_cast<void*>(game), true, observed)
                                                ? ERROR_SUCCESS : ERROR_NOT_READY;
                                            after_count = observed ? 1 : 0;
                                            if (status == ERROR_SUCCESS) {
                                                g_god_mode_override = {game, original, true};
                                            }
                                        } else {
                                            bool observed = current;
                                            if (current) {
                                                status = SetNativeGodModeFlag(api,
                                                    reinterpret_cast<void*>(game), false, observed)
                                                    ? ERROR_SUCCESS : ERROR_NOT_READY;
                                            }
                                            after_count = observed ? 1 : 0;
                                            if (status == ERROR_SUCCESS) ClearGodModeOverrideRecords();
                                        }
                                    }
                                } else {
                                    const bool current = g_god_mode_override.active &&
                                                         g_god_mode_override.game == game;
                                    before_count = current ? 1 : 0;
                                    bool observed = false;
                                    if (SetConsoleGodModeFlag(api, reinterpret_cast<void*>(game),
                                                              player, enable, observed)) {
                                        after_count = observed ? 1 : 0;
                                        status = ERROR_SUCCESS;
                                        if (enable) {
                                            g_god_mode_override = {game, false, true};
                                        } else {
                                            ClearGodModeOverrideRecords();
                                        }
                                    } else {
                                        status = ERROR_NOT_READY;
                                    }
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_set_property ||
                                   command == isaac_lens::CommandType::run_restore_property) {
                            const auto& api = *g_game_api_for_dispatch;
                            DirectPropertyKind kind{};
                            const bool pinned = (flags & isaac_lens::command_flag_pin_property) != 0;
                            const bool restore = command == isaac_lens::CommandType::run_restore_property;
                            if ((flags & ~isaac_lens::command_flag_pin_property) != 0 ||
                                (restore && (pinned || value != 0)) || slot != 0 || aux != 0 ||
                                !PropertyKindForMutation(item_id, kind)) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                status = EditRelatedProperties(api, player, kind, value,
                                    pinned, restore, before_count, after_count);
                                if (HasActivePropertyOverrides()) {
                                    SetTimer(window, kAgentPinSyncTimerId, 32, nullptr);
                                } else {
                                    KillTimer(window, kAgentPinSyncTimerId);
                                }
                            }
                        } else if (command == isaac_lens::CommandType::run_set_max_hearts) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (flags != isaac_lens::command_flag_none ||
                                item_id != isaac_lens::mutation_red_max || slot != 0 || aux != 0 ||
                                value < 0 || value > 4096 || !HasLuaConsole(api)) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                const int before = ReadPlayerIntOrLua(
                                    api, reinterpret_cast<void*>(game), player, player_index,
                                    api.get_max_hearts, "GetMaxHearts");
                                before_count = before;
                                if (before < 0 || before > 4096) {
                                    status = ERROR_INVALID_DATA;
                                } else if (InvokeInvisibleConsoleSetMaxHearts(
                                               api, reinterpret_cast<void*>(game), player,
                                               player_index, value - before)) {
                                    after_count = ReadPlayerIntOrLua(
                                        api, reinterpret_cast<void*>(game), player, player_index,
                                        api.get_max_hearts, "GetMaxHearts");
                                    status = after_count == value ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                                } else {
                                    status = ERROR_EXCEPTION_IN_SERVICE;
                                }
                            }
                        } else if (command == isaac_lens::CommandType::add_collectible ||
                                   command == isaac_lens::CommandType::remove_collectible) {
                            const auto& api = *g_game_api_for_dispatch;
                            if (item_id <= 0 ||
                                item_id > api.max_collectible_id ||
                                (flags & ~isaac_lens::command_flag_allow_protected_collectible) != 0) {
                                status = ERROR_INVALID_PARAMETER;
                            } else {
                                const bool removing =
                                    command == isaac_lens::CommandType::remove_collectible;
                                if (removing &&
                                           (api.remove_collectible != nullptr || HasLuaConsole(api))) {
                                    const int before = ReadPlayerCollectibleCount(
                                        api, reinterpret_cast<void*>(game), player, player_index, item_id);
                                    before_count = before;
                                    if (before <= 0) {
                                        after_count = before;
                                        status = before == 0 ? ERROR_NOT_FOUND : ERROR_INVALID_DATA;
                                    } else {
                                        bool ok = false;
                                        if (api.remove_collectible != nullptr) {
                                            api.remove_collectible(
                                                player, static_cast<unsigned int>(item_id), false, 0, true);
                                            ++g_collectible_inventory_revision;
                                            ok = true;
                                        } else {
                                            ok = InvokeLuaMutateCollectible(
                                                api, reinterpret_cast<void*>(game), player,
                                                player_index, item_id, true);
                                        }
                                        const int after = ok ? ReadPlayerCollectibleCount(
                                            api, reinterpret_cast<void*>(game), player, player_index, item_id) : -1;
                                        after_count = after;
                                        status = ok && after == before - 1
                                            ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                                    }
                                } else if (!removing &&
                                           (api.add_collectible.Available() || HasLuaConsole(api))) {
                                    const int before = ReadPlayerCollectibleCount(
                                        api, reinterpret_cast<void*>(game), player, player_index, item_id);
                                    before_count = before;
                                    bool ok = false;
                                    if (api.add_collectible.Available()) {
                                        api.add_collectible.Add(player, item_id, 0, true, 0, 0);
                                        ++g_collectible_inventory_revision;
                                        ok = true;
                                    } else {
                                        ok = InvokeLuaMutateCollectible(
                                            api, reinterpret_cast<void*>(game), player,
                                            player_index, item_id, false);
                                    }
                                    const int after = ok && before >= 0 ? ReadPlayerCollectibleCount(
                                        api, reinterpret_cast<void*>(game), player, player_index, item_id) : -1;
                                    after_count = after;
                                    status = ok && before >= 0 && after == before + 1
                                        ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                                } else {
                                    status = ERROR_NOT_SUPPORTED;
                                }
                            }
                        } else if (command == isaac_lens::CommandType::set_resource && value >= 0 && value <= 9999) {
                            const auto& api = *g_game_api_for_dispatch;
                            GetPlayerValueFunction getter = nullptr;
                            AddPlayerValueFunction adder = nullptr;
                            const char* lua_getter = nullptr;
                            const char* lua_adder = nullptr;
                            switch (item_id) {
                            case isaac_lens::mutation_coins: getter = api.get_num_coins; adder = api.add_coins; lua_getter = "GetNumCoins"; lua_adder = "AddCoins"; break;
                            case isaac_lens::mutation_bombs: getter = api.get_num_bombs; adder = api.add_bombs; lua_getter = "GetNumBombs"; lua_adder = "AddBombs"; break;
                            case isaac_lens::mutation_keys: getter = api.get_num_keys; adder = api.add_keys; lua_getter = "GetNumKeys"; lua_adder = "AddKeys"; break;
                            default: break;
                            }
                            const int before = ReadPlayerIntOrLua(
                                api, reinterpret_cast<void*>(game), player, player_index, getter, lua_getter);
                            if ((getter == nullptr && (!HasLuaConsole(api) || lua_getter == nullptr)) ||
                                (adder == nullptr && (!HasLuaConsole(api) || lua_adder == nullptr))) {
                                status = ERROR_NOT_SUPPORTED;
                            } else if (before < 0 || before > 9999) {
                                status = ERROR_INVALID_DATA;
                            } else {
                                before_count = before;
                                before_aux = after_aux = 0;
                                before_aux2 = after_aux2 = 0;
                                int target = before;
                                if (!isaac_lens::resource_commands::ResolveResourceTarget(
                                        before, value, flags, target)) {
                                    after_count = before;
                                    status = ERROR_ARITHMETIC_OVERFLOW;
                                } else {
                                    const int delta = static_cast<int>(target) - before;
                                    if (adder != nullptr) {
                                        adder(player, delta);
                                    } else {
                                        InvokePlayerLuaMethodDelta(api, player, lua_adder, delta);
                                    }
                                    const int after = ReadPlayerIntOrLua(
                                        api, reinterpret_cast<void*>(game), player, player_index, getter, lua_getter);
                                    after_count = after;
                                    status = after == target ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                                }
                            }
                        } else if (command == isaac_lens::CommandType::set_health && value >= 0 && value <= 4096) {
                            const auto& api = *g_game_api_for_dispatch;
                            const bool has_lua = HasLuaConsole(api);
                            int before = -1;
                            int after = -1;
                            bool supported = false;
                            before_aux = after_aux = 0;
                            before_aux2 = after_aux2 = 0;
                            if (item_id == isaac_lens::mutation_red_hearts &&
                                api.get_hearts != nullptr && (api.add_hearts != nullptr || has_lua)) {
                                before = api.get_hearts(player);
                                if (before >= 0 && before <= 4096) {
                                    before_count = before;
                                    supported = InvokePlayerAddHearts(api, player, value - before);
                                    after = api.get_hearts(player);
                                }
                            } else if (item_id == isaac_lens::mutation_soul_hearts &&
                                       api.get_soul_hearts != nullptr && (api.add_soul_hearts != nullptr || has_lua)) {
                                before = api.get_soul_hearts(player);
                                if (before >= 0 && before <= 4096) {
                                    before_count = before;
                                    supported = InvokePlayerAddSoulHearts(api, player, value - before);
                                    after = api.get_soul_hearts(player);
                                }
                            } else if (item_id == isaac_lens::mutation_bone_hearts &&
                                       api.get_bone_hearts != nullptr && (api.add_bone_hearts != nullptr || has_lua)) {
                                before = api.get_bone_hearts(player);
                                if (before >= 0 && before <= 4096) {
                                    before_count = before;
                                    supported = InvokePlayerAddBoneHearts(api, player, value - before);
                                    after = api.get_bone_hearts(player);
                                }
                            } else if (item_id == isaac_lens::mutation_rotten_hearts &&
                                       api.get_rotten_hearts != nullptr && (api.add_rotten_hearts != nullptr || has_lua)) {
                                before = api.get_rotten_hearts(player);
                                if (before >= 0 && before <= 4096) {
                                    before_count = before;
                                    supported = InvokePlayerAddRottenHearts(api, player, value - before);
                                    after = api.get_rotten_hearts(player);
                                }
                            }
                            if (!supported) status = ERROR_NOT_SUPPORTED;
                            else {
                                after_count = after;
                                status = after == value ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                            }
                        } else if (command == isaac_lens::CommandType::run_add_life &&
                                   (g_game_api_for_dispatch->add_extra_lives != nullptr ||
                                    HasLuaConsole(*g_game_api_for_dispatch)) &&
                                   value >= 0 && value <= 1000) {
                            before_aux = after_aux = 0;
                            before_aux2 = after_aux2 = 0;
                            status = ExecuteLifeTarget(player, *g_game_api_for_dispatch,
                                value, before_count, after_count);
                        } else if (command == isaac_lens::CommandType::set_active_charge &&
                                   (g_game_api_for_dispatch->set_active_charge != nullptr ||
                                    HasLuaConsole(*g_game_api_for_dispatch)) &&
                                   g_game_api_for_dispatch->get_active_charge != nullptr &&
                                   slot >= 0 && slot < static_cast<LONG>(isaac_lens::kActiveSlotCount) &&
                                   value >= 0 && value <= 9999) {
                            const auto& api = *g_game_api_for_dispatch;
                            const int before = api.get_active_charge(player, slot);
                            if (before < 0 || before > 9999) {
                                status = ERROR_NOT_SUPPORTED;
                            } else {
                                before_count = before;
                                before_aux = slot;
                                before_aux2 = after_aux2 = 0;
                                if (api.set_active_charge != nullptr) {
                                    api.set_active_charge(player, value, slot);
                                } else {
                                    char cmd[128]{};
                                    std::snprintf(cmd, sizeof(cmd),
                                        "l local p=Isaac.GetPlayer(%ld); if p then p:SetActiveCharge(%ld,%ld) end",
                                        player_index, value, slot);
                                    InvokeInvisibleConsoleCommandNoOutput(
                                        api, reinterpret_cast<void*>(game), player, cmd);
                                }
                                const int after = api.get_active_charge(player, slot);
                                after_count = after;
                                after_aux = slot;
                                status = after == value ? ERROR_SUCCESS : ERROR_INVALID_DATA;
                            }
                        }
                    }
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                status = ERROR_EXCEPTION_IN_SERVICE;
            }
            task->before_count = before_count;
            task->after_count = after_count;
            task->before_aux = before_aux;
            task->after_aux = after_aux;
            task->before_aux2 = before_aux2;
            task->after_aux2 = after_aux2;
            task->status = status;
            InterlockedExchange(&task->state, static_cast<LONG>(CommandDispatchState::completed));
            SetEvent(task->completed_event);
            ReleaseCommandTask(task);
            return 0;
        }
        if (operation == WindowDispatchOperation::snapshot ||
            operation == WindowDispatchOperation::snapshot_fast) {
            g_runtime_read_report = {};
            g_runtime_read_report.header = isaac_lens::MakeHeader<isaac_lens::RuntimeReadReportPacket>(
                isaac_lens::PacketType::runtime_read_report);
            if (g_game_api_for_dispatch == nullptr) {
                g_runtime_read_report.status = ERROR_NOT_READY;
                g_main_thread_state = {};
                g_main_thread_state.header = isaac_lens::MakeHeader<isaac_lens::GameStatePacket>(
                    isaac_lens::PacketType::game_state);
            } else {
                g_main_thread_state = CaptureGameState(*g_game_api_for_dispatch,
                    operation != WindowDispatchOperation::snapshot_fast);
            }
            return 0;
        }
    }
    return CallWindowProcW(g_original_window_proc, window, message, w_param, l_param);
}

BOOL CALLBACK FindGameWindowCallback(HWND window, LPARAM parameter) {
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    if (process_id == GetCurrentProcessId() && GetWindow(window, GW_OWNER) == nullptr && IsWindowVisible(window)) {
        RECT client{}, previous{};
        GetClientRect(window, &client);
        auto& selected = *reinterpret_cast<HWND*>(parameter);
        if (selected != nullptr) GetClientRect(selected, &previous);
        const auto area = static_cast<std::int64_t>(client.right) * client.bottom;
        const auto previous_area = static_cast<std::int64_t>(previous.right) * previous.bottom;
        if (client.right >= 120 && client.bottom >= 90 && area > previous_area)
            selected = window;
    }
    return TRUE;
}

isaac_lens::DispatcherReportPacket InstallMainThreadDispatcher() {
    isaac_lens::DispatcherReportPacket report{};
    report.header = isaac_lens::MakeHeader<isaac_lens::DispatcherReportPacket>(isaac_lens::PacketType::dispatcher_report);
    if (g_dispatch_message == 0) {
        // A fresh message identity also isolates DLL reloads. Old cancelled
        // posted messages must never claim a new session's generation 1.
        LARGE_INTEGER epoch{};
        QueryPerformanceCounter(&epoch);
        wchar_t message_name[160]{};
        swprintf_s(message_name, L"IsaacLens.Agent.Dispatch.%lu.%llu.%llu",
            GetCurrentProcessId(), static_cast<unsigned long long>(GetTickCount64()),
            static_cast<unsigned long long>(epoch.QuadPart));
        g_dispatch_message = RegisterWindowMessageW(message_name);
    }
    g_game_window = nullptr;
    EnumWindows(FindGameWindowCallback, reinterpret_cast<LPARAM>(&g_game_window));
    if (g_dispatch_message == 0 || g_game_window == nullptr) {
        report.status = GetLastError() != ERROR_SUCCESS ? GetLastError() : ERROR_NOT_FOUND;
        return report;
    }

    report.window_thread_id = GetWindowThreadProcessId(g_game_window, nullptr);
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR original = SetWindowLongPtrW(
        g_game_window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(AgentWindowProc));
    if (original == 0 && GetLastError() != ERROR_SUCCESS) {
        report.status = GetLastError();
        return report;
    }
    g_original_window_proc = reinterpret_cast<WNDPROC>(original);

    InterlockedExchange(&g_dispatch_thread_id, 0);
    DWORD_PTR probe_result = 0;
    if (!SendMessageTimeoutW(g_game_window, g_dispatch_message,
            static_cast<WPARAM>(WindowDispatchOperation::probe), 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &probe_result)) {
        report.status = ERROR_TIMEOUT;
        // A timeout is not proof that the callback stopped. Keep its DLL and
        // original procedure alive until the synchronous restore succeeds.
        return report;
    }
    report.dispatch_thread_id = static_cast<std::uint32_t>(InterlockedCompareExchange(&g_dispatch_thread_id, 0, 0));
    report.installed = report.dispatch_thread_id == report.window_thread_id ? 1u : 0u;
    report.status = report.installed != 0 ? ERROR_SUCCESS : ERROR_INVALID_THREAD_ID;
    return report;
}

void RestoreMainThreadDispatcher() {
    if (g_original_window_proc != nullptr && g_game_window != nullptr && g_dispatch_message != 0) {
        // A posted event can wake the worker before the callback has returned
        // into the game. Synchronous completion is required before DLL unload.
        while (g_original_window_proc != nullptr) {
            DWORD_PTR result = ERROR_BUSY;
            if (SendMessageTimeoutW(g_game_window, g_dispatch_message,
                    static_cast<WPARAM>(WindowDispatchOperation::restore), 0,
                    SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result) && result == 0) break;
            // Keep this worker's API context and the DLL alive on timeout.
            // Never replace the WNDPROC from here or free a live trampoline.
            Sleep(1000);
        }
    }
}

DWORD ExecuteCommandOnGameThread(HANDLE pipe,
    const isaac_lens::CommandPacket& command,
    isaac_lens::CommandResultPacket& result, bool& pipe_alive) noexcept {
    auto* task = new (std::nothrow) CommandDispatchTask{};
    if (task == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    task->completed_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (task->completed_event == nullptr) {
        const DWORD error = GetLastError();
        ReleaseCommandTask(task);
        return error != ERROR_SUCCESS ? error : ERROR_NOT_ENOUGH_MEMORY;
    }
    task->command = command.command;
    task->player_index = static_cast<LONG>(command.player_index);
    task->item_id = command.item_id;
    task->value = command.value;
    task->slot = command.slot;
    task->aux = command.aux;
    task->flags = command.flags;
    task->request_id = command.request_id;
    do {
        task->generation = static_cast<ULONG>(InterlockedIncrement(&g_command_dispatch_generation));
    } while (task->generation == 0);

    AcquireSRWLockExclusive(&g_command_dispatch_lock);
    const bool available = g_active_command_task == nullptr;
    if (available) g_active_command_task = task;
    ReleaseSRWLockExclusive(&g_command_dispatch_lock);
    if (!available) {
        ReleaseCommandTask(task);
        return ERROR_BUSY;
    }

    if (!PostMessageW(g_game_window, g_dispatch_message,
            static_cast<WPARAM>(WindowDispatchOperation::execute),
            static_cast<LPARAM>(task->generation))) {
        const DWORD error = GetLastError();
        if (CancelQueuedCommandTask(task)) {
            RetireCommandTask(task);
            return error != ERROR_SUCCESS ? error : ERROR_NOT_READY;
        }
        // A task already claimed by the game thread must still be retained.
    }

    DWORD wait_result = WaitForSingleObject(task->completed_event, 3000);
    if (wait_result != WAIT_OBJECT_0 && CancelQueuedCommandTask(task)) {
        // The queued message is now harmless: its generation no longer names
        // an active task, even if the game drains it after a newer command.
        RetireCommandTask(task);
        return ERROR_TIMEOUT;
    }

    while (wait_result != WAIT_OBJECT_0) {
        // Once native execution has started, a timeout cannot undo its effects.
        // Report progress, keep the mutation queue occupied, and never publish
        // a false failure or reuse the task before its final result is known.
        if (pipe_alive) {
            DWORD available_bytes = 0;
            pipe_alive = PeekNamedPipe(pipe, nullptr, 0, nullptr,
                                      &available_bytes, nullptr) != FALSE;
        }
        if (pipe_alive) {
            auto progress = result;
            progress.status = ERROR_IO_PENDING;
            const isaac_lens::HeartbeatPacket heartbeat{
                isaac_lens::MakeHeader<isaac_lens::HeartbeatPacket>(isaac_lens::PacketType::heartbeat),
                GetCurrentProcessId(), GetTickCount64(),
            };
            pipe_alive = WritePacket(pipe, heartbeat) && WritePacket(pipe, progress);
        }
        // A disconnected controller must not cause a live callback or native
        // trampoline to be freed. Wait for completion before restoring hooks.
        wait_result = WaitForSingleObject(task->completed_event, 1000);
        if (wait_result == WAIT_FAILED) Sleep(1000);
    }

    result.before_count = task->before_count;
    result.after_count = task->after_count;
    result.before_aux = task->before_aux;
    result.after_aux = task->after_aux;
    result.before_aux2 = task->before_aux2;
    result.after_aux2 = task->after_aux2;
    const DWORD status = task->status;
    RetireCommandTask(task);
    return status;
}

struct BytePattern {
    const std::uint8_t* bytes;
    const char* mask;
    std::size_t length;
};

std::uintptr_t FindUniquePattern(HMODULE image, const BytePattern& pattern) {
    if (pattern.length == 0) return 0;
    const auto base = reinterpret_cast<std::uint8_t*>(image);
    const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
        return 0;
    }
    const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) {
        return 0;
    }

    std::uintptr_t match = 0;
    unsigned int match_count = 0;
    const bool anchor_first = (pattern.mask[0] == 'x');
    const std::uint8_t first_byte = pattern.bytes[0];
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD section_index = 0; section_index < nt->FileHeader.NumberOfSections; ++section_index, ++section) {
        if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) {
            continue;
        }
        const std::size_t size = section->Misc.VirtualSize;
        const std::uint8_t* start = base + section->VirtualAddress;
        if (size < pattern.length) {
            continue;
        }
        const std::size_t limit = size - pattern.length;
        for (std::size_t offset = 0; offset <= limit; ++offset) {
            if (anchor_first) {
                const auto* hit = static_cast<const std::uint8_t*>(
                    std::memchr(start + offset, first_byte, limit - offset + 1));
                if (hit == nullptr) break;
                offset = static_cast<std::size_t>(hit - start);
            }
            bool equal = true;
            for (std::size_t byte_index = anchor_first ? 1 : 0; byte_index < pattern.length; ++byte_index) {
                if (pattern.mask[byte_index] == 'x' && start[offset + byte_index] != pattern.bytes[byte_index]) {
                    equal = false;
                    break;
                }
            }
            if (equal) {
                match = reinterpret_cast<std::uintptr_t>(start + offset);
                if (++match_count > 1) {
                    return 0;
                }
            }
        }
    }
    return match_count == 1 ? match : 0;
}

std::vector<std::uintptr_t> FindAsciiStringAddresses(HMODULE image, const char* text) {
    std::vector<std::uintptr_t> addresses;
    if (image == nullptr || text == nullptr || *text == '\0') return addresses;
    const auto base = reinterpret_cast<std::uint8_t*>(image);
    const auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return addresses;
    const auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return addresses;
    const std::size_t length = std::strlen(text);
    const std::uint8_t first_char = static_cast<std::uint8_t>(text[0]);
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD section_index = 0; section_index < nt->FileHeader.NumberOfSections; ++section_index, ++section) {
        const std::size_t size = section->Misc.VirtualSize;
        const std::uint8_t* start = base + section->VirtualAddress;
        if (size <= length) continue;
        const std::size_t limit = size - length;
        for (std::size_t offset = 0; offset < limit; ++offset) {
            const auto* hit = static_cast<const std::uint8_t*>(
                std::memchr(start + offset, first_char, limit - offset));
            if (hit == nullptr) break;
            offset = static_cast<std::size_t>(hit - start);
            if (std::memcmp(start + offset, text, length) == 0 && start[offset + length] == 0) {
                addresses.push_back(reinterpret_cast<std::uintptr_t>(start + offset));
            }
        }
    }
    return addresses;
}

// Registration tables can contain pointers to helper data or non-callable
// thunks when a Lua method is overloaded.  Only accept candidates that land
// inside an executable PE section before exposing them as native functions.
bool IsExecutableImageAddress(HMODULE image, std::uintptr_t candidate) {
    if (image == nullptr || candidate == 0) return false;
    const auto base = reinterpret_cast<std::uint8_t*>(image);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD section_index = 0; section_index < nt->FileHeader.NumberOfSections;
         ++section_index, ++section) {
        const std::uintptr_t begin = reinterpret_cast<std::uintptr_t>(base) +
            section->VirtualAddress;
        const std::uintptr_t end = begin + section->Misc.VirtualSize;
        if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0 &&
            candidate >= begin && candidate < end) {
            return true;
        }
    }
    return false;
}

bool IsWritableImageAddress(HMODULE image, std::uintptr_t candidate, std::size_t bytes) {
    const auto base = reinterpret_cast<const std::uint8_t*>(image);
    if (!base || bytes == 0) return false;
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        const auto begin = reinterpret_cast<std::uintptr_t>(base) + section->VirtualAddress;
        const auto size = section->Misc.VirtualSize;
        if ((section->Characteristics & IMAGE_SCN_MEM_WRITE) &&
            candidate >= begin && bytes <= size && candidate - begin <= size - bytes)
            return IsReadableRange(reinterpret_cast<void*>(candidate), bytes);
    }
    return false;
}

// Repentance+ 1.9.7.17 uses x86 member functions that clean two explicit
// arguments (`ret 8`) for ChangeRoom and TryBlowOpen.  Scan far enough to
// cover the complete native prologue/body; the door implementation places its
// epilogue beyond the first 192 bytes. Keeping this independent of a hardcoded
// RVA lets an unsupported build fail closed instead of calling a Lua adapter.
std::uintptr_t FollowEntryJumpIfHooked(std::uintptr_t candidate) {
    for (int hop = 0; hop < 2 && candidate != 0; ++hop) {
        if (!IsReadableRange(reinterpret_cast<void*>(candidate), 5)) break;
        const auto* code = reinterpret_cast<const std::uint8_t*>(candidate);
        if (code[0] != 0xE9) break;
        std::int32_t rel = 0;
        std::memcpy(&rel, code + 1, 4);
        const std::uintptr_t target = static_cast<std::uintptr_t>(
            static_cast<std::intptr_t>(candidate + 5) + rel);
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(target), &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) {
            break;
        }
        candidate = target;
    }
    return candidate;
}

bool HasX86StackCleanupReturn(std::uintptr_t candidate, std::uint16_t bytes,
                              std::size_t scan_bytes) {
    if (candidate == 0 || bytes == 0 || bytes > 0x40 || scan_bytes < 3 ||
        scan_bytes > 0x10000) {
        return false;
    }
    const auto check_range = [&](std::uintptr_t start) -> bool {
        if (start == 0 || !IsReadableRange(reinterpret_cast<void*>(start), scan_bytes)) return false;
        __try {
            const auto* code = reinterpret_cast<const std::uint8_t*>(start);
            for (std::size_t offset = 0; offset + 2 < scan_bytes; ++offset) {
                if (code[offset] == 0xC2 && code[offset + 1] ==
                        static_cast<std::uint8_t>(bytes & 0xFFu) &&
                    code[offset + 2] == static_cast<std::uint8_t>(bytes >> 8)) {
                    return true;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        return false;
    };
    if (check_range(candidate)) return true;
    const std::uintptr_t unhooked = FollowEntryJumpIfHooked(candidate);
    return unhooked != candidate && check_range(unhooked);
}

std::int32_t ResolveDynamicConsoleOffset(HMODULE image, std::uintptr_t console_run_command) {
    if (image == nullptr || console_run_command == 0) return -1;
    const auto base = reinterpret_cast<const std::uint8_t*>(image);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return -1;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return -1;
    std::int32_t agreed_offset = -1;
    unsigned int matches = 0;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD idx = 0; idx < nt->FileHeader.NumberOfSections; ++idx, ++section) {
        if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        const std::size_t size = section->Misc.VirtualSize;
        const std::uint8_t* start = base + section->VirtualAddress;
        if (!IsReadableRange(start, size) || size < 32) continue;
        for (std::size_t pos = 24; pos + 5 <= size; ++pos) {
            if (start[pos] != 0xE8) continue;
            std::int32_t rel = 0;
            std::memcpy(&rel, start + pos + 1, 4);
            const auto call_site = reinterpret_cast<std::uintptr_t>(start + pos);
            const auto target = static_cast<std::uintptr_t>(
                static_cast<std::intptr_t>(call_site + 5) + rel);
            if (target != console_run_command) continue;
            // Look in the 64 bytes immediately before `call Console::RunCommand`
            // for `lea ecx, [reg + disp32]` (8D 88..8F disp32, excluding ESP 8D 8C).
            const std::size_t window_begin = pos >= 64 ? pos - 64 : 0;
            for (std::size_t scan = window_begin; scan + 6 <= pos; ++scan) {
                const std::uint8_t modrm = start[scan + 1];
                if (start[scan] == 0x8D && modrm >= 0x88 && modrm <= 0x8F && modrm != 0x8C) {
                    std::uint32_t disp = 0;
                    std::memcpy(&disp, start + scan + 2, 4);
                    if (disp >= 0x1000u && disp <= 0x200000u && (disp & 3u) == 0) {
                        const auto candidate = static_cast<std::int32_t>(disp);
                        if (agreed_offset >= 0 && agreed_offset != candidate) return -1;
                        agreed_offset = candidate;
                        ++matches;
                    }
                }
            }
        }
    }
    return matches > 0 ? agreed_offset : -1;
}

// Legacy helper retained for read-only resolver experiments.  The active
// hidden-command path no longer calls Isaac.ExecuteCommand; it resolves the
// version-pinned Console::RunCommand method below.
bool HasPlainReturn(std::uintptr_t candidate, std::size_t scan_bytes) {
    if (candidate == 0 || scan_bytes == 0 || scan_bytes > 0x400 ||
        !IsReadableRange(reinterpret_cast<void*>(candidate), scan_bytes)) {
        return false;
    }
    __try {
        const auto* code = reinterpret_cast<const std::uint8_t*>(candidate);
        for (std::size_t offset = 0; offset < scan_bytes; ++offset) {
            if (code[offset] == 0xC3) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return false;
}

struct PeSectionSpan {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    bool executable = false;
};

struct RegisteredMethodHit {
    std::uintptr_t candidate = 0;
    const std::uint8_t* sec_start = nullptr;
    std::size_t sec_size = 0;
    std::size_t offset = 0;
};

struct RegisteredPropertyHit {
    std::int32_t field_offset = -1;
    const std::uint8_t* sec_start = nullptr;
    std::size_t sec_size = 0;
    std::size_t offset = 0;
};

#include "pe_registration_index.inl"

// Registration tables may repeat the same Lua name in different class tables.
// Resolve all matching string addresses, then require one unique executable
// target; overloaded native methods still fail closed.
std::uintptr_t FindUniqueRegisteredMethod(HMODULE image, const char* method_name) {
    if (image == nullptr || method_name == nullptr || *method_name == '\0') return 0;
    const auto& index = GetPeRegistrationIndex(image);
    const auto it = index.methods.find(method_name);
    if (it == index.methods.end() || it->second.empty()) return 0;
    std::uintptr_t match = 0;
    for (const auto& hit : it->second) {
        if (match == 0) match = hit.candidate;
        else if (match != hit.candidate) return 0;
    }
    return match;
}

std::uintptr_t FindUniqueRegisteredMethodNear(HMODULE image, const char* method_name,
                                               const char* neighbor_name, std::size_t distance) {
    if (image == nullptr || method_name == nullptr || neighbor_name == nullptr) return 0;
    const auto& index = GetPeRegistrationIndex(image);
    const auto it = index.methods.find(method_name);
    if (it == index.methods.end()) return 0;
    std::uintptr_t match = 0;
    for (const auto& hit : it->second) {
        if (!HasNeighborStringNear(index, hit.sec_start, hit.sec_size, hit.offset,
                                   distance, neighbor_name)) {
            continue;
        }
        if (match == 0) match = hit.candidate;
        else if (match != hit.candidate) return 0;
    }
    return match;
}

std::uintptr_t FindUniqueAsciiString(HMODULE image, const char* text) {
    const auto addresses = FindAsciiStringAddresses(image, text);
    return addresses.size() == 1 ? addresses.front() : 0;
}

// Lua properties are registered as: push type, push field offset, push name.
// Resolve the offset from that registration sequence so a changed build fails closed.
std::int32_t FindUniqueRegisteredPropertyOffset(HMODULE image, const char* property_name) {
    if (image == nullptr || property_name == nullptr || *property_name == '\0') return -1;
    const auto& index = GetPeRegistrationIndex(image);
    const auto it = index.props.find(property_name);
    if (it == index.props.end() || it->second.empty()) return -1;
    std::int32_t field_offset = -1;
    for (const auto& hit : it->second) {
        if (field_offset >= 0 && field_offset != hit.field_offset) return -1;
        field_offset = hit.field_offset;
    }
    return field_offset;
}

std::int32_t FindUniqueRegisteredPropertyOffsetNear(HMODULE image, const char* property_name,
                                                    const char* neighbor_name, std::size_t distance) {
    if (image == nullptr || property_name == nullptr || neighbor_name == nullptr) return -1;
    const auto& index = GetPeRegistrationIndex(image);
    const auto it = index.props.find(property_name);
    if (it == index.props.end()) return -1;
    std::int32_t field_offset = -1;
    unsigned int unique_matches = 0;
    for (const auto& hit : it->second) {
        if (!HasNeighborStringNear(index, hit.sec_start, hit.sec_size, hit.offset,
                                   distance, neighbor_name)) {
            continue;
        }
        if (field_offset >= 0 && field_offset != hit.field_offset) return -1;
        field_offset = hit.field_offset;
        ++unique_matches;
    }
    return field_offset >= 0 && unique_matches != 0 ? field_offset : -1;
}

bool VerifyPinnedPlayerProperty(HMODULE image, std::uint32_t registration_rva,
                                const char* property_name, std::int32_t expected_offset) {
    if (image == nullptr || registration_rva == 0 || property_name == nullptr || expected_offset < 0) {
        return false;
    }
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
        reinterpret_cast<const std::uint8_t*>(image) +
        reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (nt->OptionalHeader.SizeOfImage < 13u ||
        registration_rva > nt->OptionalHeader.SizeOfImage - 13u) return false;
    const auto address = base + registration_rva;
    if (!IsReadableRange(reinterpret_cast<const void*>(address), 13)) return false;
    const auto* code = reinterpret_cast<const std::uint8_t*>(address);
    if (code[0] != 0x6A || code[1] != 0x01 || code[2] != 0x68 || code[7] != 0x68) {
        return false;
    }
    const auto registered_offset = *reinterpret_cast<const std::uint32_t*>(code + 3);
    if (registered_offset != static_cast<std::uint32_t>(expected_offset)) return false;
    const auto registered_name = static_cast<std::uintptr_t>(
        *reinterpret_cast<const std::uint32_t*>(code + 8));
    return GetPeRegistrationIndex(image).MatchesCStringAt(
        registered_name, property_name, std::strlen(property_name));
}

// Fixed RVAs are enabled by local layout evidence, not by distribution channel,
// version text, timestamp or a whole-file digest.  Dynamic bindings below do
// not need this proof and can work on a different compatible executable.
bool HasPlusFixedLayoutEvidence(HMODULE image) {
    if (image == nullptr) return false;
    const auto base = reinterpret_cast<const std::uint8_t*>(image);
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 0x1000) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;
    return VerifyPinnedPlayerProperty(image, 0x46A0F1u, "Damage", 0x1470) &&
        VerifyPinnedPlayerProperty(image, 0x46A150u, "MoveSpeed", 0x1568) &&
        VerifyPinnedPlayerProperty(image, 0x46A13Du, "TearRange", 0x1480) &&
        VerifyPinnedPlayerProperty(image, 0x46A104u, "TearHeight", 0x1474) &&
        VerifyPinnedPlayerProperty(image, 0x46A0DEu, "ShotSpeed", 0x1464) &&
        VerifyPinnedPlayerProperty(image, 0x46A0CBu, "MaxFireDelay", 0x1460) &&
        VerifyPinnedPlayerProperty(image, 0x46A117u, "TearFallingSpeed", 0x1478) &&
        VerifyPinnedPlayerProperty(image, 0x46A1AFu, "Luck", 0x156C);
}

bool ResolvePinnedEditablePlayerProperties(HMODULE image,
                                           ResolvedGameApi::PlayerPropertyOffsets& properties) {
    struct PinnedProperty {
        std::uint32_t registration_rva;
        const char* name;
        std::int32_t offset;
        std::int32_t ResolvedGameApi::PlayerPropertyOffsets::* member;
    };
    static constexpr std::array<PinnedProperty, 8> pinned{{
        {0x46A0F1u, "Damage",           0x1470, &ResolvedGameApi::PlayerPropertyOffsets::damage},
        {0x46A150u, "MoveSpeed",        0x1568, &ResolvedGameApi::PlayerPropertyOffsets::move_speed},
        {0x46A13Du, "TearRange",        0x1480, &ResolvedGameApi::PlayerPropertyOffsets::tear_range},
        {0x46A104u, "TearHeight",       0x1474, &ResolvedGameApi::PlayerPropertyOffsets::tear_height},
        {0x46A0DEu, "ShotSpeed",        0x1464, &ResolvedGameApi::PlayerPropertyOffsets::shot_speed},
        {0x46A0CBu, "MaxFireDelay",     0x1460, &ResolvedGameApi::PlayerPropertyOffsets::max_fire_delay},
        {0x46A117u, "TearFallingSpeed", 0x1478, &ResolvedGameApi::PlayerPropertyOffsets::tear_falling_speed},
        {0x46A1AFu, "Luck",             0x156C, &ResolvedGameApi::PlayerPropertyOffsets::luck},
    }};
    for (const auto& property : pinned) {
        if (!VerifyPinnedPlayerProperty(image, property.registration_rva,
                                        property.name, property.offset)) {
            return false;
        }
    }
    for (const auto& property : pinned) {
        if (properties.*(property.member) < 0) {
            properties.*(property.member) = property.offset;
        }
    }
    return true;
}

// `Spawn` is overloaded in the Lua registration table, so the generic
// unique-name resolver cannot distinguish it from unrelated Spawn strings.
// The supported Repentance+ 1.9.7.17 image has a stable RVA and a distinctive
// wrapper prologue; validate both before exposing the room-spawn capability.
std::uintptr_t ResolvePinnedGameSpawn(HMODULE image) {
    if (image == nullptr) return 0;
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    const auto candidate = base + 0x28B20;
    if (!IsReadableRange(reinterpret_cast<void*>(candidate), 6)) return 0;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(candidate);
    static constexpr std::uint8_t expected[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8};
    return std::memcmp(bytes, expected, sizeof(expected)) == 0 ? candidate : 0;
}

std::uintptr_t ResolveDynamicGameSpawn(HMODULE image) {
    if (image == nullptr) return 0;
    static constexpr std::uint8_t kPrologue[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8};
    const auto is_valid_game_spawn = [&](std::uintptr_t candidate) {
        if (!IsExecutableImageAddress(image, candidate) ||
            !IsReadableRange(reinterpret_cast<void*>(candidate), sizeof(kPrologue))) {
            return false;
        }
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(candidate);
        if (std::memcmp(bytes, kPrologue, sizeof(kPrologue)) != 0 && bytes[0] != 0xE9) {
            return false;
        }
        // Game::Spawn takes 7 explicit stack arguments (28 bytes = 0x1C callee cleanup).
        return HasX86StackCleanupReturn(candidate, 28, 0x2000);
    };
    std::uintptr_t reg = FindUniqueRegisteredMethodNear(image, "Spawn", "SpawnEntityDesc", 160);
    if (reg == 0) reg = FindUniqueRegisteredMethodNear(image, "Spawn", "SpawnParticles", 160);
    if (reg == 0) return 0;
    if (is_valid_game_spawn(reg)) return reg;
    if (!IsReadableRange(reinterpret_cast<void*>(reg), 384)) return 0;
    const auto* wrapper = reinterpret_cast<const std::uint8_t*>(reg);
    std::uintptr_t resolved_callee = 0;
    for (std::size_t pos = 8; pos + 5 <= 384; ++pos) {
        if (wrapper[pos] != 0xE8) continue;
        std::int32_t rel = 0;
        std::memcpy(&rel, wrapper + pos + 1, 4);
        const auto candidate = static_cast<std::uintptr_t>(
            static_cast<std::intptr_t>(reg + pos + 5) + rel);
        if (!is_valid_game_spawn(candidate)) continue;
        if (resolved_callee != 0 && resolved_callee != candidate) return 0;
        resolved_callee = candidate;
    }
    return resolved_callee;
}

// Entity::Kill is exposed by the Lua registration table alongside the other
// Entity helpers.  This wrapper is intentionally pinned and byte-checked:
// the image contains a second, unrelated `Kill` string and the generic
// registration lookup would otherwise fail open or bind the wrong overload.
// The wrapper has no Lua arguments and invokes the entity virtual kill path
// with the game's default death payload.
std::uintptr_t ResolvePinnedEntityKill(HMODULE image) {
    if (image == nullptr) return 0;
    const auto base = reinterpret_cast<std::uintptr_t>(image);
    const auto candidate = base + 0x45DC30;
    if (!IsReadableRange(reinterpret_cast<void*>(candidate), 8)) return 0;
    static constexpr std::uint8_t expected[] = {
        0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x28, 0xF3, 0x0F,
    };
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(candidate);
    return std::memcmp(bytes, expected, sizeof(expected)) == 0 ? candidate : 0;
}

// Console debug 3 toggles zero-based bit 2 in Game's debug-flag word.  Resolve
// the game's own getter and toggle implementation by their native instruction
// shapes, then require both to address the same word and the same Game global.
// This does not invoke Console::RunCommand or hold the player in hurt cooldown.
bool ResolveNativeGodModeFlag(HMODULE image, ResolvedGameApi& result) {
    if (!image || !result.game_global) return false;
    static constexpr std::uint8_t get_bytes[] = {
        0x55, 0x8B, 0xEC, 0x8B, 0x55, 0x08, 0xB8, 0x01, 0x00, 0x00, 0x00,
        0x56, 0x8B, 0xF1, 0x8B, 0xCA, 0x83, 0xE1, 0x1F, 0xC1, 0xEA, 0x05,
        0xD3, 0xE0, 0x85, 0x84, 0x96, 0, 0, 0, 0,
        0x5E, 0x0F, 0x95, 0xC0, 0x5D, 0xC2, 0x04, 0x00,
    };
    static constexpr char get_mask[] = "xxxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxxxxx";
    static constexpr std::uint8_t toggle_bytes[] = {
        0x55, 0x8B, 0xEC, 0x8B, 0x0D, 0, 0, 0, 0,
        0x8B, 0x55, 0x08, 0x81, 0xC1, 0, 0, 0, 0,
        0x83, 0xFA, 0x00, 0x73, 0x16, 0x8B, 0xC2, 0x83, 0xE2, 0x1F,
        0xC1, 0xE8, 0x05, 0x8D, 0x0C, 0x81, 0x8B, 0x01, 0x0F, 0xBB,
        0xD0, 0x89, 0x01, 0x5D, 0xC2, 0x04, 0x00,
    };
    static constexpr char toggle_mask[] =
        "xxxxx????xxxxx????xx?xxxxxxxxxxxxxxxxxxxxxxxx";
    static_assert(sizeof(get_bytes) == sizeof(get_mask) - 1);
    static_assert(sizeof(toggle_bytes) == sizeof(toggle_mask) - 1);
    const auto toggle = FindUniquePattern(image,
        {toggle_bytes, toggle_mask, sizeof(toggle_bytes)});
    if (!toggle ||
        !IsReadableRange(reinterpret_cast<const void*>(toggle), sizeof(toggle_bytes))) return false;
    const std::uint8_t max_flag = *reinterpret_cast<const std::uint8_t*>(toggle + 20);
    if (max_flag < 14u || max_flag > 31u) return false;
    const auto toggle_field = *reinterpret_cast<const std::uint32_t*>(toggle + 14);
    const auto toggle_global = *reinterpret_cast<const std::uint32_t*>(toggle + 5);
    if (toggle_field < 0x1000 || toggle_field > 0x100000 || (toggle_field & 3u) != 0 ||
        toggle_global != reinterpret_cast<std::uintptr_t>(result.game_global)) return false;

    // Scan executable sections for the unique GetDebugFlag matching toggle_field
    std::uintptr_t getter = 0;
    const auto* base = reinterpret_cast<const std::uint8_t*>(image);
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
    for (WORD idx = 0; idx < nt->FileHeader.NumberOfSections; ++idx, ++section) {
        if ((section->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0) continue;
        const std::size_t size = section->Misc.VirtualSize;
        const std::uint8_t* start = base + section->VirtualAddress;
        if (!IsReadableRange(start, size) || size < sizeof(get_bytes)) continue;
        for (std::size_t pos = 0; pos + sizeof(get_bytes) <= size; ++pos) {
            bool matched = true;
            for (std::size_t k = 0; k < sizeof(get_bytes); ++k) {
                if (get_mask[k] == 'x' && start[pos + k] != get_bytes[k]) {
                    matched = false;
                    break;
                }
            }
            if (!matched) continue;
            std::uint32_t field = 0;
            std::memcpy(&field, start + pos + 27, 4);
            if (field != toggle_field) continue;
            const auto candidate = reinterpret_cast<std::uintptr_t>(start + pos);
            if (getter != 0 && getter != candidate) return false;
            getter = candidate;
        }
    }
    if (getter == 0) return false;
    result.get_game_debug_flag = reinterpret_cast<GetGameDebugFlagFunction>(getter);
    result.toggle_game_debug_flag = reinterpret_cast<ToggleGameDebugFlagFunction>(toggle);
    result.game_debug_flags_offset = static_cast<std::int32_t>(toggle_field);
    return true;
}

ResolvedGameApi ResolveGameApiForImage(HMODULE image) {
    ResolvedGameApi result{};

    if (HasRepentanceBasicLayout(image)) return ResolveRepentanceBasic(image);

    // The + backend is selected by its native interface signatures below.
    // In particular, an ordinary Repentance layout must not reach its ABI.

    static constexpr std::uint8_t game_global_bytes[] = {
        0xA1, 0, 0, 0, 0, 0xC3, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC,
        0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x08, 0x8D, 0x4D,
    };
    static constexpr char game_global_mask[] = "x????xxxxxxxxxxxxxxxxxxx";
    static constexpr std::uint8_t get_player_bytes[] = {0x55, 0x8B, 0xEC, 0x51, 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x97};
    static constexpr char get_player_mask[] = "xxxxxxxxxx";
    static constexpr std::uint8_t get_num_players_bytes[] = {
        0x8B, 0x81, 0, 0, 0, 0, 0x2B, 0x81, 0, 0, 0, 0, 0xC1, 0xF8, 0x02, 0xC3,
    };
    static constexpr char get_num_players_mask[] = "xx????xx????xxxx";
    static constexpr std::uint8_t has_collectible_bytes[] = {
        0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x1C, 0x53, 0x8B, 0x5D, 0, 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x0D,
    };
    static constexpr char has_collectible_mask[] = "xxxxxxxxxxxx?xxxxxx";
    static constexpr std::uint8_t remove_collectible_bytes[] = {
        0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0, 0, 0, 0, 0x64, 0xA1, 0x00, 0x00, 0x00, 0x00,
        0x50, 0x83, 0xEC, 0x2C, 0xA1, 0, 0, 0, 0, 0x33, 0xC5, 0x89, 0x45, 0xF0,
        0x53, 0x56, 0x57, 0x50, 0x8D, 0x45, 0xF4, 0x64, 0xA3, 0x00, 0x00, 0x00, 0x00,
        0x8B, 0xF9, 0x8B, 0x5D, 0x08, 0x8B, 0x75, 0x10, 0x89, 0x75, 0xC8, 0x85, 0xDB,
    };
    static constexpr char remove_collectible_mask[] =
        "xxxxxx????xxxxxxxxxxx????xxxxxxxxxxxxxx????xxxxxxxxxxxxxx";
    static constexpr std::uint8_t add_collectible_bytes[] = {
        0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0, 0, 0, 0, 0x64, 0xA1, 0, 0, 0, 0,
        0x50, 0x81, 0xEC, 0x1C, 0x04, 0x00, 0x00, 0xA1, 0, 0, 0, 0, 0x33, 0xC5,
        0x89, 0x45, 0xF0, 0x56, 0x57,
    };
    static constexpr char add_collectible_mask[] = "xxxxxx????xx????xxxxxxxx????xxxxxxx";
    static constexpr std::uint8_t get_collectible_num_bytes[] = {
        0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x0C, 0x53, 0x56, 0x8B, 0x75, 0, 0x8B, 0xD9,
    };
    static constexpr char get_collectible_num_mask[] = "xxxxxxxxxxxxx?xx";

    std::uintptr_t game_global_match = FindUniquePattern(image, {game_global_bytes, game_global_mask, sizeof(game_global_bytes)});
    // Padding and the following unrelated function are not part of the
    // getter's ABI. Accept a unique six-byte accessor only when its absolute
    // operand is a readable writable global inside this executable.
    if (game_global_match == 0) {
        static constexpr std::uint8_t accessor[] = {0xA1, 0, 0, 0, 0, 0xC3};
        const auto candidate = FindUniquePattern(image, {accessor, "x????x", sizeof(accessor)});
        if (candidate && IsWritableImageAddress(image,
                *reinterpret_cast<const std::uint32_t*>(candidate + 1), sizeof(std::uintptr_t)))
            game_global_match = candidate;
    }
    if (game_global_match != 0) {
        result.game_global = *reinterpret_cast<std::uintptr_t**>(game_global_match + 1);
    }
    if (result.game_global == nullptr) {
        // Multi-version dynamic fallback: extract g_Game from Isaac.ExecuteCommand
        // (either via a called `mov eax, [g_Game]; ret` accessor or direct `.data` load
        // followed by `lea ecx, [reg + console_offset]`).
        const std::uintptr_t exec_cmd = FollowEntryJumpIfHooked(
            FindUniqueRegisteredMethod(image, "ExecuteCommand"));
        if (exec_cmd != 0 && IsReadableRange(reinterpret_cast<const void*>(exec_cmd), 192)) {
            const auto* code = reinterpret_cast<const std::uint8_t*>(exec_cmd);
            std::uintptr_t resolved_global = 0;
            for (std::size_t pos = 0; pos + 6 <= 192; ++pos) {
                if (code[pos] == 0xE8) {
                    std::int32_t rel = 0;
                    std::memcpy(&rel, code + pos + 1, 4);
                    const auto target = FollowEntryJumpIfHooked(static_cast<std::uintptr_t>(
                        static_cast<std::intptr_t>(exec_cmd + pos + 5) + rel));
                    if (IsExecutableImageAddress(image, target) &&
                        IsReadableRange(reinterpret_cast<const void*>(target), 6)) {
                        const auto* tb = reinterpret_cast<const std::uint8_t*>(target);
                        if (tb[0] == 0xA1 && tb[5] == 0xC3) {
                            std::uint32_t addr = 0;
                            std::memcpy(&addr, tb + 1, 4);
                            if (IsWritableImageAddress(image, addr, sizeof(std::uintptr_t))) {
                                resolved_global = addr;
                                break;
                            }
                        }
                    }
                }
                std::uint32_t candidate_addr = 0;
                if (code[pos] == 0xA1 && pos + 6 < 192 && code[pos + 5] != 0x33) {
                    std::memcpy(&candidate_addr, code + pos + 1, 4);
                } else if (code[pos] == 0x8B &&
                           (code[pos + 1] == 0x0D || code[pos + 1] == 0x15 ||
                            code[pos + 1] == 0x1D || code[pos + 1] == 0x2D ||
                            code[pos + 1] == 0x35 || code[pos + 1] == 0x3D)) {
                    std::memcpy(&candidate_addr, code + pos + 2, 4);
                }
                if (candidate_addr != 0 &&
                    IsWritableImageAddress(image, candidate_addr, sizeof(std::uintptr_t))) {
                    // Require a Console member lea ecx, [reg + disp32] shortly after
                    const std::size_t scan_end = (std::min)(static_cast<std::size_t>(192), pos + 64);
                    for (std::size_t s = pos + 5; s + 6 <= scan_end; ++s) {
                        if (code[s] == 0x8D && code[s + 1] >= 0x88 &&
                            code[s + 1] <= 0x8F && code[s + 1] != 0x8C) {
                            std::uint32_t disp = 0;
                            std::memcpy(&disp, code + s + 2, 4);
                            if (disp >= 0x1000u && disp <= 0x200000u && (disp & 3u) == 0) {
                                resolved_global = candidate_addr;
                                break;
                            }
                        }
                    }
                    if (resolved_global != 0) break;
                }
            }
            if (resolved_global != 0) {
                result.game_global = reinterpret_cast<std::uintptr_t*>(resolved_global);
            }
        }
    }
    if (result.game_global != nullptr) {
        result.flags |= isaac_lens::resolver_game_global;
        ResolveNativeGodModeFlag(image, result);
    }
    if (FindUniquePattern(image, {get_player_bytes, get_player_mask, sizeof(get_player_bytes)}) != 0 ||
        FindUniqueRegisteredMethod(image, "GetPlayer") != 0) {
        result.flags |= isaac_lens::resolver_get_player;
    }
    std::uintptr_t get_num_players_match = FindUniquePattern(
        image, {get_num_players_bytes, get_num_players_mask, sizeof(get_num_players_bytes)});
    if (get_num_players_match != 0) {
        const auto end_offset = *reinterpret_cast<const std::uint32_t*>(get_num_players_match + 2);
        const auto begin_offset = *reinterpret_cast<const std::uint32_t*>(get_num_players_match + 8);
        if (begin_offset >= 0x400u && begin_offset < 0x200000u &&
            (begin_offset & 3u) == 0 && end_offset == begin_offset + 4u) {
            result.players_offset = begin_offset;
            result.flags |= isaac_lens::resolver_get_num_players;
        }
    }
    if (result.players_offset == 0) {
        // Dynamic register-agnostic GetNumPlayers parser (also follows REPENTOGON E9 hooks)
        const auto candidate = FollowEntryJumpIfHooked(
            FindUniqueRegisteredMethod(image, "GetNumPlayers"));
        if (candidate != 0 && IsReadableRange(reinterpret_cast<const void*>(candidate), 32)) {
            const auto* code = reinterpret_cast<const std::uint8_t*>(candidate);
            std::vector<std::uint32_t> disps;
            bool has_sar2 = false;
            for (std::size_t i = 0; i + 3 <= 32; ++i) {
                if (code[i] == 0xC1 && code[i + 1] >= 0xF8 && code[i + 2] == 0x02) {
                    has_sar2 = true;
                }
                if (i + 6 <= 32 && (code[i] == 0x8B || code[i] == 0x2B) &&
                    (code[i + 1] & 0xC7u) == 0x81u) {
                    std::uint32_t d = 0;
                    std::memcpy(&d, code + i + 2, 4);
                    if (d >= 0x400u && d < 0x200000u && (d & 3u) == 0) {
                        disps.push_back(d);
                    }
                }
            }
            if (has_sar2 && disps.size() >= 2) {
                const std::uint32_t lo = (std::min)(disps[0], disps[1]);
                const std::uint32_t hi = (std::max)(disps[0], disps[1]);
                if (hi == lo + 4u) {
                    result.players_offset = lo;
                    result.flags |= isaac_lens::resolver_get_num_players;
                }
            }
        }
    }
    if (FindUniquePattern(image, {has_collectible_bytes, has_collectible_mask, sizeof(has_collectible_bytes)}) != 0 ||
        FindUniqueRegisteredMethod(image, "HasCollectible") != 0) {
        result.flags |= isaac_lens::resolver_has_collectible;
    }
    std::uintptr_t remove_collectible_match = FindUniquePattern(
        image, {remove_collectible_bytes, remove_collectible_mask, sizeof(remove_collectible_bytes)});
    if (remove_collectible_match == 0) {
        const std::uintptr_t candidate = FindUniqueRegisteredMethod(image, "RemoveCollectible");
        if (candidate != 0 && HasX86StackCleanupReturn(candidate, 16, 0x6000)) {
            remove_collectible_match = candidate;
        }
    }
    if (remove_collectible_match != 0) {
        result.remove_collectible = reinterpret_cast<RemoveCollectibleFunction>(remove_collectible_match);
        result.flags |= isaac_lens::resolver_remove_collectible;
    }
    const std::uintptr_t add_collectible_match = FindUniquePattern(
        image, {add_collectible_bytes, add_collectible_mask, sizeof(add_collectible_bytes)});
    if (add_collectible_match != 0 && HasX86StackCleanupReturn(add_collectible_match, 24, 0x6000)) {
        if (result.add_collectible.BindRepentancePlus(
                isaac_lens::game_build::kRepentancePlus19717,
                reinterpret_cast<AddCollectibleFunction>(add_collectible_match))) {
            result.flags |= isaac_lens::resolver_add_collectible;
        }
    }
    // Dynamic multi-version fallback for Repentance 1.7.x (e.g. 1.7.8 / 1.7.9b
    // standalone/学习版), other Repentance+ patches, and Afterbirth+:
    // trace the unique native callee invoked by the registered Lua "AddCollectible"
    // wrapper and bind ONLY when its `ret imm16` cleanup matches a known ABI.
    if (!result.add_collectible.Available()) {
        const std::uintptr_t lua_add_wrapper = FindUniqueRegisteredMethod(image, "AddCollectible");
        if (lua_add_wrapper != 0 && IsReadableRange(reinterpret_cast<void*>(lua_add_wrapper), 384)) {
            const auto* wrapper = reinterpret_cast<const std::uint8_t*>(lua_add_wrapper);
            std::uintptr_t resolved_callee = 0;
            for (std::size_t pos = 16; pos + 5 <= 384; ++pos) {
                if (wrapper[pos] != 0xE8) continue;
                std::int32_t rel = 0;
                std::memcpy(&rel, wrapper + pos + 1, 4);
                const auto candidate = static_cast<std::uintptr_t>(
                    static_cast<std::intptr_t>(lua_add_wrapper + pos + 5) + rel);
                if (!IsExecutableImageAddress(image, candidate)) continue;
                const bool ret24 = HasX86StackCleanupReturn(candidate, 24, 0x6000);
                const bool ret20 = HasX86StackCleanupReturn(candidate, 20, 0x6000);
                const bool ret12 = HasX86StackCleanupReturn(candidate, 12, 0x6000);
                if ((ret24 ? 1 : 0) + (ret20 ? 1 : 0) + (ret12 ? 1 : 0) == 1) {
                    if (resolved_callee != 0 && resolved_callee != candidate) {
                        resolved_callee = 0;
                        break;
                    }
                    resolved_callee = candidate;
                }
            }
            if (resolved_callee != 0) {
                const std::uint16_t cleanup =
                    HasX86StackCleanupReturn(resolved_callee, 24, 0x6000) ? 24 :
                    HasX86StackCleanupReturn(resolved_callee, 20, 0x6000) ? 20 : 12;
                if (result.add_collectible.BindByVerifiedStackCleanup(
                        reinterpret_cast<void*>(resolved_callee), cleanup)) {
                    result.flags |= isaac_lens::resolver_add_collectible;
                    if (cleanup == 12) result.max_collectible_id = 552;
                }
            }
        }
    }
    if (FindUniqueAsciiString(image, "Afterbirth+ v") != 0 ||
        FindUniqueAsciiString(image, "Isaac: Afterbirth+") != 0) {
        if (FindUniqueAsciiString(image, "Repentance") == 0) {
            result.max_collectible_id = 552;
        }
    }
    std::uintptr_t get_collectible_num_match = FindUniquePattern(
        image, {get_collectible_num_bytes, get_collectible_num_mask, sizeof(get_collectible_num_bytes)});
    if (get_collectible_num_match == 0) {
        // Dynamic multi-version fallback: check registered "GetCollectibleNum" directly
        // or trace its unique 2-stack-arg (`ret 8`) native callee.
        const std::uintptr_t lua_gcn = FollowEntryJumpIfHooked(
            FindUniqueRegisteredMethod(image, "GetCollectibleNum"));
        if (lua_gcn != 0) {
            if (HasX86StackCleanupReturn(lua_gcn, 8, 0x1000)) {
                get_collectible_num_match = lua_gcn;
            } else if (IsReadableRange(reinterpret_cast<const void*>(lua_gcn), 256)) {
                const auto* wrapper = reinterpret_cast<const std::uint8_t*>(lua_gcn);
                std::uintptr_t found_callee = 0;
                for (std::size_t pos = 8; pos + 5 <= 256; ++pos) {
                    if (wrapper[pos] != 0xE8) continue;
                    std::int32_t rel = 0;
                    std::memcpy(&rel, wrapper + pos + 1, 4);
                    const auto candidate = static_cast<std::uintptr_t>(
                        static_cast<std::intptr_t>(lua_gcn + pos + 5) + rel);
                    if (!IsExecutableImageAddress(image, candidate)) continue;
                    if (!HasX86StackCleanupReturn(candidate, 8, 0x1000)) continue;
                    if (found_callee != 0 && found_callee != candidate) {
                        found_callee = 0;
                        break;
                    }
                    found_callee = candidate;
                }
                get_collectible_num_match = found_callee;
            }
        }
    }
    if (get_collectible_num_match != 0) {
        result.get_collectible_num = reinterpret_cast<GetCollectibleNumFunction>(get_collectible_num_match);
        result.flags |= isaac_lens::resolver_get_collectible_num;
    }
    // Preserve each independently resolved interface. Missing collectible
    // mutators must not discard a working player/resource/health read path.
    const bool fixed_layout = HasPlusFixedLayoutEvidence(image);
    result.fixed_plus_layout = fixed_layout;
    const std::uintptr_t get_player_type_match = FindUniqueRegisteredMethod(image, "GetPlayerType");
    {
        const auto sub = FindUniqueRegisteredMethod(image, "GetSubPlayer");
        const auto twin = FindUniqueRegisteredMethod(image, "GetOtherTwin");
        const auto cache = FindUniqueRegisteredMethod(image, "AddCacheFlags");
        const auto evaluate = FindUniqueRegisteredMethod(image, "EvaluateItems");
        const auto check_ptr_getter = [](std::uintptr_t fn) {
            if (!fn || !IsReadableRange(reinterpret_cast<void*>(fn), 7)) return false;
            const auto* b = reinterpret_cast<const std::uint8_t*>(fn);
            if (b[0] != 0x8B || b[1] != 0x81 || b[6] != 0xC3) return false;
            std::uint32_t disp = 0;
            std::memcpy(&disp, b + 2, 4);
            return disp >= 0x800u && disp <= 0x8000u && (disp & 3u) == 0;
        };
        if (check_ptr_getter(sub)) result.get_sub_player = reinterpret_cast<GetObjectFunction>(sub);
        if (check_ptr_getter(twin)) result.get_other_twin = reinterpret_cast<GetObjectFunction>(twin);
        if (cache && HasX86StackCleanupReturn(cache, 4, 256) && evaluate &&
            IsReadableRange(reinterpret_cast<void*>(evaluate), 5)) {
            const auto* eval_bytes = reinterpret_cast<const std::uint8_t*>(evaluate);
            if ((eval_bytes[0] == 0x55 && eval_bytes[1] == 0x8B && eval_bytes[2] == 0xEC) ||
                eval_bytes[0] == 0xE9) {
                result.add_cache_flags = reinterpret_cast<decltype(result.add_cache_flags)>(cache);
                result.evaluate_items = reinterpret_cast<decltype(result.evaluate_items)>(evaluate);
            }
        }
    }
    if (get_player_type_match != 0) {
        result.get_player_type = reinterpret_cast<GetPlayerTypeFunction>(get_player_type_match);
        result.flags |= isaac_lens::resolver_get_player_type;
    }
    const auto resolve_player_value = [&](const char* name, GetPlayerValueFunction& target,
                                          std::uint32_t flag) {
        const std::uintptr_t match = FindUniqueRegisteredMethod(image, name);
        if (match == 0) return;
        target = reinterpret_cast<GetPlayerValueFunction>(match);
        result.flags |= flag;
    };
    resolve_player_value("GetHearts", result.get_hearts, isaac_lens::resolver_get_hearts);
    resolve_player_value("GetMaxHearts", result.get_max_hearts, isaac_lens::resolver_get_max_hearts);
    resolve_player_value("GetSoulHearts", result.get_soul_hearts, isaac_lens::resolver_get_soul_hearts);
    resolve_player_value("GetBlackHearts", result.get_black_hearts, isaac_lens::resolver_get_black_hearts);
    resolve_player_value("GetBoneHearts", result.get_bone_hearts, isaac_lens::resolver_get_bone_hearts);
    resolve_player_value("GetRottenHearts", result.get_rotten_hearts, isaac_lens::resolver_get_rotten_hearts);
    resolve_player_value("GetNumCoins", result.get_num_coins, isaac_lens::resolver_get_num_coins);
    resolve_player_value("GetNumBombs", result.get_num_bombs, isaac_lens::resolver_get_num_bombs);
    resolve_player_value("GetNumKeys", result.get_num_keys, isaac_lens::resolver_get_num_keys);
    result.is_bone_heart = reinterpret_cast<GetPlayerIndexedBoolFunction>(
        FindUniqueRegisteredMethod(image, "IsBoneHeart"));
    if (result.is_bone_heart != nullptr) {
        result.flags |= isaac_lens::resolver_is_bone_heart;
    }
    const auto resolve_player_mutation = [&](const char* name, AddPlayerValueFunction& target) {
        const std::uintptr_t match = FindUniqueRegisteredMethod(image, name);
        if (match != 0) target = reinterpret_cast<AddPlayerValueFunction>(match);
    };
    resolve_player_mutation("AddCoins", result.add_coins);
    resolve_player_mutation("AddBombs", result.add_bombs);
    {
        std::uintptr_t keys_match = FindUniqueRegisteredMethod(image, "AddKeys");
        if (keys_match == 0) keys_match = FindUniqueRegisteredMethodNear(image, "AddKeys", "AddBombs", 256);
        if (keys_match == 0) keys_match = FindUniqueRegisteredMethodNear(image, "AddKeys", "AddCoins", 256);
        if (keys_match == 0) keys_match = FindUniqueRegisteredMethodNear(image, "AddKeys", "GetNumKeys", 256);
        result.add_keys = reinterpret_cast<AddPlayerValueFunction>(keys_match);
    }
    if (result.add_coins != nullptr && result.add_bombs != nullptr && result.add_keys != nullptr) {
        result.flags |= isaac_lens::resolver_add_resources;
    }
    {
        // [P0 Safety Fix] Verify exact x86 callee stack cleanup before binding:
        // Repentance+ AddHearts cleans 12 bytes (`ret 0Ch`), Repentance 1.7.x cleans 8 (`ret 8`).
        // Repentance+ AddSoulHearts cleans 8 bytes (`ret 8`), Repentance 1.7.x cleans 4 (`ret 4`).
        std::uintptr_t hearts_match = FindUniqueRegisteredMethod(image, "AddHearts");
        if (hearts_match == 0) hearts_match = FindUniqueRegisteredMethodNear(image, "AddHearts", "AddSoulHearts", 256);
        if (hearts_match == 0) hearts_match = FindUniqueRegisteredMethodNear(image, "AddHearts", "AddMaxHearts", 256);
        if (hearts_match != 0) {
            const bool clean12 = HasX86StackCleanupReturn(hearts_match, 12, 512);
            const bool clean8 = HasX86StackCleanupReturn(hearts_match, 8, 512);
            if (clean12 && !clean8) {
                result.add_hearts = reinterpret_cast<AddHeartsFunction>(hearts_match);
            } else if (clean8 && !clean12) {
                result.add_hearts.BindOld(
                    reinterpret_cast<isaac_lens::agent_build::RedHeartCall::Repentance>(hearts_match));
            }
        }
        const std::uintptr_t soul_match = FindUniqueRegisteredMethod(image, "AddSoulHearts");
        if (soul_match != 0) {
            const bool clean8 = HasX86StackCleanupReturn(soul_match, 8, 512);
            const bool clean4 = HasX86StackCleanupReturn(soul_match, 4, 512);
            if (clean8 && !clean4) {
                result.add_soul_hearts =
                    reinterpret_cast<AddPlayerValueWithBooleanFunction>(soul_match);
            } else if (clean4 && !clean8) {
                result.add_soul_hearts.BindOld(
                    reinterpret_cast<isaac_lens::agent_build::SoulHeartCall::Repentance>(soul_match));
            }
        }
    }
    resolve_player_mutation("AddBlackHearts", result.add_black_hearts);
    resolve_player_mutation("AddBoneHearts", result.add_bone_hearts);
    result.add_rotten_hearts = reinterpret_cast<AddPlayerValueWithBooleanFunction>(
        FindUniqueRegisteredMethod(image, "AddRottenHearts"));
    if (result.add_hearts != nullptr && result.add_soul_hearts != nullptr &&
        result.add_black_hearts != nullptr && result.add_bone_hearts != nullptr &&
        (result.add_rotten_hearts != nullptr || result.max_collectible_id == 552)) {
        result.flags |= isaac_lens::resolver_add_health;
    }
    std::uintptr_t add_extra_lives_match = FindUniqueRegisteredMethod(image, "AddExtraLives");
    if (add_extra_lives_match == 0) {
        add_extra_lives_match = FindUniqueRegisteredMethodNear(
            image, "AddExtraLives", "AddRottenHearts", 256);
    }
    if (add_extra_lives_match == 0) {
        add_extra_lives_match = FindUniqueRegisteredMethodNear(
            image, "AddExtraLives", "GetExtraLives", 256);
    }
    result.add_extra_lives = reinterpret_cast<AddPlayerValueFunction>(add_extra_lives_match);
    result.set_active_charge = reinterpret_cast<SetPlayerSlotValueFunction>(
        FindUniqueRegisteredMethod(image, "SetActiveCharge"));
    if (result.set_active_charge != nullptr) {
        result.flags |= isaac_lens::resolver_set_active_charge;
    }
    result.add_trinket = reinterpret_cast<AddTrinketFunction>(
        FindUniqueRegisteredMethod(image, "AddTrinket"));
    result.try_remove_trinket = reinterpret_cast<TryRemoveTrinketFunction>(
        FindUniqueRegisteredMethod(image, "TryRemoveTrinket"));
    result.get_max_trinkets = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetMaxTrinkets"));
    result.add_card = reinterpret_cast<AddPocketValueFunction>(
        FindUniqueRegisteredMethod(image, "AddCard"));
    result.add_pill = reinterpret_cast<AddPocketValueFunction>(
        FindUniqueRegisteredMethod(image, "AddPill"));
    result.drop_pocket_item = reinterpret_cast<DropPocketItemFunction>(
        FindUniqueRegisteredMethod(image, "DropPocketItem"));
    result.get_max_pocket_items = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetMaxPocketItems"));
    const auto resolve_player_slot_value = [&](const char* name, GetPlayerSlotValueFunction& target) {
        const std::uintptr_t match = FindUniqueRegisteredMethod(image, name);
        if (match != 0) target = reinterpret_cast<GetPlayerSlotValueFunction>(match);
    };
    resolve_player_slot_value("GetActiveItem", result.get_active_item);
    resolve_player_slot_value("GetActiveCharge", result.get_active_charge);
    resolve_player_slot_value("GetBatteryCharge", result.get_battery_charge);
    {
        std::uintptr_t card_m = FindUniqueRegisteredMethod(image, "GetCard");
        if (card_m == 0) card_m = FindUniqueRegisteredMethodNear(image, "GetCard", "AddCard", 256);
        if (card_m == 0) card_m = FindUniqueRegisteredMethodNear(image, "GetCard", "GetPill", 256);
        result.get_card = reinterpret_cast<GetPlayerSlotValueFunction>(card_m);

        std::uintptr_t pill_m = FindUniqueRegisteredMethod(image, "GetPill");
        if (pill_m == 0) pill_m = FindUniqueRegisteredMethodNear(image, "GetPill", "AddPill", 256);
        if (pill_m == 0) pill_m = FindUniqueRegisteredMethodNear(image, "GetPill", "GetCard", 256);
        result.get_pill = reinterpret_cast<GetPlayerSlotValueFunction>(pill_m);

        std::uintptr_t trinket_m = FindUniqueRegisteredMethod(image, "GetTrinket");
        if (trinket_m == 0) trinket_m = FindUniqueRegisteredMethodNear(image, "GetTrinket", "GetPlayerType", 256);
        if (trinket_m == 0) trinket_m = FindUniqueRegisteredMethodNear(image, "GetTrinket", "AddTrinket", 256);
        if (trinket_m == 0) trinket_m = FindUniqueRegisteredMethodNear(image, "GetTrinket", "TryRemoveTrinket", 256);
        result.get_trinket = reinterpret_cast<GetPlayerSlotValueFunction>(trinket_m);
    }
    if (result.get_active_item != nullptr && result.get_active_charge != nullptr &&
        result.get_battery_charge != nullptr && result.get_card != nullptr &&
        result.get_pill != nullptr && result.get_trinket != nullptr) {
        result.flags |= isaac_lens::resolver_player_slots;
    }
    if (result.get_trinket != nullptr && result.get_max_trinkets != nullptr &&
        result.add_trinket != nullptr && result.try_remove_trinket != nullptr) {
        result.flags |= isaac_lens::resolver_trinket_mutation;
    }
    if (result.get_card != nullptr && result.get_pill != nullptr &&
        result.add_card != nullptr && result.add_pill != nullptr &&
        result.drop_pocket_item != nullptr && result.get_max_pocket_items != nullptr) {
        result.flags |= isaac_lens::resolver_card_pill_mutation;
    }
    if (result.get_num_coins != nullptr && result.add_coins != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_coins;
    }
    if (result.get_num_bombs != nullptr && result.add_bombs != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_bombs;
    }
    if (result.get_num_keys != nullptr && result.add_keys != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_keys;
    }
    if (result.get_hearts != nullptr && result.add_hearts != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_red_hearts;
    }
    if (result.get_soul_hearts != nullptr && result.get_black_hearts != nullptr &&
        result.get_bone_hearts != nullptr && result.is_bone_heart != nullptr &&
        result.add_soul_hearts != nullptr && result.add_black_hearts != nullptr &&
        result.add_bone_hearts != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_soul_black_layout;
    }
    if (result.get_bone_hearts != nullptr && result.add_bone_hearts != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_bone_hearts;
    }
    if (result.get_rotten_hearts != nullptr && result.add_rotten_hearts != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_rotten_hearts;
    }
    if (result.get_extra_lives != nullptr && result.add_extra_lives != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_extra_lives;
    }
    if (result.get_active_charge != nullptr && result.set_active_charge != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_active_charge;
    }
    if (result.get_trinket != nullptr && result.get_max_trinkets != nullptr &&
        result.add_trinket != nullptr && result.try_remove_trinket != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_layout;
    }
    if (result.get_card != nullptr && result.add_card != nullptr &&
        result.drop_pocket_item != nullptr && result.get_max_pocket_items != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_card_layout;
    }
    if (result.get_pill != nullptr && result.add_pill != nullptr &&
        result.drop_pocket_item != nullptr && result.get_max_pocket_items != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_pill_layout;
    }
    result.player_properties.damage = FindUniqueRegisteredPropertyOffset(image, "Damage");
    result.player_properties.move_speed = FindUniqueRegisteredPropertyOffset(image, "MoveSpeed");
    result.player_properties.tear_range = FindUniqueRegisteredPropertyOffset(image, "TearRange");
    result.player_properties.tear_height = FindUniqueRegisteredPropertyOffset(image, "TearHeight");
    result.player_properties.shot_speed = FindUniqueRegisteredPropertyOffset(image, "ShotSpeed");
    result.player_properties.max_fire_delay = FindUniqueRegisteredPropertyOffset(image, "MaxFireDelay");
    result.player_properties.tear_falling_speed = FindUniqueRegisteredPropertyOffset(image, "TearFallingSpeed");
    result.player_properties.luck = FindUniqueRegisteredPropertyOffset(image, "Luck");
    if (fixed_layout && !result.player_properties.complete()) {
        ResolvePinnedEditablePlayerProperties(image, result.player_properties);
    }
    if (result.player_properties.complete()) {
        result.flags |= isaac_lens::resolver_player_properties;
        if (result.add_cache_flags && result.evaluate_items && result.get_player_type) {
            if (result.player_properties.move_speed >= 0)
                result.mutation_capabilities |= isaac_lens::mutation_capability_run_speed;
            result.mutation_capabilities |= isaac_lens::mutation_capability_run_properties;
        }
    }
    if (result.get_game_debug_flag != nullptr && result.toggle_game_debug_flag != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_run_god_mode;
    }
    result.get_level = reinterpret_cast<GetObjectFunction>(FindUniqueRegisteredMethod(image, "GetLevel"));
    result.get_room = reinterpret_cast<GetObjectFunction>(FindUniqueRegisteredMethod(image, "GetRoom"));
    // Level::GetCurrentRoomDesc is the descriptor route used by the door
    // controls. Keep it separate from GetRoom (the live Room entity list).
    result.get_current_room_desc = reinterpret_cast<GetObjectFunction>(
        FindUniqueRegisteredMethod(image, "GetCurrentRoomDesc"));
    result.get_stage = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "GetStage"));
    result.get_stage_type = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "GetStageType"));
    result.get_current_room_index = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetCurrentRoomIndex"));
    // Level::GetPreviousRoomIndex() is a read-only getter registered next to
    // GetCurrentRoomIndex in Repentance+ 1.9.7.17.  Keep it independent from
    // the core context capability so older builds can still report room data.
    result.get_previous_room_index = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetPreviousRoomIndex"));
    if (result.get_previous_room_index != nullptr) {
        result.flags |= isaac_lens::resolver_room_previous;
    }
    // "ChangeRoom" is registered by both Level and Game. Pin the writable
    // route to the Game table by requiring the adjacent StartRoomTransition
    // registration; accepting the ambiguous global lookup would be unsafe.
    std::uintptr_t change_room_match =
        FindUniqueRegisteredMethodNear(image, "ChangeRoom", "StartRoomTransition", 256);
    if (change_room_match == 0) {
        change_room_match =
            FindUniqueRegisteredMethodNear(image, "ChangeRoom", "StartStageTransition", 256);
    }
    if (change_room_match != 0 && HasX86StackCleanupReturn(change_room_match, 8)) {
        result.change_room = reinterpret_cast<ChangeRoomFunction>(change_room_match);
    }
    const auto change_room_candidates = FindRegisteredMethodCandidates(image, "ChangeRoom");
    if (change_room_match != 0 && change_room_candidates.size() >= 2) {
        std::uintptr_t level_match = 0;
        for (const auto candidate : change_room_candidates) {
            if (candidate == change_room_match || !HasX86StackCleanupReturn(candidate, 8)) {
                continue;
            }
            if (level_match != 0) {
                level_match = 0;
                break;
            }
            level_match = candidate;
        }
        if (level_match != 0) {
            result.change_room_level = reinterpret_cast<ChangeRoomFunction>(level_match);
        }
    }
    if ((result.change_room != nullptr || result.change_room_level != nullptr) &&
        result.get_level != nullptr &&
        result.get_current_room_index != nullptr && result.get_previous_room_index != nullptr) {
        result.flags |= isaac_lens::resolver_room_change;
    }
    {
        std::uintptr_t rtype = FindUniqueRegisteredMethodNear(image, "GetType", "GetDoor", 256);
        if (rtype == 0) rtype = FindUniqueRegisteredMethodNear(image, "GetType", "GetAliveEnemiesCount", 256);
        if (rtype == 0) rtype = FindUniqueRegisteredMethodNear(image, "GetType", "SetClear", 256);
        result.get_room_type = reinterpret_cast<GetIntFunction>(rtype);

        std::uintptr_t fcnt = FindUniqueRegisteredMethodNear(image, "GetFrameCount", "StartStageTransition", 256);
        if (fcnt == 0) fcnt = FindUniqueRegisteredMethodNear(image, "GetFrameCount", "GetLevel", 256);
        if (fcnt == 0) fcnt = FindUniqueRegisteredMethodNear(image, "GetFrameCount", "GetRoom", 256);
        result.get_game_frame_count = reinterpret_cast<GetIntFunction>(fcnt);
    }
    result.get_difficulty = reinterpret_cast<GetIntFunction>(FindUniqueRegisteredMethod(image, "Difficulty"));
    if (result.get_level != nullptr && result.get_room != nullptr && result.get_stage != nullptr &&
        result.get_stage_type != nullptr && result.get_current_room_index != nullptr &&
        result.get_room_type != nullptr && result.get_game_frame_count != nullptr &&
        result.get_difficulty != nullptr) {
        result.flags |= isaac_lens::resolver_game_context;
    }
    result.get_room_entities = reinterpret_cast<GetRoomEntitiesFunction>(
        FindUniqueRegisteredMethod(image, "GetEntities"));
    // Entity identity is exposed as three read-only Lua properties in the
    // supported executable. Resolve their registered native getters instead
    // of relying on hardcoded object offsets; any ambiguity disables only the
    // inspector snapshot while the existing room controls remain available.
    result.get_entity_type = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "Type"));
    result.get_entity_variant = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "Variant"));
    result.get_entity_subtype = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "SubType"));
    result.get_alive_enemies_count = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetAliveEnemiesCount"));
    result.set_room_clear = reinterpret_cast<SetBoolFunction>(
        FindUniqueRegisteredMethod(image, "SetClear"));
    result.is_active_enemy = reinterpret_cast<IsActiveEnemyFunction>(
        FindUniqueRegisteredMethod(image, "IsActiveEnemy"));
    if (fixed_layout) result.kill_entity = reinterpret_cast<KillEntityFunction>(
        ResolvePinnedEntityKill(image));
    if (result.kill_entity == nullptr) {
        std::uintptr_t dynamic_kill = FindUniqueRegisteredMethodNear(image, "Kill", "Die", 256);
        if (dynamic_kill == 0) dynamic_kill = FindUniqueRegisteredMethodNear(image, "Kill", "Remove", 256);
        if (dynamic_kill == 0) dynamic_kill = FindUniqueRegisteredMethodNear(image, "Kill", "IsActiveEnemy", 512);
        if (dynamic_kill != 0 && HasPlainReturn(dynamic_kill, 512)) {
            result.kill_entity = reinterpret_cast<KillEntityFunction>(dynamic_kill);
        }
    }
    // RoomDescriptor::GetDoor(int slot) is a one-argument x86 member
    // function, so its native epilogue must clean exactly four bytes.  The
    // check is deliberately separate from the name resolver: a future build
    // may expose another GetDoor helper with a different ABI, and calling it
    // through the door-control path would corrupt the game thread stack.
    const std::uintptr_t get_door_match = FindUniqueRegisteredMethod(image, "GetDoor");
    if (get_door_match != 0 && HasX86StackCleanupReturn(get_door_match, 4)) {
        result.get_door = reinterpret_cast<GetDoorFunction>(get_door_match);
    }
    // IsOpen is useful for diagnostics but is ambiguous in this executable;
    // TryBlowOpen is the version-pinned writable route and returns a boolean
    // indicating whether the door accepted the request. Prefer the candidate
    // registered near GetDoor so a similarly named Lua helper cannot be used
    // as a GridEntity_Door member by accident.
    std::uintptr_t try_blow_open_match = FindUniqueRegisteredMethodNear(
        image, "TryBlowOpen", "GetDoor", 120);
    if (try_blow_open_match == 0) {
        try_blow_open_match = FindUniqueRegisteredMethod(image, "TryBlowOpen");
    }
    if (try_blow_open_match != 0 && HasX86StackCleanupReturn(try_blow_open_match, 8)) {
        result.try_blow_open = reinterpret_cast<TryBlowOpenFunction>(try_blow_open_match);
    }
    // Game::RerollLevelCollectibles() and Game::RerollLevelPickups(int seed)
    // are stable Lua registrations in Repentance+ 1.9.7.17. Keep both
    // bindings required so a partial/ambiguous resolution never exposes a
    // button that can reroll only half the requested floor state.
    result.reroll_level_collectibles = reinterpret_cast<RerollLevelCollectiblesFunction>(
        FindUniqueRegisteredMethod(image, "RerollLevelCollectibles"));
    result.reroll_level_pickups = reinterpret_cast<RerollLevelPickupsFunction>(
        FindUniqueRegisteredMethod(image, "RerollLevelPickups"));
    // Resolve the actual Console::RunCommand implementation used by the
    // game's own console.  The signature is version-pinned from the same
    // source shape used by REPENTOGON: RunCommand(std::string&,
    // std::string*, Entity_Player*) and a 0x0C callee cleanup.  We do not call
    // the higher-level Isaac.ExecuteCommand wrapper because it passes a null
    // player and is unsafe for an injected external caller.
    static constexpr std::uint8_t console_run_command_bytes[] = {
        0x55, 0x8B, 0xEC, 0x6A, 0xFF, 0x68, 0, 0, 0, 0,
        0x64, 0xA1, 0, 0, 0, 0, 0x50, 0x81, 0xEC, 0x3C,
        0x02, 0x00, 0x00, 0xA1, 0, 0, 0, 0, 0x33, 0xC5,
        0x89, 0x45, 0xF0, 0x53, 0x56, 0x57, 0x50, 0x8D,
        0x45, 0xF4, 0x64, 0xA3, 0, 0, 0, 0, 0x8B, 0xD9,
        0x89, 0x9D, 0xF8, 0xFD, 0xFF, 0xFF, 0x8B, 0x55,
        0x08, 0x8D, 0x8D, 0x10, 0xFE, 0xFF, 0xFF, 0x8B, 0x7D,
        0x10,
    };
    static constexpr char console_run_command_mask[] =
        "xxxxxx????xx????xxxxxxxx????xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx";
    std::uintptr_t console_run_command_match = FindUniquePattern(
        image, {console_run_command_bytes, console_run_command_mask,
                sizeof(console_run_command_bytes)});
    if (console_run_command_match == 0) {
        // Multi-version dynamic fallback (AB+ / Repentance 1.7.x / future Rep+):
        // trace the unique Console::RunCommand (ret 0x0C) callee inside Isaac.ExecuteCommand.
        const std::uintptr_t exec_cmd = FindUniqueRegisteredMethod(image, "ExecuteCommand");
        if (exec_cmd != 0 && IsReadableRange(reinterpret_cast<const void*>(exec_cmd), 256)) {
            const auto* code = reinterpret_cast<const std::uint8_t*>(exec_cmd);
            std::uintptr_t found_fn = 0;
            for (std::size_t pos = 16; pos + 5 <= 256; ++pos) {
                if (code[pos] != 0xE8) continue;
                std::int32_t rel = 0;
                std::memcpy(&rel, code + pos + 1, 4);
                const auto target = static_cast<std::uintptr_t>(
                    static_cast<std::intptr_t>(exec_cmd + pos + 5) + rel);
                if (!IsExecutableImageAddress(image, target)) continue;
                if (!HasX86StackCleanupReturn(target, 0x0C, 0x6000)) continue;
                // Confirm a Console member lea ecx, [reg + disp32] precedes this call.
                const std::size_t win = pos >= 64 ? pos - 64 : 0;
                bool has_console_lea = false;
                for (std::size_t s = win; s + 6 <= pos; ++s) {
                    if (code[s] == 0x8D && code[s + 1] >= 0x88 && code[s + 1] <= 0x8F && code[s + 1] != 0x8C) {
                        std::uint32_t disp = 0;
                        std::memcpy(&disp, code + s + 2, 4);
                        if (disp >= 0x1000u && disp <= 0x200000u && (disp & 3u) == 0) {
                            has_console_lea = true;
                            break;
                        }
                    }
                }
                if (!has_console_lea) continue;
                if (found_fn != 0 && found_fn != target) {
                    found_fn = 0;
                    break;
                }
                found_fn = target;
            }
            console_run_command_match = found_fn;
        }
    }
    if (console_run_command_match != 0 &&
        HasX86StackCleanupReturn(console_run_command_match, 0x0C, 0x6000)) {
        result.console_run_command = reinterpret_cast<ConsoleRunCommandFunction>(
            console_run_command_match);
        if (fixed_layout) {
            result.console_offset = 0x68D78;
        } else {
            result.console_offset = ResolveDynamicConsoleOffset(image, console_run_command_match);
        }
    }
    if (result.get_room_entities != nullptr && result.get_alive_enemies_count != nullptr &&
        result.set_room_clear != nullptr && result.is_active_enemy != nullptr &&
        result.kill_entity != nullptr) {
        result.flags |= isaac_lens::resolver_room_clear;
    }
    if (result.get_level != nullptr && result.get_current_room_desc != nullptr &&
        result.get_door != nullptr && result.try_blow_open != nullptr) {
        result.flags |= isaac_lens::resolver_room_doors;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_room != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_doors;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_level != nullptr && result.get_current_room_index != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_reset;
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_teleport;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_reroll;
    }
    // The command backend supplies only the previously failed actions. Keep
    // the existing readback requirements so an unsupported/partial build is
    // still disabled instead of presenting an unverifiable button.
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_room != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_clear;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_level != nullptr &&
        result.get_current_room_index != nullptr &&
        result.get_previous_room_index != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_previous;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_max_hearts != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_max_hearts;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0)
        result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_actions;
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_active_item != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_active_items;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_active_item != nullptr && result.get_active_charge != nullptr &&
        result.get_battery_charge != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_active_item_actions;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0 &&
        result.get_card != nullptr && result.get_pill != nullptr &&
        result.get_max_pocket_items != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_pocket_item_use;
    }
    if (result.console_run_command != nullptr && result.console_offset >= 0) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_broken_hearts;
        result.mutation_capabilities |= isaac_lens::mutation_capability_player_pickup_spawn;
    }
    // SpawnEntityDesc is the safest native route for a collectible pedestal:
    // the game itself performs entity configuration and pickup initialization.
    // The player position is read from the registered Entity::Position field;
    // if either binding is ambiguous, the capability stays disabled.
    result.spawn_entity_desc = reinterpret_cast<SpawnEntityDescFunction>(
        FindUniqueRegisteredMethod(image, "SpawnEntityDesc"));
    if (fixed_layout) result.spawn = reinterpret_cast<SpawnFunction>(ResolvePinnedGameSpawn(image));
    if (result.spawn == nullptr) {
        result.spawn = reinterpret_cast<SpawnFunction>(ResolveDynamicGameSpawn(image));
    }
    result.position_offset = FindUniqueRegisteredPropertyOffset(image, "Position");
    if (result.position_offset < 0) {
        result.position_offset = FindUniqueRegisteredPropertyOffsetNear(image, "Position", "Velocity", 128);
    }
    if (result.position_offset < 0) {
        // Repentance+ registers Entity::Position via getter/setter pair near "Velocity".
        // Extract the x/y float pair offset directly from Entity::GetPosition:
        //   mov edx, [ecx + disp_x]; mov ecx, [ecx + disp_x + 4]  (8B 91 <x> 8B 89 <x+4>)
        const std::uintptr_t pos_getter = FindUniqueRegisteredMethodNear(image, "Position", "Velocity", 128);
        if (pos_getter != 0 && IsReadableRange(reinterpret_cast<const void*>(pos_getter), 32)) {
            const auto* code = reinterpret_cast<const std::uint8_t*>(pos_getter);
            for (std::size_t i = 0; i + 12 <= 28; ++i) {
                if (code[i] == 0x8B && code[i + 1] == 0x91 &&
                    code[i + 6] == 0x8B && code[i + 7] == 0x89) {
                    std::uint32_t dx = 0, dy = 0;
                    std::memcpy(&dx, code + i + 2, 4);
                    std::memcpy(&dy, code + i + 8, 4);
                    if (dy == dx + 4u && dx >= 0x100u && dx <= 0x1000u && (dx & 3u) == 0) {
                        result.position_offset = static_cast<std::int32_t>(dx);
                        break;
                    }
                }
            }
        }
    }
    // Position is registered by several entity classes in Repentance+, so the
    // generic property resolver quite correctly rejects it as ambiguous.  The
    // supported 1.9.7.17 Entity layout has m_position at 0x294 (see the
    // version-pinned Lua decomp layout).  Keep the fallback behind the already
    // resolved SpawnEntityDesc binding and retain the readable/finite checks at
    // dispatch time; an unknown build therefore still fails closed in practice.
    if (fixed_layout && result.spawn != nullptr && result.position_offset < 0) {
        result.position_offset = 0x294;
    }
    if (result.spawn != nullptr && result.position_offset >= 0) {
        result.flags |= isaac_lens::resolver_spawn_entity_desc;
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_spawn;
        if (result.drop_pocket_item != nullptr && result.get_card != nullptr &&
            result.get_pill != nullptr && result.get_max_pocket_items != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_pocket_item_drop;
        }
        if (result.get_trinket != nullptr && result.get_max_trinkets != nullptr &&
            result.add_trinket != nullptr && result.try_remove_trinket != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_drop;
        }
    } else if (result.console_run_command != nullptr && result.console_offset >= 0 &&
               result.get_room != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_room_spawn;
    }
    result.has_weapon_type = reinterpret_cast<HasWeaponTypeFunction>(
        FindUniqueRegisteredMethod(image, "HasWeaponType"));
    result.is_sub_player = reinterpret_cast<GetBoolFunction>(
        FindUniqueRegisteredMethod(image, "IsSubPlayer"));
    result.is_coop_ghost = reinterpret_cast<GetBoolFunction>(
        FindUniqueRegisteredMethod(image, "IsCoopGhost"));
    result.get_extra_lives = reinterpret_cast<GetIntFunction>(
        FindUniqueRegisteredMethod(image, "GetExtraLives"));
    // GetExtraLives is resolved after the main mutation-capability pass
    // above, so publish the paired getter/setter capability here as well.
    // Keeping this check next to the combat resolver prevents the run-level
    // life control from remaining disabled even when both bindings resolved.
    if (result.get_extra_lives != nullptr && result.add_extra_lives != nullptr) {
        result.mutation_capabilities |= isaac_lens::mutation_capability_extra_lives;
    }
    result.can_fly_offset = FindUniqueRegisteredPropertyOffset(image, "CanFly");
    if (result.has_weapon_type != nullptr && result.is_sub_player != nullptr &&
        result.is_coop_ghost != nullptr && result.get_extra_lives != nullptr &&
        result.can_fly_offset >= 0) {
        result.flags |= isaac_lens::resolver_player_combat;
    }

    // Universal hidden-Lua fallback promotion & controller write-gate synchronization:
    // Whenever Console::RunCommand + console_offset is available, back every feature
    // whose native writer wasn't pinned on this build, and align legacy resolver_* bits
    // so RequiredResolverFlagForCommand never false-rejects an available capability.
    const bool can_lua = result.console_run_command != nullptr && result.console_offset >= 0;
    if (can_lua) {
        result.flags |= isaac_lens::resolver_get_collectible_num |
                        isaac_lens::resolver_add_collectible |
                        isaac_lens::resolver_remove_collectible |
                        isaac_lens::resolver_game_context |
                        isaac_lens::resolver_room_clear |
                        isaac_lens::resolver_room_doors |
                        isaac_lens::resolver_room_previous |
                        isaac_lens::resolver_room_change |
                        isaac_lens::resolver_add_resources;
        result.mutation_capabilities |= isaac_lens::mutation_capability_run_god_mode |
                                        isaac_lens::mutation_capability_coins |
                                        isaac_lens::mutation_capability_bombs |
                                        isaac_lens::mutation_capability_keys |
                                        isaac_lens::mutation_capability_max_hearts |
                                        isaac_lens::mutation_capability_active_items |
                                        isaac_lens::mutation_capability_broken_hearts |
                                        isaac_lens::mutation_capability_trinket_actions |
                                        isaac_lens::mutation_capability_player_pickup_spawn |
                                        isaac_lens::mutation_capability_room_doors |
                                        isaac_lens::mutation_capability_room_reset |
                                        isaac_lens::mutation_capability_room_teleport |
                                        isaac_lens::mutation_capability_room_reroll |
                                        isaac_lens::mutation_capability_room_clear |
                                        isaac_lens::mutation_capability_room_previous |
                                        isaac_lens::mutation_capability_room_spawn;
        if (result.get_hearts != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_red_hearts;
        }
        if (result.get_soul_hearts != nullptr && result.get_black_hearts != nullptr &&
            result.get_bone_hearts != nullptr && result.is_bone_heart != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_soul_black_layout;
        }
        if (result.get_bone_hearts != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_bone_hearts;
        }
        if (result.get_rotten_hearts != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_rotten_hearts;
        }
        if (result.get_active_charge != nullptr) {
            result.flags |= isaac_lens::resolver_set_active_charge;
            result.mutation_capabilities |= isaac_lens::mutation_capability_active_charge;
        }
        if (result.get_trinket != nullptr && result.get_max_trinkets != nullptr) {
            result.flags |= isaac_lens::resolver_trinket_mutation;
            result.mutation_capabilities |= isaac_lens::mutation_capability_trinket_layout |
                                            isaac_lens::mutation_capability_trinket_drop;
        }
        if (result.get_card != nullptr && result.get_pill != nullptr &&
            result.get_max_pocket_items != nullptr) {
            result.flags |= isaac_lens::resolver_card_pill_mutation;
            result.mutation_capabilities |= isaac_lens::mutation_capability_card_layout |
                                            isaac_lens::mutation_capability_pill_layout |
                                            isaac_lens::mutation_capability_pocket_item_drop;
        }
        if (result.get_extra_lives != nullptr) {
            result.mutation_capabilities |= isaac_lens::mutation_capability_extra_lives;
        }
        if (result.player_properties.complete()) {
            result.flags |= isaac_lens::resolver_player_properties;
            if (result.player_properties.move_speed >= 0) {
                result.mutation_capabilities |= isaac_lens::mutation_capability_run_speed;
            }
            result.mutation_capabilities |= isaac_lens::mutation_capability_run_properties;
        }
    }
    if ((result.mutation_capabilities & isaac_lens::mutation_capability_extra_lives) != 0) {
        result.flags |= isaac_lens::resolver_player_combat;
    }
    if ((result.mutation_capabilities &
         (isaac_lens::mutation_capability_max_hearts |
          isaac_lens::mutation_capability_active_items |
          isaac_lens::mutation_capability_broken_hearts)) != 0) {
        result.flags |= isaac_lens::resolver_player_properties;
    }
    if ((result.mutation_capabilities & isaac_lens::mutation_capability_room_clear) != 0) {
        result.flags |= isaac_lens::resolver_room_clear;
    }
    if ((result.mutation_capabilities & isaac_lens::mutation_capability_room_doors) != 0) {
        result.flags |= isaac_lens::resolver_room_doors;
    }
    if ((result.mutation_capabilities & isaac_lens::mutation_capability_room_previous) != 0) {
        result.flags |= isaac_lens::resolver_room_previous;
    }
    if ((result.mutation_capabilities &
         (isaac_lens::mutation_capability_room_reset |
          isaac_lens::mutation_capability_room_teleport |
          isaac_lens::mutation_capability_room_reroll |
          isaac_lens::mutation_capability_room_spawn)) != 0) {
        result.flags |= isaac_lens::resolver_room_change;
    }
    return result;
}

ResolvedGameApi ResolveGameApi() {
    return ResolveGameApiForImage(GetModuleHandleW(nullptr));
}

bool IsReadableRange(const void* address, std::size_t size) {
    if (address == nullptr || size == 0) {
        return false;
    }
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(address, &memory, sizeof(memory)) != sizeof(memory) || memory.State != MEM_COMMIT ||
        (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return false;
    }
    const auto begin = reinterpret_cast<std::uintptr_t>(address);
    const auto region_end = reinterpret_cast<std::uintptr_t>(memory.BaseAddress) + memory.RegionSize;
    return begin <= region_end && size <= region_end - begin;
}

bool IsWritableRange(void* address, std::size_t size) {
    if (address == nullptr || size == 0) return false;
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(address, &memory, sizeof(memory)) != sizeof(memory) ||
        memory.State != MEM_COMMIT || (memory.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
        return false;
    }
    const DWORD protection = memory.Protect & 0xFFu;
    if (protection != PAGE_READWRITE && protection != PAGE_WRITECOPY &&
        protection != PAGE_EXECUTE_READWRITE && protection != PAGE_EXECUTE_WRITECOPY) {
        return false;
    }
    const auto begin = reinterpret_cast<std::uintptr_t>(address);
    const auto region_end = reinterpret_cast<std::uintptr_t>(memory.BaseAddress) + memory.RegionSize;
    return begin <= region_end && size <= region_end - begin;
}

bool InvokeConsoleRunCommandProtected(const ResolvedGameApi& api,
                                      void* console,
                                      std::string& input,
                                      std::string& output,
                                      void* player) {
    if (api.console_run_command == nullptr || console == nullptr || player == nullptr) {
        return false;
    }
    __try {
        // The command is executed through the game's own Console object, with
        // a real player pointer.  Both strings use the process' MSVC runtime,
        // so long commands are supported without truncating them to SSO size.
        api.console_run_command(console, input, &output, player);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool InvokeInvisibleConsoleCommand(const ResolvedGameApi& api,
                                   void* game,
                                   void* player,
                                   const char* command,
                                   std::string& output) {
    output.clear();
    if (api.console_run_command == nullptr || api.console_offset < 0 || game == nullptr ||
        player == nullptr || command == nullptr || *command == '\0' ||
        std::strlen(command) > 4096) {
        return false;
    }
    auto* console = reinterpret_cast<void*>(
        reinterpret_cast<std::uintptr_t>(game) + static_cast<std::uintptr_t>(api.console_offset));
    const std::size_t console_bytes = api.repentance_basic ? 0x128 : 0x108;
    if (!IsReadableRange(console, console_bytes) || !IsWritableRange(console, console_bytes)) return false;
    std::string input(command);
    std::string native_output;
    // Old RunCommand stores the caller's output pointer at +124 and normally
    // clears it on return. Restore the previous pointer even on SEH failure.
    std::uintptr_t previous_output = 0;
    auto* output_slot = reinterpret_cast<std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(console)+0x124);
    if (api.repentance_basic) previous_output = *output_slot;
    const bool invoked = InvokeConsoleRunCommandProtected(api, console, input, native_output, player);
    if (api.repentance_basic) *output_slot = previous_output;
    if (!invoked) {
        return false;
    }
    output.swap(native_output);
    if (api.repentance_basic && (output.find("Error") != std::string::npos ||
        output.find("error") != std::string::npos || output.find("Unknown command") != std::string::npos)) return false;
    return true;
}

bool InvokeInvisibleConsoleCommandNoOutput(const ResolvedGameApi& api,
                                           void* game,
                                           void* player,
                                           const char* command) {
    std::string output;
    return InvokeInvisibleConsoleCommand(api, game, player, command, output);
}

bool InvokeInvisibleConsoleChangeRoom(const ResolvedGameApi& api,
                                      void* game,
                                      void* player,
                                      std::int32_t room_index) {
    const std::string command = "l Game():ChangeRoom(" + std::to_string(room_index) + ", -1)";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleReroll(const ResolvedGameApi& api,
                                  void* game,
                                  void* player,
                                  std::int32_t mode) {
    std::string command;
    if (mode == 0) {
        command = "l Game():RerollLevelCollectibles()";
    } else if (mode == 1) {
        command = "l Game():RerollLevelPickups(Random())";
    } else if (mode == 2) {
        command = "l Game():RerollLevelCollectibles(); Game():RerollLevelPickups(Random())";
    } else {
        return false;
    }
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleSetMaxHearts(const ResolvedGameApi& api,
                                        void* game,
                                        void* player,
                                        std::int32_t player_index,
                                        std::int32_t delta) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        delta < -4096 || delta > 4096) {
        return false;
    }
    const std::string command =
        "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then p:AddMaxHearts(" + std::to_string(delta) + ", true) end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleSetActiveItem(const ResolvedGameApi& api,
                                         void* game,
                                         void* player,
                                         std::int32_t player_index,
                                         std::int32_t item_id,
                                         std::int32_t slot) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        item_id < 0 || item_id > isaac_lens::kMaxSupportedCollectibleId ||
        slot < 0 || slot >= static_cast<std::int32_t>(isaac_lens::kActiveSlotCount)) {
        return false;
    }
    // 槽 2 为口袋主动槽（SetPocketActiveItem）；槽 0/1 为主槽/书包槽，通过 RemoveCollectible / AddCollectible 精确设置并补满初始充能
    std::string command;
    if (slot == 2) {
        command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
            "); if p then local cur=p:GetActiveItem(2); "
            "if " + std::to_string(item_id) + "==0 then if cur~=0 then p:RemoveCollectible(cur,false,2,true) end "
            "else pcall(function() p:SetPocketActiveItem(" + std::to_string(item_id) + ",2,true) end) end end";
    } else {
        command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
            "); if p then local s=" + std::to_string(slot) +
            "; local cur=p:GetActiveItem(s); if cur~=0 then p:RemoveCollectible(cur,false,s,true) end; "
            "if " + std::to_string(item_id) + ">0 then local cfg=Isaac.GetItemConfig():GetCollectible(" +
            std::to_string(item_id) + "); local ch=cfg and cfg.MaxCharges or 0; "
            "p:AddCollectible(" + std::to_string(item_id) + ",ch,true,s,0) end end";
    }
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleAddBrokenHearts(const ResolvedGameApi& api,
                                           void* game,
                                           void* player,
                                           std::int32_t player_index,
                                           std::int32_t quantity) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        quantity < 1 || quantity > 16) {
        return false;
    }
    // Broken hearts have no Pickup variant. Route the documented Player API
    // through the game's own hidden console object while keeping the console
    // window closed to the user.
    const std::string command =
        "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then p:AddBrokenHearts(" + std::to_string(quantity) + ") end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

int InvokeInvisibleConsoleSpawnFreePickup(const ResolvedGameApi& api,
                                          void* game,
                                          void* player,
                                          std::int32_t player_index,
                                          std::int32_t variant,
                                          std::int32_t subtype,
                                          std::int32_t quantity) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        quantity < 1 || quantity > 16) {
        return -1;
    }
    const std::string command =
        "l local g=Game(); local r=g:GetRoom(); local p=Isaac.GetPlayer(" +
        std::to_string(player_index) + "); local c=0; "
        "if p and r then for i=1," + std::to_string(quantity) + " do "
        "local pos=r:FindFreePickupSpawnPosition(p.Position,40,true); "
        "local s=Random(); if s==0 then s=1 end; "
        "if g:Spawn(5," + std::to_string(variant) + ",pos,Vector(0,0),nil," +
        std::to_string(subtype) + ",s) then c=c+1 end end end; print('ILSP:'..c)";
    std::string output;
    if (!InvokeInvisibleConsoleCommand(api, game, player, command.c_str(), output)) {
        return -1;
    }
    const std::size_t marker = output.rfind("ILSP:");
    int count = -1;
    if (marker == std::string::npos || sscanf_s(output.c_str() + marker, "ILSP:%d", &count) != 1) {
        return -1;
    }
    return count;
}

int InvokeInvisibleConsoleSpawnSafeEnemy(const ResolvedGameApi& api,
                                         void* game,
                                         void* player,
                                         std::int32_t player_index,
                                         std::int32_t type,
                                         std::int32_t variant,
                                         std::int32_t subtype,
                                         std::int32_t quantity,
                                         bool friendly) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        quantity < 1 || quantity > 16) {
        return -1;
    }
    // 朝房间中心方向拉开至少 140px 安全距离并按角度分散，再用 FindFreeTilePosition 避开墙体/障碍物，且 Spawner 传 nil；
    // friendly=true 时附加永久魅惑友军标记（Charmed + FLAG_FRIENDLY）帮玩家作战
    const std::string friendly_code = friendly
        ? "e:AddCharmed(EntityRef(p),-1); e:AddEntityFlags(EntityFlag.FLAG_FRIENDLY); "
        : "";
    const std::string command =
        "l local g=Game(); local r=g:GetRoom(); local p=Isaac.GetPlayer(" +
        std::to_string(player_index) + "); local c=0; "
        "if p and r then local dir=r:GetCenterPos()-p.Position; "
        "if dir:Length()<1 then dir=Vector(1,0) else dir=dir:Normalized() end; "
        "for i=0," + std::to_string(quantity - 1) + " do "
        "local ang=(i==0) and 0 or (((i%2==1) and 1 or -1)*math.ceil(i/2)*35); "
        "local want=p.Position+dir:Rotated(ang)*" + std::string(friendly ? "90" : "140") + "; "
        "local pos=r:FindFreeTilePosition(want,160); "
        "if not " + std::string(friendly ? "true" : "false") +
        " and pos:Distance(p.Position)<80 then pos=r:FindFreeTilePosition(r:GetCenterPos(),160) end; "
        "local s=Random(); if s==0 then s=1 end; "
        "local e=g:Spawn(" + std::to_string(type) + "," + std::to_string(variant) +
        ",pos,Vector(0,0),nil," + std::to_string(subtype) + ",s); "
        "if e then " + friendly_code + "c=c+1 end end end; print('ILSE:'..c)";
    std::string output;
    if (!InvokeInvisibleConsoleCommand(api, game, player, command.c_str(), output)) {
        return -1;
    }
    const std::size_t marker = output.rfind("ILSE:");
    int count = -1;
    if (marker == std::string::npos || sscanf_s(output.c_str() + marker, "ILSE:%d", &count) != 1) {
        return -1;
    }
    return count;
}

bool InvokeInvisibleConsoleSpawnPlayerPickup(const ResolvedGameApi& api,
                                             void* game,
                                             void* player,
                                             std::int32_t player_index,
                                             std::int32_t variant,
                                             std::int32_t subtype,
                                             std::int32_t quantity) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        !isaac_lens::IsSupportedPlayerPickupVariant(variant) ||
        (variant == 70 ? !isaac_lens::IsValidPillEffect(subtype) :
         variant == 300 ? !isaac_lens::IsValidCardValue(subtype) :
         subtype < 0 || subtype > 10000) ||
        quantity < 1 || quantity > 16) {
        return false;
    }
    const std::string spawn_subtype = variant == 70
        ? "Game():GetItemPool():GetPillColor(" + std::to_string(subtype) + ")"
        : std::to_string(subtype);
    const std::string min_q = (variant == 70 || variant == 300) ? "1" : "0";
    const std::string command =
        "l local g=Game(); local r=g:GetRoom(); local p=Isaac.GetPlayer(" +
        std::to_string(player_index) + "); if p and r then for i=1," +
        std::to_string(quantity) + " do local pos=r:FindFreePickupSpawnPosition(p.Position,40,true); "
        "local q=" + spawn_subtype + "; local s=Random(); if s==0 then s=1 end; "
        "if q and q>=" + min_q + " then g:Spawn(5," + std::to_string(variant) +
        ",pos,Vector(0,0),nil,q,s) end end end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleSetPillEffect(const ResolvedGameApi& api,
                                         void* game,
                                         void* player,
                                         std::int32_t player_index,
                                         std::int32_t effect,
                                         std::int32_t slot,
                                         std::int32_t capacity) {
    if (player_index < 0 || player_index >= static_cast<std::int32_t>(isaac_lens::kMaxPlayers) ||
        !isaac_lens::IsValidPillEffect(effect) || slot < 0 || slot >= capacity ||
        capacity < 1 || capacity > static_cast<std::int32_t>(isaac_lens::kPocketSlotCount)) {
        return false;
    }
    // The encyclopedia identifies pills by effect, while Player:GetPill and
    // Player:AddPill use the seed-specific visible colour. Resolve the effect
    // on the game thread, rebuild the two pocket slots in order, and let the
    // caller validate the resulting native layout afterwards.
    const std::string selected_slot = slot == 0
        ? "q0=e; c0=0;"
        : "q1=e; c1=0;";
    const std::string drop_slot_one = capacity >= 2
        ? "p:DropPocketItem(1,Vector(0,0));"
        : "";
    const std::string add_slot_one = capacity >= 2
        ? "if c1~=0 then p:AddCard(c1) elseif q1~=0 then p:AddPill(q1) end;"
        : "";
    const std::string command =
        "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then local c0=p:GetCard(0); local c1=p:GetCard(1); "
        "local q0=p:GetPill(0); local q1=p:GetPill(1); "
        "local e=Game():GetItemPool():GetPillColor(" + std::to_string(effect) +
        "); if e and e>=1 and e<=14 then " + selected_slot +
        drop_slot_one + "p:DropPocketItem(0,Vector(0,0));"
        "if c0~=0 then p:AddCard(c0) elseif q0~=0 then p:AddPill(q0) end;" +
        add_slot_one + " end end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool ReadPlayerPosition(const ResolvedGameApi& api, void* player, VectorNative& position) {
    if (player == nullptr || api.position_offset < 0) return false;
    const auto address = reinterpret_cast<const std::uint8_t*>(player) +
        static_cast<std::uintptr_t>(api.position_offset);
    if (!IsReadableRange(address, sizeof(position))) return false;
    std::memcpy(&position, address, sizeof(position));
    return std::isfinite(position.x) && std::isfinite(position.y) &&
        std::abs(position.x) < 10000.0f && std::abs(position.y) < 10000.0f;
}

bool InvokeInvisibleConsoleUseActive(const ResolvedGameApi& api, void* game, void* player,
                                     int player_index, int item_id, int slot) {
    // UseFlag=0（正常使用而非 USE_MIMIC=4），并在未自动消耗充能时补调 DischargeActiveItem
    const std::string command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then local s=" + std::to_string(slot) +
        "; local b=p:GetActiveCharge(s)+p:GetBatteryCharge(s); p:UseActiveItem(" +
        std::to_string(item_id) + ",0,s,0); "
        "if p:GetActiveItem(s)==" + std::to_string(item_id) +
        " and b>0 and (p:GetActiveCharge(s)+p:GetBatteryCharge(s))>=b then "
        "p:DischargeActiveItem(s) end end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleFullCharge(const ResolvedGameApi& api, void* game, void* player,
                                      int player_index, int slot) {
    const std::string command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then p:FullCharge(" + std::to_string(slot) + ",true) end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleUseCard(const ResolvedGameApi& api, void* game, void* player,
                                   int player_index, int card, int slot) {
    // 先消耗对应槽位的卡牌再以 UseFlags=0 触发效果，避免卡牌滞留手里并满足回读校验
    const std::string command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then local s=" + std::to_string(slot) +
        "; if p:GetCard(s)==" + std::to_string(card) +
        " then p:SetCard(s,0); p:UseCard(" + std::to_string(card) + ",0) end end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeInvisibleConsoleUsePill(const ResolvedGameApi& api, void* game, void* player,
                                   int player_index, int pill, int slot) {
    // 先消耗对应槽位的胶囊再以 UseFlags=0 触发效果
    const std::string command = "l local p=Isaac.GetPlayer(" + std::to_string(player_index) +
        "); if p then local s=" + std::to_string(slot) + "; local c=" + std::to_string(pill) +
        "; local e=Game():GetItemPool():GetPillEffect(c,p); "
        "if e and p:GetPill(s)==c then p:SetPill(s,0); p:UsePill(e,c,0) end end";
    return InvokeInvisibleConsoleCommandNoOutput(api, game, player, command.c_str());
}

bool InvokeChangeRoom(const ResolvedGameApi& api, void* game, void* level,
                      std::int32_t room_index, std::int32_t dimension) {
    bool invoked = false;
    if (api.change_room != nullptr && game != nullptr) {
        __try {
            api.change_room(game, room_index, dimension);
            invoked = true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            invoked = false;
        }
    }
    // Level::ChangeRoom is a lower-level fallback. It is only populated after
    // the resolver has found exactly one second executable ChangeRoom
    // candidate with the same x86 stack cleanup, so a wrapper exception does
    // not force the feature off when the underlying implementation is usable.
    if (!invoked && api.change_room_level != nullptr && level != nullptr) {
        __try {
            api.change_room_level(level, room_index, dimension);
            invoked = true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            invoked = false;
        }
    }
    return invoked;
}

void* TryGetCurrentRoomDesc(const ResolvedGameApi& api, void* level, void* game) {
    if (api.get_current_room_desc == nullptr) return nullptr;
    void* descriptor = nullptr;
    if (level != nullptr) {
        __try {
            descriptor = api.get_current_room_desc(level);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            descriptor = nullptr;
        }
    }
    // Some builds register this getter on Game instead of Level. Keep the
    // fallback local and read-only so a mismatched receiver cannot unwind the
    // whole command dispatcher.
    if (descriptor == nullptr && game != nullptr && game != level) {
        __try {
            descriptor = api.get_current_room_desc(game);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            descriptor = nullptr;
        }
    }
    return descriptor;
}

void* TryGetDoor(const ResolvedGameApi& api, void* descriptor, int slot) {
    if (api.get_door == nullptr || descriptor == nullptr || slot < 0 || slot >= 8) {
        return nullptr;
    }
    __try {
        return api.get_door(descriptor, slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool TryBlowOpenDoor(const ResolvedGameApi& api, void* door, void* source) {
    if (api.try_blow_open == nullptr || door == nullptr) return false;
    __try {
        return api.try_blow_open(door, true, source);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ReadRoomEntityPointers(void* room, const ResolvedGameApi& api,
                            void** entities, std::size_t capacity,
                            std::size_t& count) {
    count = 0;
    if (entities == nullptr || capacity == 0) return false;
    if (room == nullptr || api.get_room_entities == nullptr) return false;
    void* list_address = api.get_room_entities(room);
    if (list_address == nullptr || !IsReadableRange(list_address, sizeof(EntityListNative))) {
        return false;
    }
    const auto list = *reinterpret_cast<const EntityListNative*>(list_address);
    // A room normally has far fewer entities; these bounds prevent a bad
    // pointer or a corrupted container from turning into an unbounded scan.
    if (list.size > 2048 || list.capacity < list.size ||
        list.capacity > 65536 || (list.size != 0 && list.data == 0)) {
        return false;
    }
    if (list.size == 0) return true;
    const auto bytes = static_cast<std::size_t>(list.size) * sizeof(std::uintptr_t);
    if (!IsReadableRange(reinterpret_cast<void*>(list.data), bytes)) return false;
    const auto* pointers = reinterpret_cast<const std::uintptr_t*>(list.data);
    // Per-snapshot stack-allocated region cache: avoids hundreds of repeated
    // VirtualQuery kernel transitions across entities residing in the same
    // committed heap regions while keeping zero cross-frame stale state.
    struct ValidRegion {
        std::uintptr_t begin = 0;
        std::uintptr_t end = 0;
    };
    std::array<ValidRegion, 8> region_cache{};
    std::size_t cache_cursor = 0;
    const auto is_readable_entity = [&](std::uintptr_t address) -> bool {
        for (const auto& region : region_cache) {
            if (region.end > region.begin &&
                address >= region.begin &&
                sizeof(std::uintptr_t) <= region.end - address) {
                return true;
            }
        }
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<const void*>(address), &mbi, sizeof(mbi)) != sizeof(mbi) ||
            mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) {
            return false;
        }
        const auto reg_begin = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const auto reg_end = reg_begin + mbi.RegionSize;
        if (address < reg_begin || address > reg_end ||
            sizeof(std::uintptr_t) > reg_end - address) {
            return false;
        }
        region_cache[cache_cursor] = {reg_begin, reg_end};
        cache_cursor = (cache_cursor + 1) & (region_cache.size() - 1);
        return true;
    };
    for (std::uint32_t index = 0; index < list.size; ++index) {
        const std::uintptr_t entity = pointers[index];
        if (entity == 0 || !is_readable_entity(entity)) {
            continue;
        }
        if (count >= capacity) return false;
        entities[count++] = reinterpret_cast<void*>(entity);
    }
    return true;
}

bool ReadRoomEntityIdentity(void* entity, const ResolvedGameApi& api,
                            isaac_lens::RoomEntityStack& identity) {
    if (entity == nullptr || api.get_entity_type == nullptr ||
        api.get_entity_variant == nullptr || api.get_entity_subtype == nullptr) {
        return false;
    }
    __try {
        identity.type = api.get_entity_type(entity);
        identity.variant = api.get_entity_variant(entity);
        identity.subtype = api.get_entity_subtype(entity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    identity.count = 1;
    return identity.type >= 0 && identity.type <= 100000 &&
        identity.variant >= 0 && identity.variant <= 100000 &&
        identity.subtype >= 0 && identity.subtype <= 1000000;
}

void CaptureRoomEntities(isaac_lens::GameStatePacket& state,
                         const ResolvedGameApi& api, void* room) {
    if (room == nullptr || api.get_room_entities == nullptr ||
        api.get_entity_type == nullptr || api.get_entity_variant == nullptr ||
        api.get_entity_subtype == nullptr) {
        return;
    }
    std::array<void*, 2048> pointers{};
    std::size_t pointer_count = 0;
    if (!ReadRoomEntityPointers(room, api, pointers.data(), pointers.size(), pointer_count)) {
        return;
    }

    std::vector<isaac_lens::RoomEntityStack> grouped;
    grouped.reserve((std::min)(pointer_count, static_cast<std::size_t>(128)));
    std::uint32_t accepted_count = 0;
    for (std::size_t index = 0; index < pointer_count; ++index) {
        isaac_lens::RoomEntityStack identity{};
        if (!ReadRoomEntityIdentity(pointers[index], api, identity)) continue;
        ++accepted_count;
        const auto found = std::find_if(grouped.begin(), grouped.end(),
            [&identity](const isaac_lens::RoomEntityStack& row) {
                return row.type == identity.type && row.variant == identity.variant &&
                    row.subtype == identity.subtype;
            });
        if (found == grouped.end()) grouped.push_back(identity);
        else ++found->count;
    }
    std::sort(grouped.begin(), grouped.end(),
        [](const isaac_lens::RoomEntityStack& left,
           const isaac_lens::RoomEntityStack& right) {
            if (left.type != right.type) return left.type < right.type;
            if (left.variant != right.variant) return left.variant < right.variant;
            return left.subtype < right.subtype;
        });
    state.total_room_entities = accepted_count;
    state.total_room_entity_types = static_cast<std::uint32_t>(grouped.size());
    state.reported_room_entity_count = static_cast<std::uint32_t>((std::min)(
        grouped.size(), static_cast<std::size_t>(isaac_lens::kMaxReportedRoomEntityTypes)));
    for (std::uint32_t index = 0; index < state.reported_room_entity_count; ++index)
        state.room_entities[index] = grouped[index];
    state.context_flags |= isaac_lens::game_context_room_entities;
}

bool ReadPlayerFloat(void* player, std::int32_t field_offset, float& value) {
    if (player == nullptr || field_offset < 0) return false;
    const auto address = reinterpret_cast<std::uintptr_t>(player) +
        static_cast<std::uintptr_t>(field_offset);
    if (!IsReadableRange(reinterpret_cast<void*>(address), sizeof(float))) return false;
    __try {
        const float candidate = *reinterpret_cast<const float*>(address);
        if (!std::isfinite(candidate) || candidate < -100000.0f || candidate > 100000.0f) return false;
        value = candidate;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WritePlayerFloat(void* player, std::int32_t field_offset, float value) {
    if (player == nullptr || field_offset < 0 || !std::isfinite(value)) return false;
    const auto address = reinterpret_cast<std::uintptr_t>(player) +
        static_cast<std::uintptr_t>(field_offset);
    if (!IsWritableRange(reinterpret_cast<void*>(address), sizeof(float))) return false;
    __try {
        *reinterpret_cast<float*>(address) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PropertyKindForMutation(std::int32_t mutation, DirectPropertyKind& kind) {
    switch (mutation) {
    case isaac_lens::mutation_damage: kind = DirectPropertyKind::damage; return true;
    case isaac_lens::mutation_fire_rate: kind = DirectPropertyKind::fire_rate; return true;
    case isaac_lens::mutation_range: kind = DirectPropertyKind::range; return true;
    case isaac_lens::mutation_shot_speed: kind = DirectPropertyKind::shot_speed; return true;
    case isaac_lens::mutation_luck: kind = DirectPropertyKind::luck; return true;
    default: return false;
    }
}

std::int32_t PropertyOffset(const ResolvedGameApi& api, DirectPropertyKind kind) {
    switch (kind) {
    case DirectPropertyKind::damage: return api.player_properties.damage;
    case DirectPropertyKind::fire_rate: return api.player_properties.max_fire_delay;
    case DirectPropertyKind::range: return api.player_properties.tear_range;
    case DirectPropertyKind::shot_speed: return api.player_properties.shot_speed;
    case DirectPropertyKind::luck: return api.player_properties.luck;
    case DirectPropertyKind::move_speed: return api.player_properties.move_speed;
    default: return -1;
    }
}

#include "property_units.inl"

#include "native_property_backend.inl"

bool ReadPlayerInt(void* player, std::int32_t field_offset, std::int32_t& value) {
    if (player == nullptr || field_offset < 0) return false;
    const auto address = reinterpret_cast<std::uintptr_t>(player) +
        static_cast<std::uintptr_t>(field_offset);
    if (!IsReadableRange(reinterpret_cast<void*>(address), sizeof(std::int32_t))) return false;
    __try {
        const std::int32_t candidate = *reinterpret_cast<const std::int32_t*>(address);
        if (candidate < -100000000 || candidate > 100000000) return false;
        value = candidate;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool WritePlayerInt(void* player, std::int32_t field_offset, std::int32_t value) {
    if (player == nullptr || field_offset < 0 || value < -100000000 || value > 100000000) {
        return false;
    }
    const auto address = reinterpret_cast<std::uintptr_t>(player) +
        static_cast<std::uintptr_t>(field_offset);
    if (!IsWritableRange(reinterpret_cast<void*>(address), sizeof(std::int32_t))) return false;
    __try {
        *reinterpret_cast<std::int32_t*>(address) = value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void ClearGodModeOverrideRecords() {
    g_god_mode_override = {};
}

bool ReadNativeGodModeFlag(const ResolvedGameApi& api, void* game, bool& enabled) {
    if (!game || !api.get_game_debug_flag || !api.game_global ||
        api.game_debug_flags_offset < 0) return false;
    const auto field = reinterpret_cast<std::uintptr_t>(game) +
        static_cast<std::uintptr_t>(api.game_debug_flags_offset);
    if (!IsReadableRange(reinterpret_cast<const void*>(field), sizeof(std::uint32_t))) return false;
    __try {
        if (*api.game_global != reinterpret_cast<std::uintptr_t>(game)) return false;
        enabled = api.get_game_debug_flag(game, kGodModeDebugFlagIndex);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool SetNativeGodModeFlag(const ResolvedGameApi& api, void* game,
                          bool desired, bool& observed) {
    observed = false;
    if (!api.toggle_game_debug_flag || api.game_debug_flags_offset < 0) return false;
    const auto field = reinterpret_cast<std::uintptr_t>(game) +
        static_cast<std::uintptr_t>(api.game_debug_flags_offset);
    if (!IsWritableRange(reinterpret_cast<void*>(field), sizeof(std::uint32_t)) ||
        !ReadNativeGodModeFlag(api, game, observed)) return false;
    if (observed == desired) return true;
    __try {
        api.toggle_game_debug_flag(game, kGodModeDebugFlagIndex);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return ReadNativeGodModeFlag(api, game, observed) && observed == desired;
}

void UpdateGodModeOverrideContext(const ResolvedGameApi& api, std::uintptr_t game,
                                   std::uintptr_t players_begin, std::size_t player_count) {
    const bool has_native = api.get_game_debug_flag && api.toggle_game_debug_flag;
    if (!has_native && !HasLuaConsole(api)) {
        ClearGodModeOverrideRecords();
        return;
    }
    if (game == 0 || players_begin == 0 || player_count == 0 ||
        player_count > isaac_lens::kMaxPlayers ||
        !IsReadableRange(reinterpret_cast<void*>(players_begin),
                         player_count * sizeof(std::uintptr_t))) {
        RestoreAllGodModeOverrides(api);
        return;
    }
    if (!g_god_mode_override.active) return;
    if (g_god_mode_override.game != game) {
        ClearGodModeOverrideRecords();
        return;
    }
    if (has_native) {
        bool enabled = false;
        if (!ReadNativeGodModeFlag(api, reinterpret_cast<void*>(game), enabled)) {
            ClearGodModeOverrideRecords();
        } else if (!enabled) {
            bool observed = false;
            if (!SetNativeGodModeFlag(api, reinterpret_cast<void*>(game), true, observed)) {
                ClearGodModeOverrideRecords();
            }
        }
    }
}

bool RestoreAllGodModeOverrides(const ResolvedGameApi& api) {
    if (!g_god_mode_override.active) return true;
    if (!api.game_global ||
        !IsReadableRange(api.game_global, sizeof(std::uintptr_t))) return false;
    std::uintptr_t current_game = 0;
    __try {
        current_game = *api.game_global;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (current_game != g_god_mode_override.game || current_game == 0) {
        ClearGodModeOverrideRecords();
        return true;
    }
    if (api.get_game_debug_flag && api.toggle_game_debug_flag) {
        bool observed = false;
        if (!SetNativeGodModeFlag(api, reinterpret_cast<void*>(current_game),
                                  g_god_mode_override.original_enabled, observed)) return false;
    } else if (HasLuaConsole(api) && api.players_offset &&
               IsReadableRange(reinterpret_cast<void*>(current_game + api.players_offset), 8)) {
        const auto first = *reinterpret_cast<std::uintptr_t*>(current_game + api.players_offset);
        const auto last = *reinterpret_cast<std::uintptr_t*>(current_game + api.players_offset + 4);
        if (last > first && IsReadableRange(reinterpret_cast<void*>(first), sizeof(std::uintptr_t))) {
            void* p0 = *reinterpret_cast<void**>(first);
            bool observed = false;
            if (p0) SetConsoleGodModeFlag(api, reinterpret_cast<void*>(current_game),
                                          p0, g_god_mode_override.original_enabled, observed);
        }
    }
    ClearGodModeOverrideRecords();
    return true;
}

bool ReadPlayerBool(void* player, std::int32_t field_offset, bool& value) {
    if (player == nullptr || field_offset < 0) return false;
    const auto address = reinterpret_cast<std::uintptr_t>(player) +
        static_cast<std::uintptr_t>(field_offset);
    if (!IsReadableRange(reinterpret_cast<void*>(address), sizeof(std::uint8_t))) return false;
    __try {
        const std::uint8_t candidate = *reinterpret_cast<const std::uint8_t*>(address);
        if (candidate > 1) return false;
        value = candidate != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void CapturePlayerTypes(isaac_lens::GameStatePacket& state, const ResolvedGameApi& api,
                        std::uintptr_t players_begin, std::size_t player_count) {
    if (players_begin == 0 || player_count > isaac_lens::kMaxPlayers) return;
    for (std::size_t index = 0; index < player_count; ++index) {
        const std::uintptr_t player = *reinterpret_cast<const std::uintptr_t*>(
            players_begin + index * sizeof(std::uintptr_t));
        if (player == 0) continue;
        auto& player_state = state.players[index];
        __try {
            if (api.get_player_type != nullptr) {
                const int player_type = api.get_player_type(reinterpret_cast<void*>(player));
                if (player_type >= 0 && player_type <= 4096) {
                    player_state.flags |= isaac_lens::player_state_type;
                    player_state.player_type = player_type;
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            RecordReadFailure(isaac_lens::runtime_read_type, GetExceptionCode());
        }
        player_state.property_pin_mask = NativePropertyPinMask(reinterpret_cast<void*>(player));
        const bool ab_plus_no_rotten = (api.max_collectible_id == 552 && api.get_rotten_hearts == nullptr);
        const bool health_methods = api.get_hearts != nullptr && api.get_max_hearts != nullptr &&
            api.get_soul_hearts != nullptr && api.get_black_hearts != nullptr &&
            api.get_bone_hearts != nullptr && (api.get_rotten_hearts != nullptr || ab_plus_no_rotten);
        __try { if (health_methods) {
            player_state.hearts = api.get_hearts(reinterpret_cast<void*>(player));
            player_state.max_hearts = api.get_max_hearts(reinterpret_cast<void*>(player));
            player_state.soul_hearts = api.get_soul_hearts(reinterpret_cast<void*>(player));
            player_state.black_heart_mask = static_cast<std::uint32_t>(
                api.get_black_hearts(reinterpret_cast<void*>(player)));
            player_state.black_hearts = CountBlackHeartHalfUnits(
                player_state.black_heart_mask, player_state.soul_hearts);
            player_state.bone_hearts = api.get_bone_hearts(reinterpret_cast<void*>(player));
            const bool bone_layout_valid = ReadBoneHeartMask(
                reinterpret_cast<void*>(player), api, player_state.soul_hearts,
                player_state.bone_hearts, player_state.bone_heart_mask);
            player_state.rotten_hearts = api.get_rotten_hearts != nullptr
                ? api.get_rotten_hearts(reinterpret_cast<void*>(player)) : 0;
            if (player_state.hearts >= 0 && player_state.hearts <= 4096 &&
                player_state.max_hearts >= 0 && player_state.max_hearts <= 4096 &&
                player_state.soul_hearts >= 0 && player_state.soul_hearts <= 64 &&
                player_state.black_hearts >= 0 && player_state.black_hearts <= 4096 &&
                player_state.bone_hearts >= 0 && player_state.bone_hearts <= 4096 &&
                player_state.rotten_hearts >= 0 && player_state.rotten_hearts <= 4096) {
                player_state.flags |= isaac_lens::player_state_health;
                if (bone_layout_valid && isaac_lens::health_layout::RedValid(
                        player_state.hearts, player_state.rotten_hearts) &&
                    isaac_lens::health_layout::NonRedValid(player_state.soul_hearts,
                        player_state.black_heart_mask, player_state.bone_heart_mask)) {
                    player_state.flags |= isaac_lens::player_state_health_layout;
                }
            }
        }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            player_state.flags &= ~(isaac_lens::player_state_health | isaac_lens::player_state_health_layout);
            RecordReadFailure(isaac_lens::runtime_read_health, GetExceptionCode());
        }
        const bool resource_methods = api.get_num_coins != nullptr && api.get_num_bombs != nullptr &&
            api.get_num_keys != nullptr;
        __try { if (resource_methods) {
            player_state.coins = api.get_num_coins(reinterpret_cast<void*>(player));
            player_state.bombs = api.get_num_bombs(reinterpret_cast<void*>(player));
            player_state.keys = api.get_num_keys(reinterpret_cast<void*>(player));
            if (player_state.coins >= 0 && player_state.coins <= 9999 &&
                player_state.bombs >= 0 && player_state.bombs <= 9999 &&
                player_state.keys >= 0 && player_state.keys <= 9999) {
                player_state.flags |= isaac_lens::player_state_resources;
            }
        }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            player_state.flags &= ~isaac_lens::player_state_resources;
            RecordReadFailure(isaac_lens::runtime_read_resources, GetExceptionCode());
        }
        __try { if (api.player_properties.complete()) {
            float damage = 0.0f;
            float move_speed = 0.0f;
            float tear_range = 0.0f;
            float tear_height = 0.0f;
            float shot_speed = 0.0f;
            float max_fire_delay = 0.0f;
            float tear_falling_speed = 0.0f;
            float luck = 0.0f;
            // The controller displays five live properties.  Read those as a
            // required group; the two auxiliary tear fields are optional and
            // should never turn a valid game snapshot into an all-unknown row.
            const bool properties_read =
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.damage, damage) &&
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.move_speed, move_speed) &&
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.tear_range, tear_range) &&
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.shot_speed, shot_speed) &&
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.max_fire_delay, max_fire_delay) &&
                ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.luck, luck);
            if (properties_read) {
                player_state.damage = damage;
                player_state.move_speed = move_speed;
                player_state.tear_range = tear_range;
                player_state.shot_speed = shot_speed;
                player_state.max_fire_delay = max_fire_delay;
                player_state.luck = luck;
                // Keep optional fields harmless and finite for the packet
                // validator.  They are not used by the editable rows.
                if (!ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.tear_height, tear_height)) {
                    tear_height = 0.0f;
                }
                if (!ReadPlayerFloat(reinterpret_cast<void*>(player), api.player_properties.tear_falling_speed, tear_falling_speed)) {
                    tear_falling_speed = 0.0f;
                }
                player_state.tear_height = tear_height;
                player_state.tear_falling_speed = tear_falling_speed;
                player_state.flags |= isaac_lens::player_state_properties;
            }
        }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            player_state.flags &= ~isaac_lens::player_state_properties;
            RecordReadFailure(isaac_lens::runtime_read_properties, GetExceptionCode());
        }
        // Active/pocket accessors and trinket accessors are resolved
        // independently.  A build can expose a usable active/card/pill API
        // while the trinket registration is ambiguous; that must not blank
        // every equipment row in the controller.
        const bool slot_methods = api.get_active_item != nullptr && api.get_active_charge != nullptr &&
            api.get_battery_charge != nullptr && api.get_card != nullptr && api.get_pill != nullptr;
        __try { if (slot_methods) {
            bool slots_valid = true;
            for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot) {
                player_state.active_items[slot] = api.get_active_item(
                    reinterpret_cast<void*>(player), static_cast<int>(slot));
                player_state.active_charges[slot] = api.get_active_charge(
                    reinterpret_cast<void*>(player), static_cast<int>(slot));
                player_state.battery_charges[slot] = api.get_battery_charge(
                    reinterpret_cast<void*>(player), static_cast<int>(slot));
                // Lua slot accessors use -1 for an empty/unavailable slot in
                // some Repentance+ builds.  The game's empty value is 0 and
                // is what the mutation protocol and UI already use.
                if (player_state.active_items[slot] == -1) player_state.active_items[slot] = 0;
                if (player_state.active_charges[slot] == -1) player_state.active_charges[slot] = 0;
                if (player_state.battery_charges[slot] == -1) player_state.battery_charges[slot] = 0;
                slots_valid = slots_valid && player_state.active_items[slot] >= 0 &&
                    player_state.active_items[slot] <= static_cast<int>(isaac_lens::kMaxCollectibleTypes) &&
                    player_state.active_charges[slot] >= 0 && player_state.active_charges[slot] <= 9999 &&
                    player_state.battery_charges[slot] >= 0 && player_state.battery_charges[slot] <= 9999;
            }
            for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
                player_state.cards[slot] = api.get_card(
                    reinterpret_cast<void*>(player), static_cast<int>(slot));
                player_state.pills[slot] = api.get_pill(
                    reinterpret_cast<void*>(player), static_cast<int>(slot));
                if (player_state.cards[slot] == -1) player_state.cards[slot] = 0;
                if (player_state.pills[slot] == -1) player_state.pills[slot] = 0;
                slots_valid = slots_valid && player_state.cards[slot] >= 0 && player_state.cards[slot] <= 4096 &&
                    player_state.pills[slot] >= 0 && player_state.pills[slot] <= 4096;
            }
            if (api.get_trinket != nullptr) {
                for (std::size_t slot = 0; slot < isaac_lens::kTrinketSlotCount; ++slot) {
                    player_state.trinkets[slot] = api.get_trinket(
                        reinterpret_cast<void*>(player), static_cast<int>(slot));
                    if (player_state.trinkets[slot] == -1) player_state.trinkets[slot] = 0;
                    slots_valid = slots_valid &&
                        isaac_lens::IsValidTrinketValue(player_state.trinkets[slot]);
                }
            }
            if (slots_valid) player_state.flags |= isaac_lens::player_state_slots;
        }
        int trinket_slot_zero = -1;
        int trinket_slot_one = -1;
        int trinket_capacity = -1;
        if (ReadTrinketLayout(reinterpret_cast<void*>(player), api,
                              trinket_slot_zero, trinket_slot_one, trinket_capacity)) {
            player_state.trinkets[0] = trinket_slot_zero;
            player_state.trinkets[1] = trinket_slot_one;
            player_state.max_trinkets = trinket_capacity;
            player_state.flags |= isaac_lens::player_state_trinket_capacity;
        }
        if (api.get_max_pocket_items != nullptr) {
            const int pocket_capacity = api.get_max_pocket_items(reinterpret_cast<void*>(player));
            if (pocket_capacity >= 1 &&
                pocket_capacity <= static_cast<int>(isaac_lens::kPocketSlotCount)) {
                player_state.max_pocket_items = pocket_capacity;
                player_state.flags |= isaac_lens::player_state_pocket_capacity;
            }
        }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            player_state.flags &= ~(isaac_lens::player_state_slots | isaac_lens::player_state_trinket_capacity |
                                    isaac_lens::player_state_pocket_capacity);
            RecordReadFailure(isaac_lens::runtime_read_slots, GetExceptionCode());
        }
        const bool combat_methods = api.has_weapon_type != nullptr && api.is_sub_player != nullptr &&
            api.is_coop_ghost != nullptr && api.get_extra_lives != nullptr && api.can_fly_offset >= 0;
        __try { if (combat_methods) {
            std::uint32_t weapon_mask = 0;
            for (int weapon_type = 1; weapon_type <= 16; ++weapon_type) {
                if (api.has_weapon_type(reinterpret_cast<void*>(player), weapon_type)) {
                    weapon_mask |= 1u << static_cast<unsigned int>(weapon_type - 1);
                }
            }
            bool can_fly = false;
            const bool can_fly_read = ReadPlayerBool(
                reinterpret_cast<void*>(player), api.can_fly_offset, can_fly);
            const bool sub_player = api.is_sub_player(reinterpret_cast<void*>(player));
            const bool coop_ghost = api.is_coop_ghost(reinterpret_cast<void*>(player));
            const int extra_lives = api.get_extra_lives(reinterpret_cast<void*>(player));
            if (can_fly_read && extra_lives >= 0 && extra_lives <= 1000) {
                player_state.weapon_type_mask = weapon_mask;
                player_state.combat_flags =
                    (can_fly ? isaac_lens::player_combat_can_fly : 0u) |
                    (sub_player ? isaac_lens::player_combat_sub_player : 0u) |
                    (coop_ghost ? isaac_lens::player_combat_coop_ghost : 0u);
                player_state.extra_lives = extra_lives;
                player_state.flags |= isaac_lens::player_state_combat;
            }
        } } __except (EXCEPTION_EXECUTE_HANDLER) {
            player_state.flags &= ~isaac_lens::player_state_combat;
            RecordReadFailure(isaac_lens::runtime_read_combat, GetExceptionCode());
        }
    }
}

void CaptureGameContext(isaac_lens::GameStatePacket& state, const ResolvedGameApi& api, void* game) {
    if (game == nullptr) return;
    if (api.get_difficulty != nullptr && api.get_game_frame_count != nullptr) {
        const int difficulty = api.get_difficulty(game);
        const int frame_count = api.get_game_frame_count(game);
        if (difficulty >= 0 && difficulty <= 100 && frame_count >= 0) {
            state.difficulty = difficulty;
            state.frame_count = static_cast<std::uint32_t>(frame_count);
            state.context_flags |= isaac_lens::game_context_difficulty_time;
        }
    }
    if (api.get_level == nullptr || api.get_room == nullptr || api.get_stage == nullptr ||
        api.get_stage_type == nullptr || api.get_current_room_index == nullptr ||
        api.get_room_type == nullptr) {
        return;
    }
    void* level = api.get_level(game);
    void* room = api.get_room(game);
    if (level == nullptr || room == nullptr) return;
    if (api.get_alive_enemies_count != nullptr) {
        const int alive = api.get_alive_enemies_count(room);
        if (alive >= 0 && alive <= 2048) {
            state.alive_enemies = alive;
            state.context_flags |= isaac_lens::game_context_alive_enemies;
        }
    }
    CaptureRoomEntities(state, api, room);
    const int stage = api.get_stage(level);
    const int stage_type = api.get_stage_type(level);
    const int room_index = api.get_current_room_index(level);
    if (api.get_previous_room_index != nullptr) {
        const int previous_room_index = api.get_previous_room_index(level);
        if (previous_room_index >= -20 && previous_room_index <= 168) {
            state.previous_room_index = previous_room_index;
            state.context_flags |= isaac_lens::game_context_previous_room;
        }
    }
    const int room_type = api.get_room_type(room);
    if (stage < 0 || stage > 100 || stage_type < -10 || stage_type > 100 ||
        room_index < -20 || room_index > 168 || room_type < 0 || room_type > 1000) {
        return;
    }
    state.stage = stage;
    state.stage_type = stage_type;
    state.room_index = room_index;
    state.room_type = room_type;
    state.context_flags |= isaac_lens::game_context_floor_room;
}

void CaptureSmeltedTrinkets(const ResolvedGameApi& api, void* game, void* player,
                           isaac_lens::GameStatePacket& state, bool allow_refresh) {
    struct Cached {
        void* game = nullptr;
        void* player = nullptr;
        ULONGLONG tick = 0;
        std::uint32_t frame = 0;
        bool frame_valid = false;
        bool stale = false;
        std::uint64_t generation = 0;
        std::uint64_t attempted_revision = 0;
        std::uint64_t sampled_revision = 0;
        isaac_lens::PlayerState inventory{};
    };
    static std::array<Cached, isaac_lens::kMaxPlayers> cache{};
    const unsigned index = state.selected_player_index;
    if (index >= state.player_count || player == nullptr) return;
    auto& saved = cache[index];
    const ULONGLONG now = GetTickCount64();
    const bool frame_valid =
        (state.context_flags & isaac_lens::game_context_difficulty_time) != 0;
    const bool context_changed = saved.game != game || saved.player != player ||
        saved.generation != g_trinket_inventory_generation ||
        (frame_valid && saved.frame_valid && state.frame_count < saved.frame);
    if (context_changed) {
        saved = {};
        saved.game = game;
        saved.player = player;
        saved.generation = g_trinket_inventory_generation;
    }
    if (frame_valid) {
        saved.frame = state.frame_count;
        saved.frame_valid = true;
    }
    // Command readback must not run a 188-entry optional Lua inventory scan.
    // Retain the last successful sample after a transient failure, marking it
    // stale. Track attempts separately so a failed parse cannot busy-loop.
    if (allow_refresh && (context_changed || saved.tick == 0 || now - saved.tick >= 1000 ||
        saved.attempted_revision != g_trinket_inventory_revision)) {
        saved.tick = now;
        saved.attempted_revision = g_trinket_inventory_revision;
        saved.stale = true;
        const auto script = isaac_lens::trinket_inventory::ReadScript(index);
        std::string output;
        isaac_lens::PlayerState candidate{};
        if (InvokeInvisibleConsoleCommand(api, game, player, script.c_str(), output) &&
            isaac_lens::trinket_inventory::Parse(output, candidate)) {
            saved.inventory = candidate;
            saved.sampled_revision = g_trinket_inventory_revision;
            saved.stale = false;
        }
    }
    auto& target = state.players[index];
    target.flags &= ~(isaac_lens::player_state_smelted_trinkets |
                      isaac_lens::player_state_smelted_exact |
                      isaac_lens::player_state_smelted_stale);
    target.flags |= saved.inventory.flags & (isaac_lens::player_state_smelted_trinkets |
                                             isaac_lens::player_state_smelted_exact);
    if ((target.flags & isaac_lens::player_state_smelted_trinkets) != 0 &&
        (saved.stale || saved.sampled_revision != g_trinket_inventory_revision))
        target.flags |= isaac_lens::player_state_smelted_stale;
    std::copy(std::begin(saved.inventory.smelted_trinkets), std::end(saved.inventory.smelted_trinkets),
              std::begin(target.smelted_trinkets));
}

bool CaptureCollectibleVector(const ResolvedGameApi& api, std::uintptr_t player,
                              isaac_lens::GameStatePacket& state) noexcept {
    __try {
        const std::uintptr_t offset = api.repentance_basic ? 0x15F0 : 0x16B8;
        if (!(api.fixed_plus_layout || api.repentance_basic) ||
            !IsReadableRange(reinterpret_cast<void*>(player + offset), 8)) return false;
        const auto begin = *reinterpret_cast<const std::uintptr_t*>(player + offset);
        const auto end = *reinterpret_cast<const std::uintptr_t*>(player + offset + 4);
        if (begin == 0 || end < begin || (end - begin) % sizeof(std::int32_t) != 0)
            return false;
        const auto count = (end - begin) / sizeof(std::int32_t);
        // An unrelated/empty vector at an old offset is not an empty inventory.
        // Both supported DLCs contain the complete built-in collectible catalog.
        if (count <= isaac_lens::kMaxSupportedCollectibleId ||
            count > isaac_lens::kMaxCollectibleTypes ||
            !IsReadableRange(reinterpret_cast<void*>(begin), count * sizeof(std::int32_t)))
            return false;
        const auto counts = reinterpret_cast<const std::int32_t*>(begin);
        for (std::size_t id = 1; id < count; ++id) {
            if (counts[id] < 0 || counts[id] > 9999) return false;
        }
        state.total_collectible_types = static_cast<std::uint32_t>(count);
        for (std::size_t id = 1; id < count &&
             state.reported_collectible_count < isaac_lens::kMaxReportedCollectibles; ++id) {
            if (counts[id] > 0)
                state.collectibles[state.reported_collectible_count++] =
                    {static_cast<int>(id), counts[id]};
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state.total_collectible_types = state.reported_collectible_count = 0;
        return false;
    }
}

bool CaptureCollectibleGetters(const ResolvedGameApi& api, std::uintptr_t player,
                               isaac_lens::GameStatePacket& state) noexcept {
    if (api.get_collectible_num == nullptr || state.selected_player_index >= state.player_count) return false;
    struct GetterCache {
        std::uintptr_t player = 0;
        std::uint32_t frame = 0;
        bool frame_valid = false;
        std::uint64_t generation = 0;
        std::uint64_t revision = 0;
        bool valid = false;
        std::uint32_t total_types = 0;
        std::uint32_t reported_count = 0;
        std::array<isaac_lens::CollectibleStack, isaac_lens::kMaxReportedCollectibles> items{};
    };
    static std::array<GetterCache, isaac_lens::kMaxPlayers> cache{};
    auto& saved = cache[state.selected_player_index];
    const bool has_frame = (state.context_flags & isaac_lens::game_context_difficulty_time) != 0;
    if (saved.valid && saved.player == player &&
        saved.generation == g_collectible_inventory_generation &&
        saved.revision == g_collectible_inventory_revision &&
        has_frame && saved.frame_valid && state.frame_count >= saved.frame &&
        (state.frame_count - saved.frame) < 15u) {
        state.total_collectible_types = saved.total_types;
        state.reported_collectible_count = saved.reported_count;
        for (std::uint32_t i = 0; i < saved.reported_count; ++i) {
            state.collectibles[i] = saved.items[i];
        }
        return true;
    }
    const int max_id = std::clamp(api.max_collectible_id, 1, isaac_lens::kMaxSupportedCollectibleId);
    __try {
        state.total_collectible_types = static_cast<std::uint32_t>(max_id + 1);
        for (int id = 1; id <= max_id &&
             state.reported_collectible_count < isaac_lens::kMaxReportedCollectibles; ++id) {
            const int count = api.get_collectible_num(reinterpret_cast<void*>(player), id, true);
            if (count < 0 || count > 9999) {
                state.total_collectible_types = state.reported_collectible_count = 0;
                return false;
            }
            if (count > 0)
                state.collectibles[state.reported_collectible_count++] = {id, count};
        }
        saved.player = player;
        saved.frame = state.frame_count;
        saved.frame_valid = has_frame;
        saved.generation = g_collectible_inventory_generation;
        saved.revision = g_collectible_inventory_revision;
        saved.total_types = state.total_collectible_types;
        saved.reported_count = state.reported_collectible_count;
        for (std::uint32_t i = 0; i < state.reported_collectible_count; ++i) {
            saved.items[i] = state.collectibles[i];
        }
        saved.valid = true;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state.total_collectible_types = state.reported_collectible_count = 0;
        return false;
    }
}

bool CaptureCollectibleLua(const ResolvedGameApi& api, void* game, void* player,
                           isaac_lens::GameStatePacket& state, bool allow_refresh) {
    if (!HasLuaConsole(api) || game == nullptr || player == nullptr ||
        state.selected_player_index >= state.player_count) {
        return false;
    }
    struct CachedCollectibles {
        void* game = nullptr;
        void* player = nullptr;
        ULONGLONG tick = 0;
        std::uint64_t generation = 0;
        std::uint64_t sampled_revision = 0;
        bool valid = false;
        std::uint32_t total_types = 0;
        std::uint32_t reported_count = 0;
        std::array<isaac_lens::CollectibleStack, isaac_lens::kMaxReportedCollectibles> items{};
    };
    static std::array<CachedCollectibles, isaac_lens::kMaxPlayers> cache{};
    const unsigned index = state.selected_player_index;
    auto& saved = cache[index];
    const ULONGLONG now = GetTickCount64();
    const int max_id = std::clamp(api.max_collectible_id, 1, isaac_lens::kMaxSupportedCollectibleId);
    const bool context_changed = saved.game != game || saved.player != player ||
                                 saved.generation != g_collectible_inventory_generation;
    if (context_changed) {
        saved = {};
        saved.game = game;
        saved.player = player;
        saved.generation = g_collectible_inventory_generation;
    }
    if (allow_refresh && (!saved.valid || context_changed || now - saved.tick >= 1000 ||
        saved.sampled_revision != g_collectible_inventory_revision)) {
        saved.tick = now;
        const std::string cmd = "l local p=Isaac.GetPlayer(" + std::to_string(index) +
            "); if p then local t={}; for i=1," + std::to_string(max_id) +
            " do local n=p:GetCollectibleNum(i,true); if n and n>0 then t[#t+1]=i..':'..n end end; "
            "print('ILCOL:'..table.concat(t,',')..':END') end";
        std::string output;
        if (InvokeInvisibleConsoleCommand(api, game, player, cmd.c_str(), output)) {
            const auto start = output.rfind("ILCOL:");
            const auto finish = start != std::string::npos ? output.find(":END", start + 6) : std::string::npos;
            if (start != std::string::npos && finish != std::string::npos) {
                std::array<isaac_lens::CollectibleStack, isaac_lens::kMaxReportedCollectibles> parsed{};
                std::uint32_t count = 0;
                std::size_t cursor = start + 6;
                bool parse_ok = true;
                while (cursor < finish && count < isaac_lens::kMaxReportedCollectibles) {
                    const auto comma = output.find(',', cursor);
                    const std::size_t token_end = (comma == std::string::npos || comma > finish) ? finish : comma;
                    if (token_end > cursor) {
                        const std::string token = output.substr(cursor, token_end - cursor);
                        int id = 0, qty = 0;
                        if (sscanf_s(token.c_str(), "%d:%d", &id, &qty) == 2 &&
                            id >= 1 && id <= max_id && qty > 0 && qty <= 9999) {
                            parsed[count++] = {id, qty};
                        } else {
                            parse_ok = false;
                            break;
                        }
                    }
                    cursor = token_end + 1;
                }
                if (parse_ok) {
                    saved.items = parsed;
                    saved.reported_count = count;
                    saved.total_types = static_cast<std::uint32_t>(max_id + 1);
                    saved.sampled_revision = g_collectible_inventory_revision;
                    saved.valid = true;
                }
            }
        }
    }
    if (!saved.valid) return false;
    state.total_collectible_types = saved.total_types;
    state.reported_collectible_count = saved.reported_count;
    for (std::uint32_t i = 0; i < saved.reported_count; ++i) {
        state.collectibles[i] = saved.items[i];
    }
    return true;
}

void CaptureFallbackStateViaLua(const ResolvedGameApi& api, void* game, void* player,
                                int player_index, isaac_lens::GameStatePacket& state) {
    if (!HasLuaConsole(api) || game == nullptr || player == nullptr ||
        player_index < 0 || static_cast<std::uint32_t>(player_index) >= state.player_count) {
        return;
    }
    auto& ps = state.players[player_index];
    const bool need_ctx = (state.context_flags & isaac_lens::game_context_floor_room) == 0;
    const bool need_res = (ps.flags & isaac_lens::player_state_resources) == 0;
    const bool need_hp = (ps.flags & isaac_lens::player_state_health) == 0;
    const bool need_props = (ps.flags & isaac_lens::player_state_properties) == 0;
    const bool need_slots = (ps.flags & isaac_lens::player_state_slots) == 0;
    const bool need_combat = (ps.flags & isaac_lens::player_state_combat) == 0;
    if (!need_ctx && !need_res && !need_hp && !need_props && !need_slots && !need_combat) {
        return;
    }
    const std::string cmd =
        "l local g=Game(); local lv=g:GetLevel(); local r=g:GetRoom(); local p=Isaac.GetPlayer(" +
        std::to_string(player_index) +
        "); if lv and r and p then print(string.format('ILFB:%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d',"
        "g.Difficulty or 0, g:GetFrameCount(), lv:GetStage(), lv:GetStageType(), lv:GetCurrentRoomIndex(),"
        "lv.GetPreviousRoomIndex and lv:GetPreviousRoomIndex() or -1000, r:GetType(),"
        "r.GetAliveEnemiesCount and r:GetAliveEnemiesCount() or 0, p:GetPlayerType(),"
        "p:GetHearts(), p:GetMaxHearts(), p:GetSoulHearts(), p:GetBlackHearts(),"
        "p.GetBoneHearts and p:GetBoneHearts() or 0, p.GetRottenHearts and p:GetRottenHearts() or 0,"
        "p:GetNumCoins(), p:GetNumBombs(), p:GetNumKeys(),"
        "p.Damage, p.MoveSpeed, p.TearRange or 260, p.ShotSpeed, p.MaxFireDelay, p.Luck,"
        "p:GetActiveItem(0), p:GetActiveCharge(0), p:GetBatteryCharge(0),"
        "p:GetActiveItem(1), p:GetActiveCharge(1),"
        "p:GetActiveItem(2), p:GetActiveCharge(2),"
        "p:GetCard(0), p:GetPill(0), p:GetTrinket(0), p:GetTrinket(1),"
        "p:GetExtraLives(), p.CanFly and 1 or 0)) end";
    std::string out;
    if (!InvokeInvisibleConsoleCommand(api, game, player, cmd.c_str(), out)) return;
    const auto pos = out.rfind("ILFB:");
    if (pos == std::string::npos) return;
    int diff = 0, frames = 0, stg = 0, stgt = 0, ridx = 0, prev_ridx = -1000, rtype = 0, alive = 0, ptype = 0;
    int hp = 0, mhp = 0, shp = 0, bmask = 0, bone = 0, rot = 0, coins = 0, bombs = 0, keys = 0;
    float dmg = 0, spd = 0, rng = 0, sspd = 0, fdel = 0, luck = 0;
    int ai0 = 0, ac0 = 0, bc0 = 0, ai1 = 0, ac1 = 0, ai2 = 0, ac2 = 0;
    int card0 = 0, pill0 = 0, trk0 = 0, trk1 = 0, lives = 0, fly = 0;
    if (sscanf_s(out.c_str() + pos,
                 "ILFB:%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%f,%f,%f,%f,%f,%f,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                 &diff, &frames, &stg, &stgt, &ridx, &prev_ridx, &rtype, &alive, &ptype,
                 &hp, &mhp, &shp, &bmask, &bone, &rot, &coins, &bombs, &keys,
                 &dmg, &spd, &rng, &sspd, &fdel, &luck,
                 &ai0, &ac0, &bc0, &ai1, &ac1, &ai2, &ac2,
                 &card0, &pill0, &trk0, &trk1, &lives, &fly) != 37) {
        return;
    }
    if ((state.context_flags & isaac_lens::game_context_difficulty_time) == 0 && diff >= 0 && frames >= 0) {
        state.difficulty = diff;
        state.frame_count = static_cast<std::uint32_t>(frames);
        state.context_flags |= isaac_lens::game_context_difficulty_time;
    }
    if (need_ctx && stg >= 0 && stg <= 100 && ridx >= -20 && ridx <= 168 && rtype >= 0 && rtype <= 1000) {
        state.stage = stg;
        state.stage_type = stgt;
        state.room_index = ridx;
        state.room_type = rtype;
        state.context_flags |= isaac_lens::game_context_floor_room;
        if (alive >= 0 && alive <= 2048) {
            state.alive_enemies = alive;
            state.context_flags |= isaac_lens::game_context_alive_enemies;
        }
        if (prev_ridx >= -20 && prev_ridx <= 168) {
            state.previous_room_index = prev_ridx;
            state.context_flags |= isaac_lens::game_context_previous_room;
        }
    }
    if ((ps.flags & isaac_lens::player_state_type) == 0 && ptype >= 0 && ptype <= 4096) {
        ps.player_type = ptype;
        ps.flags |= isaac_lens::player_state_type;
    }
    if (need_hp && hp >= 0 && mhp >= 0 && shp >= 0 && shp <= 64) {
        ps.hearts = hp;
        ps.max_hearts = mhp;
        ps.soul_hearts = shp;
        ps.black_heart_mask = static_cast<std::uint32_t>(bmask);
        const int bh = CountBlackHeartHalfUnits(ps.black_heart_mask, shp);
        ps.black_hearts = bh >= 0 ? bh : 0;
        ps.bone_hearts = bone >= 0 ? bone : 0;
        ps.rotten_hearts = rot >= 0 ? rot : 0;
        ps.flags |= isaac_lens::player_state_health;
    }
    if (need_res && coins >= 0 && coins <= 9999 && bombs >= 0 && bombs <= 9999 && keys >= 0 && keys <= 9999) {
        ps.coins = coins;
        ps.bombs = bombs;
        ps.keys = keys;
        ps.flags |= isaac_lens::player_state_resources;
    }
    if (need_props && std::isfinite(dmg) && std::isfinite(spd) && std::isfinite(rng) &&
        std::isfinite(sspd) && std::isfinite(fdel) && std::isfinite(luck)) {
        ps.damage = dmg;
        ps.move_speed = spd;
        ps.tear_range = rng;
        ps.shot_speed = sspd;
        ps.max_fire_delay = fdel;
        ps.luck = luck;
        ps.flags |= isaac_lens::player_state_properties;
    }
    if (need_slots) {
        ps.active_items[0] = ai0 < 0 ? 0 : ai0;
        ps.active_charges[0] = ac0 < 0 ? 0 : ac0;
        ps.battery_charges[0] = bc0 < 0 ? 0 : bc0;
        ps.active_items[1] = ai1 < 0 ? 0 : ai1;
        ps.active_charges[1] = ac1 < 0 ? 0 : ac1;
        ps.active_items[2] = ai2 < 0 ? 0 : ai2;
        ps.active_charges[2] = ac2 < 0 ? 0 : ac2;
        ps.cards[0] = card0 < 0 ? 0 : card0;
        ps.pills[0] = pill0 < 0 ? 0 : pill0;
        ps.trinkets[0] = trk0 < 0 ? 0 : trk0;
        ps.trinkets[1] = trk1 < 0 ? 0 : trk1;
        ps.flags |= isaac_lens::player_state_slots;
    }
    if (need_combat && lives >= 0 && lives <= 1000) {
        ps.extra_lives = lives;
        ps.combat_flags = fly != 0 ? isaac_lens::player_combat_can_fly : 0u;
        ps.flags |= isaac_lens::player_state_combat;
    }
}

isaac_lens::GameStatePacket CaptureGameState(const ResolvedGameApi& api, bool include_optional_inventory) {
    // Called only by the window dispatcher, never by the pipe/worker thread.
    isaac_lens::GameStatePacket state{};
    state.header = isaac_lens::MakeHeader<isaac_lens::GameStatePacket>(isaac_lens::PacketType::game_state);
    if (!isaac_lens::runtime_resolver::HasSnapshotEntryPoint(api.flags) || api.game_global == nullptr) {
        g_runtime_read_report.status = ERROR_NOT_SUPPORTED;
        return state;
    }
    std::uintptr_t game = 0, players_begin = 0, players_end = 0;
    std::size_t player_count = 0;
    __try {
        if (!IsReadableRange(api.game_global, sizeof(std::uintptr_t))) {
            g_runtime_read_report.status = ERROR_INVALID_ADDRESS;
            return state;
        }
        game = *api.game_global;
        if (game == 0) {
            ++g_trinket_inventory_generation;
            ++g_collectible_inventory_generation;
            return state;
        }
        if (api.players_offset == 0 ||
            !IsReadableRange(reinterpret_cast<void*>(game + api.players_offset), 8)) {
            g_runtime_read_report.status = ERROR_INVALID_ADDRESS;
            return state;
        }
        players_begin = *reinterpret_cast<std::uintptr_t*>(game + api.players_offset);
        players_end = *reinterpret_cast<std::uintptr_t*>(game + api.players_offset + 4);
        if (players_begin == players_end) {
            ++g_trinket_inventory_revision;
            ++g_trinket_inventory_generation;
            ++g_collectible_inventory_revision;
            ++g_collectible_inventory_generation;
            RestoreAllSpeedOverrides(api);
            RestoreAllGodModeOverrides(api);
            RestoreAllPropertyOverrides(api);
            return state;
        }
        if (players_begin == 0 || players_end < players_begin ||
            (players_end - players_begin) % sizeof(std::uintptr_t) != 0) {
            g_runtime_read_report.status = ERROR_INVALID_DATA;
            return state;
        }
        player_count = (players_end - players_begin) / sizeof(std::uintptr_t);
        if (player_count > isaac_lens::kMaxPlayers ||
            !IsReadableRange(reinterpret_cast<void*>(players_begin), player_count * sizeof(std::uintptr_t))) {
            g_runtime_read_report.status = ERROR_INVALID_DATA;
            return state;
        }
        LONG selected = InterlockedCompareExchange(&g_selected_player_index, 0, 0);
        if (selected < 0 || static_cast<std::size_t>(selected) >= player_count) {
            selected = 0;
            InterlockedExchange(&g_selected_player_index, 0);
        }
        const auto player = *reinterpret_cast<const std::uintptr_t*>(
            players_begin + selected * sizeof(std::uintptr_t));
        if (player == 0) return state; // Run teardown can retain the array briefly.
        state.game_active = 1;
        state.player_count = static_cast<std::uint32_t>(player_count);
        state.selected_player_index = static_cast<std::uint32_t>(selected);
        g_runtime_read_report.available_groups |= isaac_lens::runtime_read_players;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RecordReadFailure(isaac_lens::runtime_read_players, GetExceptionCode());
        return state;
    }
    __try {
        UpdateSpeedOverrideContext(api, game, players_begin, player_count);
        UpdateGodModeOverrideContext(api, game, players_begin, player_count);
        UpdatePropertyOverrideContext(api, game, players_begin, player_count);
        bool immunity = false;
        const bool has_native_god = api.get_game_debug_flag && api.toggle_game_debug_flag;
        state.god_mode_override_active = g_god_mode_override.active &&
            g_god_mode_override.game == game &&
            (!has_native_god ||
             (ReadNativeGodModeFlag(api, reinterpret_cast<void*>(game), immunity) && immunity)) ? 1u : 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RecordReadFailure(isaac_lens::runtime_read_overrides, GetExceptionCode());
    }
    __try {
        CaptureGameContext(state, api, reinterpret_cast<void*>(game));
        if (state.context_flags != 0)
            g_runtime_read_report.available_groups |= isaac_lens::runtime_read_context;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // Keep player and independently captured context fields.
        RecordReadFailure(isaac_lens::runtime_read_context, GetExceptionCode());
    }
    __try {
        CapturePlayerTypes(state, api, players_begin, player_count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        RecordReadFailure(isaac_lens::runtime_read_players, GetExceptionCode());
    }
    if (include_optional_inventory && HasLuaConsole(api)) {
        __try {
            const auto selected_player = *reinterpret_cast<const std::uintptr_t*>(
                players_begin + state.selected_player_index * sizeof(std::uintptr_t));
            CaptureFallbackStateViaLua(
                api, reinterpret_cast<void*>(game), reinterpret_cast<void*>(selected_player),
                static_cast<int>(state.selected_player_index), state);
            if (state.context_flags != 0) {
                g_runtime_read_report.available_groups |= isaac_lens::runtime_read_context;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    for (std::size_t index = 0; index < player_count; ++index) {
        const auto flags = state.players[index].flags;
        if (flags & isaac_lens::player_state_type) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_type;
        if (flags & isaac_lens::player_state_health) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_health;
        if (flags & isaac_lens::player_state_resources) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_resources;
        if (flags & isaac_lens::player_state_properties) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_properties;
        if (flags & isaac_lens::player_state_slots) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_slots;
        if (flags & isaac_lens::player_state_combat) g_runtime_read_report.available_groups |= isaac_lens::runtime_read_combat;
    }
    __try {
        const auto player = *reinterpret_cast<const std::uintptr_t*>(
            players_begin + state.selected_player_index * sizeof(std::uintptr_t));
        if (CaptureCollectibleVector(api, player, state) ||
            CaptureCollectibleGetters(api, player, state) ||
            CaptureCollectibleLua(api, reinterpret_cast<void*>(game),
                                  reinterpret_cast<void*>(player), state, include_optional_inventory)) {
            g_runtime_read_report.available_groups |= isaac_lens::runtime_read_collectibles;
        } else {
            RecordReadFailure(isaac_lens::runtime_read_collectibles, 0);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        state.total_collectible_types = 0;
        state.reported_collectible_count = 0;
        RecordReadFailure(isaac_lens::runtime_read_collectibles, GetExceptionCode());
    }
    // Optional trinket reads have their own fault boundary. A missing or
    // faulting Lua interface must never erase an already captured item list.
    __try {
        const auto player = *reinterpret_cast<const std::uintptr_t*>(
            players_begin + state.selected_player_index * sizeof(std::uintptr_t));
        CaptureSmeltedTrinkets(api, reinterpret_cast<void*>(game),
            reinterpret_cast<void*>(player), state, include_optional_inventory);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        auto& target = state.players[state.selected_player_index];
        target.flags &= ~(isaac_lens::player_state_smelted_trinkets |
                          isaac_lens::player_state_smelted_exact |
                          isaac_lens::player_state_smelted_stale);
        std::memset(target.smelted_trinkets, 0, sizeof(target.smelted_trinkets));
    }
    return state;
}

isaac_lens::GameStatePacket CaptureGameStateOnMainThread(const ResolvedGameApi& api,
    const isaac_lens::DispatcherReportPacket& dispatcher,
    isaac_lens::RuntimeReadReportPacket& report, bool include_optional_inventory = true) {
    report = {};
    report.header = isaac_lens::MakeHeader<isaac_lens::RuntimeReadReportPacket>(
        isaac_lens::PacketType::runtime_read_report);
    isaac_lens::GameStatePacket empty{};
    empty.header = isaac_lens::MakeHeader<isaac_lens::GameStatePacket>(isaac_lens::PacketType::game_state);
    if (dispatcher.installed == 0 || g_dispatch_message == 0 || g_game_window == nullptr) {
        report.status = isaac_lens::runtime_resolver::HasSnapshotEntryPoint(api.flags)
            ? ERROR_NOT_READY : ERROR_NOT_SUPPORTED;
        return empty; // Never invoke native game getters on the pipe thread.
    }
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(g_game_window, g_dispatch_message,
            static_cast<WPARAM>(include_optional_inventory ? WindowDispatchOperation::snapshot :
                WindowDispatchOperation::snapshot_fast), 0,
            SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result)) {
        report.status = ERROR_TIMEOUT;
        return empty;
    }
    report = g_runtime_read_report;
    return g_main_thread_state;
}

bool SameGameStatePayload(const isaac_lens::GameStatePacket& left,
                          const isaac_lens::GameStatePacket& right) {
    constexpr std::size_t volatile_begin = offsetof(isaac_lens::GameStatePacket, snapshot_sequence);
    constexpr std::size_t volatile_end = offsetof(isaac_lens::GameStatePacket, monotonic_milliseconds) +
        sizeof(std::uint64_t);
    if (std::memcmp(reinterpret_cast<const std::uint8_t*>(&left) + sizeof(isaac_lens::PacketHeader),
                    reinterpret_cast<const std::uint8_t*>(&right) + sizeof(isaac_lens::PacketHeader),
                    volatile_begin - sizeof(isaac_lens::PacketHeader)) != 0) {
        return false;
    }
    return std::memcmp(reinterpret_cast<const std::uint8_t*>(&left) + volatile_end,
                       reinterpret_cast<const std::uint8_t*>(&right) + volatile_end,
                       sizeof(isaac_lens::GameStatePacket) - volatile_end) == 0;
}

DWORD WINAPI AgentMain(void*) {
    const DWORD process_id = GetCurrentProcessId();
    HANDLE pipe = isaac_lens::agent_transport::ConnectToController(process_id);
    if (pipe == INVALID_HANDLE_VALUE) {
        FreeLibraryAndExitThread(g_module, ERROR_PIPE_NOT_CONNECTED);
    }

    const auto hello = isaac_lens::agent_handshake::BuildHello(process_id);
    if (!WritePacket(pipe, hello)) {
        CloseHandle(pipe);
        FreeLibraryAndExitThread(g_module, ERROR_WRITE_FAULT);
    }

    ResolvedGameApi game_api = ResolveGameApi();
    const auto resolver_report = isaac_lens::agent_handshake::BuildResolverReport(
        game_api.flags, static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))),
        game_api.mutation_capabilities);
    if (!WritePacket(pipe, resolver_report)) {
        CloseHandle(pipe);
        FreeLibraryAndExitThread(g_module, ERROR_WRITE_FAULT);
    }

    isaac_lens::DispatcherReportPacket dispatcher_report{};
    g_game_api_for_dispatch = &game_api;
    if (isaac_lens::agent_handshake::HasRequiredDispatcherResolvers(game_api.flags)) {
        dispatcher_report = InstallMainThreadDispatcher();
    } else {
        dispatcher_report = isaac_lens::agent_handshake::FailedDispatcherReport(ERROR_INVALID_DATA);
    }
    if (!WritePacket(pipe, dispatcher_report)) {
        RestoreMainThreadDispatcher();
        CloseHandle(pipe);
        FreeLibraryAndExitThread(g_module, ERROR_WRITE_FAULT);
    }

    bool shutdown_requested = false;
    ULONGLONG last_heartbeat = 0;
    bool have_last_game_state = false;
    isaac_lens::GameStatePacket last_game_state{};
    bool have_last_read_report = false;
    isaac_lens::RuntimeReadReportPacket last_read_report{};
    ULONGLONG last_dispatch_retry = GetTickCount64();
    while (!shutdown_requested) {
        const ULONGLONG now = GetTickCount64();
        // Retry delayed SteamStub unpacking or late main-window creation every 1.5s.
        if (dispatcher_report.installed == 0 && g_original_window_proc == nullptr &&
            now - last_dispatch_retry >= 1500) {
            last_dispatch_retry = now;
            if (!isaac_lens::runtime_resolver::HasSnapshotEntryPoint(game_api.flags) ||
                game_api.mutation_capabilities == 0) {
                GetPeRegistrationIndex(nullptr);
                const ResolvedGameApi refreshed = ResolveGameApi();
                if (refreshed.flags != game_api.flags ||
                    refreshed.mutation_capabilities != game_api.mutation_capabilities) {
                    game_api = refreshed;
                    const auto updated_resolver = isaac_lens::agent_handshake::BuildResolverReport(
                        game_api.flags,
                        static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr))),
                        game_api.mutation_capabilities);
                    if (!WritePacket(pipe, updated_resolver)) break;
                }
            }
            if (isaac_lens::agent_handshake::HasRequiredDispatcherResolvers(game_api.flags)) {
                dispatcher_report = InstallMainThreadDispatcher();
                if (!WritePacket(pipe, dispatcher_report)) break;
            }
        }
        DWORD queued_bytes = 0;
        const bool command_waiting = PeekNamedPipe(pipe, nullptr, 0, nullptr,
            &queued_bytes, nullptr) != FALSE && queued_bytes >= sizeof(isaac_lens::CommandPacket);
        // Explicit user actions outrank periodic (and optional Lua) readback.
        if (now - last_heartbeat >= 1000 && !command_waiting) {
            const isaac_lens::HeartbeatPacket heartbeat{
                isaac_lens::MakeHeader<isaac_lens::HeartbeatPacket>(isaac_lens::PacketType::heartbeat),
                process_id,
                now,
            };
            if (!WritePacket(pipe, heartbeat)) {
                break;
            }
            isaac_lens::RuntimeReadReportPacket read_report{};
            isaac_lens::GameStatePacket game_state = CaptureGameStateOnMainThread(game_api, dispatcher_report, read_report);
            const bool read_report_changed = !have_last_read_report ||
                std::memcmp(&read_report, &last_read_report, sizeof(read_report)) != 0;
            if (read_report_changed) {
                if (!WritePacket(pipe, read_report)) break;
                last_read_report = read_report;
                have_last_read_report = true;
            }
            // A successfully sampled but unchanged snapshot is still fresh.
            // The controller deduplicates its visible/inventory updates; only
            // deduplicating here makes paused games hit its stale-state gate.
            // Failed captures retain the previous change-only reporting path.
            if (read_report.status == ERROR_SUCCESS || read_report_changed ||
                !have_last_game_state || !SameGameStatePayload(game_state, last_game_state)) {
                game_state.snapshot_sequence = static_cast<std::uint64_t>(
                    InterlockedIncrement64(&g_snapshot_sequence));
                game_state.monotonic_milliseconds = now;
                if (!WritePacket(pipe, game_state)) {
                    break;
                }
                last_game_state = game_state;
                have_last_game_state = true;
            }
            last_heartbeat = now;
        }

        isaac_lens::CommandPacket command{};
        if (TryReadCommand(pipe, command)) {
            std::uint32_t status = ERROR_NOT_SUPPORTED;
            bool pipe_alive = true;
            isaac_lens::CommandResultPacket result{
                isaac_lens::MakeHeader<isaac_lens::CommandResultPacket>(isaac_lens::PacketType::command_result),
                command.request_id, command.command, status,
                command.player_index, command.item_id, command.value,
                command.slot, command.aux, command.flags,
                -1, -1, -1, -1, -1, -1,
            };
            const bool invalid_equipment = isaac_lens::equipment_commands::Validate(command.command,
                    command.item_id, command.value, command.slot, command.aux,
                    command.flags) != isaac_lens::equipment_commands::Error::none;
            const bool invalid_resource = isaac_lens::resource_commands::Validate(command.command,
                command.item_id, command.value, command.slot, command.aux, command.flags) !=
                isaac_lens::resource_commands::Error::none;
            if (invalid_equipment || invalid_resource) {
                status = ERROR_INVALID_PARAMETER;
            } else if (command.command == isaac_lens::CommandType::shutdown) {
                status = ERROR_SUCCESS;
                shutdown_requested = true;
            } else if (command.command == isaac_lens::CommandType::refresh_state) {
                if (dispatcher_report.installed == 0) {
                    status = ERROR_NOT_READY;
                } else if (command.player_index != 0 || command.item_id != 0 ||
                           command.value != 0 || command.slot != 0 || command.aux != 0 ||
                           command.flags != isaac_lens::command_flag_none) {
                    status = ERROR_INVALID_PARAMETER;
                } else {
                    isaac_lens::RuntimeReadReportPacket read_report{};
                    isaac_lens::GameStatePacket state =
                        CaptureGameStateOnMainThread(game_api, dispatcher_report, read_report);
                    state.snapshot_sequence = static_cast<std::uint64_t>(
                        InterlockedIncrement64(&g_snapshot_sequence));
                    state.monotonic_milliseconds = GetTickCount64();
                    if (WritePacket(pipe, read_report) && WritePacket(pipe, state)) {
                        last_read_report = read_report;
                        have_last_read_report = true;
                        last_game_state = state;
                        have_last_game_state = true;
                        status = read_report.status;
                    } else {
                        status = ERROR_WRITE_FAULT;
                        pipe_alive = false;
                    }
                }
            } else if ((command.command == isaac_lens::CommandType::select_player ||
                        command.command == isaac_lens::CommandType::add_collectible ||
                        command.command == isaac_lens::CommandType::remove_collectible ||
                         command.command == isaac_lens::CommandType::set_resource ||
                         command.command == isaac_lens::CommandType::set_health ||
                         command.command == isaac_lens::CommandType::set_active_charge ||
                         command.command == isaac_lens::CommandType::set_trinket ||
                       command.command == isaac_lens::CommandType::set_card ||
                       command.command == isaac_lens::CommandType::set_pill ||
                       command.command == isaac_lens::CommandType::room_clear ||
                       command.command == isaac_lens::CommandType::room_previous ||
                       command.command == isaac_lens::CommandType::room_open_doors ||
                       command.command == isaac_lens::CommandType::room_reset ||
                       command.command == isaac_lens::CommandType::room_teleport ||
                       command.command == isaac_lens::CommandType::room_reroll ||
                       command.command == isaac_lens::CommandType::room_spawn_pickup ||
                       command.command == isaac_lens::CommandType::room_spawn_basic_pickup ||
                       command.command == isaac_lens::CommandType::room_spawn_player_pickup ||
                       command.command == isaac_lens::CommandType::run_trinket_action ||
                       command.command == isaac_lens::CommandType::room_spawn_enemy ||
                        command.command == isaac_lens::CommandType::run_set_speed ||
                        command.command == isaac_lens::CommandType::run_restore_speed ||
                        command.command == isaac_lens::CommandType::run_set_property ||
                        command.command == isaac_lens::CommandType::run_restore_property ||
                        command.command == isaac_lens::CommandType::run_set_max_hearts ||
                       command.command == isaac_lens::CommandType::run_set_active_item ||
                       command.command == isaac_lens::CommandType::run_add_broken_hearts ||
                       command.command == isaac_lens::CommandType::run_set_god_mode ||
                       command.command == isaac_lens::CommandType::run_add_life ||
                       command.command == isaac_lens::CommandType::run_use_active_item ||
                       command.command == isaac_lens::CommandType::run_full_charge_active ||
                       command.command == isaac_lens::CommandType::run_use_card ||
                       command.command == isaac_lens::CommandType::run_use_pill ||
                       command.command == isaac_lens::CommandType::run_drop_pocket_item ||
                       command.command == isaac_lens::CommandType::run_drop_trinket) &&
                       dispatcher_report.installed != 0) {
                status = ExecuteCommandOnGameThread(pipe, command, result, pipe_alive);
            }
            result.status = status;
            if (!pipe_alive || !WritePacket(pipe, result)) break;
            if (shutdown_requested) break;
            if (status == ERROR_SUCCESS &&
                command.command != isaac_lens::CommandType::refresh_state) {
                // Publish the actual post-command inventory now, rather than
                // waiting up to a second for the next polling heartbeat.
                // Slow optional trinket scans stay on the idle polling path.
                isaac_lens::RuntimeReadReportPacket read_report{};
                auto state = CaptureGameStateOnMainThread(
                    game_api, dispatcher_report, read_report, false);
                state.snapshot_sequence = static_cast<std::uint64_t>(
                    InterlockedIncrement64(&g_snapshot_sequence));
                state.monotonic_milliseconds = GetTickCount64();
                if (!WritePacket(pipe, read_report) || !WritePacket(pipe, state)) break;
                last_read_report = read_report;
                have_last_read_report = true;
                last_game_state = state;
                have_last_game_state = true;
                // Avoid a second full scan in the very next loop iteration.
                last_heartbeat = state.monotonic_milliseconds;
            }
            continue; // Drain queued commands without the idle polling sleep.
        }
        Sleep(20);
    }

    RestoreMainThreadDispatcher();
    FlushFileBuffers(pipe);
    CloseHandle(pipe);
    FreeLibraryAndExitThread(g_module, ERROR_SUCCESS);
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, AgentMain, nullptr, 0, nullptr);
        if (thread == nullptr) {
            return FALSE;
        }
        CloseHandle(thread);
    }
    return TRUE;
}
