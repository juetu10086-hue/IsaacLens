#pragma once

#include <list>
#include <unordered_map>

#include "collection_journal_rules.h"

namespace isaac_lens::controller::library_collection::journal {

// Keeps the same + (move to end), - (remove), v (move to front) semantics
// without scanning/erasing a growing vector for every historical record.
// Local to a replay; file ownership and transactional Store commits are unchanged.
class ReplayState final {
public:
    ReplayState() { recent_index_.reserve(Store::kRecentLimit + 1); }
    ReplayState(const ReplayState&) = delete;
    ReplayState& operator=(const ReplayState&) = delete;

    bool Apply(const Record& record) {
        if (record.revision <= revision_ ||
            record.revision == (std::numeric_limits<std::uint64_t>::max)() ||
            !Valid(record.key) || (record.operation != '+' &&
                record.operation != '-' && record.operation != 'v')) return false;
        if (record.operation == 'v') {
            const auto found = recent_index_.find(record.key);
            if (found != recent_index_.end()) {
                recent_.splice(recent_.begin(), recent_, found->second);
            } else {
                recent_.push_front(record.key);
                try { recent_index_.emplace(record.key, recent_.begin()); }
                catch (...) { recent_.pop_front(); throw; }
                if (recent_.size() > Store::kRecentLimit) {
                    recent_index_.erase(recent_.back());
                    recent_.pop_back();
                }
            }
        } else {
            const auto found = favorite_index_.find(record.key);
            if (record.operation == '-') {
                if (found != favorite_index_.end()) {
                    favorites_.erase(found->second);
                    favorite_index_.erase(found);
                }
            } else if (found != favorite_index_.end()) {
                favorites_.splice(favorites_.end(), favorites_, found->second);
            } else {
                favorites_.push_back(record.key);
                auto last = favorites_.end();
                --last;
                try { favorite_index_.emplace(record.key, last); }
                catch (...) { favorites_.pop_back(); throw; }
            }
        }
        revision_ = record.revision;
        return true;
    }

    [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }
    void Export(std::vector<Key>& favorites, std::vector<Key>& recent) const {
        // Prepare both before changing either output. Allocation failure is
        // handled by Store's existing exception boundary, preserving live data.
        std::vector<Key> next_favorites(favorites_.begin(), favorites_.end());
        std::vector<Key> next_recent(recent_.begin(), recent_.end());
        favorites.swap(next_favorites);
        recent.swap(next_recent);
    }
private:
    using Order = std::list<Key>;
    using Index = std::unordered_map<Key, Order::iterator, KeyHash>;
    Order favorites_, recent_;
    Index favorite_index_, recent_index_;
    std::uint64_t revision_ = 0;
};

} // namespace isaac_lens::controller::library_collection::journal
