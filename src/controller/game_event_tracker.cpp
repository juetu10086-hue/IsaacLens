#include "game_event_tracker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <sstream>

#include "protocol.h"

namespace isaac_lens::controller::game_events {
namespace {

constexpr std::size_t kMaximumEvents = 500;

std::wstring ItemName(const Formatters& formatters, int item_id) {
    if (formatters.item_name) return formatters.item_name(item_id);
    return L"收藏品 #" + std::to_wstring(item_id);
}

std::wstring RoomName(const Formatters& formatters, int room_type) {
    if (formatters.room_type) return formatters.room_type(room_type);
    return L"房型 #" + std::to_wstring(room_type);
}

std::wstring Decimal(double value, int precision = 2) {
    std::wostringstream output;
    output << std::fixed << std::setprecision(precision) << value;
    return output.str();
}

void AddChange(std::vector<std::wstring>& changes, const wchar_t* label,
               int before, int after) {
    if (before == after) return;
    changes.push_back(std::wstring(label) + L" " + std::to_wstring(before) +
                      L"→" + std::to_wstring(after));
}

void AddFloatChange(std::vector<std::wstring>& changes, const wchar_t* label,
                    double before, double after) {
    if (std::abs(before - after) < 0.005) return;
    changes.push_back(std::wstring(label) + L" " + Decimal(before) +
                      L"→" + Decimal(after));
}

std::wstring Join(const std::vector<std::wstring>& values) {
    std::wstring result;
    for (const auto& value : values) {
        if (!result.empty()) result += L" · ";
        result += value;
    }
    return result;
}

double TearRate(const isaac_lens::PlayerState& player) {
    return player.max_fire_delay > -0.99f
        ? 30.0 / (static_cast<double>(player.max_fire_delay) + 1.0) : 0.0;
}

double DisplayRange(const Formatters& formatters, float value) {
    return formatters.range_display
        ? formatters.range_display(value) : static_cast<double>(value);
}

bool HasPlayer(const InventorySnapshot& snapshot, std::uint32_t index) {
    return snapshot.active && index < snapshot.player_count &&
        index < isaac_lens::kMaxPlayers;
}

std::map<int, int> CollectibleCounts(
    const std::vector<isaac_lens::CollectibleStack>& values) {
    std::map<int, int> result;
    for (const auto& value : values) {
        if (value.item_id > 0 && value.count > 0) result[value.item_id] = value.count;
    }
    return result;
}

} // namespace

const wchar_t* FilterLabel(Filter filter) noexcept {
    switch (filter) {
    case Filter::all: return L"全部事件";
    case Filter::collectible: return L"道具变化";
    case Filter::survival: return L"资源与血量";
    case Filter::properties: return L"属性变化";
    case Filter::equipment: return L"装备变化";
    case Filter::room: return L"房间与楼层";
    default: return L"全部事件";
    }
}

const wchar_t* CategoryLabel(Category category) noexcept {
    switch (category) {
    case Category::system: return L"本局";
    case Category::collectible: return L"道具";
    case Category::resources: return L"资源";
    case Category::health: return L"血量";
    case Category::properties: return L"属性";
    case Category::equipment: return L"装备";
    case Category::room: return L"房间";
    default: return L"事件";
    }
}

bool MatchesFilter(const Event& event, Filter filter) noexcept {
    switch (filter) {
    case Filter::all: return true;
    case Filter::collectible: return event.category == Category::collectible;
    case Filter::survival:
        return event.category == Category::resources ||
            event.category == Category::health;
    case Filter::properties: return event.category == Category::properties;
    case Filter::equipment: return event.category == Category::equipment;
    case Filter::room:
        return event.category == Category::room || event.category == Category::system;
    default: return true;
    }
}

std::wstring FormatEventLine(const Event& event) {
    const std::uint32_t seconds = event.frame_count / 30;
    std::wostringstream output;
    output << L"[" << std::setfill(L'0') << std::setw(2) << seconds / 3600
           << L":" << std::setw(2) << (seconds / 60) % 60
           << L":" << std::setw(2) << seconds % 60 << L"] ["
           << CategoryLabel(event.category) << L"] " << event.text;
    if (event.player_index >= 0)
        output << L" · 玩家 " << event.player_index + 1;
    return output.str();
}

void Tracker::Append(const InventorySnapshot& snapshot, Category category,
                     std::int32_t player_index, std::wstring text,
                     int item_id) {
    if (text.empty()) return;
    if (events_.size() >= kMaximumEvents)
        events_.erase(events_.begin(), events_.begin() +
            static_cast<std::ptrdiff_t>(events_.size() - kMaximumEvents + 1));
    events_.push_back(Event{
        next_id_, snapshot.session_id, snapshot.snapshot_sequence,
        snapshot.frame_count, player_index, category, item_id, std::move(text)});
    next_id_ = next_id_ == static_cast<std::uint32_t>(
        (std::numeric_limits<std::int32_t>::max)()) ? 1u : next_id_ + 1u;
}

bool Tracker::Observe(const GameStateStore& previous,
                      const InventorySnapshot& next,
                      const Formatters& formatters) {
    // At the history limit Append replaces the oldest row without changing
    // size. Its sequence still changes, so the UI must rebuild its projection.
    const std::uint32_t before_id = next_id_;
    const bool new_session = next.active &&
        (!previous.active || previous.session_id != next.session_id || next.run_time_rewound);
    if (new_session) {
        Clear();
        Append(next, Category::system, -1,
               L"已连接游戏，开始记录本局真实状态变化");
        return true;
    }
    if (!next.active) {
        if (previous.active)
            Append(next, Category::system, -1, L"游戏局已结束，事件记录已保留");
        return next_id_ != before_id;
    }
    if (!previous.active || previous.session_id != next.session_id)
        return next_id_ != before_id;

    if (previous.stage != next.stage || previous.stage_type != next.stage_type) {
        Append(next, Category::room, -1,
            L"进入新楼层：层级 " + std::to_wstring(next.stage) +
            L" · " + RoomName(formatters, next.room_type) + L" #" +
            std::to_wstring(next.room_index));
    } else if (previous.room_index != next.room_index ||
               previous.room_type != next.room_type) {
        Append(next, Category::room, -1,
            L"进入 " + RoomName(formatters, next.room_type) + L" #" +
            std::to_wstring(next.room_index) + L"（来自 #" +
            std::to_wstring(previous.room_index) + L"）");
    } else if (previous.alive_enemies > 0 && next.alive_enemies == 0) {
        Append(next, Category::room, -1,
            L"当前" + RoomName(formatters, next.room_type) + L"已清空");
    }

    if (previous.selected_player != next.selected_player_index) {
        Append(next, Category::system,
               static_cast<std::int32_t>(next.selected_player_index),
               L"目标玩家已切换");
        return next_id_ != before_id;
    }
    const std::uint32_t player_index = next.selected_player_index;
    if (!HasPlayer(next, player_index) || player_index >= previous.player_count ||
        player_index >= isaac_lens::kMaxPlayers)
        return next_id_ != before_id;

    const auto old_items = CollectibleCounts(previous.collectibles);
    const auto new_items = CollectibleCounts(next.collectibles);
    std::vector<int> item_ids;
    item_ids.reserve(old_items.size() + new_items.size());
    for (const auto& [id, count] : old_items) item_ids.push_back(id);
    for (const auto& [id, count] : new_items) item_ids.push_back(id);
    std::sort(item_ids.begin(), item_ids.end());
    item_ids.erase(std::unique(item_ids.begin(), item_ids.end()), item_ids.end());
    for (int item_id : item_ids) {
        const auto old_found = old_items.find(item_id);
        const auto new_found = new_items.find(item_id);
        const int old_count = old_found == old_items.end() ? 0 : old_found->second;
        const int new_count = new_found == new_items.end() ? 0 : new_found->second;
        if (old_count == new_count) continue;
        const int difference = new_count - old_count;
        Append(next, Category::collectible, static_cast<int>(player_index),
            std::wstring(difference > 0 ? L"获得 " : L"失去 ") +
            ItemName(formatters, item_id) + L" ×" +
            std::to_wstring(std::abs(difference)) + L"（#" +
            std::to_wstring(item_id) + L"）", item_id);
    }

    const auto& old_player = previous.player_states[player_index];
    const auto& new_player = next.players[player_index];
    const auto both_have = [&](std::uint32_t flag) {
        return (old_player.flags & flag) != 0 && (new_player.flags & flag) != 0;
    };

    if (both_have(isaac_lens::player_state_resources)) {
        std::vector<std::wstring> changes;
        AddChange(changes, L"硬币", old_player.coins, new_player.coins);
        AddChange(changes, L"炸弹", old_player.bombs, new_player.bombs);
        AddChange(changes, L"钥匙", old_player.keys, new_player.keys);
        if (!changes.empty())
            Append(next, Category::resources, static_cast<int>(player_index), Join(changes));
    }

    if (both_have(isaac_lens::player_state_health)) {
        std::vector<std::wstring> changes;
        AddChange(changes, L"红心", old_player.hearts, new_player.hearts);
        AddChange(changes, L"上限", old_player.max_hearts, new_player.max_hearts);
        AddChange(changes, L"魂心", old_player.soul_hearts, new_player.soul_hearts);
        AddChange(changes, L"黑心", old_player.black_hearts, new_player.black_hearts);
        AddChange(changes, L"骨心", old_player.bone_hearts, new_player.bone_hearts);
        AddChange(changes, L"腐心", old_player.rotten_hearts, new_player.rotten_hearts);
        if (!changes.empty())
            Append(next, Category::health, static_cast<int>(player_index), Join(changes));
    }
    if (both_have(isaac_lens::player_state_combat)) {
        std::vector<std::wstring> changes;
        AddChange(changes, L"额外生命", old_player.extra_lives, new_player.extra_lives);
        if (!changes.empty())
            Append(next, Category::health, static_cast<int>(player_index), Join(changes));
    }

    if (both_have(isaac_lens::player_state_properties)) {
        std::vector<std::wstring> changes;
        AddFloatChange(changes, L"伤害", old_player.damage, new_player.damage);
        AddFloatChange(changes, L"射速", TearRate(old_player), TearRate(new_player));
        AddFloatChange(changes, L"射程", DisplayRange(formatters, old_player.tear_range),
                       DisplayRange(formatters, new_player.tear_range));
        AddFloatChange(changes, L"弹速", old_player.shot_speed, new_player.shot_speed);
        AddFloatChange(changes, L"移速", old_player.move_speed, new_player.move_speed);
        AddFloatChange(changes, L"幸运", old_player.luck, new_player.luck);
        if (!changes.empty())
            Append(next, Category::properties, static_cast<int>(player_index), Join(changes));
    }

    if (both_have(isaac_lens::player_state_slots)) {
        const auto append_slot = [&](const wchar_t* label, std::size_t slot,
                                     int before, int after) {
            if (before == after) return;
            Append(next, Category::equipment, static_cast<int>(player_index),
                std::wstring(label) + L" " + std::to_wstring(slot + 1) + L"：" +
                std::to_wstring(before) + L"→" + std::to_wstring(after));
        };
        for (std::size_t slot = 0; slot < isaac_lens::kActiveSlotCount; ++slot)
            append_slot(L"主动槽", slot, old_player.active_items[slot],
                        new_player.active_items[slot]);
        for (std::size_t slot = 0; slot < isaac_lens::kPocketSlotCount; ++slot) {
            append_slot(L"卡牌槽", slot, old_player.cards[slot], new_player.cards[slot]);
            append_slot(L"胶囊槽", slot, old_player.pills[slot], new_player.pills[slot]);
        }
        for (std::size_t slot = 0; slot < isaac_lens::kTrinketSlotCount; ++slot)
            append_slot(L"饰品槽", slot, old_player.trinkets[slot],
                        new_player.trinkets[slot]);
    }
    return next_id_ != before_id;
}

void Tracker::Clear() noexcept {
    // Do not reuse IDs after a clear/run boundary: queued UI selections must
    // not resolve to unrelated events in the next projection.
    events_.clear();
}

const Event* Tracker::FindById(std::uint32_t id) const noexcept {
    if (id == 0) return nullptr;
    const auto found = std::find_if(events_.begin(), events_.end(),
        [id](const Event& event) { return event.id == id; });
    return found == events_.end() ? nullptr : &*found;
}

std::vector<std::size_t> Tracker::Filtered(Filter filter) const {
    std::vector<std::size_t> result;
    result.reserve(events_.size());
    for (std::size_t reverse = events_.size(); reverse > 0; --reverse) {
        const std::size_t index = reverse - 1;
        if (MatchesFilter(events_[index], filter)) result.push_back(index);
    }
    return result;
}

} // namespace isaac_lens::controller::game_events
