#pragma once

#include <cstdint>
#include <string>
#include "trinket_actions.h"

namespace isaac_lens::controller::trinket_panel {

// Shared by popup presentation and the final send-time check. Optional slot
// readback must not disable operations that validate their own state in Lua.
struct ViewState {
    bool connected = false, active = false, advanced = false, writable = false;
    bool busy = false, slots_valid = false, visuals_deferred = false;
    bool commands_stopped = false;
    bool queue_supported = false;
    std::uint32_t player = 0;
    std::uint64_t session = 0, capabilities = 0;
    std::uint64_t run_generation = 0;
    int slot_zero = 0, slot_one = 0, capacity = 0;
    std::wstring write_block_reason;
    bool operator==(const ViewState&) const = default;
};

struct OperationAvailability {
    bool allowed;
    std::wstring reason;
};

inline bool HasTrinketLayout(const PlayerState& player) {
    // ReadTrinketLayout publishes both trinket IDs with this flag. The generic
    // player_state_slots flag also requires unrelated active/pocket getters.
    return (player.flags & player_state_trinket_capacity) != 0 &&
        player.max_trinkets >= 1 && player.max_trinkets <= 2 &&
        IsValidTrinketValue(player.trinkets[0]) &&
        IsValidTrinketValue(player.trinkets[1]) &&
        !(player.max_trinkets < 2 && player.trinkets[1] != 0) &&
        !(player.trinkets[0] == 0 && player.trinkets[1] != 0);
}

inline OperationAvailability EvaluateOperation(const ViewState& s,
    trinket_actions::Action action, bool selected, bool pending) {
    if (!s.connected) return {false, L"离线浏览可用。添加饰品需先连接代理。"};
    if (!s.active) return {false, L"请进入一局，等待角色状态同步。"};
    if (s.commands_stopped) return {false, L"写入已停止，请先解除紧急停止。"};
    if (!s.queue_supported && (pending || s.busy)) return {false, L"正在执行修改，请等待确认。"};
    if (!s.writable) return {false, s.write_block_reason.empty()
        ? L"当前游戏数据尚未同步，请等待回读或重新刷新。" : s.write_block_reason};
    if (!(s.capabilities & mutation_capability_trinket_actions))
        return {false, L"当前代理未提供饰品操作，请断开后连接本包新版代理。"};
    if (!selected) return {false, L"请先选择一个饰品。"};
    if (!trinket_actions::ValidAction(static_cast<int>(action)))
        return {false, L"饰品操作参数无效。"};
    if (action == trinket_actions::Action::equip) {
        if (!s.slots_valid || s.capacity < 1 || s.capacity > 2)
            return {false, L"饰品槽尚未同步；仍可吞下或在脚边生成。"};
        const int occupied = (s.slot_zero != 0 ? 1 : 0) + (s.slot_one != 0 ? 1 : 0);
        if (occupied >= s.capacity)
            return {false, L"饰品槽已满；仍可吞下或在脚边生成。"};
    }
    return {true, {}};
}

} // namespace isaac_lens::controller::trinket_panel
