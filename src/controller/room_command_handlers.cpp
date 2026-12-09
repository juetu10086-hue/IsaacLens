#include "room_command_handlers.h"

#include <cmath>
#include <cwchar>
#include <utility>

#include "item_operations.h"
#include "controller_command_registry.h"
#include "room_operations.h"

namespace isaac_lens::controller::room_commands {

void BindController(Context& context, ControllerContext& controller) {
    context.app = &controller.app;
    context.advanced_mode = controller.advanced_mode;
    context.capabilities = controller.mutation_capabilities.load();
    context.inventory_active = controller.game_state.active;
    context.context_flags = controller.game_state.context_flags;
    context.selected_player_index = controller.selected_player_index;
    context.active_session_id = controller.agent.ActiveSessionId();
    context.room_index = controller.game_state.room_index;
    context.previous_room_index = controller.game_state.previous_room_index;
    context.room_type = controller.game_state.room_type;
    context.alive_enemies = controller.game_state.alive_enemies;
    context.god_mode_active = controller.god_mode_active.load();
    context.god_mode_player = controller.god_mode_player.load();
    context.current_coins = ResourceValue(controller.game_state,
        static_cast<std::int32_t>(controller.selected_player_index),
        isaac_lens::mutation_coins);
    context.current_bombs = ResourceValue(controller.game_state,
        static_cast<std::int32_t>(controller.selected_player_index),
        isaac_lens::mutation_bombs);
    context.current_keys = ResourceValue(controller.game_state,
        static_cast<std::int32_t>(controller.selected_player_index),
        isaac_lens::mutation_keys);
}

namespace {

void Log(const Context& context, const std::wstring& message) {
    if (context.post_log) context.post_log(message);
}

std::wstring Text(const Context& context, HWND control) {
    return context.read_text ? context.read_text(control) : L"";
}

bool Confirm(const Context& context, const std::wstring& text,
             const std::wstring& title) {
    return context.confirm && context.confirm(text, title);
}

bool Send(Context& context, isaac_lens::CommandType command,
          int item_id, int value, int slot, int aux,
          std::uint32_t flags, std::wstring& error) {
    return context.send_mutation && context.send_mutation(
        command, context.selected_player_index, item_id, value, slot, aux,
        flags, MutationPurpose::normal, error);
}

bool RequireAdvanced(const Context&, const std::wstring&) {
    return true;
}

bool RequireCapability(const Context& context, std::uint64_t capability,
                       const std::wstring& message) {
    if ((context.capabilities & capability) != 0) return true;
    Log(context, message);
    return false;
}

} // namespace

void RequestSpawnCollectible(Context& context) {
    if (context.app == nullptr) return;
    int item_id = 0;
    if (!items::ParseCollectibleId(Text(context, context.app->item_id_edit), item_id)) {
        Log(context, L"请输入 1-732 之间的收藏品 ID。");
        return;
    }
    RequestSpawnCollectible(context, item_id, 1);
}

void RequestSpawnCollectible(Context& context, int item_id, int count) {
    if (!RequireAdvanced(context, L"生成道具底座")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_spawn,
                           L"当前游戏版本未通过底座生成函数校验，按钮已安全禁用。")) return;
    if (item_id < 1 || item_id > 732 || count < 1 || count > 16) {
        Log(context, L"生成道具底座未开始：道具 ID 需为 1–732，数量需为 1–16。");
        return;
    }
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"生成道具底座未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring name = context.item_display_name
        ? context.item_display_name(item_id) : L"#" + std::to_wstring(item_id);
    const std::wstring preview = L"将在当前房间中心生成收藏品底座：\r\n" +
        name + L" × " + std::to_wstring(count) +
        L"\r\n\r\n底座会直接出现在当前房间，不会写入道具持有数量；\r\n"
        L"生成后可在游戏内拾取，属于不可自动撤销的高级修改。是否继续？";
    if (!Confirm(context, preview, L"确认生成道具底座")) {
        Log(context, L"已取消生成道具底座。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_spawn_pickup,
              item_id, 0, 0, count, 0, error)) {
        Log(context, L"底座生成请求发送失败：" + error + L"。");
    } else {
        Log(context, L"已发送底座生成请求：" + name + L" × " +
            std::to_wstring(count) + L"。");
    }
}

