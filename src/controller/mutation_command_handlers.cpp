#include "mutation_command_handlers.h"

#include <array>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>

#include "item_operations.h"
#include "mutation_input.h"
#include "protocol.h"
#include "controller_command_registry.h"

namespace isaac_lens::controller::mutation_commands {

void BindController(Context& context, ControllerContext& controller) {
    context.app = &controller.app;
    context.selected_player_index = controller.selected_player_index;
    context.state_player_count = controller.game_state.player_count;
    context.capabilities = controller.mutation_capabilities.load();
    context.advanced_mode = controller.advanced_mode;
    context.inventory_active = controller.game_state.active;
    context.context_flags = controller.game_state.context_flags;
    context.room_index = controller.game_state.room_index;
    context.previous_room_index = controller.game_state.previous_room_index;
    context.room_type = controller.game_state.room_type;
    context.alive_enemies = controller.game_state.alive_enemies;
    context.player_states = &controller.game_state.player_states;
    context.god_mode_active = controller.god_mode_active.load();
    context.god_mode_player = controller.god_mode_player.load();
    context.mutation = &controller.mutation;
}

namespace {

void Log(const Context& context, const std::wstring& message) {
    if (context.post_log) context.post_log(message);
}

std::wstring Text(const Context& context, HWND control) {
    return context.read_text ? context.read_text(control) : L"";
}

bool Confirm(const Context& context, const std::wstring& message,
             const std::wstring& title) {
    return context.confirm && context.confirm(message, title);
}

bool Begin(Context& context, isaac_lens::CommandType command,
           std::vector<ValueMutationStep> steps,
           const std::wstring& busy_message,
           const std::wstring& start_message) {
    return context.begin_value_transaction && context.begin_value_transaction(
        command, context.selected_player_index, std::move(steps),
        busy_message, start_message);
}

bool SendMutation(Context& context, isaac_lens::CommandType command,
                  int item_id, int value, int slot, int aux,
                  std::uint32_t flags, std::wstring& error) {
    return context.send_mutation && context.send_mutation(
        command, context.selected_player_index, item_id, value, slot, aux,
        flags, MutationPurpose::normal, error);
}

bool ReadMutation(const Context& context, std::int32_t kind,
                  std::int32_t& value, std::int32_t& aux,
                  std::int32_t& aux2, int slot = 0) {
    return context.read_mutation && context.read_mutation(
        static_cast<std::int32_t>(context.selected_player_index), kind,
        value, aux, aux2, slot);
}

std::wstring ItemName(const Context& context, int item_id) {
    return context.item_display_name
        ? context.item_display_name(item_id)
        : L"#" + std::to_wstring(item_id);
}

bool SendCollectible(Context& context, isaac_lens::CommandType command,
                     int item_id, std::uint32_t player_index,
                     std::wstring& error, std::uint64_t* request_id,
                     MutationPurpose purpose, std::uint32_t flags) {
    return context.send_collectible && context.send_collectible(
        command, item_id, player_index, error, request_id, purpose, 0, flags);
}

void StartBatch(Context& context, isaac_lens::CommandType type,
                std::vector<int> item_ids,
                const std::wstring& preview_header = {}) {
    if (item_ids.empty() || context.mutation == nullptr) {
        Log(context, L"批量操作未开始：事务状态不可用。");
        return;
    }
    if ((type != isaac_lens::CommandType::add_collectible &&
         type != isaac_lens::CommandType::remove_collectible) ||
        context.selected_player_index >= isaac_lens::kMaxPlayers) {
        Log(context, L"批量操作未开始：命令或目标玩家无效。");
        return;
    }
    std::vector<std::uint32_t> command_flags;
    std::wstring error;
    command_flags.reserve(item_ids.size());
    for (int item_id : item_ids) {
        if (!context.validate_collectible ||
            !context.validate_collectible(type, item_id, error)) {
            Log(context, L"批量操作已拦截：" + error + L"。");
            return;
        }
        command_flags.push_back(context.collectible_flags
            ? context.collectible_flags(type, item_id)
            : isaac_lens::command_flag_none);
    }
    if (context.mutation->IsBusy()) {
        Log(context, L"已有批量事务正在执行，请等待当前事务结束。");
        return;
    }

    std::wstring preview = preview_header.empty()
        ? (type == isaac_lens::CommandType::add_collectible
            ? L"将按顺序添加以下收藏品：\r\n"
            : L"将按顺序移除以下收藏品：\r\n")
        : preview_header;
    std::unordered_map<int, int> simulated_counts;
    for (std::size_t index = 0; index < item_ids.size(); ++index) {
        int count = context.current_collectible_count
            ? context.current_collectible_count(item_ids[index]) : -1;
        const auto simulated = simulated_counts.find(item_ids[index]);
        if (simulated != simulated_counts.end()) count = simulated->second;
        if (count < 0) {
            Log(context, L"批量操作未开始：当前道具数量回读不可用。");
            return;
        }
        if (type == isaac_lens::CommandType::remove_collectible && count == 0) {
            Log(context, L"批量操作未开始：第 " + std::to_wstring(index + 1) +
                L" 项 " + ItemName(context, item_ids[index]) + L" 当前数量为 0。");
            return;
        }
        const auto expected = static_cast<std::int64_t>(count) +
            (type == isaac_lens::CommandType::add_collectible ? 1 : -1);
        if (expected < 0 || expected > (std::numeric_limits<int>::max)()) {
            Log(context, L"批量操作未开始：目标道具数量超出有效范围，本次未发送。");
            return;
        }
        const int after = static_cast<int>(expected);
        simulated_counts[item_ids[index]] = after;
        preview += L"\r\n" + std::to_wstring(index + 1) + L". " +
            ItemName(context, item_ids[index]) + L"（" +
            std::to_wstring(count) + L" → " + std::to_wstring(after) + L"）";
        if ((command_flags[index] &
             isaac_lens::command_flag_allow_protected_collectible) != 0) {
            preview += L" [受保护]";
        }
    }
    preview += L"\r\n\r\n每一项都必须回读成功才会继续；任一失败会立即停止剩余操作。是否继续？";
    if (!Confirm(context, preview, L"确认批量游戏内修改")) {
        Log(context, L"已取消批量道具修改。");
        return;
    }
    if (context.begin_batch) {
        if (!context.begin_batch(type, {}, context.selected_player_index,
                                 item_ids, command_flags, false)) {
            Log(context, L"已有批量事务正在执行，请等待当前事务结束。");
            return;
        }
    }
    std::uint64_t request_id = 0;
    if (!SendCollectible(context, type, item_ids.front(),
                         context.selected_player_index, error, &request_id,
                         MutationPurpose::batch, command_flags.front())) {
        if (context.cancel_batch) {
            context.cancel_batch(L"批量事务未能发送第一项：" + error + L"。");
        }
        return;
    }
    if (context.set_batch_pending) context.set_batch_pending(request_id);
    else if (context.mutation) context.mutation->SetBatchPendingRequest(request_id);
    Log(context, L"批量事务已开始，共 " +
        std::to_wstring(item_ids.size()) + L" 项。");
}

} // namespace

void RequestResourceTargets(Context& context) {
    if (context.app == nullptr) return;
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(mutation_input::EditorTargetKind::resource,
        Text(context, context.app->resource_edit), false, error);
    if (values.empty()) {
        Log(context, L"资源修改未开始：" + error + L"。");
        return;
    }
    constexpr std::array<int, 3> kinds{
        isaac_lens::mutation_coins,
        isaac_lens::mutation_bombs,
        isaac_lens::mutation_keys,
    };
    const auto required = commands::EditorCapability(isaac_lens::CommandType::set_resource);
    if ((context.capabilities & required) != required) {
        Log(context, L"资源修改不可用：当前游戏版本未通过硬币、炸弹和钥匙的完整解析自检。");
        return;
    }
    std::array<int, 3> current{};
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        current[index] = context.current_resource_value
            ? context.current_resource_value(
                static_cast<std::int32_t>(context.selected_player_index), kinds[index])
            : -1;
        if (current[index] < 0) {
            Log(context, L"资源修改未开始：当前资源快照尚不可用。");
            return;
        }
    }
    std::wstring preview = L"将把玩家 " +
        std::to_wstring(context.selected_player_index + 1) + L" 的资源设置为：\r\n";
    std::vector<ValueMutationStep> steps;
    for (std::size_t index = 0; index < values.size(); ++index) {
        preview += L"\r\n" +
            std::wstring(mutation_rules::MutationValueLabel(kinds[index])) + L"：" +
            std::to_wstring(current[index]) + L" → " + std::to_wstring(values[index]);
        if (current[index] != values[index]) {
            steps.push_back(ValueMutationStep{kinds[index], values[index]});
        }
    }
    if (steps.empty()) {
        Log(context, L"资源无需修改：三个目标值都与当前快照一致。");
        return;
    }
    preview += L"\r\n\r\n将按顺序写入并逐项精确回读；任一失败都会自动逆序恢复。成功后可在历史页整组撤销。是否继续？";
    if (!Confirm(context, preview, L"确认资源修改")) {
        Log(context, L"已取消资源修改。");
        return;
    }
    const std::wstring start = L"资源事务已开始，共 " +
        std::to_wstring(steps.size()) + L" 个变化。 ";
    Begin(context, isaac_lens::CommandType::set_resource, std::move(steps),
          L"资源修改未开始：已有修改事务正在等待回读。", start);
}

