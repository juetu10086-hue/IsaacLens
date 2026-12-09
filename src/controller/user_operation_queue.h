#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <utility>

namespace isaac_lens::controller::user_operations {

// UI-thread only. Store intent, not a precomputed game-state mutation. The
// existing transaction service still owns sending, verification and rollback.
struct Identity {
    std::uint64_t session = 0, run = 0;
    std::uint32_t player = 0;
    int stage = 0, stage_type = 0, room = 0;
    bool room_bound = false;
    bool Matches(const Identity& current) const noexcept {
        return session != 0 && session == current.session && run == current.run &&
            player == current.player && (!room_bound || (stage == current.stage &&
                stage_type == current.stage_type && room == current.room));
    }
    bool SameTarget(const Identity& other) const noexcept {
        // Matching the current state is directional; combining two intents is
        // not. A room-bound spawn must never merge with a player-bound edit.
        return room_bound == other.room_bound && Matches(other);
    }
};

struct Operation {
    Identity identity;
    std::wstring label;
    std::uint64_t queued_at = 0;
    int replace_key = 0, merge_key = 0, amount = 0, row = -1;
    std::function<void(int)> execute;
    std::function<void(const std::wstring&)> cancel;
};

enum class Receipt { added, replaced, merged, full };

class Queue {
public:
    static constexpr std::size_t kLimit = 32;
    static constexpr std::uint64_t kWaitLimit = 15000;

    static constexpr bool Expired(std::uint64_t queued_at, std::uint64_t now) noexcept {
        return now >= queued_at && now - queued_at > kWaitLimit;
    }

    Receipt Push(Operation operation) {
        // Only adjacent deltas with the same sign may merge: + at the cap
        // followed by - must not be incorrectly reduced to a no-op.
        if (operation.merge_key != 0 && !waiting_.empty()) {
            auto& last = waiting_.back();
            const auto amount = static_cast<std::int64_t>(last.amount) + operation.amount;
            if (last.merge_key == operation.merge_key &&
                last.row == operation.row && last.replace_key == operation.replace_key &&
                last.identity.SameTarget(operation.identity) &&
                !Expired(last.queued_at, operation.queued_at) &&
                ((last.amount > 0 && operation.amount > 0) ||
                 (last.amount < 0 && operation.amount < 0)) &&
                amount >= -1000 && amount <= 1000) {
                // Keep the newest capture (including input revision), label
                // and wait deadline, not the callback from the first click.
                last = std::move(operation);
                last.amount = static_cast<int>(amount);
                return Receipt::merged;
            }
        }
        bool replaced = false;
        if (operation.replace_key != 0) {
            const auto previous = std::find_if(waiting_.begin(), waiting_.end(),
                [&](const Operation& item) {
                    return item.replace_key == operation.replace_key &&
                        item.identity.SameTarget(operation.identity);
                });
            if (previous != waiting_.end()) {
                // Append the newest target at its true position, after any
                // intervening item additions that can change player stats.
                waiting_.erase(previous);
                replaced = true;
            }
        }
        if (waiting_.size() >= kLimit) return Receipt::full;
        waiting_.push_back(std::move(operation));
        return replaced ? Receipt::replaced : Receipt::added;
    }

    bool Empty() const noexcept { return waiting_.empty(); }
    std::size_t Size() const noexcept { return waiting_.size(); }
    bool HasRow(int row) const noexcept {
        return std::any_of(waiting_.begin(), waiting_.end(),
            [row](const Operation& operation) { return operation.row == row; });
    }
    const Operation& Front() const { return waiting_.front(); }
    Operation Take() {
        Operation item = std::move(waiting_.front());
        waiting_.pop_front();
        return item;
    }
    void CancelAll(const std::wstring& reason) {
        // Remove first: callbacks can refresh controls or enter native loops.
        std::deque<Operation> cancelled;
        cancelled.swap(waiting_);
        for (auto& item : cancelled) if (item.cancel) item.cancel(reason);
    }
private:
    std::deque<Operation> waiting_;
};

} // namespace isaac_lens::controller::user_operations
