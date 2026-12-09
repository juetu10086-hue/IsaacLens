#pragma once

#include <Windows.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace isaac_lens {

inline constexpr std::uint32_t kProtocolMagic = 0x534E4C49; // "ILNS"
inline constexpr std::uint16_t kProtocolVersion = 37;
inline constexpr std::uint32_t kAgentVersion = 68;
inline constexpr std::uint32_t kMaxPlayers = 8;
inline constexpr std::uint32_t kMaxCollectibleTypes = 4096;
inline constexpr std::int32_t kMaxSupportedCollectibleId = 732;
// Collectible 12 is the native 1UP pickup in the supported game build. It is
// used only as a visible fallback when no safe extra-life setter is exposed.
inline constexpr std::int32_t kOneUpCollectibleId = 12;
inline constexpr std::int32_t kMaxSupportedTrinketId = 189;
inline constexpr std::int32_t kTrinketGoldenFlag = 1 << 15;
inline constexpr std::int32_t kTrinketIdMask = kTrinketGoldenFlag - 1;
inline constexpr std::int32_t kMaxSupportedCardId = 97;
inline constexpr std::int32_t kMaxSupportedPillValue = 14 | (1 << 11);
inline constexpr std::int32_t kPillGiantFlag = 1 << 11;
inline constexpr std::int32_t kPillColorMask = kPillGiantFlag - 1;
// Repentance stores TearRange in internal units.  The in-game range value is
// expressed in tiles, with 40 internal units corresponding to one displayed
// range point/tile.  Keep the wire field raw and convert only at UI/mutation
// boundaries so existing snapshots and protocol layout remain compatible.
inline constexpr double kTearRangeInternalUnitsPerDisplayUnit = 40.0;
inline constexpr std::uint32_t kMaxPacketSize = 8192;
inline constexpr wchar_t kPipePrefix[] = L"\\\\.\\pipe\\IsaacLens.Agent.";

inline constexpr bool IsValidTrinketValue(std::int32_t value) {
    if (value == 0) return true;
    if ((value & ~(kTrinketGoldenFlag | kTrinketIdMask)) != 0) return false;
    const std::int32_t id = value & kTrinketIdMask;
    return id >= 1 && id <= kMaxSupportedTrinketId;
}

inline constexpr bool IsValidCardValue(std::int32_t value) {
    return value >= 0 && value <= kMaxSupportedCardId;
}

inline constexpr bool IsValidPillValue(std::int32_t value) {
    if (value == 0) return true;
    if ((value & ~(kPillGiantFlag | kPillColorMask)) != 0) return false;
    const std::int32_t color = value & kPillColorMask;
    return color >= 1 && color <= 14;
}

// The offline pocket encyclopedia stores pills by their effect ID.  Effect
// IDs are resolved to the current run's visible pill colour by the Agent via
// ItemPool:GetPillColor before the value is written or spawned.
inline constexpr bool IsValidPillEffect(std::int32_t effect) {
    return effect >= 0 && effect <= 49;
}

enum class PacketType : std::uint16_t {
    hello = 1,
    heartbeat = 2,
    command = 3,
    command_result = 4,
    resolver_report = 5,
    game_state = 6,
    dispatcher_report = 7,
    runtime_read_report = 8,
};