void RequestSpawnBasicPickup(Context& context) {
    if (context.app == nullptr || context.app->room_pickup_edit == nullptr) {
        Log(context, L"基础掉落参数输入框不可用。");
        return;
    }
    const bool catalog_mode = context.pickup_catalog_mode &&
        context.pickup_catalog_mode();
    std::optional<pickups::SpawnRequest> selected = context.pickup_request
        ? context.pickup_request() : std::nullopt;
    pickups::SpawnRequest request;
    if (catalog_mode) {
        if (!selected) {
            Log(context, L"目录生成未开始：请选择有效条目、生成方式并输入 1–16 的数量。");
            return;
        }
        request = std::move(*selected);
        if (request.safety == pickups::Safety::blocked ||
            request.method == pickups::SpawnMethod::none) {
            Log(context, L"该目录条目只用于查看资料，不提供生成：" + request.name + L"。");
            return;
        }
    } else {
        const std::wstring text = Text(context, context.app->room_pickup_edit);
        if (text.empty() || text.size() > 128 ||
            (!items::ParseBasicPickupPreset(text, request.variant, request.subtype,
                                             request.count) &&
             !items::ParseBasicPickupParameters(text, request.variant,
                                                 request.subtype, request.count))) {
            Log(context, L"基础掉落参数无效；请输入 变体,子类型,数量，或从左侧中文目录选择。");
            return;
        }
        request.method = pickups::SpawnMethod::room;
        request.name = context.basic_pickup_label
            ? context.basic_pickup_label(request.variant) : L"基础掉落";
        request.warning = L"手动参数只进行基础范围校验，未知子类型可能被游戏拒绝。";
    }

    RequestSpawnBasicPickup(context, request);
}

