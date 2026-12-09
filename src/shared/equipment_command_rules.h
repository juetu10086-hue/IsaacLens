#pragma once

#include "protocol.h"

namespace isaac_lens::equipment_commands {

// Wire-level validation only. No UI mode, transaction purpose, busy state or
// cached player snapshot belongs here. Apply, undo and rollback share the same
// packet contract; live capacity and API availability remain Agent checks.
enum class Error { none, kind, flags, value, slot, capacity, layout };
inline constexpr bool Handles(CommandType command) {
    return command == CommandType::set_trinket ||
        command == CommandType::set_card || command == CommandType::set_pill ||
        command == CommandType::run_use_active_item ||
        command == CommandType::run_full_charge_active ||
        command == CommandType::run_use_card || command == CommandType::run_use_pill ||
        command == CommandType::run_drop_pocket_item || command == CommandType::run_drop_trinket;
}
inline constexpr Error Validate(CommandType command, std::int32_t kind,
                                std::int32_t value, std::int32_t slot,
                                std::int32_t capacity, std::uint32_t flags) {
    if (!Handles(command)) return Error::none; // Preserve unmigrated paths.
    if (command == CommandType::run_use_active_item ||
        command == CommandType::run_full_charge_active) {
        if (kind < mutation_active_item_one || kind > mutation_active_item_three) return Error::kind;
        if (flags != command_flag_none || slot < 0 || slot >= static_cast<int>(kActiveSlotCount)) return Error::slot;
        if (kind - mutation_active_item_one != slot) return Error::layout;
        if (value < 1 || value > kMaxSupportedCollectibleId || capacity < 0) return Error::value;
        return Error::none;
    }
    if (command == CommandType::run_use_card || command == CommandType::run_use_pill) {
        if (flags != command_flag_none || slot < 0 || slot >= static_cast<int>(kPocketSlotCount) || capacity < 1 || capacity > static_cast<int>(kPocketSlotCount)) return Error::slot;
        if (slot >= capacity) return Error::capacity;
        if (command == CommandType::run_use_card) {
            if (!IsValidCardValue(kind) || kind == 0 || value != 0) return Error::value;
        } else if (!IsValidPillValue(kind) || kind == 0 || value != 0) return Error::value;
        return Error::none;
    }
    if (command == CommandType::run_drop_pocket_item) {
        if (flags != command_flag_none || slot < 0 || slot >= static_cast<int>(kPocketSlotCount) || capacity < 1 || capacity > static_cast<int>(kPocketSlotCount) || slot >= capacity) return Error::slot;
        if (value != 0 && value != 1) return Error::kind;
        if (kind == 0) return Error::value;
        return value == 0 ? (IsValidCardValue(kind) && kind != 0 ? Error::none : Error::value)
                          : (IsValidPillValue(kind) && kind != 0 ? Error::none : Error::value);
    }
    if (command == CommandType::run_drop_trinket) {
        if (flags != command_flag_none || slot < 0 || slot >= static_cast<int>(kTrinketSlotCount) || capacity < 1 || capacity > static_cast<int>(kTrinketSlotCount) || slot >= capacity) return Error::slot;
        if (!IsValidTrinketValue(kind) || kind == 0 || !IsValidTrinketValue(value)) return Error::value;
        return Error::none;
    }
    if (command == CommandType::set_trinket) {
        if (kind != mutation_trinket_layout) return Error::kind;
        if (flags != command_flag_none) return Error::flags;
        if (!IsValidTrinketValue(value) || !IsValidTrinketValue(slot)) return Error::value;
        if (value == 0 && slot != 0) return Error::layout;
        if (capacity < 1 || capacity > static_cast<int>(kTrinketSlotCount)) return Error::capacity;
        return Error::none;
    }
    const bool card = command == CommandType::set_card;
    if (kind != (card ? mutation_card_layout : mutation_pill_layout)) return Error::kind;
    const bool effect = !card && (flags & command_flag_pill_effect) != 0;
    if (flags != (effect ? command_flag_pill_effect : command_flag_none)) return Error::flags;
    if (slot < 0 || slot >= static_cast<int>(kPocketSlotCount)) return Error::slot;
    if (card ? !IsValidCardValue(value) :
        effect ? !IsValidPillEffect(value) : !IsValidPillValue(value)) return Error::value;
    if (capacity < 1 || capacity > static_cast<int>(kPocketSlotCount)) return Error::capacity;
    return Error::none;
}
inline const wchar_t* Message(Error error) {
    switch (error) {
    case Error::none: return L"";
    case Error::kind: return L"装备命令与数值种类不匹配";
    case Error::flags: return L"装备命令包含不支持的操作标志";
    case Error::value: return L"装备 ID、胶囊颜色或效果 ID 超出有效范围";
    case Error::slot: return L"口袋槽位编号超出有效范围";
    case Error::capacity: return L"装备槽位容量快照无效，请等待游戏状态回读";
    case Error::layout: return L"不能在第一个饰品槽为空时写入第二个饰品槽";
    default: return L"装备命令参数无效";
    }
}
} // namespace isaac_lens::equipment_commands
