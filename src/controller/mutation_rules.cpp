#include "mutation_rules.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

#include "protocol.h"
#include "controller_command_registry.h"

namespace isaac_lens::controller::mutation_rules {

std::wstring TrinketDisplayLabel(std::int32_t value) {
    if (value == 0) return L"空";
    if (!isaac_lens::IsValidTrinketValue(value)) return L"无效";
    const bool golden = (value & isaac_lens::kTrinketGoldenFlag) != 0;
    const int id = value & isaac_lens::kTrinketIdMask;
    return golden ? L"金色 #" + std::to_wstring(id) : L"#" + std::to_wstring(id);
}

std::wstring FormatModifierNumber(double value, int decimals) {
    std::wostringstream stream;
    stream << std::fixed << std::setprecision(decimals) << value;
    std::wstring text = stream.str();
    const auto decimal = text.find(L'.');
    if (decimal != std::wstring::npos) {
        while (!text.empty() && text.back() == L'0') text.pop_back();
        if (!text.empty() && text.back() == L'.') text.pop_back();
    }
    return text.empty() ? L"0" : text;
}

double TearRangeDisplayValue(float internal) {
    return static_cast<double>(internal) /
        isaac_lens::kTearRangeInternalUnitsPerDisplayUnit;
}

std::wstring FormatHalfHearts(int half_hearts) {
    return half_hearts < 0 ? L"—" : FormatModifierNumber(half_hearts / 2.0, 1);
}

std::uint32_t BuildBlackHeartMask(int total_soul_half_units, int target_black_half_units) {
    total_soul_half_units = std::clamp(total_soul_half_units, 0, 64);
    target_black_half_units = std::clamp(target_black_half_units, 0, total_soul_half_units);
    const int slots = (total_soul_half_units + 1) / 2;
    std::uint32_t mask = 0;
    int remaining = target_black_half_units;
    for (int index = 0; index < slots && remaining > 0; ++index) {
        const int capacity = ((total_soul_half_units & 1) != 0 && index == slots - 1) ? 1 : 2;
        if (remaining >= capacity) {
            mask |= (1u << index);
            remaining -= capacity;
        }
    }
    return mask;
}

std::uint32_t BuildBoneHeartMask(int total_soul_half_units, int bones) {
    const int first_bone = (std::clamp(total_soul_half_units, 0, 64) + 1) / 2;
    const int count = std::clamp(bones, 0, std::max(0, 32 - first_bone));
    if (count == 0) return 0;
    const std::uint32_t run = count == 32 ? 0xFFFFFFFFu : ((1u << count) - 1u);
    return run << first_bone;
}

bool ModifierRowUsesBasicPickup(ModifierRow row, int& variant, int& subtype) {
    switch (row) {
    case ModifierRow::red_hearts:
        variant = 10; subtype = 1; return true;
    case ModifierRow::soul_hearts:
        variant = 10; subtype = 3; return true;
    case ModifierRow::eternal_hearts:
        variant = 10; subtype = 4; return true;
    case ModifierRow::black_hearts:
        variant = 10; subtype = 6; return true;
    case ModifierRow::golden_hearts:
        variant = 10; subtype = 7; return true;
    case ModifierRow::bone_hearts:
        variant = 10; subtype = 11; return true;
    case ModifierRow::rotten_hearts:
        variant = 10; subtype = 12; return true;
    case ModifierRow::golden_bombs:
        variant = 40; subtype = 4; return true;
    case ModifierRow::golden_keys:
        variant = 30; subtype = 2; return true;
    default:
        return false;
    }
}

bool ModifierRowUsesBasicPickup(ModifierRow row) {
    int variant = 0;
    int subtype = 0;
    return ModifierRowUsesBasicPickup(row, variant, subtype);
}

bool ModifierRowUsesBrokenHearts(ModifierRow row) {
    return row == ModifierRow::broken_hearts;
}

bool ModifierRowIsGeneratedResource(ModifierRow row) {
    int variant = 0;
    int subtype = 0;
    return ModifierRowUsesBasicPickup(row, variant, subtype) ||
        ModifierRowUsesBrokenHearts(row);
}

bool ModifierRowSupportsPin(ModifierRow row) {
    switch (row) {
    case ModifierRow::damage:
    case ModifierRow::fire_rate:
    case ModifierRow::range:
    case ModifierRow::shot_speed:
    case ModifierRow::move_speed:
    case ModifierRow::luck:
        return true;
    default:
        return false;
    }
}

bool ModifierRowSupportsActions(ModifierRow row) {
    switch (row) {
    case ModifierRow::active_slot_one:
    case ModifierRow::active_slot_two:
    case ModifierRow::active_slot_three:
    case ModifierRow::trinket_slot_one:
    case ModifierRow::trinket_slot_two:
    case ModifierRow::card_slot_one:
    case ModifierRow::card_slot_two:
    case ModifierRow::pill_slot_one:
    case ModifierRow::pill_slot_two:
        return true;
    default:
        return false;
    }
}

int PropertyMutationKindForRow(ModifierRow row) {
    switch (row) {
    case ModifierRow::damage: return isaac_lens::mutation_damage;
    case ModifierRow::fire_rate: return isaac_lens::mutation_fire_rate;
    case ModifierRow::range: return isaac_lens::mutation_range;
    case ModifierRow::shot_speed: return isaac_lens::mutation_shot_speed;
    case ModifierRow::luck: return isaac_lens::mutation_luck;
    default: return 0;
    }
}

int PropertyPinIndexForMutationKind(std::int32_t kind) {
    switch (kind) {
    case isaac_lens::mutation_damage: return 0;
    case isaac_lens::mutation_fire_rate: return 1;
    case isaac_lens::mutation_range: return 2;
    case isaac_lens::mutation_shot_speed: return 3;
    case isaac_lens::mutation_luck: return 4;
    default: return -1;
    }
}

int PropertyPinIndexForRow(ModifierRow row) {
    return PropertyPinIndexForMutationKind(PropertyMutationKindForRow(row));
}

const wchar_t* MutationValueLabel(std::int32_t kind) {
    switch (kind) {
    case isaac_lens::mutation_coins: return L"硬币";
    case isaac_lens::mutation_bombs: return L"炸弹";
    case isaac_lens::mutation_keys: return L"钥匙";
    case isaac_lens::mutation_red_hearts: return L"红心";
    case isaac_lens::mutation_soul_black_layout: return L"魂心/黑心布局";
    case isaac_lens::mutation_health_layout: return L"魂心/黑心/骨心布局";
    case isaac_lens::mutation_red_rotten_layout: return L"红心/腐心布局";
    case isaac_lens::mutation_red_max: return L"红心上限";
    case isaac_lens::mutation_bone_hearts: return L"骨心";
    case isaac_lens::mutation_rotten_hearts: return L"腐心";
    case isaac_lens::mutation_extra_lives: return L"额外生命";
    case isaac_lens::mutation_active_charge: return L"主动充能";
    case isaac_lens::mutation_trinket_layout: return L"饰品布局";
    case isaac_lens::mutation_card_layout: return L"卡牌槽位";
    case isaac_lens::mutation_pill_layout: return L"胶囊槽位";
    case isaac_lens::mutation_damage: return L"伤害";
    case isaac_lens::mutation_fire_rate: return L"射速";
    case isaac_lens::mutation_range: return L"射程";
    case isaac_lens::mutation_shot_speed: return L"弹速";
    case isaac_lens::mutation_luck: return L"幸运";
    case isaac_lens::mutation_active_item_one: return L"主动道具槽 1";
    case isaac_lens::mutation_active_item_two: return L"主动道具槽 2";
    case isaac_lens::mutation_active_item_three: return L"主动道具槽 3";
    default: return L"数值";
    }
}

std::uint64_t MutationCapabilityForKind(std::int32_t kind) {
    return commands::ValueCapability(kind);
}

bool SupportsWrite(ModifierRow row, const ModifierWriteContext& context) {
    if (!context.writable) return false;
    switch (row) {
    case ModifierRow::red_hearts:
    case ModifierRow::soul_hearts:
    case ModifierRow::black_hearts:
    case ModifierRow::bone_hearts:
    case ModifierRow::rotten_hearts:
    case ModifierRow::eternal_hearts:
    case ModifierRow::golden_hearts:
    case ModifierRow::golden_bombs:
    case ModifierRow::golden_keys:
        return (context.capabilities & isaac_lens::mutation_capability_player_pickup_spawn) != 0;
    case ModifierRow::broken_hearts:
        return (context.capabilities & isaac_lens::mutation_capability_broken_hearts) != 0;
    case ModifierRow::red_max:
        return (context.capabilities & isaac_lens::mutation_capability_max_hearts) != 0;
    case ModifierRow::coins:
    case ModifierRow::bombs:
    case ModifierRow::keys:
        return commands::EditorAllowed(isaac_lens::CommandType::set_resource,
            context.writable, context.capabilities);
    case ModifierRow::move_speed:
        return (context.capabilities & isaac_lens::mutation_capability_run_speed) != 0;
    case ModifierRow::damage:
    case ModifierRow::fire_rate:
    case ModifierRow::range:
    case ModifierRow::shot_speed:
    case ModifierRow::luck:
        return (context.capabilities & isaac_lens::mutation_capability_run_properties) != 0;
    case ModifierRow::active_charge:
        return commands::EditorAllowed(isaac_lens::CommandType::set_active_charge,
            context.writable, context.capabilities);
    case ModifierRow::active_slot_one:
    case ModifierRow::active_slot_two:
    case ModifierRow::active_slot_three:
        return (context.capabilities & isaac_lens::mutation_capability_active_items) != 0 &&
            commands::SlotAvailable(commands::EquipmentSlot::active,
                context.selected_player, context.selected_player_index, context.player_count);
    case ModifierRow::extra_lives:
        return (context.capabilities & (isaac_lens::mutation_capability_extra_lives |
                isaac_lens::mutation_capability_room_spawn)) != 0;
    case ModifierRow::god_mode:
        return (context.capabilities & isaac_lens::mutation_capability_run_god_mode) != 0;
    case ModifierRow::trinket_slot_one:
    case ModifierRow::trinket_slot_two:
        if (!commands::EditorAllowed(isaac_lens::CommandType::set_trinket,
                context.writable, context.capabilities)) {
            return false;
        }
        return row != ModifierRow::trinket_slot_two ||
            commands::SlotAvailable(commands::EquipmentSlot::trinket_second,
                context.selected_player, context.selected_player_index, context.player_count);
    case ModifierRow::card_slot_one:
    case ModifierRow::card_slot_two:
        if (!commands::EditorAllowed(isaac_lens::CommandType::set_card,
                context.writable, context.capabilities)) {
            return false;
        }
        return row != ModifierRow::card_slot_two ||
            commands::SlotAvailable(commands::EquipmentSlot::pocket_second,
                context.selected_player, context.selected_player_index, context.player_count);
    case ModifierRow::pill_slot_one:
    case ModifierRow::pill_slot_two:
        if (!commands::EditorAllowed(isaac_lens::CommandType::set_pill,
                context.writable, context.capabilities)) {
            return false;
        }
        return row != ModifierRow::pill_slot_two ||
            commands::SlotAvailable(commands::EquipmentSlot::pocket_second,
                context.selected_player, context.selected_player_index, context.player_count);
    default:
        return false;
    }
}

std::wstring LockReason(ModifierRow row, const ModifierWriteContext& context) {
    if (SupportsWrite(row, context)) {
        return ModifierRowIsGeneratedResource(row)
            ? L"可生成 · + 或输入数量"
            : L"可写 · 回车或 ± 应用";
    }
    if (!context.active_pipe_session || !context.inventory_active) {
        return L"等待 · 连接并读取当前局";
    }
    if (!context.capabilities_known) {
        return L"等待 · 正在确认当前版本能力";
    }
    if (!context.dispatcher_ready) {
        return L"等待 · 游戏线程写入调度器未就绪";
    }
    if (context.transaction_busy) {
        return L"等待 · 当前修改正在等待游戏回读";
    }
    if (ModifierRowUsesBasicPickup(row) &&
        (context.capabilities & isaac_lens::mutation_capability_player_pickup_spawn) == 0) {
        return L"等待 · 当前版本未通过角色脚边生成校验";
    }
    if (ModifierRowUsesBrokenHearts(row) &&
        (context.capabilities & isaac_lens::mutation_capability_broken_hearts) == 0) {
        return L"等待 · 当前版本未通过破碎心生成校验";
    }
    if ((row == ModifierRow::trinket_slot_two && context.selected_player != nullptr &&
         context.selected_player_index < context.player_count &&
         context.selected_player->max_trinkets < 2) ||
        ((row == ModifierRow::card_slot_two || row == ModifierRow::pill_slot_two) &&
         context.selected_player != nullptr &&
         context.selected_player_index < context.player_count &&
         context.selected_player->max_pocket_items < 2)) {
        return L"锁定 · 没有第二槽位";
    }
    return L"当前版本未提供该操作";
}

std::wstring DisplayValue(ModifierRow row,
                          const isaac_lens::PlayerState* player,
                          const ModifierDisplayContext& context) {
    if (ModifierRowIsGeneratedResource(row)) return L"";
    if (player == nullptr) return L"—";
    const bool health = (player->flags & isaac_lens::player_state_health) != 0;
    const bool resources = (player->flags & isaac_lens::player_state_resources) != 0;
    const bool properties = (player->flags & isaac_lens::player_state_properties) != 0;
    const bool slots = (player->flags & isaac_lens::player_state_slots) != 0;
    const bool combat = (player->flags & isaac_lens::player_state_combat) != 0;
    switch (row) {
    case ModifierRow::red_max: return health ? FormatHalfHearts(player->max_hearts) : L"—";
    case ModifierRow::red_hearts: return health ? FormatHalfHearts(player->hearts) : L"—";
    case ModifierRow::soul_hearts:
        return health ? FormatHalfHearts(std::max(0, player->soul_hearts - player->black_hearts)) : L"—";
    case ModifierRow::black_hearts: return health ? FormatHalfHearts(player->black_hearts) : L"—";
    case ModifierRow::bone_hearts: return health ? std::to_wstring(player->bone_hearts) : L"—";
    case ModifierRow::rotten_hearts: return health ? std::to_wstring(player->rotten_hearts) : L"—";
    case ModifierRow::coins: return resources ? std::to_wstring(player->coins) : L"—";
    case ModifierRow::bombs: return resources ? std::to_wstring(player->bombs) : L"—";
    case ModifierRow::keys: return resources ? std::to_wstring(player->keys) : L"—";
    case ModifierRow::damage: return properties ? FormatModifierNumber(player->damage) : L"—";
    case ModifierRow::fire_rate:
        return properties ? FormatModifierNumber(30.0 / (player->max_fire_delay + 1.0), 2) : L"—";
    case ModifierRow::range:
        return properties ? FormatModifierNumber(TearRangeDisplayValue(player->tear_range)) : L"—";
    case ModifierRow::shot_speed: return properties ? FormatModifierNumber(player->shot_speed) : L"—";
    case ModifierRow::move_speed: return properties ? FormatModifierNumber(player->move_speed) : L"—";
    case ModifierRow::luck: return properties ? FormatModifierNumber(player->luck) : L"—";
    case ModifierRow::active_charge: return slots ? std::to_wstring(player->active_charges[0]) : L"—";
    case ModifierRow::extra_lives: return combat ? std::to_wstring(player->extra_lives) : L"—";
    case ModifierRow::god_mode:
        return context.god_mode_active ? L"开启" : L"关闭";
    case ModifierRow::active_slot_one:
    case ModifierRow::active_slot_two:
    case ModifierRow::active_slot_three: {
        const int slot = static_cast<int>(row) - static_cast<int>(ModifierRow::active_slot_one);
        if (!slots || player->active_items[slot] <= 0) return L"空";
        const int item_id = player->active_items[slot];
        const std::wstring name = context.item_display_name
            ? context.item_display_name(item_id) : L"";
        return L"#" + std::to_wstring(item_id) +
            (name.empty() ? L"" : L" " + name);
    }
    case ModifierRow::trinket_slot_one:
    case ModifierRow::trinket_slot_two:
    case ModifierRow::card_slot_one:
    case ModifierRow::card_slot_two:
    case ModifierRow::pill_slot_one:
    case ModifierRow::pill_slot_two: {
        if (!slots) return L"—";
        const bool trinket = row == ModifierRow::trinket_slot_one || row == ModifierRow::trinket_slot_two;
        const bool card = row == ModifierRow::card_slot_one || row == ModifierRow::card_slot_two;
        const int slot = (row == ModifierRow::trinket_slot_two || row == ModifierRow::card_slot_two ||
                          row == ModifierRow::pill_slot_two) ? 1 : 0;
        const int value = trinket ? player->trinkets[slot] : card ? player->cards[slot] : player->pills[slot];
        if (value == 0) return L"空";
        const std::wstring name = context.equipment_display_name
            ? context.equipment_display_name(row, value) : L"";
        return (trinket ? TrinketDisplayLabel(value) : L"#" + std::to_wstring(value)) +
            (name.empty() ? L"" : L" " + name);
    }
    default: return L"—";
    }
}

} // namespace isaac_lens::controller::mutation_rules