void RequestHealthTargets(Context& context) {
    if (context.app == nullptr) return;
    const auto required = commands::EditorCapability(isaac_lens::CommandType::set_health);
    if ((context.capabilities & required) != required) {
        Log(context, L"心状态修改不可用：当前版本未通过红心、魂/黑心布局和腐心完整解析。");
        return;
    }
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(mutation_input::EditorTargetKind::health,
        Text(context, context.app->health_edit), false, error);
    if (values.empty()) {
        Log(context, L"心状态修改未开始：" + error + L"。");
        return;
    }
    std::int32_t current = -1, aux = -1, aux2 = -1;
    std::vector<ValueMutationStep> steps;
    if (!ReadMutation(context, isaac_lens::mutation_red_rotten_layout,
                      current, aux, aux2)) {
        Log(context, L"心状态修改未开始：当前红心/腐心布局快照不可用。");
        return;
    }
    if (current != values[0] || aux != values[4]) {
        steps.push_back(ValueMutationStep{
            isaac_lens::mutation_red_rotten_layout,
            static_cast<int>(values[0]), static_cast<int>(values[4]), 0});
    }
    if (!ReadMutation(context, isaac_lens::mutation_health_layout,
                      current, aux, aux2)) {
        Log(context, L"心状态修改未开始：当前魂/黑心/骨心布局不可安全读取。");
        return;
    }
    if (current != values[1] || aux != values[2] || aux2 != values[3]) {
        steps.push_back(ValueMutationStep{
            isaac_lens::mutation_health_layout,
            static_cast<int>(values[1]), static_cast<int>(values[2]),
            static_cast<int>(values[3])});
    }
    if (steps.empty()) {
        Log(context, L"心状态无需修改：目标布局与当前快照一致。");
        return;
    }
    std::wostringstream black_mask;
    black_mask << std::hex << values[2];
    std::wostringstream bone_mask;
    bone_mask << std::hex << values[3];
    const std::wstring preview = L"将把玩家 " +
        std::to_wstring(context.selected_player_index + 1) +
        L" 的心状态设置为：\r\n\r\n红心半心数：" + std::to_wstring(values[0]) +
        L"\r\n魂/黑心总半心数：" + std::to_wstring(values[1]) +
        L"\r\n黑心位图：0x" + black_mask.str() +
        L"\r\n骨心槽位图：0x" + bone_mask.str() +
        L"\r\n腐心整颗数量：" + std::to_wstring(values[4]) +
        L"\r\n\r\n红心/腐心与魂心/黑心/骨心分别作为原子布局重建，所有步骤都在游戏线程执行并回读验证。任一步骤失败会自动恢复。是否继续？";
    if (!Confirm(context, preview, L"确认心状态修改")) {
        Log(context, L"已取消心状态修改。");
        return;
    }
    const std::wstring start = L"心状态事务已开始，共 " +
        std::to_wstring(steps.size()) + L" 个变化。";
    Begin(context, isaac_lens::CommandType::set_health, std::move(steps),
          L"心状态修改未开始：已有修改事务正在等待回读。", start);
}