void RequestSpawnBasicPickup(Context& context,
                             const pickups::SpawnRequest& request) {
    if (!RequireAdvanced(context, L"生成基础掉落")) return;
    if (request.safety == pickups::Safety::blocked ||
        request.method == pickups::SpawnMethod::none) {
        Log(context, L"该目录条目只用于查看资料，不提供生成：" + request.name + L"。");
        return;
    }
    if (request.method != pickups::SpawnMethod::room &&
        request.method != pickups::SpawnMethod::player &&
        request.method != pickups::SpawnMethod::resource) {
        Log(context, L"基础掉落未生成：生成方式无法识别，请重新选择。");
        return;
    }
    if (request.count < 1 || request.count > 16 || request.subtype < 0 ||
        request.subtype > 10000) {
        Log(context, L"基础掉落参数无效：数量需为 1–16，子类型需为 0–10000。");
        return;
    }
    if (request.method == pickups::SpawnMethod::room &&
        !isaac_lens::IsSupportedBasicPickupVariant(request.variant)) {
        Log(context, L"基础掉落未生成：该实体变体不在已校验白名单中。");
        return;
    }
    if (request.method == pickups::SpawnMethod::player &&
        !isaac_lens::IsSupportedPlayerPickupVariant(request.variant)) {
        Log(context, L"脚边生成未开始：该掉落不支持直接给予玩家。");
        return;
    }

    if (request.method == pickups::SpawnMethod::resource) {
        const std::uint64_t capability =
            commands::ValueCapability(request.resource_kind);
        if (request.resource_amount <= 0 || capability == 0 ||
            !RequireCapability(context, capability,
                L"当前连接未提供该资源的直接修改能力。")) return;
        const int current = request.resource_kind == isaac_lens::mutation_coins
            ? context.current_coins
            : request.resource_kind == isaac_lens::mutation_bombs
            ? context.current_bombs
            : request.resource_kind == isaac_lens::mutation_keys
            ? context.current_keys : -1;
        // Check before multiplying: imported/callback requests must not overflow
        // an int and accidentally pass the subsequent resource range checks.
        if (request.resource_amount > 9999 / request.count) {
            Log(context, L"直接增加资源未开始：单次数量超出 0–9999 的资源范围。");
            return;
        }
        const int delta = request.resource_amount * request.count;
        if (!context.inventory_active || current < 0 || delta <= 0 ||
            current > 9999 - delta) {
            Log(context, L"直接增加资源未开始：当前资源尚未回读或结果超出 0–9999。");
            return;
        }
        const std::wstring preview = L"将为当前玩家直接增加资源：" + request.name +
            L" × " + std::to_wstring(request.count) + L"\r\n数值：" +
            std::to_wstring(current) + L" → " + std::to_wstring(current + delta) +
            L"\r\n\r\n以上是当前预览；执行时按原玩家的实际资源增加，不覆盖期间的拾取或消耗。继续吗？";
        if (!Confirm(context, preview, L"确认直接增加资源")) {
            Log(context, L"已取消直接增加资源。");
            return;
        }
        std::wstring error;
        int confirmed_current = -1;
        if (!context.read_current_resource || !context.add_resource_for_player ||
            context.active_session_id == 0 ||
            !context.read_current_resource(context.active_session_id,
                context.selected_player_index, request.resource_kind,
                confirmed_current, error)) {
            Log(context, L"直接增加资源未发送：" +
                (error.empty() ? L"原角色或连接状态已变化，请重新确认。" : error));
            return;
        }
        if (confirmed_current < 0 || confirmed_current > 9999 - delta) {
            Log(context, L"直接增加资源未发送：最新资源尚未回读或结果超出 0–9999。");
            return;
        }
        if (!context.add_resource_for_player(isaac_lens::CommandType::set_resource,
                context.active_session_id, context.selected_player_index,
                request.resource_kind, delta, 0, error)) {
            Log(context, L"直接增加资源请求发送失败：" + error + L"。");
        } else {
            Log(context, L"已发送直接增加资源请求：" + request.name + L"，玩家 " +
                std::to_wstring(context.selected_player_index + 1) + L" · " +
                L"增加 " + std::to_wstring(delta) + L"；最终数值以执行回读为准。");
        }
        return;
    }

    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"生成基础掉落未开始：当前房间状态尚不可用。");
        return;
    }
    const bool at_player = request.method == pickups::SpawnMethod::player;
    const std::uint64_t capability = at_player
        ? isaac_lens::mutation_capability_player_pickup_spawn
        : isaac_lens::mutation_capability_room_spawn;
    if (!RequireCapability(context, capability, at_player
        ? L"当前游戏版本未提供已校验的玩家脚边生成能力。"
        : L"当前游戏版本未通过 Game::Spawn 校验。")) return;
    std::wstring preview = L"将生成 " + std::to_wstring(request.count) + L" 个" +
        request.name + L"。\r\n编号：5." + std::to_wstring(request.variant) +
        L"." + std::to_wstring(request.subtype) + L"\r\n位置：" +
        std::wstring(at_player ? L"玩家脚边" : L"玩家右侧按间距排列") +
        L"\r\n\r\n" + request.warning + L"\r\n生成后不可由修改器自动撤销。继续吗？";
    if (request.safety == pickups::Safety::caution)
        preview = L"【需要留意】\r\n" + preview;
    if (!Confirm(context, preview, request.safety == pickups::Safety::caution
        ? L"确认生成风险掉落" : L"确认生成基础掉落")) {
        Log(context, L"已取消生成基础掉落。");
        return;
    }
    std::wstring error;
    const auto command = at_player
        ? isaac_lens::CommandType::room_spawn_player_pickup
        : isaac_lens::CommandType::room_spawn_basic_pickup;
    if (!Send(context, command, request.variant, request.subtype, 0,
              request.count, 0, error)) {
        Log(context, L"基础掉落生成请求发送失败：" + error + L"。");
    } else {
        Log(context, L"已发送基础掉落生成请求：" + request.name + L"。");
    }
}

void RequestClearRoom(Context& context) {
    if (!RequireAdvanced(context, L"清理房间敌人")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_clear,
                           L"当前游戏版本未通过房间清理函数校验，按钮已安全禁用。")) return;
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0 ||
        (context.context_flags & isaac_lens::game_context_alive_enemies) == 0) {
        Log(context, L"清理房间未开始：当前房间状态尚不可用。");
        return;
    }
    if (context.alive_enemies <= 0) {
        Log(context, L"当前房间没有活跃敌人，无需清理。");
        return;
    }
    const std::wstring room = context.room_type_label
        ? context.room_type_label(context.room_type) : L"当前房间";
    const std::wstring preview = L"将清理当前房间 #" +
        std::to_wstring(context.room_index) + L"（" + room + L"）中的 " +
        std::to_wstring(context.alive_enemies) + L" 个活跃敌人。\r\n\r\n"
        L"该操作不可撤销，可能影响房间奖励、门和头目流程。\r\n"
        L"只处理当前房间内的活跃敌人，不会修改道具、资源或玩家属性。继续吗？";
    if (!Confirm(context, preview, L"确认清理当前房间")) {
        Log(context, L"已取消清理房间。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_clear,
              0, 0, 0, 0, 0, error)) Log(context, L"清理房间请求发送失败：" + error + L"。");
    else Log(context, L"已发送清理当前房间请求。");
}