enum class CommandType : std::uint32_t {
    none = 0,
    shutdown = 1,
    add_collectible = 2,
    remove_collectible = 3,
    select_player = 4,
    set_resource = 5,
    set_health = 6,
    set_active_charge = 7,
    set_trinket = 8,
    set_card = 9,
    set_pill = 10,
    room_clear = 20,
    room_open_doors = 21,
    room_reset = 22,
    room_teleport = 23,
    room_reroll = 24,
    room_spawn_pickup = 25,
    room_spawn_enemy = 26,
    room_previous = 27,
    room_spawn_basic_pickup = 28,
    // Spawns a non-collectible pickup next to the selected player through the
    // game's Lua Position API. This avoids relying on raw entity offsets.
    room_spawn_player_pickup = 29,
    run_set_speed = 30,
    run_set_god_mode = 31,
    run_add_life = 32,
    // Restores the speed captured before the first temporary speed write for
    // the selected player. The command is intentionally separate from the
    // setter so zero can never be confused with a valid speed value.
    run_restore_speed = 33,
    // Read-only request for an immediate game snapshot after a run or room transition.
    refresh_state = 34,
    // Direct, reversible writes to the supported player combat property fields.
    // item_id carries a MutationKind and value carries the display value * 100.
    run_set_property = 35,
    // Restores the first value captured for the selected player/property pair.
    run_restore_property = 36,
    // Sets maximum red-heart capacity through the game's native AddMaxHearts API.
    run_set_max_hearts = 37,
    // Sets an active item slot through the game's Lua Player API.
    run_set_active_item = 38,
    // Adds broken hearts through the game's hidden Lua console path. Broken
    // hearts do not have a normal Pickup entity, so this is intentionally a
    // separate non-undoable command.
    run_add_broken_hearts = 39,
    // Contextual actions for the currently occupied equipment slots.
    run_use_active_item = 40,
    run_full_charge_active = 41,
    run_use_card = 42,
    run_use_pill = 43,
    run_drop_pocket_item = 44,
    run_drop_trinket = 45,
    // item_id is a normal/golden trinket, value is trinket_actions::Action.
    // The game verifies its own configuration, slots and permanent effect.
    run_trinket_action = 46,
};

// PickupVariant values intentionally kept to the common public Lua API
// variants. The Agent still lets the game validate the subtype, but unknown
// variant numbers are rejected before they reach Game::Spawn.
// Allow all valid Entity_Pickup variants (including progression items, beds,
// trophies, Crime Mode 420/421 pickups, and custom/modded variants 1..1000).
inline constexpr bool IsSupportedBasicPickupVariant(std::int32_t variant) {
    return variant >= 1 && variant <= 1000;
}

inline constexpr bool IsSupportedPlayerPickupVariant(std::int32_t variant) {
    return variant == 10 || variant == 20 || variant == 30 || variant == 40 ||
        variant == 69 || variant == 70 || variant == 90 || variant == 300 ||
        variant == 350 || variant == 420 || variant == 421;
}

enum CommandFlag : std::uint32_t {
    command_flag_none = 0,
    command_flag_allow_protected_collectible = 1u << 0,
    // For direct player property writes, keep writing the requested value on
    // every game snapshot. Without this flag retain an additive display-space
    // offset over the game's recalculated baseline for the current run.
    command_flag_pin_property = 1u << 1,
    // set_pill commands carrying a pocket encyclopedia effect ID instead of
    // the already-resolved runtime colour value.
    command_flag_pill_effect = 1u << 2,
    // For set_resource only: add a positive amount to the value read on the
    // game thread, rather than applying an absolute controller-side target.
    command_flag_resource_delta = 1u << 3,
    // 生成怪物时附加永久魅惑友军标记（Charmed + FLAG_FRIENDLY）
    command_flag_spawn_friendly = 1u << 4,
};

inline constexpr std::uint32_t kKnownCommandFlags =
    command_flag_allow_protected_collectible | command_flag_pin_property |
    command_flag_pill_effect | command_flag_resource_delta |
    command_flag_spawn_friendly;

enum class CollectibleProtection : std::uint32_t {
    none = 0,
    quest_progression = 1,
    character_intrinsic = 2,
    special_state = 3,
};

inline constexpr CollectibleProtection GlobalCollectibleProtection(std::int32_t item_id) {
    switch (item_id) {
    case 238: // Key Piece 1
    case 239: // Key Piece 2
    case 327: // The Polaroid
    case 328: // The Negative
    case 550: // Broken Shovel (handle)
    case 551: // Broken Shovel (head)
    case 552: // Mom's Shovel
    case 626: // Knife Piece 1
    case 627: // Knife Piece 2
    case 633: // Dogma
    case 668: // Dad's Note
        return CollectibleProtection::quest_progression;
    case 619: // Birthright: several character effects are not safely reversible mid-room.
    case 721: // TMTRAINER: mutates the run's generated item behaviour while held.
        return CollectibleProtection::special_state;
    default:
        return CollectibleProtection::none;
    }
}

