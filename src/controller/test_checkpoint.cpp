#include "test_checkpoint.h"

#include <Windows.h>

#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace isaac_lens::controller::test_checkpoint {
namespace {

std::wstring CurrentLocalTime() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::wostringstream text;
    text << std::setfill(L'0') << std::setw(2) << now.wHour << L":"
         << std::setw(2) << now.wMinute << L":" << std::setw(2) << now.wSecond;
    return text.str();
}

} // namespace

CaptureResult Capture(State& state, const GameStateStore& game,
                      std::uint32_t selected_player_index,
                      const std::wstring& game_sha256, Origin origin,
                      const loadout::RestoreScope& scope) {
    CaptureResult result;
    if (!scope.Any()) {
        result.message = L"临时恢复点未创建：未选择要记录的范围。";
        return result;
    }
    if (!game.active || game.session_id == 0 ||
        selected_player_index >= game.player_count ||
        selected_player_index >= isaac_lens::kMaxPlayers) {
        result.message = L"临时恢复点未创建：当前没有完整的局内玩家状态。";
        return result;
    }
    SynchronizeSession(state, game.session_id, game.active,
                       game.context_flags, game.frame_count);
    if (origin == Origin::automatic && state.valid &&
        state.origin == Origin::manual && state.session_id == game.session_id) {
        result.preserved_manual = true;
        result.message = L"已保留手动恢复点；自动保护不会覆盖它。";
        return result;
    }

    const auto& player = game.player_states[selected_player_index];
    State replacement;
    replacement.valid = true;
    replacement.automatic_capture = state.automatic_capture;
    replacement.origin = origin;
    replacement.session_id = game.session_id;
    replacement.player_index = selected_player_index;
    replacement.player_type =
        (player.flags & isaac_lens::player_state_type) != 0 ? player.player_type : -1;
    replacement.stage = game.stage;
    replacement.room_index = game.room_index;
    replacement.has_valid_frame_count =
        (game.context_flags & isaac_lens::game_context_difficulty_time) != 0;
    if (replacement.has_valid_frame_count)
        replacement.last_valid_frame_count = game.frame_count;
    replacement.created_local = CurrentLocalTime();

    auto& snapshot = replacement.snapshot;
    snapshot.loaded = true;
    snapshot.compatible = true;
    snapshot.schema_version = 1;
    snapshot.player_index = static_cast<int>(selected_player_index);
    snapshot.player_type = replacement.player_type;
    snapshot.game_sha256 = game_sha256;
    snapshot.metadata.name = origin == Origin::manual
        ? L"本次连接的手动恢复点" : L"批量修改前自动恢复点";
    snapshot.metadata.note = L"仅保存在内存中；断开当前代理会话后自动失效。";
    snapshot.metadata.role = L"临时测试恢复";
    snapshot.metadata.tags = L"临时,测试,自动恢复";
    snapshot.collectibles_recorded = game.collectibles_available &&
        game.selected_player == selected_player_index;
    if (snapshot.collectibles_recorded) snapshot.collectibles = game.collectibles;

    if ((player.flags & isaac_lens::player_state_resources) != 0) {
        snapshot.resources = {player.coins, player.bombs, player.keys};
    }
    if ((player.flags & isaac_lens::player_state_health) != 0) {
        snapshot.health = {player.hearts, player.max_hearts, player.soul_hearts,
                           player.black_hearts, player.bone_hearts,
                           player.rotten_hearts};
        snapshot.health_layout_recorded =
            (player.flags & isaac_lens::player_state_health_layout) != 0;
        if (snapshot.health_layout_recorded) {
            snapshot.black_heart_mask = player.black_heart_mask;
            snapshot.bone_heart_mask = player.bone_heart_mask;
        }
    }
    if ((player.flags & isaac_lens::player_state_properties) != 0) {
        snapshot.stats = {player.damage, player.move_speed, player.tear_range,
                          player.shot_speed, player.luck};
        if (std::isfinite(player.max_fire_delay) && player.max_fire_delay > -0.999f) {
            snapshot.fire_rate = 30.0 /
                (static_cast<double>(player.max_fire_delay) + 1.0);
        }
    }
    if ((player.flags & isaac_lens::player_state_slots) != 0) {
        for (std::size_t index = 0; index < snapshot.active_items.size(); ++index) {
            snapshot.active_items[index] = player.active_items[index];
            snapshot.active_charges[index] = player.active_charges[index];
        }
        for (std::size_t index = 0; index < snapshot.cards.size(); ++index) {
            snapshot.cards[index] = player.cards[index];
            snapshot.pills[index] = player.pills[index];
        }
        for (std::size_t index = 0; index < snapshot.trinkets.size(); ++index) {
            snapshot.trinkets[index] = player.trinkets[index];
        }
        snapshot.trinket_capacity =
            (player.flags & isaac_lens::player_state_trinket_capacity) != 0
            ? player.max_trinkets : -1;
        snapshot.pocket_capacity =
            (player.flags & isaac_lens::player_state_pocket_capacity) != 0
            ? player.max_pocket_items : -1;
        snapshot.slots_recorded = true;
    }

    snapshot = loadout::FilterLoadoutSnapshot(snapshot, scope);
    if (!loadout::RecordedRestoreScope(snapshot).Any()) {
        result.message = L"临时恢复点未创建：所选范围没有可读取的状态。";
        return result;
    }

    state = std::move(replacement);
    result.captured = true;
    result.message = origin == Origin::manual
        ? L"已创建本次连接的手动恢复点。"
        : L"已在批量修改前自动创建临时恢复点。";
    return result;
}