void RequestPreviousRoom(Context& context) {
    if (!RequireAdvanced(context, L"返回上一房间")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_previous,
                           L"当前游戏版本未通过 ChangeRoom 接收者和参数校验，按钮已安全禁用。")) return;
    const std::uint32_t required = isaac_lens::game_context_floor_room |
        isaac_lens::game_context_previous_room;
    if (!context.inventory_active || (context.context_flags & required) != required) {
        Log(context, L"返回上一房间未开始：当前房间或上一房间状态尚不可用。");
        return;
    }
    if (context.room_index < -20 || context.room_index > 168 ||
        context.previous_room_index < 0 || context.previous_room_index > 168 ||
        context.previous_room_index == context.room_index) {
        Log(context, L"返回上一房间未开始：房间索引不在当前版本验证范围内。");
        return;
    }
    const std::wstring preview = L"将从当前房间 #" +
        std::to_wstring(context.room_index) + L" 返回上一房间 #" +
        std::to_wstring(context.previous_room_index) + L"。\r\n\r\n"
        L"命令固定保持当前维度，不接受手工房间号；执行后会重新读取当前房间索引。\r\n"
        L"切到修改器时游戏可能暂停，确认后请恢复游戏一次，让主线程处理跳转。继续吗？";
    if (!Confirm(context, preview, L"确认返回上一房间")) {
        Log(context, L"已取消返回上一房间。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_previous,
              0, 0, 0, 0, 0, error)) Log(context, L"返回上一房间请求发送失败：" + error + L"。");
    else Log(context, L"已发送返回上一房间请求；若游戏暂停，请恢复游戏一次。");
}

void RequestOpenDoors(Context& context) {
    if (!RequireAdvanced(context, L"打开房门")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_doors,
                           L"当前游戏版本未通过房门解析校验，按钮已安全禁用。")) return;
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"打开房门未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring preview = L"尝试打开当前房间 #" +
        std::to_wstring(context.room_index) + L" 的全部可用房门。\r\n\r\n"
        L"每个门槽由游戏原生 TryBlowOpen 决定是否接受；不会伪造不存在的门，\r\n"
        L"可能无法打开特殊门、隐藏门或需要钥匙的门。该操作不可撤销，继续吗？";
    if (!Confirm(context, preview, L"确认打开当前房门")) {
        Log(context, L"已取消打开房门。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_open_doors,
              0, 0, 0, 0, 0, error)) Log(context, L"打开房门请求发送失败：" + error + L"。");
    else Log(context, L"已发送打开当前房门请求。");
}

void RequestRerollRoom(Context& context) {
    if (!RequireAdvanced(context, L"本层重掷")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_reroll,
                           L"当前游戏版本未通过本层重掷函数校验，按钮已安全禁用。")) return;
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"本层重掷未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring preview = L"将调用游戏原生重掷接口，重掷当前楼层的收藏品和掉落物（不是只改当前房间）。\r\n\r\n"
        L"该操作不可撤销，可能改变本层尚未拾取的道具、商店/特殊房间掉落及房间奖励。\r\n"
        L"不会直接修改玩家已持有道具、资源或属性。确认继续吗？";
    if (!Confirm(context, preview, L"确认重掷本层道具")) {
        Log(context, L"已取消本层重掷。\n");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_reroll,
              0, 2, 0, 0, 0, error)) Log(context, L"本层重掷请求发送失败：" + error + L"。");
    else Log(context, L"已发送本层重掷请求；若游戏暂停，请恢复游戏一次。");
}