inline constexpr bool IsCharacterIntrinsicCandidate(std::int32_t item_id) {
    switch (item_id) {
    case 34:  // Book of Belial
    case 36:  // The Poop
    case 45:  // Yum Heart
    case 46:  // Lucky Foot
    case 105: // The D6
    case 117: // Dead Bird
    case 122: // Whore of Babylon
    case 157: // Bloody Lust
    case 214: // Anemic
    case 313: // Holy Mantle
    case 349: // Wooden Nickel
    case 357: // Box of Friends
    case 360: // Incubus
    case 477: // Void
    case 584: // Book of Virtues
    case 609: // Eternal D6
    case 704: // Berserk!
    case 705: // Dark Arts
    case 706: // Abyss
    case 710: // Bag of Crafting
    case 711: // Flip
    case 712: // Lemegeton
    case 713: // Sumptorium
    case 714: // Recall
    case 715: // Hold
    case 722: // Anima Sola
        return true;
    default:
        return false;
    }
}

inline constexpr bool IsCharacterIntrinsicCollectible(std::int32_t player_type,
                                                       std::int32_t item_id) {
    switch (player_type) {
    case 0: return item_id == 105;
    case 1: return item_id == 45;
    case 2: return item_id == 46;
    case 3: return item_id == 34;
    case 4: return item_id == 36;
    case 5: return item_id == 117 || item_id == 122;
    case 6: return item_id == 157;
    case 8:
    case 9: return item_id == 214;
    case 10: return item_id == 313 || item_id == 609;
    case 13: return item_id == 357 || item_id == 360;
    case 14: return item_id == 349;
    case 15: return item_id == 477;
    case 18: return item_id == 584;
    case 22: return item_id == 45;
    case 23: return item_id == 710;
    case 24: return item_id == 705;
    case 25: return item_id == 715;
    case 26: return item_id == 713;
    case 27: return item_id == 704;
    case 29:
    case 38: return item_id == 711;
    case 34: return item_id == 706;
    case 35:
    case 40: return item_id == 714;
    case 36: return item_id == 712;
    case 37:
    case 39: return item_id == 722;
    default: return false;
    }
}

inline constexpr CollectibleProtection ClassifyCollectibleProtection(
    std::int32_t item_id, std::int32_t player_type, bool removing) {
    const CollectibleProtection global = GlobalCollectibleProtection(item_id);
    if (global != CollectibleProtection::none) return global;
    if (removing && IsCharacterIntrinsicCollectible(player_type, item_id)) {
        return CollectibleProtection::character_intrinsic;
    }
    return CollectibleProtection::none;
}

enum MutationKind : std::int32_t {
    mutation_coins = 1,
    mutation_bombs = 2,
    mutation_keys = 3,
    mutation_red_hearts = 10,
    mutation_soul_hearts = 11,
    mutation_black_hearts = 12,
    mutation_bone_hearts = 13,
    mutation_rotten_hearts = 14,
    mutation_soul_black_layout = 15,
    mutation_health_layout = 16,
    mutation_red_rotten_layout = 17,
    mutation_red_max = 18,
    mutation_broken_hearts = 19,
    mutation_extra_lives = 20,
    mutation_active_charge = 30,
    mutation_trinket_layout = 31,
    mutation_card_layout = 32,
    mutation_pill_layout = 33,
    mutation_damage = 40,
    mutation_fire_rate = 41,
    mutation_range = 42,
    mutation_shot_speed = 43,
    mutation_luck = 44,
    mutation_active_item_one = 50,
    mutation_active_item_two = 51,
    mutation_active_item_three = 52,
};

