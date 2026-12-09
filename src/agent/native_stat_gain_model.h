#pragma once

// Pure state/calibration layer. No game memory access and no runtime hooks.
// An adapter must supply verified native stages before this replaces the
// legacy final-value override path.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace isaac_lens::native_stats {

enum class Stat : std::size_t { damage, tears, range, shot_speed, luck, speed, count };
enum class Mode { disabled, gain, pinned };
constexpr std::size_t kStatCount = static_cast<std::size_t>(Stat::count);

// Identity is provided by the native relationship adapter. Types and the
// selected UI player index are deliberately absent: Forgotten/Soul swap types.
// Epoch must change on a new run or when an entity identity is invalidated.
struct GroupKey {
    std::uint64_t epoch = 0;
    std::uintptr_t first = 0;
    std::uintptr_t second = 0;
    static GroupKey Make(std::uint64_t epoch, std::uintptr_t a, std::uintptr_t b = 0) {
        if (!a || (b && a == b)) return {};
        if (b && b < a) std::swap(a, b);
        return {epoch, a, b};
    }
    bool Valid() const { return epoch && first && (!second || first < second); }
    friend bool operator==(const GroupKey&, const GroupKey&) = default;
};

struct Setting {
    Mode mode = Mode::disabled;
    // Native-stage units, NEVER a difference between displayed final values.
    double gain = 0;
    // Display units, used only by the explicit final-value lock adapter.
    double pinned_display = 0;
    bool Valid() const {
        return std::isfinite(gain) && std::isfinite(pinned_display) &&
            (mode == Mode::disabled || mode == Mode::gain || mode == Mode::pinned);
    }
    double StageGain() const { return mode == Mode::disabled ? 0 : gain; }
    std::optional<double> FinalLock() const {
        return mode == Mode::pinned ? std::optional<double>(pinned_display) : std::nullopt;
    }
};

template<std::size_t Capacity = 16>
class GainStore {
    struct Record {
        GroupKey key{};
        std::array<Setting, kStatCount> stats{};
    };
    std::array<Record, Capacity> records_{};
public:
    const Setting* Find(GroupKey key, Stat stat) const {
        const auto index = static_cast<std::size_t>(stat);
        if (!key.Valid() || index >= kStatCount) return nullptr;
        for (const auto& r : records_) if (r.key == key) return &r.stats[index];
        return nullptr;
    }
    // Commit only after the adapter's native evaluation/readback transaction
    // has succeeded. Failure leaves every existing setting untouched.
    bool Commit(GroupKey key, Stat stat, Setting setting) {
        const auto index = static_cast<std::size_t>(stat);
        if (!key.Valid() || index >= kStatCount || !setting.Valid()) return false;
        Record* empty = nullptr;
        for (auto& r : records_) {
            if (r.key == key) {
                r.stats[index] = setting;
                if (std::all_of(r.stats.begin(), r.stats.end(), [](const auto& s) {
                    return s.mode == Mode::disabled;
                })) r = {};
                return true;
            }
            if (!r.key.Valid() && !empty) empty = &r;
        }
        if (setting.mode == Mode::disabled) return true;
        if (!empty) return false;
        empty->key = key;
        empty->stats[index] = setting;
        return true;
    }
    // Caller must provide a COMPLETE verified live group snapshot, not just
    // the currently selected/visible body. A failed read must not call this.
    void Retain(std::span<const GroupKey> live) {
        for (auto& r : records_) if (r.key.Valid() &&
            std::find(live.begin(), live.end(), r.key) == live.end()) r = {};
    }
    void Clear() { records_ = {}; }
    [[nodiscard]] bool Empty() const {
        return std::none_of(records_.begin(), records_.end(),
            [](const auto& record) { return record.key.Valid(); });
    }
};

enum class SolveStatus { matched, invalid_options, evaluation_failed, unreachable,
                         non_monotonic, exhausted };