void RequestLifeTarget(Context& context) {
    if (context.app == nullptr) return;
    const bool native_available =
        (context.capabilities & isaac_lens::mutation_capability_extra_lives) != 0;
    const bool spawn_fallback = !native_available &&
        (context.capabilities & isaac_lens::mutation_capability_room_spawn) != 0;
    if (!native_available && !spawn_fallback) {
        Log(context, L"额外生命修改未开始：当前版本未通过生命 setter 解析，且 1UP 底座替代不可用。\r\n");
        return;
    }
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(mutation_input::EditorTargetKind::life,
        Text(context, context.app->life_edit), spawn_fallback, error);
    if (values.empty()) {
        Log(context, L"额外生命修改未开始：" + error + L"。");
        return;
    }
    if (native_available) {
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (!ReadMutation(context, isaac_lens::mutation_extra_lives, current, aux, aux2)) {
            Log(context, L"生命修改未开始：当前生命快照不可用，请等待回读。");
            return;
        }
        if (current == values[0]) {
            Log(context, L"额外生命无需修改：目标与当前快照一致。");
            return;
        }
    }
    const std::wstring preview = spawn_fallback
        ? L"当前版本没有安全的额外生命 setter。\r\n\r\n将在当前房间中心生成 " +
          std::to_wstring(values[0]) +
          L" 个 1UP 底座；拾取后由游戏原生逻辑增加生命，操作不可自动撤销。\r\n\r\n是否继续？"
        : L"将把额外生命设置为 " + std::to_wstring(values[0]) +
          L"。\r\n\r\n是否继续？";
    if (!Confirm(context, preview, L"确认生命修改")) {
        Log(context, L"已取消额外生命修改。");
        return;
    }
    if (spawn_fallback) {
        if (!SendMutation(context, isaac_lens::CommandType::room_spawn_pickup,
                          isaac_lens::kOneUpCollectibleId, 0, 0,
                          values[0], 0, error)) {
            Log(context, L"1UP 底座生成失败：" + error + L"。");
        } else {
            Log(context, L"已生成 " + std::to_wstring(values[0]) +
                L" 个 1UP 底座；拾取后增加生命。");
        }
    } else {
        Begin(context, isaac_lens::CommandType::run_add_life,
              {ValueMutationStep{isaac_lens::mutation_extra_lives, values[0], 0, 0}},
              L"生命修改未开始：已有修改事务正在等待回读。",
              L"额外生命事务已开始，等待精确回读。");
    }
}