enum MutationCapability : std::uint64_t {
    mutation_capability_none = 0,
    mutation_capability_coins = 1ull << 0,
    mutation_capability_bombs = 1ull << 1,
    mutation_capability_keys = 1ull << 2,
    mutation_capability_red_hearts = 1ull << 3,
    mutation_capability_soul_black_layout = 1ull << 4,
    mutation_capability_bone_hearts = 1ull << 5,
    mutation_capability_rotten_hearts = 1ull << 6,
    mutation_capability_extra_lives = 1ull << 7,
    mutation_capability_active_charge = 1ull << 8,
    mutation_capability_trinket_layout = 1ull << 9,
    mutation_capability_card_layout = 1ull << 10,
    mutation_capability_pill_layout = 1ull << 11,
    // Advanced, non-undoable entity creation. Kept separate from inventory
    // mutations so the controller can gate it behind the resolver report.
    mutation_capability_room_spawn = 1ull << 12,
    // Advanced, non-undoable room mutation. The Agent exposes this only when
    // entity enumeration, active-enemy checks, Kill and room-clear readback all
    // resolve for the supported executable.
    mutation_capability_room_clear = 1ull << 13,
    // Advanced room transition pinned to Game::ChangeRoom for the supported
    // executable. The command itself only accepts the read-back previous-room
    // index and always keeps the current dimension.
    mutation_capability_room_previous = 1ull << 14,
    // Advanced room door mutation. Only exposed when the current executable's
    // RoomDescriptor::GetDoor and GridEntity_Door::TryBlowOpen registrations
    // resolve together; unresolved builds remain read-only for this action.
    mutation_capability_room_doors = 1ull << 15,
    // Advanced floor reroll using the game's native collectible/pickup reroll
    // methods. This is deliberately separate because the native API affects
    // the current floor rather than only the visible room.
    mutation_capability_room_reroll = 1ull << 16,
    // Advanced re-entry of the current room through the verified Game::ChangeRoom
    // wrapper. It is separate from previous-room navigation so the UI can show
    // the more destructive reset action independently.
    mutation_capability_room_reset = 1ull << 17,
    mutation_capability_room_teleport = 1ull << 18,
    mutation_capability_run_speed = 1ull << 19,
    // Run-wide damage immunity through the verified native debug-flag getter
    // and toggle. It never extends a player's hurt cooldown.
    mutation_capability_run_god_mode = 1ull << 20,
    // Direct, reversible writes to Damage/MaxFireDelay/TearRange/ShotSpeed/Luck.
    mutation_capability_run_properties = 1ull << 21,
    // Native AddMaxHearts command routed through the invisible console bridge.
    mutation_capability_max_hearts = 1ull << 22,
    mutation_capability_active_items = 1ull << 23,
    // Hidden Lua Player:AddBrokenHearts path. This is an additive command
    // without a safe native readback/removal counterpart.
    mutation_capability_broken_hearts = 1ull << 24,
    // Hidden Lua Game:Spawn path anchored to Isaac.GetPlayer(index).Position.
    mutation_capability_player_pickup_spawn = 1ull << 25,
    // Direct actions are kept separate from replacement/layout writes so the
    // UI can fail closed when a build only exposes the latter.
    mutation_capability_active_item_actions = 1ull << 26,
    mutation_capability_pocket_item_use = 1ull << 27,
    mutation_capability_pocket_item_drop = 1ull << 28,
    mutation_capability_trinket_drop = 1ull << 29,
    mutation_capability_trinket_actions = 1ull << 30,
};

#pragma pack(push, 1)

struct PacketHeader {
    std::uint32_t magic;
    std::uint16_t protocol_version;
    PacketType packet_type;
    std::uint32_t packet_size;
};

struct HelloPacket {
    PacketHeader header;
    std::uint32_t process_id;
    std::uint32_t agent_version;
    std::uint32_t architecture;
};

struct HeartbeatPacket {
    PacketHeader header;
    std::uint32_t process_id;
    std::uint64_t monotonic_milliseconds;
};

struct CommandPacket {
    PacketHeader header;
    std::uint64_t request_id;
    CommandType command;
    std::int32_t player_index;
    std::int32_t item_id;
    std::int32_t value;
    std::int32_t slot;
    std::int32_t aux;
    std::uint32_t flags;
};

struct CommandResultPacket {
    PacketHeader header;
    std::uint64_t request_id;
    CommandType command;
    std::uint32_t status;
    std::int32_t player_index;
    std::int32_t item_id;
    std::int32_t value;
    std::int32_t slot;
    std::int32_t aux;
    std::uint32_t flags;
    std::int32_t before_count;
    std::int32_t after_count;
    std::int32_t before_aux;
    std::int32_t after_aux;
    std::int32_t before_aux2;
    std::int32_t after_aux2;
};

