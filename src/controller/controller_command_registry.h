#pragma once

#include <string>
#include "protocol.h"

namespace isaac_lens::controller::commands {

// Parameter-independent commands. Value transactions use the separate kind
// registry below: a single-resource packet must not require all three resources.
struct Descriptor {
    CommandType command;
    const wchar_t* name;
    std::uint64_t capability;
    std::uint32_t context_flags;
};
inline constexpr Descriptor registry[] = {
    {CommandType::run_trinket_action, L"饰品操作", mutation_capability_trinket_actions, game_context_floor_room},
    {CommandType::run_set_god_mode, L"临时无敌", mutation_capability_run_god_mode, 0},
    {CommandType::run_set_speed, L"修改移速", mutation_capability_run_speed, 0},
    {CommandType::run_restore_speed, L"恢复移速", mutation_capability_run_speed, 0},
    {CommandType::room_clear, L"清理房间", mutation_capability_room_clear,
        game_context_floor_room | game_context_alive_enemies},
    {CommandType::room_previous, L"返回上一房间", mutation_capability_room_previous,
        game_context_floor_room | game_context_previous_room},
    {CommandType::room_open_doors, L"打开房门", mutation_capability_room_doors, game_context_floor_room},
    {CommandType::room_reroll, L"重掷房间", mutation_capability_room_reroll, game_context_floor_room},
    {CommandType::room_reset, L"重置房间", mutation_capability_room_reset, game_context_floor_room},
    {CommandType::room_teleport, L"房间传送", mutation_capability_room_teleport, game_context_floor_room},
    {CommandType::room_spawn_pickup, L"生成道具底座", mutation_capability_room_spawn, game_context_floor_room},
    {CommandType::room_spawn_enemy, L"生成怪物", mutation_capability_room_spawn, game_context_floor_room},
    {CommandType::room_spawn_basic_pickup, L"生成基础掉落", mutation_capability_room_spawn, game_context_floor_room},
    {CommandType::room_spawn_player_pickup, L"玩家脚边生成掉落",
        mutation_capability_player_pickup_spawn, game_context_floor_room},
    {CommandType::run_use_active_item, L"使用当前主动道具",
        mutation_capability_active_item_actions, 0},
    {CommandType::run_full_charge_active, L"充满当前主动道具",
        mutation_capability_active_item_actions, 0},
    {CommandType::run_use_card, L"使用当前卡牌",
        mutation_capability_pocket_item_use, 0},
    {CommandType::run_use_pill, L"使用当前胶囊",
        mutation_capability_pocket_item_use, 0},
    {CommandType::run_drop_pocket_item, L"丢弃当前口袋物品",
        mutation_capability_pocket_item_drop, 0},
    {CommandType::run_drop_trinket, L"丢弃当前饰品",
        mutation_capability_trinket_drop, 0},
};
inline const Descriptor* Find(CommandType command) {
    for (const auto& entry : registry) if (entry.command == command) return &entry;
    return nullptr;
}
struct Context {
    bool writable = false;
    bool advanced_mode = false;
    std::uint64_t capabilities = 0;
    std::uint32_t context_flags = 0;
    int alive_enemies = -1;
    int room_index = 0;
    int previous_room_index = -1;
};
struct Availability {
    bool allowed;
    std::wstring reason;
};
inline constexpr std::uint64_t resource_capabilities =
    mutation_capability_coins | mutation_capability_bombs | mutation_capability_keys;
inline constexpr std::uint64_t health_capabilities =
    mutation_capability_red_hearts | mutation_capability_soul_black_layout |
    mutation_capability_rotten_hearts;

struct ValueDescriptor {
    std::int32_t kind;
    std::uint64_t capability;
};
inline constexpr ValueDescriptor value_registry[] = {
    {mutation_coins, mutation_capability_coins},
    {mutation_bombs, mutation_capability_bombs},
    {mutation_keys, mutation_capability_keys},
    {mutation_red_hearts, mutation_capability_red_hearts},
    {mutation_soul_black_layout, mutation_capability_soul_black_layout},
    {mutation_health_layout, mutation_capability_soul_black_layout},
    {mutation_red_rotten_layout, mutation_capability_red_hearts | mutation_capability_rotten_hearts},
    {mutation_red_max, mutation_capability_max_hearts},
    {mutation_bone_hearts, mutation_capability_bone_hearts},
    {mutation_rotten_hearts, mutation_capability_rotten_hearts},
    {mutation_extra_lives, mutation_capability_extra_lives},
    {mutation_active_charge, mutation_capability_active_charge},
    {mutation_trinket_layout, mutation_capability_trinket_layout},
    {mutation_card_layout, mutation_capability_card_layout},
    {mutation_pill_layout, mutation_capability_pill_layout},
    {mutation_damage, mutation_capability_run_properties},
    {mutation_fire_rate, mutation_capability_run_properties},
    {mutation_range, mutation_capability_run_properties},
    {mutation_shot_speed, mutation_capability_run_properties},
    {mutation_luck, mutation_capability_run_properties},
    {mutation_active_item_one, mutation_capability_active_items},
    {mutation_active_item_two, mutation_capability_active_items},
    {mutation_active_item_three, mutation_capability_active_items},
};
inline constexpr std::uint64_t ValueCapability(std::int32_t kind) {
    for (const auto& entry : value_registry)
        if (entry.kind == kind) return entry.capability;
    return mutation_capability_none;
}
inline constexpr bool HasAll(std::uint64_t available, std::uint64_t required) {
    return required != 0 && (available & required) == required;
}
// Entry-level requirements for grouped editors, not wire-packet requirements.
// Slot capacity, input validation, snapshot checks and rollback stay with the
// existing request/transaction implementation.
inline constexpr std::uint64_t EditorCapability(CommandType command) {
    switch (command) {
    case CommandType::set_resource: return resource_capabilities;
    case CommandType::set_health: return health_capabilities;
    case CommandType::set_active_charge: return ValueCapability(mutation_active_charge);
    case CommandType::set_trinket: return ValueCapability(mutation_trinket_layout);
    case CommandType::set_card: return ValueCapability(mutation_card_layout);
    case CommandType::set_pill: return ValueCapability(mutation_pill_layout);
    default: return 0;
    }
}
inline bool EditorAllowed(CommandType command, bool writable, std::uint64_t capabilities) {
    return writable && HasAll(capabilities, EditorCapability(command));
}
enum class EquipmentSlot { active, trinket_second, pocket_second };
inline bool SlotAvailable(EquipmentSlot slot, const PlayerState* player,
                          std::uint32_t index, std::uint32_t count) {
    if (player == nullptr || index >= count) return false;
    switch (slot) {
    case EquipmentSlot::active: return (player->flags & player_state_slots) != 0;
    case EquipmentSlot::trinket_second: return player->max_trinkets >= 2;
    case EquipmentSlot::pocket_second: return player->max_pocket_items >= 2;
    default: return false;
    }
}
inline Availability Evaluate(CommandType command, const Context& context) {
    const auto* entry = Find(command);
    if (entry == nullptr) return {false, L"命令尚未接入统一规则"};
    if (!context.writable) return {false, L"当前写入会话未就绪或有修改尚未完成"};
    if ((context.capabilities & entry->capability) != entry->capability)
        return {false, std::wstring(L"当前连接未提供“") + entry->name + L"”所需的写入能力"};
    if ((context.context_flags & entry->context_flags) != entry->context_flags)
        return {false, L"所需房间状态尚未回读，请等待游戏状态更新"};
    if (command == CommandType::room_clear && context.alive_enemies <= 0)
        return {false, L"当前房间没有可清理的活跃敌人"};
    if (command == CommandType::room_previous &&
        (context.room_index < -20 || context.room_index > 168 ||
         context.previous_room_index < 0 || context.previous_room_index > 168 ||
         context.previous_room_index == context.room_index))
        return {false, L"没有可返回的有效上一房间记录"};
    return {true, {}};
}
} // namespace isaac_lens::controller::commands