void RequestChargeTarget(Context& context) {
    if (context.app == nullptr) return;
    if (!commands::HasAll(context.capabilities,
            commands::EditorCapability(isaac_lens::CommandType::set_active_charge))) {
        Log(context, L"主动充能修改不可用：当前游戏版本未通过充能 setter/getter 解析。");
        return;
    }
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(mutation_input::EditorTargetKind::charge,
        Text(context, context.app->charge_edit), false, error);
    if (values.empty()) {
        Log(context, L"主动充能修改未开始：" + error + L"。");
        return;
    }
    std::int32_t current = -1, aux = -1, aux2 = -1;
    if (!ReadMutation(context, isaac_lens::mutation_active_charge,
                      current, aux, aux2, values[0])) {
        Log(context, L"主动充能修改未开始：当前槽位的充能快照不可用。");
        return;
    }
    if (current == values[1]) {
        Log(context, L"主动充能无需修改：目标值与当前回读一致。");
        return;
    }
    const std::wstring preview = L"将把玩家 " +
        std::to_wstring(context.selected_player_index + 1) + L" 的主动槽位 " +
        std::to_wstring(values[0]) + L" 充能设置为 " +
        std::to_wstring(current) + L" → " + std::to_wstring(values[1]) +
        L"。\r\n\r\n命令在游戏线程执行并精确回读，失败不会进入历史。是否继续？";
    if (!Confirm(context, preview, L"确认主动充能修改")) {
        Log(context, L"已取消主动充能修改。");
        return;
    }
    Begin(context, isaac_lens::CommandType::set_active_charge,
          {ValueMutationStep{isaac_lens::mutation_active_charge,
                             values[1], values[0], 0}},
          L"主动充能修改未开始：已有修改事务正在等待回读。",
          L"主动充能事务已开始。");
}