void RequestResetRoom(Context& context) {
    if (!RequireAdvanced(context, L"重置当前房间")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_reset,
                           L"当前游戏版本未通过房间重置函数校验，按钮已安全禁用。")) return;
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0 ||
        context.room_index < -20 || context.room_index > 168) {
        Log(context, L"重置当前房间未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring preview = L"将重新进入当前房间 #" +
        std::to_wstring(context.room_index) + L"，让游戏重新构建房间状态。\r\n\r\n"
        L"这可能重置敌人、掉落物、门和房间奖励状态；不会改动玩家持有道具、资源或属性。\r\n"
        L"操作不可撤销，执行后需要让游戏运行一小段时间完成过渡。继续吗？";
    if (!Confirm(context, preview, L"确认重置当前房间")) {
        Log(context, L"已取消重置当前房间。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_reset,
              0, 0, 0, 0, 0, error)) Log(context, L"重置当前房间请求发送失败：" + error + L"。");
    else Log(context, L"已发送重置当前房间请求；请恢复游戏让房间过渡完成。");
}

void RequestTeleportRoom(Context& context) {
    if (context.app == nullptr || context.app->room_target_edit == nullptr) {
        Log(context, L"房间目标输入框不可用。");
        return;
    }
    int target = 0;
    if (!room::ParseRoomTarget(Text(context, context.app->room_target_edit), target)) {
        Log(context, L"请输入 -20 到 168 之间的房间号；特殊房间请先确认当前版本地图有效。");
        return;
    }
    RequestTeleportRoom(context, target);
}

void RequestTeleportRoom(Context& context, int target) {
    if (!RequireAdvanced(context, L"房间传送")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_teleport,
                           L"当前游戏版本未通过房间传送函数校验，按钮已安全禁用。")) return;
    if (target < -20 || target > 168) {
        Log(context, L"房间传送未开始：房间号需为 -20–168。");
        return;
    }
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"房间传送未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring preview = L"将从当前房间 #" +
        std::to_wstring(context.room_index) + L" 传送到房间 #" +
        std::to_wstring(target) + L"，维度固定保持当前维度。\r\n\r\n"
        L"目标房间号只做范围校验，不保证该房间在当前楼层存在；无效地图可能被游戏拒绝或进入异常房间。\r\n"
        L"操作不可撤销，执行后需要让游戏运行完成过渡。继续吗？";
    if (!Confirm(context, preview, L"确认传送到指定房间")) {
        Log(context, L"已取消房间传送。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_teleport,
              target, 0, 0, 0, 0, error)) Log(context, L"房间传送请求发送失败：" + error + L"。");
    else Log(context, L"已发送房间传送请求；请恢复游戏让房间过渡完成。");
}

void RequestSpawnEnemy(Context& context) {
    if (context.app == nullptr || context.app->room_enemy_edit == nullptr) {
        Log(context, L"敌人参数输入框不可用。");
        return;
    }
    const std::wstring text = Text(context, context.app->room_enemy_edit);
    if (text.empty() || text.size() > 128) {
        Log(context, L"请输入敌人参数：类型,变体,子类型,数量（数量 1-16）。");
        return;
    }
    int type = 0, variant = 0, subtype = 0, count = 0;
    if (!room::ParseEnemySpawnParameters(text,
                                         type, variant, subtype, count)) {
        Log(context, L"敌人参数无效；格式为 类型,变体,子类型,数量，例如 10,0,0,1。");
        return;
    }
    RequestSpawnEnemy(context, type, variant, subtype, count);
}

void RequestSpawnEnemy(Context& context, int type, int variant,
                       int subtype, int count) {
    if (!RequireAdvanced(context, L"生成敌人")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_room_spawn,
                           L"当前游戏版本未通过实体生成函数校验，按钮已安全禁用。")) return;
    if (type < 1 || type > 1000 || variant < 0 || variant > 1000 ||
        subtype < 0 || subtype > 10000 || count < 1 || count > 16) {
        Log(context, L"生成怪物未开始：实体参数超出已校验范围，数量需为 1–16。");
        return;
    }
    if (!context.inventory_active ||
        (context.context_flags & isaac_lens::game_context_floor_room) == 0) {
        Log(context, L"生成敌人未开始：当前房间状态尚不可用。");
        return;
    }
    const std::wstring preview = L"将在当前房间生成 " + std::to_wstring(count) +
        L" 个实体：类型 " + std::to_wstring(type) + L"，变体 " +
        std::to_wstring(variant) + L"，子类型 " + std::to_wstring(subtype) +
        L"。\r\n\r\n实体由游戏原生 Spawn 创建，位置在玩家右侧；未知类型可能被游戏拒绝。\r\n"
        L"该操作不可自动撤销，继续吗？";
    if (!Confirm(context, preview, L"确认生成敌人")) {
        Log(context, L"已取消生成敌人。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::room_spawn_enemy,
              type, variant, subtype, count, 0, error)) Log(context, L"生成敌人请求发送失败：" + error + L"。");
    else Log(context, L"已发送生成敌人请求。");
}

