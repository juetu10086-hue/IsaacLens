#pragma once

#include "library_collection.h"

namespace isaac_lens::controller::library_collection {

// Event-driven: a failed visit may retry on a later browse event, without a
// timer or disk work on every redraw. Store itself deduplicates successful visits.
class VisitRetryGate final {
public:
    bool ShouldAttempt(const Key& key, const std::filesystem::path& path,
                       std::uint64_t now) {
        if (!Valid(key) || path.empty()) return false;
        if (path != path_) {
            path_ = path;
            last_attempt_.reset();
            failed_ = false;
        }
        if (failed_ && last_attempt_ == key && now >= failed_at_ &&
            now - failed_at_ < 1000) return false;
        last_attempt_ = key;
        return true;
    }
    void Complete(bool success, std::uint64_t now) noexcept {
        failed_ = !success;
        failed_at_ = now;
    }
private:
    std::filesystem::path path_;
    std::optional<Key> last_attempt_;
    bool failed_ = false;
    std::uint64_t failed_at_ = 0;
};

} // namespace isaac_lens::controller::library_collection