void RequestTrinketTarget(Context& context) {
    if (context.app == nullptr) return;
    if (!commands::HasAll(context.capabilities,
            commands::EditorCapability(isaac_lens::CommandType::set_trinket))) {
        Log(context, L"饰品修改不可用：当前游戏版本未通过添加、移除、容量和双槽回读解析。");
        return;
    }
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(mutation_input::EditorTargetKind::trinket,
        Text(context, context.app->trinket_edit), false, error);
    if (values.empty()) {
        Log(context, L"饰品修改未开始：" + error + L"。");
        return;
    }
    std::int32_t current_zero = -1, current_one = -1, capacity = -1;
    if (!ReadMutation(context, isaac_lens::mutation_trinket_layout,
                      current_zero, current_one, capacity)) {
        Log(context, L"饰品修改未开始：当前双槽和容量快照不可用。");
        return;
    }
    if (capacity < 2 && values[1] != 0) {
        Log(context, L"饰品修改未开始：当前角色只有一个饰品槽；获得妈妈的钱包等扩容后才能使用槽 1。");
        return;
    }
    if (current_zero == values[0] && current_one == values[1]) {
        Log(context, L"饰品布局无需修改：两个目标槽位与当前回读一致。");
        return;
    }
    const std::wstring preview = L"玩家 " +
        std::to_wstring(context.selected_player_index + 1) + L" · 当前容量 " +
        std::to_wstring(capacity) + L" 个槽位\r\n\r\n槽 0：" +
        mutation_rules::TrinketDisplayLabel(current_zero) + L"  →  " +
        mutation_rules::TrinketDisplayLabel(values[0]) + L"\r\n槽 1：" +
        mutation_rules::TrinketDisplayLabel(current_one) + L"  →  " +
        mutation_rules::TrinketDisplayLabel(values[1]) +
        L"\r\n\r\n0 表示删除。添加、替换和删除会作为一个双槽事务执行；不会触发首次拾取计数，失败会立即恢复原布局。是否继续？";
    if (!Confirm(context, preview, L"确认饰品布局")) {
        Log(context, L"已取消饰品布局修改。");
        return;
    }
    Begin(context, isaac_lens::CommandType::set_trinket,
          {ValueMutationStep{isaac_lens::mutation_trinket_layout,
                             values[0], values[1], capacity}},
          L"饰品修改未开始：已有修改事务正在等待回读。",
          L"饰品双槽事务已开始。");
}

void RequestPocketTarget(Context& context, bool card) {
    if (context.app == nullptr) return;
    const auto capability = commands::EditorCapability(card
        ? isaac_lens::CommandType::set_card : isaac_lens::CommandType::set_pill);
    if ((context.capabilities & capability) == 0) {
        Log(context, card
            ? L"卡牌修改不可用：当前版本未通过卡牌口袋槽解析。"
            : L"胶囊修改不可用：当前版本未通过胶囊口袋槽解析。");
        return;
    }
    const HWND edit = card ? context.app->card_edit : context.app->pill_edit;
    const std::wstring pocket_name = card ? L"卡牌" : L"胶囊";
    std::wstring error;
    const auto values = mutation_input::ParseEditorTarget(card ? mutation_input::EditorTargetKind::card
        : mutation_input::EditorTargetKind::pill, Text(context, edit), false, error);
    if (values.empty()) {
        Log(context, pocket_name + L"修改未开始：" + error + L"。");
        return;
    }
    std::int32_t current = -1, aux = -1, aux2 = -1;
    const int kind = card ? isaac_lens::mutation_card_layout
                          : isaac_lens::mutation_pill_layout;
    if (!ReadMutation(context, kind, current, aux, aux2, values[0])) {
        Log(context, pocket_name + L"修改未开始：当前槽位快照不可用。");
        return;
    }
    if (current == values[1] && aux == 0) {
        Log(context, pocket_name + L"槽位无需修改：目标与当前回读一致。");
        return;
    }
    const std::wstring preview = pocket_name + L"槽位 " +
        std::to_wstring(values[0]) + L"：" + std::to_wstring(current) +
        L" → " + std::to_wstring(values[1]) +
        L"\r\n\r\n0 表示清空；命令会在游戏线程执行并精确回读，失败自动恢复。是否继续？";
    if (!Confirm(context, preview, card ? L"确认卡牌槽位" : L"确认胶囊槽位")) {
        Log(context, L"已取消口袋槽修改。");
        return;
    }
    Begin(context, card ? isaac_lens::CommandType::set_card
                        : isaac_lens::CommandType::set_pill,
          {ValueMutationStep{kind, values[1], values[0], aux2}},
          L"口袋槽修改未开始：已有修改事务正在等待回读。",
          pocket_name + L"槽位事务已开始。");
}

