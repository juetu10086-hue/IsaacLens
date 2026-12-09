#include "modifier_requests.h"

#include <algorithm>
#include <cmath>

#include "mutation_input.h"
#include "protocol.h"

namespace isaac_lens::controller::modifier_requests {
namespace {

std::wstring Label(const RequestContext& context) {
    return context.row_label ? context.row_label(context.row) : L"该项目";
}

void Log(const RequestContext& context, const std::wstring& message) {
    if (context.post_log) context.post_log(message);
}

void Set(const RequestContext& context, HWND control, const std::wstring& text) {
    if (context.set_text) context.set_text(control, text);
}

std::wstring Text(const RequestContext& context, HWND control) {
    return context.read_text ? context.read_text(control) : L"";
}

bool Send(const RequestContext& context, isaac_lens::CommandType command,
          int item_id, int value, int slot, int aux, std::uint32_t flags,
          MutationPurpose purpose, std::wstring& error) {
    return context.send_mutation && context.send_mutation(
        command, context.player_index, item_id, value, slot, aux, flags,
        purpose, 0, error);
}

bool Begin(const RequestContext& context, isaac_lens::CommandType command,
           std::vector<ValueMutationStep> steps,
           const std::wstring& busy_message, const std::wstring& start_message) {
    return context.begin_transaction && context.begin_transaction(
        command, steps, busy_message, start_message);
}

bool ReadGenerationQuantity(const RequestContext& context, HWND edit, int& quantity) {
    quantity = 1;
    if (context.direction != 0) return true;
    std::wstring error;
    const auto values = mutation_input::ParseTargetValues(Text(context, edit), 1, 1, 16, error);
    if (values.size() != 1) return false;
    quantity = values.front();
    return true;
}

} // namespace

bool Handle(const RequestContext& context) {
    if (context.app == nullptr) return false;
    const std::size_t index = static_cast<std::size_t>(context.row);
    if (index >= context.app->modifier_rows.size()) return false;
    const HWND edit = context.app->modifier_rows[index].edit;
    const std::wstring label = Label(context);

    int variant = 0;
    int subtype = 0;
    if (mutation_rules::ModifierRowUsesBasicPickup(context.row, variant, subtype)) {
        if (context.direction < 0) {
            Log(context, label +
                L"是掉落实体生成操作，生成后无法通过此按钮安全减少；请直接拾取或清理房间。用输入框填写 1-16 后回车可一次生成多个。");
            return true;
        }
        int quantity = 1;
        if (!ReadGenerationQuantity(context, edit, quantity)) {
            Log(context, label + L"：请输入 1-16 的整数生成数量后按回车；输入已保留，本次未发送。");
            return true;
        }
        std::wstring error;
        if (!Send(context, isaac_lens::CommandType::room_spawn_player_pickup,
                  variant, subtype, 0, quantity, 0, MutationPurpose::normal, error)) {
            Log(context, label + L"生成请求发送失败：" + error + L"。");
        } else {
            Set(context, edit, L"");
            Log(context, L"已发送" + label + L"生成请求：" +
                std::to_wstring(quantity) + L" 个，落点在角色脚下。");
        }
        return true;
    }

    if (mutation_rules::ModifierRowUsesBrokenHearts(context.row)) {
        if (context.direction < 0) {
            Log(context, L"破碎心只能通过 AddBrokenHearts 增加，当前没有安全的减少接口。");
            return true;
        }
        int quantity = 1;
        if (!ReadGenerationQuantity(context, edit, quantity)) {
            Log(context, L"破碎心：请输入 1-16 的整数生成数量后按回车；输入已保留，本次未发送。");
            return true;
        }
        std::wstring error;
        if (!Send(context, isaac_lens::CommandType::run_add_broken_hearts,
                  isaac_lens::mutation_broken_hearts, quantity, 0, 0, 0,
                  MutationPurpose::normal, error)) {
            Log(context, L"破碎心生成请求发送失败：" + error + L"。");
        } else {
            Set(context, edit, L"");
            Log(context, L"已发送破碎心生成请求：" + std::to_wstring(quantity) +
                L" 个（通过隐藏 Lua AddBrokenHearts）。");
        }
        return true;
    }

    if (context.row == ModifierRow::extra_lives && context.life_spawn_fallback) {
        if (context.direction < 0) {
            Log(context, L"当前使用 1UP 底座替代；生成后不能通过减号安全移除额外生命。");
            return true;
        }
        int quantity = 1;
        if (!ReadGenerationQuantity(context, edit, quantity)) {
            Log(context, L"1UP 底座：请输入 1-16 的整数生成数量；输入已保留，本次未发送。");
            return true;
        }
        std::wstring error;
        if (!Send(context, isaac_lens::CommandType::room_spawn_pickup,
                isaac_lens::kOneUpCollectibleId, 0, 0, quantity, 0, MutationPurpose::normal, error)) {
            Log(context, L"1UP 底座生成请求未发送：" + error);
        } else {
            Set(context, edit, L"");
            Log(context, L"已发送 1UP 底座生成请求：" + std::to_wstring(quantity) + L" 个；拾取后增加生命。");
        }
        return true;
    }

    if (context.player == nullptr) {
        Log(context, L"当前没有可用的玩家状态快照。");
        return true;
    }

    if (context.row == ModifierRow::coins || context.row == ModifierRow::bombs ||
        context.row == ModifierRow::keys) {
        const auto plan = modifier_action::BuildResourcePlan(
            context.row, *context.player, Text(context, edit), context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        // A row edit targets only that resource. Do not turn it into a
        // three-resource write using unrelated (possibly older) snapshots.
        const int kind = context.row == ModifierRow::coins ? isaac_lens::mutation_coins
            : context.row == ModifierRow::bombs ? isaac_lens::mutation_bombs
                                              : isaac_lens::mutation_keys;
        const int target = plan.values[static_cast<std::size_t>(plan.index)];
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (!context.read_mutation || !context.read_mutation(
                static_cast<std::int32_t>(context.player_index), kind, current, aux, aux2)) {
            Log(context, label + L"：当前资源尚未回读，输入已保留。");
            return true;
        }
        if (target == current) {
            Log(context, label + L"无需修改：目标值与当前值一致。");
            return true;
        }
        Begin(context, isaac_lens::CommandType::set_resource,
              {ValueMutationStep{kind, target, 0, 0}},
              label + L"修改未开始：已有操作正在等待回读。",
              L"正在修改" + label + L"并等待游戏回读。");
        return true;
    }

    if (context.row == ModifierRow::red_max) {
        const auto parsed = modifier_action::ParseNumericTarget(
            Text(context, edit), context.player->max_hearts / 2.0,
            0.5, 0.0, 2048.0, 1, context.direction);
        if (!parsed.valid) {
            Log(context, label + L"：请输入数字后按回车。");
            return true;
        }
        Set(context, edit, parsed.formatted);
        const int target = static_cast<int>(std::lround(parsed.value * 2.0));
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (!context.read_mutation || !context.read_mutation(
                static_cast<std::int32_t>(context.player_index),
                isaac_lens::mutation_red_max, current, aux, aux2)) {
            Log(context, L"红心上限：当前状态快照尚不可用。");
            return true;
        }
        if (target == current) {
            Log(context, L"红心上限无需修改：目标值与当前快照一致。");
            return true;
        }
        const std::wstring preview = L"将把玩家 " +
            std::to_wstring(context.player_index + 1) +
            L" 的红心上限设置为 " + parsed.formatted + L" 颗（" +
            std::to_wstring(target) +
            L" 个半心）。\r\n\r\n代理会调用游戏原生 AddMaxHearts 并用 GetMaxHearts 回读验证，保留金心；失败不会继续写入。继续吗？";
        if (!context.confirm || !context.confirm(preview, L"确认红心上限修改")) {
            Log(context, L"已取消红心上限修改。");
            return true;
        }
        Begin(context, isaac_lens::CommandType::run_set_max_hearts,
              {ValueMutationStep{isaac_lens::mutation_red_max, target, 0, 0}},
              L"红心上限修改未开始：已有修改事务正在等待回读。",
              L"红心上限事务已开始：正在调用原生接口并等待回读。");
        return true;
    }

    if (context.row == ModifierRow::active_slot_one ||
        context.row == ModifierRow::active_slot_two ||
        context.row == ModifierRow::active_slot_three) {
        const int slot = static_cast<int>(context.row) -
            static_cast<int>(ModifierRow::active_slot_one);
        const auto parsed = modifier_action::ParseIntegerTarget(
            Text(context, edit), context.player->active_items[slot], 1, 0,
            isaac_lens::kMaxSupportedCollectibleId, context.direction);
        if (!parsed.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, parsed.formatted);
        const int target = parsed.value;
        const std::int32_t kind = isaac_lens::mutation_active_item_one + slot;
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (!context.read_mutation || !context.read_mutation(
                static_cast<std::int32_t>(context.player_index), kind,
                current, aux, aux2)) {
            Log(context, label + L"：当前槽位快照尚不可用。");
            return true;
        }
        if (target == current) {
            Log(context, label + L"无需修改：目标值与当前快照一致。");
            return true;
        }
        const std::wstring item_text = target == 0
            ? L"空" : L"#" + std::to_wstring(target) + L" " +
                (context.item_display_name ? context.item_display_name(target) : L"");
        const std::wstring preview = L"将把玩家 " +
            std::to_wstring(context.player_index + 1) + L" 的" + label +
            L"设置为 " + item_text +
            L"。\r\n\r\n代理会通过游戏内部主动道具接口写入并用 GetActiveItem 回读；失败不会继续。继续吗？";
        if (!context.confirm || !context.confirm(preview, L"确认主动道具槽修改")) {
            Log(context, L"已取消主动道具槽修改。");
            return true;
        }
        Begin(context, isaac_lens::CommandType::run_set_active_item,
              {ValueMutationStep{kind, target, slot, 0}},
              L"主动道具槽修改未开始：已有修改事务正在等待回读。",
              L"主动道具槽事务已开始：正在写入并等待精确回读。");
        return true;
    }

    if (context.row == ModifierRow::red_hearts ||
        context.row == ModifierRow::soul_hearts ||
        context.row == ModifierRow::black_hearts ||
        context.row == ModifierRow::bone_hearts ||
        context.row == ModifierRow::rotten_hearts) {
        const auto plan = modifier_action::BuildHealthPlan(
            context.row, *context.player, Text(context, edit), context.direction);
        if (!plan.valid) {
            Log(context, label + (plan.integer_input
                ? L"：请输入整数后按回车。" : L"：请输入数字后按回车。"));
            return true;
        }
        Set(context, edit, plan.formatted);
        Set(context, context.app->health_edit,
            std::to_wstring(plan.red) + L", " + std::to_wstring(plan.soul) + L", " +
            std::to_wstring(mutation_rules::BuildBlackHeartMask(plan.soul, plan.black)) + L", " +
            std::to_wstring(mutation_rules::BuildBoneHeartMask(plan.soul, plan.bones)) + L", " +
            std::to_wstring(plan.rotten));
        if (context.request_health) context.request_health();
        return true;
    }

    if (context.row == ModifierRow::move_speed) {
        const auto plan = modifier_action::ParseNumericTarget(
            Text(context, edit), context.player->move_speed,
            0.1, 0.1, 5.0, 2, context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入数字后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        Set(context, context.app->speed_edit, plan.formatted);
        if (context.request_speed) context.request_speed();
        return true;
    }

    if (context.row == ModifierRow::damage || context.row == ModifierRow::fire_rate ||
        context.row == ModifierRow::range || context.row == ModifierRow::shot_speed ||
        context.row == ModifierRow::luck) {
        const auto spec = modifier_action::BuildPropertySpec(context.row, *context.player);
        if (!spec.valid || !std::isfinite(spec.current)) {
            Log(context, label + L"：当前属性回读不可用。");
            return true;
        }
        const auto parsed = modifier_action::ParseNumericTarget(
            Text(context, edit), spec.current, spec.step, spec.minimum,
            spec.maximum, spec.decimals, context.direction);
        if (!parsed.valid) {
            Log(context, label + L"：请输入数字后按回车。");
            return true;
        }
        Set(context, edit, parsed.formatted);
        const int target = static_cast<int>(std::lround(parsed.value * 100.0));
        std::int32_t current = -1, aux = -1, aux2 = -1;
        if (!context.read_mutation || !context.read_mutation(
                static_cast<std::int32_t>(context.player_index), spec.kind,
                current, aux, aux2)) {
            Log(context, label + L"：当前属性快照尚不可用。");
            return true;
        }
        if (target == current) {
            Log(context, label + L"无需修改：目标值与当前快照一致。");
            return true;
        }
        const std::wstring preview = L"将把玩家 " +
            std::to_wstring(context.player_index + 1) + L" 的" + label +
            L"设置为 " + parsed.formatted +
            L"。\r\n\r\n未固定时保留本次调整量，拾取道具后在游戏新属性上继续叠加；点击“固定”则保持目标值。双子两人、遗骸与灵魂会一起设置，各自保留调整量。仅本次游戏连接有效，不写入存档。继续吗？";
        if (!context.confirm || !context.confirm(preview, L"确认玩家属性修改")) {
            Log(context, L"已取消玩家属性修改。");
            return true;
        }
        Begin(context, isaac_lens::CommandType::run_set_property,
              {ValueMutationStep{spec.kind, target, 0, 0}},
              L"玩家属性修改未开始：已有修改事务正在等待回读。",
              L"玩家属性事务已开始：正在写入并等待精确回读。");
        return true;
    }

    if (context.row == ModifierRow::active_charge) {
        const auto plan = modifier_action::ParseIntegerTarget(
            Text(context, edit), context.player->active_charges[0], 1, 0, 9999,
            context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        Set(context, context.app->charge_edit, L"0, " + std::to_wstring(plan.value));
        if (context.request_charge) context.request_charge();
        return true;
    }

    if (context.row == ModifierRow::extra_lives) {
        const auto plan = modifier_action::ParseIntegerTarget(
            Text(context, edit), context.player->extra_lives, 1, 0, 1000,
            context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        Set(context, context.app->life_edit, std::to_wstring(plan.value));
        if (context.request_life) context.request_life();
        return true;
    }

    if (context.row == ModifierRow::god_mode) {
        if (context.direction == 0) return true;
        const bool current = context.current_god_mode && context.current_god_mode();
        const bool target = context.direction > 0;
        if (current != target && context.toggle_god_mode) context.toggle_god_mode();
        return true;
    }

    if (context.row == ModifierRow::trinket_slot_one ||
        context.row == ModifierRow::trinket_slot_two) {
        const int slot = context.row == ModifierRow::trinket_slot_one ? 0 : 1;
        const auto plan = modifier_action::ParseIntegerTarget(
            Text(context, edit), context.player->trinkets[slot], 1, 0, 0xFFFF,
            context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        const int other = context.player->trinkets[slot == 0 ? 1 : 0];
        int target_zero = slot == 0 ? plan.value : other;
        int target_one = slot == 0 ? other : plan.value;
        if (target_zero == 0 && target_one != 0) {
            target_zero = target_one;
            target_one = 0;
            Log(context, L"第一个饰品槽清空后，第二槽饰品将自动前移到第一槽。");
        }
        Set(context, context.app->trinket_edit,
            std::to_wstring(target_zero) + L", " + std::to_wstring(target_one));
        if (context.request_trinket) context.request_trinket();
        return true;
    }

    if (context.row == ModifierRow::card_slot_one ||
        context.row == ModifierRow::card_slot_two ||
        context.row == ModifierRow::pill_slot_one ||
        context.row == ModifierRow::pill_slot_two) {
        const bool card = context.row == ModifierRow::card_slot_one ||
            context.row == ModifierRow::card_slot_two;
        const int slot = context.row == ModifierRow::card_slot_two ||
            context.row == ModifierRow::pill_slot_two ? 1 : 0;
        const int current = card ? context.player->cards[slot] : context.player->pills[slot];
        const auto plan = modifier_action::ParseIntegerTarget(
            Text(context, edit), current, 1, 0, card ? 97 : 4095, context.direction);
        if (!plan.valid) {
            Log(context, label + L"：请输入整数后按回车。");
            return true;
        }
        Set(context, edit, plan.formatted);
        Set(context, card ? context.app->card_edit : context.app->pill_edit,
            std::to_wstring(slot) + L", " + std::to_wstring(plan.value));
        if (context.request_pocket) context.request_pocket(card);
        return true;
    }

    return false;
}

} // namespace isaac_lens::controller::modifier_requests