void Clear(State& state) noexcept {
    const bool automatic_capture = state.automatic_capture;
    state = {};
    state.automatic_capture = automatic_capture;
}

void SynchronizeSession(State& state, std::uint64_t session_id,
                        bool game_active, std::uint32_t context_flags,
                        std::uint32_t frame_count) noexcept {
    if (!game_active || session_id == 0 ||
        (state.valid && state.session_id != session_id)) {
        Clear(state);
        return;
    }
    // A quick restart can keep the pipe session and character unchanged.
    // Only a valid game-time readback may establish or reset this baseline.
    if (!state.valid ||
        (context_flags & isaac_lens::game_context_difficulty_time) == 0) return;
    if (state.has_valid_frame_count && frame_count < state.last_valid_frame_count) {
        Clear(state);
        return;
    }
    state.has_valid_frame_count = true;
    state.last_valid_frame_count = frame_count;
}

bool ValidateRestoreTarget(const State& state, const GameStateStore& game,
                           std::uint32_t selected_player_index,
                           std::wstring& error) {
    error.clear();
    if (!state.valid) {
        error = L"本次连接还没有临时恢复点";
        return false;
    }
    if (!game.active || game.session_id == 0 || game.session_id != state.session_id) {
        error = L"恢复点不属于当前代理会话，已禁止复用旧连接状态";
        return false;
    }
    if (state.has_valid_frame_count &&
        (game.context_flags & isaac_lens::game_context_difficulty_time) != 0 &&
        game.frame_count < state.last_valid_frame_count) {
        error = L"游戏时间已回退，恢复点不属于当前局，请重新创建";
        return false;
    }
    if (selected_player_index != state.player_index ||
        selected_player_index >= game.player_count ||
        selected_player_index >= isaac_lens::kMaxPlayers) {
        error = L"恢复点属于玩家 " + std::to_wstring(state.player_index + 1) +
            L"，请切回该玩家后再恢复";
        return false;
    }
    const auto& player = game.player_states[selected_player_index];
    if (state.player_type >= 0 &&
        (player.flags & isaac_lens::player_state_type) != 0 &&
        player.player_type != state.player_type) {
        error = L"当前角色与恢复点记录的角色不一致";
        return false;
    }
    return true;
}

std::wstring CoverageText(const State& state) {
    if (!state.valid) return L"";
    return L"已记录：" + loadout::RestoreScopeText(
        loadout::RecordedRestoreScope(state.snapshot)) + L"\r\n" +
        loadout::SnapshotBoundaryText();
}

std::wstring StatusText(const State& state) {
    const std::wstring auto_text = state.automatic_capture ? L"自动保护开" : L"自动保护关";
    if (!state.valid) {
        return L"暂无恢复点 · " + auto_text +
            L"\r\n不恢复房间实体、生成物与流程";
    }
    const wchar_t* origin = state.origin == Origin::manual ? L"手动" : L"自动";
    const wchar_t* phase = state.restore_phase == RestorePhase::collectibles
        ? L" · 正在恢复收藏品" : state.restore_phase == RestorePhase::values
        ? L" · 正在恢复数值与槽位" : L"";
    return std::wstring(origin) + L" " + state.created_local + L" · P" +
        std::to_wstring(state.player_index + 1) + L" · " + auto_text + phase +
        L"\r\n已记录 " + loadout::RestoreScopeText(
            loadout::RecordedRestoreScope(state.snapshot)) +
        L" · 不含 房间/楼层/生成物";
}

} // namespace isaac_lens::controller::test_checkpoint