void RequestCollectibleCommand(Context& context, isaac_lens::CommandType type) {
    if (context.app == nullptr) return;
    int item_id = 0;
    if (!items::ParseCollectibleId(Text(context, context.app->item_id_edit), item_id)) {
        Log(context, L"请输入 1-732 之间的收藏品 ID。");
        return;
    }
    int quantity = 0;
    if (!items::ParseCollectibleQuantity(Text(context, context.app->quantity_edit), quantity)) {
        Log(context, L"请输入 1-64 之间的道具数量。");
        return;
    }
    if (quantity > 1) {
        RequestCollectibleQuantityCommand(context, type, item_id, quantity);
        return;
    }
    RequestCollectibleSingleCommand(context, type, item_id);
}

void RequestCollectibleSingleCommand(Context& context,
                                     isaac_lens::CommandType type, int item_id) {
    if ((type != isaac_lens::CommandType::add_collectible &&
         type != isaac_lens::CommandType::remove_collectible) ||
        item_id <= 0 || item_id > isaac_lens::kMaxSupportedCollectibleId) {
        Log(context, L"单项道具操作未开始：命令或道具编号无效。");
        return;
    }
    std::wstring error;
    if (!context.validate_collectible ||
        !context.validate_collectible(type, item_id, error)) {
        Log(context, L"修改已拦截：" + error + L"。");
        return;
    }
    const int current_count = context.current_collectible_count
        ? context.current_collectible_count(item_id) : -1;
    if (type == isaac_lens::CommandType::remove_collectible && current_count == 0) {
        Log(context, L"移除未执行：当前玩家没有 " + ItemName(context, item_id) + L"。");
        return;
    }
    std::wstring confirmation = type == isaac_lens::CommandType::add_collectible
        ? L"将向玩家 " + std::to_wstring(context.selected_player_index + 1) + L" 添加："
        : L"将从玩家 " + std::to_wstring(context.selected_player_index + 1) + L" 移除：";
    confirmation += ItemName(context, item_id);
    if (current_count >= 0) {
        confirmation += L"\r\n当前数量：" + std::to_wstring(current_count) +
            (type == isaac_lens::CommandType::add_collectible
                ? L"\r\n执行后预计增加 1。" : L"\r\n执行后预计减少 1。");
    }
    confirmation += L"\r\n\r\n命令会在游戏主线程执行，并在执行后回读数量。是否继续？";
    if (!Confirm(context, confirmation, L"确认游戏内修改")) {
        Log(context, L"已取消道具修改。");
        return;
    }
    const std::uint32_t flags = context.collectible_flags
        ? context.collectible_flags(type, item_id)
        : isaac_lens::command_flag_none;
    if (!SendCollectible(context, type, item_id, context.selected_player_index,
                         error, nullptr, MutationPurpose::normal, flags)) {
        Log(context, L"道具命令发送失败：" + error);
    } else {
        Log(context, (type == isaac_lens::CommandType::add_collectible
                ? L"已发送添加请求：" : L"已发送移除请求：") +
            ItemName(context, item_id) + L"。");
    }
}

void RequestCollectibleQuantityCommand(Context& context,
                                       isaac_lens::CommandType type,
                                       int item_id, int quantity) {
    const int current = context.current_collectible_count
        ? context.current_collectible_count(item_id) : -1;
    if (quantity >= 1 && quantity <= 64 && current >= 0 &&
        type == isaac_lens::CommandType::remove_collectible && quantity > current) {
        Log(context, L"数量控制未开始：当前只有 " + std::to_wstring(current) +
            L" 个，不能删除 " + std::to_wstring(quantity) + L" 个；本次未发送。");
        return;
    }
    const auto plan = items::BuildQuantityPlan(
        type, item_id, quantity, context.selected_player_index,
        current, ItemName(context, item_id));
    if (!plan.has_value()) {
        Log(context, L"数量控制未开始：请核对道具编号、目标玩家和 1-64 的数量，目标总数不能超出有效范围。");
        return;
    }
    StartBatch(context, type, std::move(plan->item_ids), plan->preview_header);
}