struct SolveOptions {
    double minimum_gain = 0;
    double maximum_gain = 0;
    double initial_gain = 0;
    double first_step = 1;
    double tolerance = 0.004; // less than half of the UI's 0.01 display unit
    std::size_t max_evaluations = 64;
};
struct SolveResult {
    SolveStatus status = SolveStatus::invalid_options;
    double gain = 0;
    double displayed = 0;
    std::size_t evaluations = 0;
    bool Matched() const { return status == SolveStatus::matched; }
};

// Evaluate(total stage gain) -> optional displayed native result.
// This solver makes no assumption about character multipliers or tears math.
// The verified adapter must isolate and roll back EVERY trial evaluation,
// including other affected caches, and disallow unsafe/reentrant callbacks.
// Sampled monotonicity checks are a guard, not proof for an arbitrary function.
template<class Evaluate>
SolveResult SolveGain(double target, const SolveOptions& o, Evaluate&& evaluate) {
    SolveResult result;
    if (!std::isfinite(target) || !std::isfinite(o.minimum_gain) ||
        !std::isfinite(o.maximum_gain) || !std::isfinite(o.initial_gain) ||
        !std::isfinite(o.first_step) || !std::isfinite(o.tolerance) ||
        o.minimum_gain > o.maximum_gain || o.initial_gain < o.minimum_gain ||
        o.initial_gain > o.maximum_gain || o.first_step <= 0 ||
        o.tolerance <= 0 || !o.max_evaluations) return result;
    struct Sample { double gain, value; };
    auto sample = [&](double gain) -> std::optional<Sample> {
        if (result.evaluations >= o.max_evaluations) {
            result.status = SolveStatus::exhausted;
            return std::nullopt;
        }
        ++result.evaluations;
        const auto value = evaluate(gain);
        if (!value || !std::isfinite(*value)) {
            result.status = SolveStatus::evaluation_failed;
            return std::nullopt;
        }
        return Sample{gain, *value};
    };
    auto accept = [&](Sample s) {
        if (std::abs(s.value - target) > o.tolerance) return false;
        result.status = SolveStatus::matched;
        result.gain = s.gain;
        result.displayed = s.value;
        return true;
    };
    auto initial = sample(o.initial_gain);
    if (!initial || accept(*initial)) return result;
    Sample low = *initial, high = *initial;
    const bool upwards = initial->value < target;
    double step = o.first_step;
    for (;;) {
        const auto previous = upwards ? high : low;
        const double bound = upwards ? o.maximum_gain : o.minimum_gain;
        const double gain = upwards ? std::min(previous.gain + step, bound)
                                    : std::max(previous.gain - step, bound);
        if (gain == previous.gain) { result.status = SolveStatus::unreachable; return result; }
        auto next = sample(gain);
        if (!next) return result;
        if ((upwards && next->value < previous.value - o.tolerance) ||
            (!upwards && next->value > previous.value + o.tolerance)) {
            result.status = SolveStatus::non_monotonic;
            return result;
        }
        if (accept(*next)) return result;
        if (upwards) { low = high; high = *next; }
        else { high = low; low = *next; }
        if (low.value <= target && high.value >= target) break;
        if (gain == bound) { result.status = SolveStatus::unreachable; return result; }
        // Finite native input bounds keep the next sample finite even if the
        // arithmetic step overflows; no caller chooses bounds from UI input.
        step = std::min(step * 2, o.maximum_gain - o.minimum_gain);
    }
    while (result.evaluations < o.max_evaluations) {
        const double middle = low.gain * 0.5 + high.gain * 0.5;
        if (middle == low.gain || middle == high.gain) {
            result.status = SolveStatus::unreachable;
            return result;
        }
        auto next = sample(middle);
        if (!next) return result;
        if (next->value < low.value - o.tolerance || next->value > high.value + o.tolerance) {
            result.status = SolveStatus::non_monotonic;
            return result;
        }
        if (accept(*next)) return result;
        if (next->value < target) low = *next;
        else high = *next;
    }
    result.status = SolveStatus::exhausted;
    return result;
}

} // namespace isaac_lens::native_stats
