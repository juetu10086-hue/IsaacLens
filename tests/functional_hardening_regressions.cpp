#include "functional_hardening_regressions.h"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>

#include "hotkey_manager.h"
#include "modifier_requests.h"
#include "mutation_command_handlers.h"
#include "room_command_handlers.h"
#include "user_operation_queue.h"
#include "user_operation_policy.h"
#include "modifier_feedback_lifecycle.h"
#include "mutation_input.h"
#include "item_operations.h"
#include "controller_command_registry.h"

namespace isaac_lens::controller::tests {
namespace {

void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void CheckGenerationQuantity(ModifierRow row) {
    AppState app;
    modifier_requests::RequestContext context;
    context.app = &app;
    context.row = row;
    context.direction = 0;
    std::wstring input;
    std::wstring log;
    int sends = 0;
    int clears = 0;
    int generated = 0;
    context.read_text = [&](HWND) { return input; };
    context.post_log = [&](const std::wstring& text) { log = text; };
    context.set_text = [&](HWND, const std::wstring&) { ++clears; };
    context.send_mutation = [&](CommandType command, std::uint32_t, int, int value,
        int, int aux, std::uint32_t, MutationPurpose, std::uint64_t, std::wstring&) {
        ++sends;
        generated = command == CommandType::run_add_broken_hearts ? value : aux;
        return true;
    };
    for (const wchar_t* invalid : {L"", L"0", L"-1", L"17", L"1.5", L"2 3",
                                  L"999999999999999999999999"}) {
        input = invalid;
        Require(modifier_requests::Handle(context), "generated row must be handled");
        Require(sends == 0 && clears == 0, "invalid generation count must preserve input and send nothing");
        Require(log.find(L"本次未发送") != std::wstring::npos,
                "invalid generation count must explain that no command was sent");
    }
    for (const wchar_t* valid : {L"1", L"16", L" 2 "}) {
        input = valid;
        Require(modifier_requests::Handle(context), "valid generation count must be handled");
        Require(generated >= 1 && generated <= 16, "valid count must be sent unchanged");
    }
    Require(sends == 3 && clears == 3, "valid generated requests clear only after successful send");
    input = L"invalid";
    context.direction = 1;
    Require(modifier_requests::Handle(context), "plus action must keep one-click generation");
    Require(sends == 4 && generated == 1, "plus action must generate exactly one");
    context.direction = -1;
    Require(modifier_requests::Handle(context), "minus action must explain unavailable removal");
    Require(sends == 4, "minus action must not generate or delete an entity");
}

void CheckPresetValidation() {
    HotkeyPreset preset;
    preset.name = L"我的配装";
    preset.type = HotkeyPresetType::apply_loadout_items;
    preset.text = L"配装_20261002.json";
    std::wstring error;
    Require(ValidateHotkeyPreset(preset, error), "ordinary Chinese snapshot filenames stay valid");
    for (const wchar_t* invalid : {L"../preset.json", L"a.json:stream.json", L"a?.json",
                                   L"a|b.json", L" preset.json", L"preset.json "}) {
        preset.text = invalid;
        Require(!ValidateHotkeyPreset(preset, error), "unsafe snapshot filename must not be accepted");
    }
    preset.text = L"配装_20261002.json";
    preset.type = static_cast<HotkeyPresetType>(255);
    Require(!ValidateHotkeyPreset(preset, error), "unknown preset enum must be rejected");
    preset.type = HotkeyPresetType::use_active_slot;
    preset.values[0] = 1;
    preset.name = L"   ";
    Require(!ValidateHotkeyPreset(preset, error), "whitespace-only preset name is not visible");
    HotkeyManager manager;
    preset.type = HotkeyPresetType::none;
    Require(!manager.SetPreset(0, preset, error), "empty preset must also require a visible name");
}

void CheckFirstRollbackRequestBinding() {
    mutation_commands::Context context;
    batch_commands::ResultTransition transition;
    transition.matched = true;
    transition.rollback_started = true;
    transition.next.available = true;
    transition.next.command = CommandType::remove_collectible;
    transition.next.player_index = 1;
    transition.next.item_id = 25;
    context.apply_batch_result = [&](const CommandResultPacket&) { return transition; };
    std::uint64_t bound_request = 0;
    bool saw_request_pointer = false;
    context.send_collectible = [&](CommandType command, int item, std::uint32_t player,
        std::wstring&, std::uint64_t* request, MutationPurpose purpose,
        std::uint64_t, std::uint32_t) {
        Require(command == CommandType::remove_collectible && item == 25 && player == 1,
                "rollback must keep the planned target");
        Require(purpose == MutationPurpose::batch, "rollback must keep batch routing");
        saw_request_pointer = request != nullptr;
        if (request != nullptr) *request = 817;
        return true;
    };
    context.set_batch_pending = [&](std::uint64_t request) { bound_request = request; };
    const CommandResultPacket packet{};
    const auto result = mutation_commands::HandleBatchCommandResult(context, packet);
    Require(result.rollback_started && saw_request_pointer && bound_request == 817,
            "first rollback request must bind its request ID before waiting for a result");

    bool cancelled = false;
    bound_request = 0;
    context.send_collectible = [](CommandType, int, std::uint32_t, std::wstring& error,
        std::uint64_t*, MutationPurpose, std::uint64_t, std::uint32_t) {
        error = L"模拟发送失败";
        return false;
    };
    context.cancel_batch = [&](const std::wstring&) { cancelled = true; };
    (void)mutation_commands::HandleBatchCommandResult(context, packet);
    Require(cancelled && bound_request == 0, "failed rollback send must not bind a phantom request");
}

void CheckNextBatchSendFailure() {
    MutationService service;
    mutation_commands::Context context;
    context.mutation = &service;
    std::wstring log;
    context.post_log = [&](const std::wstring& message) { log = message; };
    int attempts = 0;
    context.send_collectible = [&](CommandType command, int item, std::uint32_t player,
        std::wstring& error, std::uint64_t*, MutationPurpose purpose, std::uint64_t, std::uint32_t flags) {
        ++attempts;
        Require(command == CommandType::add_collectible && item == 26 && player == 1 &&
            purpose == MutationPurpose::batch && flags == command_flag_none,
            "continuation must retain its admitted payload");
        error = L"模拟连接中断";
        return false;
    };
    // A changed policy must not rewrite the already admitted step's flags.
    context.collectible_flags = [](CommandType, int) { return command_flag_allow_protected_collectible; };
    Require(service.BeginBatchPlan(CommandType::add_collectible, {}, 1, {25, 26, 27}, {0, 0, 0},
        false, L"busy"), "valid ordinary batch must start");
    service.SetBatchPendingRequest(91);
    CommandResultPacket packet{};
    packet.request_id = 91; packet.command = CommandType::add_collectible;
    packet.item_id = 25; packet.player_index = 1;
    packet.status = ERROR_SUCCESS; packet.before_count = 0; packet.after_count = 1;
    const auto transition = mutation_commands::HandleBatchCommandResult(context, packet);
    Require(transition.matched && !transition.completed && !transition.next.available &&
        !transition.failure.empty() && transition.completed_steps == 1 && transition.total_steps == 3,
        "a continuation send failure must propagate incomplete progress instead of successful completion");
    Require(log.find(L"#26") != std::wstring::npos && log.find(L"模拟连接中断") != std::wstring::npos,
        "send failure must explain the next target and preserve the cause");
    Require(!service.IsBatchActive() && !service.CommandsStopped() && attempts == 1,
        "ordinary interrupted batch must retire without retrying or a permanent write stop");
    Require(!mutation_commands::HandleBatchCommandResult(context, packet).matched && attempts == 1,
        "duplicate final result cannot resend an interrupted continuation");

    Require(service.BeginBatchPlan(CommandType::add_collectible, {}, 1, {25, 26}, {0, 0},
        false, L"busy"), "a subsequent independently authorized plan may start");
    service.SetBatchPendingRequest(92);
    packet.request_id = 92;
    bool cancelled = false;
    context.cancel_batch = [&](const std::wstring& reason) {
        cancelled = !reason.empty();
        service.CancelBatch();
    };
    const auto callback_result = mutation_commands::HandleBatchCommandResult(context, packet);
    Require(cancelled && !callback_result.failure.empty() && !service.IsBatchActive() && attempts == 2,
        "callback and fallback cancellation paths must both retain terminal failure");
}

void CheckInvalidPickupRequests() {
    room_commands::Context context;
    context.advanced_mode = true;
    context.inventory_active = true;
    context.current_coins = 0;
    context.capabilities = mutation_capability_coins | mutation_capability_room_spawn;
    context.context_flags = game_context_floor_room;
    int confirmations = 0;
    int sends = 0;
    context.confirm = [&](const std::wstring&, const std::wstring&) { ++confirmations; return true; };
    context.send_mutation = [&](CommandType, std::uint32_t, int, int, int, int,
        std::uint32_t, MutationPurpose, std::wstring&) { ++sends; return true; };
    pickups::SpawnRequest request;
    request.name = L"硬币";
    request.method = pickups::SpawnMethod::resource;
    request.resource_kind = mutation_coins;
    request.resource_amount = (std::numeric_limits<int>::max)();
    request.count = 16;
    room_commands::RequestSpawnBasicPickup(context, request);
    Require(confirmations == 0 && sends == 0, "resource multiplication overflow must be blocked before confirmation");
    request.method = static_cast<pickups::SpawnMethod>(255);
    request.variant = 20;
    request.subtype = 1;
    request.count = 1;
    room_commands::RequestSpawnBasicPickup(context, request);
    Require(confirmations == 0 && sends == 0, "unknown pickup method must not fall back to room spawning");
}

void CheckDirectResourceRow() {
    AppState app;
    PlayerState player{};
    player.coins = 5;
    player.bombs = 2;
    player.keys = 3;
    modifier_requests::RequestContext context;
    context.app = &app;
    context.player = &player;
    context.player_index = 1;
    context.row = ModifierRow::coins;
    context.read_text = [](HWND) { return std::wstring(L"17"); };
    context.read_mutation = [](std::int32_t player_index, std::int32_t kind,
        std::int32_t& value, std::int32_t& aux, std::int32_t& aux2) {
        Require(player_index == 1 && kind == mutation_coins, "resource row must retain target player and kind");
        value = 5;
        aux = aux2 = 0;
        return true;
    };
    bool started = false;
    bool grouped_resources = false;
    context.request_resource = [&] { grouped_resources = true; };
    context.begin_transaction = [&](CommandType command, const std::vector<ValueMutationStep>& steps,
        const std::wstring&, const std::wstring&) {
        Require(command == CommandType::set_resource && steps.size() == 1,
                "a resource row must not start a three-resource plan");
        Require(steps.front().kind == mutation_coins && steps.front().target == 17,
                "direct edit must send the entered resource target");
        started = true;
        return true;
    };
    Require(modifier_requests::Handle(context) && started && !grouped_resources,
            "direct resource editing must remain independent of removed draft UI");
}

void CheckExplicitSingleCollectible() {
    mutation_commands::Context context;
    context.selected_player_index = 1;
    context.read_text = [](HWND) -> std::wstring {
        throw std::runtime_error("context single item must not read hidden quantity controls");
    };
    context.validate_collectible = [](CommandType, int, std::wstring&) { return true; };
    context.current_collectible_count = [](int) { return 0; };
    context.confirm = [](const std::wstring&, const std::wstring&) { return true; };
    int sends = 0;
    context.send_collectible = [&](CommandType command, int id, std::uint32_t player,
        std::wstring&, std::uint64_t*, MutationPurpose purpose, std::uint64_t, std::uint32_t) {
        Require(command == CommandType::add_collectible && id == 25 && player == 1,
                "single item must use the explicit item and selected player");
        Require(purpose == MutationPurpose::normal, "single item must not use batch draft routing");
        ++sends;
        return true;
    };
    mutation_commands::RequestCollectibleSingleCommand(context, CommandType::add_collectible, 25);
    Require(sends == 1, "context action must send exactly one collectible");
}

user_operations::Operation QueuedIntent(int amount = 0, int merge_key = 0,
                                       std::uint64_t queued_at = 100) {
    user_operations::Operation operation;
    operation.identity = {1, 2, 0, 1, 0, 17, false};
    operation.amount = amount;
    operation.merge_key = merge_key;
    operation.queued_at = queued_at;
    operation.row = 3;
    return operation;
}

void CheckQueueMergeCapturesAndDeadlines() {
    using user_operations::Receipt;
    user_operations::Queue queue;
    int capture = 0, executed_amount = 0;
    auto first = QueuedIntent(2, 203, 100);
    first.execute = [&](int) { capture = 1; };
    queue.Push(std::move(first));
    auto latest = QueuedIntent(3, 203, 15000);
    latest.label = L"latest revision";
    latest.execute = [&](int amount) { capture = 2; executed_amount = amount; };
    latest.cancel = [&](const std::wstring&) { capture = 3; };
    Require(queue.Push(std::move(latest)) == Receipt::merged && queue.Size() == 1,
            "adjacent fresh same-sign requests must merge");
    auto merged = queue.Take();
    Require(merged.amount == 5 && merged.queued_at == 15000 && merged.label == L"latest revision",
            "merged request must keep the latest label and deadline");
    merged.execute(merged.amount);
    Require(capture == 2 && executed_amount == 5, "merged request must use the latest captured input");
    merged.cancel(L"cancel");
    Require(capture == 3, "merged request must use the latest cancellation callback");
    Require(!user_operations::Queue::Expired(15000, 30000) &&
            user_operations::Queue::Expired(15000, 30001) &&
            !user_operations::Queue::Expired(15000, 14999),
            "queue timeout must use the refreshed deadline without unsigned underflow");

    queue.Push(QueuedIntent(1, 203, 100));
    Require(queue.Push(QueuedIntent(1, 203, 15101)) == Receipt::added && queue.Size() == 2,
            "a new click must not revive an already expired delta");
    queue.CancelAll(L"clear");
    queue.Push(QueuedIntent(-2, 203));
    Require(queue.Push(QueuedIntent(-3, 203)) == Receipt::merged && queue.Front().amount == -5,
            "same-sign negative deltas must retain their sum");
    Require(queue.Push(QueuedIntent(5, 203)) == Receipt::added,
            "opposite signs must retain order and cap semantics");
    queue.CancelAll(L"clear");
    queue.Push(QueuedIntent(999, 203));
    Require(queue.Push(QueuedIntent(1, 203)) == Receipt::merged && queue.Front().amount == 1000,
            "merge bound must include exactly 1000");
    Require(queue.Push(QueuedIntent(1, 203)) == Receipt::added,
            "deltas above the merge bound remain separate");
    for (int huge : {std::numeric_limits<int>::max(), std::numeric_limits<int>::min()}) {
        queue.CancelAll(L"clear");
        queue.Push(QueuedIntent(huge, 203));
        Require(queue.Push(QueuedIntent(huge, 203)) == Receipt::added,
                "extreme signed deltas must not overflow or merge");
    }
}

void CheckQueueIdentityOrderingAndCapacity() {
    using user_operations::Receipt;
    user_operations::Queue queue;
    for (bool room_bound : {false, true}) {
        queue.CancelAll(L"clear");
        auto first = QueuedIntent(1, 203);
        first.identity.room_bound = room_bound;
        queue.Push(std::move(first));
        auto other = QueuedIntent(1, 203);
        other.identity.room_bound = !room_bound;
        Require(queue.Push(std::move(other)) == Receipt::added,
                "different identity scopes must not merge in either direction");
    }
    const auto identity = QueuedIntent().identity;
    auto moved = identity;
    moved.room = 18;
    Require(identity.SameTarget(moved), "player-bound intents survive movement within the run");
    auto room_identity = identity;
    room_identity.room_bound = moved.room_bound = true;
    Require(!room_identity.SameTarget(moved) && !room_identity.Matches(moved),
            "room-bound intents do not survive room changes");
    for (int change = 0; change < 3; ++change) {
        auto other = identity;
        if (change == 0) ++other.session;
        if (change == 1) ++other.run;
        if (change == 2) ++other.player;
        Require(!identity.SameTarget(other), "session run and player identity must all match");
    }
    queue.CancelAll(L"clear");
    queue.Push(QueuedIntent(1, 203));
    auto other_row = QueuedIntent(1, 203);
    ++other_row.row;
    Require(queue.Push(std::move(other_row)) == Receipt::added,
            "a merge key collision must not combine different modifier rows");
    queue.CancelAll(L"clear");
    auto old_target = QueuedIntent();
    old_target.replace_key = 100;
    queue.Push(std::move(old_target));
    queue.Push(QueuedIntent()); // Non-idempotent item operation in between.
    auto newest_target = QueuedIntent();
    newest_target.replace_key = 100;
    Require(queue.Push(std::move(newest_target)) == Receipt::replaced && queue.Size() == 2,
            "absolute targets may supersede only their own prior target");
    Require(queue.Take().replace_key == 0 && queue.Take().replace_key == 100,
            "latest absolute target must remain after intervening item additions");
    for (std::size_t i = 0; i < user_operations::Queue::kLimit; ++i)
        Require(queue.Push(QueuedIntent()) == Receipt::added, "duplicates of non-idempotent actions are distinct");
    Require(queue.Push(QueuedIntent()) == Receipt::full && queue.Size() == user_operations::Queue::kLimit,
            "a full queue must preserve all previously accepted intents");
    int cancellations = 0;
    queue.CancelAll(L"clear");
    auto with_cancel = QueuedIntent();
    with_cancel.cancel = [&](const std::wstring&) { ++cancellations; queue.Push(QueuedIntent()); };
    queue.Push(with_cancel);
    queue.Push(with_cancel);
    queue.CancelAll(L"cancel");
    Require(cancellations == 2 && queue.Size() == 2,
            "cancellation must detach the old queue before entering callbacks");
}

void CheckQueueSlotAndRoomPolicy() {
    using user_operations::SlotTargetReplaceKey;
    Require(SlotTargetReplaceKey(CommandType::set_active_charge, 0, 0) == 2030 &&
            SlotTargetReplaceKey(CommandType::set_active_charge, 2, 9999) == 2032 &&
            SlotTargetReplaceKey(CommandType::set_active_charge, 3, 1) == 0 &&
            SlotTargetReplaceKey(CommandType::set_active_charge, 20, 1) == 0,
            "charge keys must not escape the three active slots");
    Require(SlotTargetReplaceKey(CommandType::set_card, 3, 97) == 2053 &&
            SlotTargetReplaceKey(CommandType::set_card, 4, 1) == 0 &&
            SlotTargetReplaceKey(CommandType::set_card, 0, 98) == 0,
            "card keys must validate slot and target before superseding an intent");
    Require(SlotTargetReplaceKey(CommandType::set_pill, 3, kPillGiantFlag | 14) == 2063 &&
            SlotTargetReplaceKey(CommandType::set_pill, 0, 15) == 0 &&
            SlotTargetReplaceKey(CommandType::set_pill, -1, 1) == 0,
            "pill keys must retain giant colours and reject invalid inputs");
    user_operations::Queue queue;
    auto valid_card = QueuedIntent();
    valid_card.replace_key = SlotTargetReplaceKey(CommandType::set_card, 0, 1);
    queue.Push(std::move(valid_card));
    auto invalid_charge = QueuedIntent();
    invalid_charge.replace_key = SlotTargetReplaceKey(CommandType::set_active_charge, 20, 1);
    Require(queue.Push(std::move(invalid_charge)) == user_operations::Receipt::added && queue.Size() == 2,
            "invalid charge slot 20 must not erase valid card slot 0");
    Require(!user_operations::DirectCommandIsRoomBound(CommandType::run_trinket_action,
                static_cast<int>(trinket_actions::Action::equip)) &&
            !user_operations::DirectCommandIsRoomBound(CommandType::run_trinket_action,
                static_cast<int>(trinket_actions::Action::smelt)) &&
            user_operations::DirectCommandIsRoomBound(CommandType::run_trinket_action,
                static_cast<int>(trinket_actions::Action::spawn)) &&
            user_operations::DirectCommandIsRoomBound(CommandType::room_spawn_enemy, 0),
            "only room actions including trinket spawn must bind to the original room");
}

void CheckFeedbackLifetimeOwnership() {
    using modifier_feedback::CanExpire;
    Require(CanExpire(1, 100, 99, 2, 81, true),
            "an unrelated row's old display may expire without clearing a pending owner");
    Require(!CanExpire(2, 100, 99, 2, 81, false) &&
            !CanExpire(2, 100, 99, 2, 0, true),
            "a pending command or transaction must retain feedback beyond its display deadline");
    Require(CanExpire(2, 100, 99, 2, 0, false) &&
            !CanExpire(2, 99, 99, 2, 0, false) &&
            !CanExpire(2, 100, 0, 2, 0, false),
            "completed feedback expires only after a nonzero deadline");
}

void CheckSharedEditorAdmission() {
    using mutation_input::EditorTargetKind;
    std::wstring error;
    const auto parse = [&](EditorTargetKind kind, const wchar_t* input, bool fallback = false) {
        return mutation_input::ParseEditorTarget(kind, input, fallback, error);
    };
    Require(parse(EditorTargetKind::resource, L" 12，3；4 ") == std::vector<int>({12, 3, 4}),
            "resource admission must retain Chinese separators and surrounding whitespace");
    Require(parse(EditorTargetKind::resource, L"12,100,4").empty() && !error.empty(),
            "invalid grouped resources must fail before any queue replacement");
    user_operations::Queue queue;
    auto valid = QueuedIntent();
    valid.replace_key = 1000;
    queue.Push(std::move(valid));
    if (!parse(EditorTargetKind::resource, L"12,100,4").empty()) {
        auto invalid = QueuedIntent();
        invalid.replace_key = 1000;
        queue.Push(std::move(invalid));
    }
    Require(queue.Size() == 1 && queue.Front().replace_key == 1000,
            "failed admission must leave the previous valid target queued");
    Require(parse(EditorTargetKind::health, L"6,4,0x1,0,1") == std::vector<int>({6, 4, 1, 0, 1}),
            "valid health layout must preserve hexadecimal masks");
    for (const wchar_t* input : {L"4,2,0,0,3", L"4,2,2,0,0", L"4,64,0,1,0",
            L"4,2,0,0", L"4,2,9999999999999999999999999,0,0"})
        Require(parse(EditorTargetKind::health, input).empty(),
                "invalid red rotten and non-red combinations must fail atomically");
    Require(parse(EditorTargetKind::life, L"0") == std::vector<int>({0}) &&
            parse(EditorTargetKind::life, L"0", true).empty() &&
            parse(EditorTargetKind::life, L"16", true) == std::vector<int>({16}) &&
            parse(EditorTargetKind::life, L"17", true).empty(),
            "native life target and spawn quantity must keep different validated semantics");
    Require(parse(EditorTargetKind::charge, L"20,1").empty() &&
            parse(EditorTargetKind::card, L"0,98").empty() &&
            parse(EditorTargetKind::pill, L"0,2048").empty() &&
            parse(EditorTargetKind::pill, L"3,2062") == std::vector<int>({3, 2062}),
            "pocket admission must reject bad slots and values but keep giant pills");
    Require(parse(EditorTargetKind::trinket, L"金123,0") ==
            std::vector<int>({kTrinketGoldenFlag | 123, 0}) &&
            parse(EditorTargetKind::trinket, L"0,1").empty() &&
            parse(EditorTargetKind::trinket, L"190,0").empty(),
            "trinket admission must preserve golden labels and reject invalid layouts");
    Require(!parse(EditorTargetKind::resource, L"1,2,3").empty() && error.empty(),
            "successful parsing must not retain an earlier error message");

    AppState app;
    mutation_commands::Context context;
    context.app = &app;
    context.capabilities = commands::EditorCapability(CommandType::set_health);
    context.read_text = [](HWND) { return std::wstring(L"4,2,2,0,0"); };
    context.read_mutation = [](std::int32_t, std::int32_t, std::int32_t&, std::int32_t&,
        std::int32_t&, int) -> bool { throw std::runtime_error("invalid health must not even start readback"); };
    context.begin_value_transaction = [](CommandType, std::uint32_t,
        std::vector<ValueMutationStep>, const std::wstring&, const std::wstring&) -> bool {
        throw std::runtime_error("invalid grouped health must not start any write");
    };
    mutation_commands::RequestHealthTargets(context);
}

void CheckLifeSpawnFallbackIntent() {
    Require(user_operations::LifeUsesSpawnFallback(mutation_capability_room_spawn) &&
            !user_operations::LifeUsesSpawnFallback(mutation_capability_room_spawn | mutation_capability_extra_lives) &&
            !user_operations::LifeUsesSpawnFallback(0),
            "1UP fallback is available only without the native life setter and with room spawning");
    AppState app;
    PlayerState player{};
    player.extra_lives = 9;
    modifier_requests::RequestContext context;
    context.app = &app;
    context.row = ModifierRow::extra_lives;
    context.player = &player;
    context.life_spawn_fallback = true;
    context.direction = 1;
    std::wstring text = L"16";
    int sends = 0, clears = 0, quantity = 0;
    bool success = true;
    context.read_text = [&](HWND) { return text; };
    context.set_text = [&](HWND, const std::wstring& value) {
        Require(value.empty(), "accepted fallback generation clears only its quantity input");
        ++clears;
    };
    context.send_mutation = [&](CommandType command, std::uint32_t, int id, int value,
        int slot, int count, std::uint32_t flags, MutationPurpose purpose, std::uint64_t, std::wstring&) {
        Require(command == CommandType::room_spawn_pickup && id == kOneUpCollectibleId &&
                value == 0 && slot == 0 && flags == 0 && purpose == MutationPurpose::normal,
                "fallback must send a real 1UP pedestal instead of a player life target");
        quantity = count;
        ++sends;
        return success;
    };
    Require(modifier_requests::Handle(context) && sends == 1 && quantity == 1 && clears == 1,
            "plus must spawn exactly one pedestal regardless of existing life count or input");
    context.direction = 0;
    text = L"3";
    Require(modifier_requests::Handle(context) && sends == 2 && quantity == 3 && clears == 2,
            "explicit fallback input is a quantity, not an absolute life target");
    context.direction = -1;
    Require(modifier_requests::Handle(context) && sends == 2,
            "minus must never generate a pedestal or try to remove a life in fallback mode");
    context.direction = 0;
    for (const wchar_t* invalid : {L"0", L"17", L"-1", L"1.5", L""}) {
        text = invalid;
        Require(modifier_requests::Handle(context) && sends == 2 && clears == 2,
                "invalid fallback quantity must preserve input and send nothing");
    }
    success = false;
    text = L"2";
    Require(modifier_requests::Handle(context) && sends == 3 && clears == 2,
            "failed fallback send must never clear input or be counted as success");
}

void CheckWhitespaceAndExactInputs() {
    int id = 0, count = 0;
    Require(items::ParseCollectibleId(L" 25 \r\n", id) && id == 25 &&
            items::ParseCollectibleQuantity(L" 2 \t", count) && count == 2,
            "pasted collectible identifiers and quantities may have surrounding whitespace");
    Require(!items::ParseCollectibleId(L"25 26", id) &&
            !items::ParseCollectibleQuantity(L"2 extra", count),
            "scalar input must not silently ignore extra data");
    int variant = 41, subtype = 2, quantity = 3;
    Require(!items::ParseBasicPickupParameters(L"40,7,1 extra", variant, subtype, quantity) &&
            variant == 41 && subtype == 2 && quantity == 3,
            "malformed pickup parameters must not modify outputs or spawn from a valid prefix");
    Require(!items::ParseBasicPickupParameters(L"40,7,1.5", variant, subtype, quantity) &&
            items::ParseBasicPickupParameters(L" 40，7；1 ", variant, subtype, quantity) && quantity == 1,
            "pickup quantities must be exact integers with the existing delimiter choices");
    const auto numeric = modifier_action::ParseNumericTarget(L" 3.5 \t", 0, 1, 0, 100, 1, 0);
    Require(numeric.valid && numeric.value == 3.5 &&
            !modifier_action::ParseNumericTarget(L"3.5 extra", 0, 1, 0, 100, 1, 0).valid,
            "numeric edits must allow surrounding whitespace without accepting partial input");
    const auto upper = modifier_action::ParseIntegerTarget(L"", (std::numeric_limits<int>::max)(),
        (std::numeric_limits<int>::max)(), 0, 999, 2);
    const auto lower = modifier_action::ParseIntegerTarget(L"", (std::numeric_limits<int>::min)(),
        (std::numeric_limits<int>::max)(), 0, 999, -2);
    Require(upper.valid && upper.value == 999 && lower.valid && lower.value == 0,
            "relative integer bounds must be calculated without signed overflow");
    Require(!items::BuildQuantityPlan(CommandType::add_collectible, 733, 1, 0, 0, L"bad").has_value() &&
            !items::BuildQuantityPlan(CommandType::remove_collectible, 25, 2, 0, 1, L"item").has_value() &&
            !items::BuildQuantityPlan(CommandType::add_collectible, 25, 1, 0,
                (std::numeric_limits<int>::max)(), L"item").has_value(),
            "invalid and impossible quantity plans must be rejected before starting a batch");
}

} // namespace

void RunFunctionalHardeningRegressions() {
    CheckGenerationQuantity(ModifierRow::golden_hearts);
    CheckGenerationQuantity(ModifierRow::broken_hearts);
    CheckPresetValidation();
    CheckFirstRollbackRequestBinding();
    CheckNextBatchSendFailure();
    CheckInvalidPickupRequests();
    CheckDirectResourceRow();
    CheckExplicitSingleCollectible();
    CheckQueueMergeCapturesAndDeadlines();
    CheckQueueIdentityOrderingAndCapacity();
    CheckQueueSlotAndRoomPolicy();
    CheckFeedbackLifetimeOwnership();
    CheckSharedEditorAdmission();
    CheckLifeSpawnFallbackIntent();
    CheckWhitespaceAndExactInputs();
}

} // namespace isaac_lens::controller::tests