void RequestSpeedTarget(Context& context) {
    if (!RequireAdvanced(context, L"临时速度修改")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_run_speed,
                           L"当前游戏版本未通过 MoveSpeed 字段校验，速度按钮已安全禁用。")) return;
    if (context.app == nullptr || context.app->speed_edit == nullptr) {
        Log(context, L"速度输入框不可用。");
        return;
    }
    const std::wstring text = Text(context, context.app->speed_edit);
    wchar_t* end = nullptr;
    const double parsed = wcstod(text.c_str(), &end);
    if (end == text.c_str() || *end != L'\0' || !std::isfinite(parsed) ||
        parsed < 0.10 || parsed > 5.00) {
        Log(context, L"速度必须是 0.10-5.00 之间的小数，例如 1.88。");
        return;
    }
    const int encoded = static_cast<int>(std::lround(parsed * 100.0));
    const std::wstring preview = L"将把玩家 " +
        std::to_wstring(context.selected_player_index + 1) + L" 的移动速度设置为 " +
        std::to_wstring(encoded / 100.0) + L"。\r\n\r\n未固定时保留移速调整量，拾取道具后继续叠加；固定时保持目标值。双子两人、遗骸与灵魂会一起设置。仅本次游戏连接有效，不写入存档。执行后立即回读。继续吗？";
    if (!Confirm(context, preview, L"确认移动速度")) {
        Log(context, L"已取消移动速度修改。");
        return;
    }
    std::wstring error;
    const std::uint32_t flags = context.speed_pinned && context.speed_pinned()
        ? isaac_lens::command_flag_pin_property : isaac_lens::command_flag_none;
    if (!Send(context, isaac_lens::CommandType::run_set_speed,
              0, encoded, 0, 0, flags, error)) Log(context, L"移动速度请求发送失败：" + error + L"。");
    else Log(context, L"已发送移动速度请求，等待回读。");
}

void RequestRestoreSpeed(Context& context) {
    if (!RequireAdvanced(context, L"恢复临时速度")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_run_speed,
                           L"当前游戏版本未通过 MoveSpeed 字段校验，恢复按钮已安全禁用。")) return;
    if (!context.inventory_active || !context.selected_player_properties_available ||
        !context.selected_player_properties_available()) {
        Log(context, L"恢复速度未开始：当前玩家属性状态尚不可用。");
        return;
    }
    const std::wstring preview = L"将恢复玩家 " +
        std::to_wstring(context.selected_player_index + 1) +
        L" 第一次临时速度修改前保存的原始值。\r\n\r\n如果当前玩家对象已经更换，代理会拒绝复用旧记录；没有可恢复记录时不会写入游戏。继续吗？";
    if (!Confirm(context, preview, L"确认恢复原始速度")) {
        Log(context, L"已取消恢复原始速度。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::run_restore_speed,
              0, 0, 0, 0, 0, error)) Log(context, L"恢复原始速度请求发送失败：" + error + L"。");
    else Log(context, L"已发送恢复原始速度请求，等待回读。");
}

void RequestToggleGodMode(Context& context) {
    if (!RequireAdvanced(context, L"临时无敌")) return;
    if (!RequireCapability(context, isaac_lens::mutation_capability_run_god_mode,
                            L"当前游戏没有通过原生免伤标志校验，无敌按钮已安全禁用。")) return;
    const bool enable = !context.god_mode_active;
    const std::wstring preview = enable
        ? L"将开启本局全体角色的原生免伤标志。这与游戏的 debug 3 免伤状态相同，但不发送控制台命令，也不持续刷新受伤冷却，因此不会一直播放受伤闪烁。关闭按钮或安全卸载时会恢复开启前的标志状态。\r\n\r\n请勿在每日挑战或联机中使用。继续吗？"
        : L"将结束修改器的全局免伤覆盖，并恢复开启前的游戏标志状态。如果游戏原本就已开启该标志，关闭修改器覆盖不会替你关闭它。\r\n\r\n继续吗？";
    if (!Confirm(context, preview, enable ? L"确认开启临时无敌" : L"确认关闭临时无敌")) {
        Log(context, L"已取消临时无敌修改。");
        return;
    }
    std::wstring error;
    if (!Send(context, isaac_lens::CommandType::run_set_god_mode,
              0, enable ? 1 : 0, 0, 0, 0, error)) Log(context, L"临时无敌请求发送失败：" + error + L"。");
    else Log(context, enable ? L"已发送开启临时无敌请求，等待回读。"
                             : L"已发送关闭临时无敌请求，等待回读。");
}

} // namespace isaac_lens::controller::room_commands