void RequestBatchCollectibleCommand(Context& context,
                                    isaac_lens::CommandType type) {
    if (context.app == nullptr || context.app->batch_edit == nullptr) {
        Log(context, L"批量操作未开始：批量输入框不可用。");
        return;
    }
    const std::wstring raw = Text(context, context.app->batch_edit);
    if (raw.empty() || raw.size() > 4096) {
        Log(context, raw.empty()
            ? L"批量操作未开始：请输入收藏品 ID 列表。"
            : L"批量操作未开始：批量输入过长。");
        return;
    }
    std::vector<int> item_ids;
    std::wstring error;
    if (!batch_commands::ParseCollectibleIds(raw, item_ids, error)) {
        Log(context, L"批量操作未开始：" + error + L"。");
        return;
    }
    StartBatch(context, type, std::move(item_ids));
}

batch_commands::ResultTransition HandleBatchCommandResult(
    Context& context, const isaac_lens::CommandResultPacket& packet) {
    batch_commands::ResultTransition transition{};
    if (context.apply_batch_result) {
        transition = context.apply_batch_result(packet);
    } else if (context.mutation) {
        transition = context.mutation->ApplyBatchResult(
            packet, context.collectible_flags);
    } else {
        return transition;
    }
    if (!transition.matched) return transition;
    // Flags belong to the admitted plan (or its constructed inverse plan).
    // Re-reading a changed UI policy here would change the bound payload.
    if (!transition.failure.empty()) {
        if (transition.critical_failure && context.mutation)
            context.mutation->SetCommandsStopped(true);
        Log(context, transition.failure);
        return transition;
    }
    if (transition.rollback_started) {
        Log(context, L"配装道具事务失败，正在逆序恢复已经完成的收藏品步骤。");
    }
    if (transition.completed) {
        if (transition.rollback_completed) {
            Log(context, L"配装道具事务已停止，但已完成的收藏品步骤已逆序恢复。");
        } else if (transition.loadout_completed) {
            Log(context, L"配装道具差异全部完成，每一项均已回读验证。");
        } else {
            Log(context, L"批量事务全部完成，每一项均已回读验证。");
        }
        if (transition.critical_failure && context.mutation)
            context.mutation->SetCommandsStopped(true);
        return transition;
    }
    if (!transition.next.available) return transition;
    std::wstring error;
    std::uint64_t request_id = 0;
    if (!SendCollectible(context, transition.next.command,
                         transition.next.item_id, transition.next.player_index,
                         error, &request_id, MutationPurpose::batch,
                         transition.next.flags)) {
        if (transition.rollback_active) {
            transition.critical_failure = true;
            transition.failure = transition.rollback_context +
                L"\r\n自动恢复命令发送失败：" +
                (error.empty() ? L"未取得发送成功确认" : error) +
                L"。自动恢复未完成，已停止新的写入；不会自动重发，请核对上述剩余道具状态。";
            transition.next = {};
            // Latch safety before retiring the queue. This applies to the
            // first inverse command and every later rollback continuation.
            if (context.mutation) {
                context.mutation->SetCommandsStopped(true);
                context.mutation->CancelBatch();
                Log(context, transition.failure);
            } else if (context.cancel_batch) {
                context.cancel_batch(transition.failure);
            } else {
                Log(context, transition.failure);
            }
            return transition;
        }
        transition.failure = L"批量事务已停止：已确认 " +
            std::to_wstring(transition.completed_steps) + L" / " +
            std::to_wstring(transition.total_steps) + L" 项；下一项 #" +
            std::to_wstring(transition.next.item_id) + L" 发送失败，" +
            (error.empty() ? L"未取得发送成功确认" : error) +
            L"。\r\n剩余项目未发送；已确认的项目保留在历史中，不会自动重发或整批重试，请先核对游戏状态。";
        transition.next = {};
        if (context.cancel_batch) {
            context.cancel_batch(transition.failure);
        } else {
            if (context.mutation) context.mutation->CancelBatch();
            Log(context, transition.failure);
        }
        return transition;
    }
    if (context.set_batch_pending) context.set_batch_pending(request_id);
    else if (context.mutation) context.mutation->SetBatchPendingRequest(request_id);
    return transition;
}

} // namespace isaac_lens::controller::mutation_commands