enum ResolverFlag : std::uint32_t {
    resolver_game_global = 1u << 0,
    resolver_get_player = 1u << 1,
    resolver_get_num_players = 1u << 2,
    resolver_has_collectible = 1u << 3,
    resolver_remove_collectible = 1u << 4,
    resolver_add_collectible = 1u << 5,
    resolver_get_collectible_num = 1u << 6,
    resolver_get_player_type = 1u << 7,
    resolver_get_hearts = 1u << 8,
    resolver_get_max_hearts = 1u << 9,
    resolver_get_soul_hearts = 1u << 10,
    resolver_get_black_hearts = 1u << 11,
    resolver_get_bone_hearts = 1u << 12,
    resolver_get_rotten_hearts = 1u << 13,
    resolver_get_num_coins = 1u << 14,
    resolver_get_num_bombs = 1u << 15,
    resolver_get_num_keys = 1u << 16,
    resolver_player_properties = 1u << 17,
    resolver_player_slots = 1u << 18,
    resolver_game_context = 1u << 19,
    resolver_player_combat = 1u << 20,
    resolver_add_resources = 1u << 21,
    resolver_add_health = 1u << 22,
    resolver_set_active_charge = 1u << 23,
    resolver_trinket_mutation = 1u << 24,
    resolver_card_pill_mutation = 1u << 25,
    resolver_is_bone_heart = 1u << 26,
    resolver_spawn_entity_desc = 1u << 27,
    resolver_room_clear = 1u << 28,
    resolver_room_previous = 1u << 29,
    resolver_room_change = 1u << 30,
    resolver_room_doors = 1u << 31,
};

struct ResolverReportPacket {
    PacketHeader header;
    std::uint32_t resolved_flags;
    std::uint32_t image_base;
    std::uint64_t mutation_capabilities;
};

struct CollectibleStack {
    std::int32_t item_id;
    std::int32_t count;
};

enum GameContextFlag : std::uint32_t {
    game_context_floor_room = 1u << 0,
    game_context_difficulty_time = 1u << 1,
    game_context_alive_enemies = 1u << 2,
    // Read-only previous-room index. A value of -1 means that the game has
    // no valid previous room (for example, at the start of a run).
    game_context_previous_room = 1u << 3,
    // Read-only, aggregated (Type, Variant, SubType) rows for the current
    // room. The flag is absent when the Agent cannot verify all three native
    // getters, so the controller never presents guessed entity identities.
    game_context_room_entities = 1u << 4,
};

enum PlayerStateFlag : std::uint32_t {
    player_state_type = 1u << 0,
    player_state_health = 1u << 1,
    player_state_resources = 1u << 2,
    player_state_properties = 1u << 3,
    player_state_slots = 1u << 4,
    player_state_combat = 1u << 5,
    player_state_health_layout = 1u << 6,
    player_state_trinket_capacity = 1u << 7,
    player_state_pocket_capacity = 1u << 8,
    player_state_smelted_trinkets = 1u << 9,
    player_state_smelted_exact = 1u << 10,
    // A same-run last-good sample, not a confirmed current inventory.
    player_state_smelted_stale = 1u << 11,
};

enum PlayerCombatFlag : std::uint32_t {
    player_combat_can_fly = 1u << 0,
    player_combat_sub_player = 1u << 1,
    player_combat_coop_ghost = 1u << 2,
};

inline constexpr std::size_t kActiveSlotCount = 3;
inline constexpr std::size_t kPocketSlotCount = 4;
inline constexpr std::size_t kTrinketSlotCount = 2;

struct PlayerState {
    std::uint32_t flags;
    std::int32_t player_type;
    std::int32_t hearts;
    std::int32_t max_hearts;
    std::int32_t soul_hearts;
    std::int32_t black_hearts;
    std::uint32_t black_heart_mask;
    std::int32_t bone_hearts;
    std::uint32_t bone_heart_mask;
    std::int32_t rotten_hearts;
    std::int32_t coins;
    std::int32_t bombs;
    std::int32_t keys;
    float damage;
    float move_speed;
    float tear_range;
    float tear_height;
    float shot_speed;
    float max_fire_delay;
    float tear_falling_speed;
    float luck;
    std::int32_t active_items[kActiveSlotCount];
    std::int32_t active_charges[kActiveSlotCount];
    std::int32_t battery_charges[kActiveSlotCount];
    std::int32_t cards[kPocketSlotCount];
    std::int32_t pills[kPocketSlotCount];
    std::int32_t trinkets[kTrinketSlotCount];
    std::int32_t max_trinkets;
    std::int32_t max_pocket_items;
    std::uint32_t weapon_type_mask;
    std::uint32_t combat_flags;
    std::int32_t extra_lives;
    // Bits 0..4: damage/rate/range/shot speed/luck, bit 5: movement speed.
    // Authoritative per-entity pin state, including linked twins/forms.
    std::uint32_t property_pin_mask;
    // Exact: low byte = normal count, high byte = golden count. Otherwise
    // the value is swallowed effect units (normal + 2 * golden), not a
    // fabricated count or gold classification. Only valid with its flag.
    std::uint16_t smelted_trinkets[kMaxSupportedTrinketId + 1];
};

inline constexpr std::uint32_t kMaxReportedCollectibles = 256;
inline constexpr std::uint32_t kMaxReportedRoomEntityTypes = 64;

struct RoomEntityStack {
    std::int32_t type;
    std::int32_t variant;
    std::int32_t subtype;
    std::int32_t count;
};

struct GameStatePacket {
    PacketHeader header;
    std::uint32_t game_active;
    std::uint32_t player_count;
    std::uint32_t selected_player_index;
    std::uint64_t snapshot_sequence;
    std::uint64_t monotonic_milliseconds;
    std::uint32_t reported_collectible_count;
    std::uint32_t total_collectible_types;
    std::uint32_t context_flags;
    std::int32_t stage;
    std::int32_t stage_type;
    std::int32_t room_index;
    std::int32_t previous_room_index;
    std::int32_t room_type;
    std::int32_t difficulty;
    std::uint32_t frame_count;
    std::int32_t alive_enemies;
    std::uint32_t reported_room_entity_count;
    std::uint32_t total_room_entity_types;
    std::uint32_t total_room_entities;
    PlayerState players[kMaxPlayers];
    CollectibleStack collectibles[kMaxReportedCollectibles];
    RoomEntityStack room_entities[kMaxReportedRoomEntityTypes];
    std::uint32_t god_mode_override_active;
};

struct DispatcherReportPacket {
    PacketHeader header;
    std::uint32_t installed;
    std::uint32_t window_thread_id;
    std::uint32_t dispatch_thread_id;
    std::uint32_t status;
};

// Read diagnostics are independent of the transport heartbeat. A live pipe
// does not imply that a native game interface or a snapshot is usable.
enum RuntimeReadGroup : std::uint32_t {
    runtime_read_players = 1u << 0,
    runtime_read_context = 1u << 1,
    runtime_read_type = 1u << 2,
    runtime_read_health = 1u << 3,
    runtime_read_resources = 1u << 4,
    runtime_read_properties = 1u << 5,
    runtime_read_slots = 1u << 6,
    runtime_read_combat = 1u << 7,
    runtime_read_collectibles = 1u << 8,
    runtime_read_overrides = 1u << 9,
};

struct RuntimeReadReportPacket {
    PacketHeader header;
    std::uint32_t status; // Win32 status; ERROR_SUCCESS also covers the menu.
    std::uint32_t available_groups;
    std::uint32_t failed_groups;
    std::uint32_t exception_code;
};

static_assert(sizeof(CommandPacket) == 48);
static_assert(sizeof(CommandResultPacket) == 76);
static_assert(GlobalCollectibleProtection(238) == CollectibleProtection::quest_progression);
static_assert(GlobalCollectibleProtection(619) == CollectibleProtection::special_state);
static_assert(IsCharacterIntrinsicCollectible(23, 710));
static_assert(IsCharacterIntrinsicCollectible(37, 722));
static_assert(IsValidTrinketValue(1));
static_assert(IsValidTrinketValue(kTrinketGoldenFlag | kMaxSupportedTrinketId));
static_assert(!IsValidTrinketValue(kMaxSupportedTrinketId + 1));
static_assert(IsValidCardValue(97));
static_assert(IsValidPillValue(14));
static_assert(IsValidPillValue(kPillGiantFlag | 14));
static_assert(!IsValidCardValue(98));
static_assert(!IsCharacterIntrinsicCollectible(0, 710));
static_assert(sizeof(GameStatePacket) <= kMaxPacketSize);

#pragma pack(pop)

template <typename Packet>
PacketHeader MakeHeader(PacketType packet_type) {
    return PacketHeader{
        kProtocolMagic,
        kProtocolVersion,
        packet_type,
        static_cast<std::uint32_t>(sizeof(Packet)),
    };
}

inline bool IsValidHeader(const PacketHeader& header) {
    return header.magic == kProtocolMagic &&
           header.protocol_version == kProtocolVersion &&
           header.packet_size >= sizeof(PacketHeader) &&
           header.packet_size <= kMaxPacketSize;
}

inline std::wstring PipeNameForProcess(DWORD process_id) {
    return std::wstring(kPipePrefix) + std::to_wstring(process_id);
}

} // namespace isaac_lens
