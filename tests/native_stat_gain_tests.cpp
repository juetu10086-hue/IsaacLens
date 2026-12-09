#include "../src/agent/native_stat_gain_model.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace isaac_lens::native_stats;
void Check(bool ok, const char* message) {
    if (!ok) { std::printf("FAIL: %s\n", message); std::exit(1); }
}
bool Near(double a, double b) { return std::abs(a-b) <= 0.004; }
int main() {
    GainStore<2> store;
    const auto pair = GroupKey::Make(1, 100, 200);
    const auto reversed = GroupKey::Make(1, 200, 100);
    const auto stranger = GroupKey::Make(1, 300);
    Check(pair == reversed, "pair identity independent of active form/order");
    Check(!GroupKey::Make(1, 100, 100).Valid(), "self pair rejected");
    Check(!GroupKey::Make(0, 100).Valid(), "unknown run rejected");
    Check(store.Commit(pair, Stat::damage, {Mode::gain, 2, 0}), "store stage gain");
    Check(store.Find(reversed, Stat::damage)->StageGain() == 2, "form swap shares gain");
    Check(!store.Find(stranger, Stat::damage), "unrelated coop isolated");
    Check(!store.Find(GroupKey::Make(2, 100, 200), Stat::damage), "new run does not inherit");
    Check(store.Commit(stranger, Stat::luck, {Mode::gain, 3, 0}), "second group");
    Check(!store.Commit(GroupKey::Make(1, 400), Stat::luck, {Mode::gain, 1, 0}), "capacity failure");
    Check(store.Find(pair, Stat::damage)->gain == 2, "failed commit preserves existing state");
    Check(!store.Commit(pair, Stat::damage, {Mode::gain,
          std::numeric_limits<double>::quiet_NaN(), 0}), "NaN rejected");
    Check(!store.Commit(pair, Stat::count, {}), "invalid stat rejected");
    Check(store.Commit(pair, Stat::damage, {Mode::pinned, 2, 10}), "pin keeps prior gain");
    Check(store.Find(pair, Stat::damage)->FinalLock() == 10 &&
          store.Find(pair, Stat::damage)->StageGain() == 2, "pin is final lock, not gain toggle");
    const std::array live{reversed};
    store.Retain(live);
    Check(!store.Find(stranger, Stat::luck) && store.Find(pair, Stat::damage), "complete live snapshot cleanup");
    Check(store.Commit(pair, Stat::damage, {}), "restore removes source");
    Check(!store.Find(pair, Stat::damage), "empty group releases slot");

    // Synthetic formulas test the model, NOT the offsets or game integration.
    auto body = [](double gain) -> std::optional<double> { return (3.5 + gain) * 1.5; };
    auto soul = [](double gain) -> std::optional<double> { return 3.5 + gain; };
    SolveOptions options{-3, 100, 0, 1, 0.004, 64};
    auto solved = SolveGain(10, options, body);
    Check(solved.Matched() && Near(*body(solved.gain), 10), "calibrate selected form");
    Check(Near(*soul(solved.gain), 10.0/1.5), "same gain, different form result");
    Check(!Near(*soul(solved.gain), 10), "never copy final value to partner");
    auto pickup = [&](double gain) -> std::optional<double> { return (3.5 + 1 + gain) * 2; };
    Check(Near(*pickup(solved.gain), (*soul(solved.gain)+1)*2), "later pickup and multiplier include source");
    options.initial_gain = solved.gain;
    auto repeated = SolveGain(12, options, body);
    Check(repeated.Matched() && Near(*body(repeated.gain), 12), "repeat edit replaces total source");
    options = {-3, 100, 0, 1, 0.004, 64};
    auto lower = SolveGain(2, options, body);
    Check(lower.Matched() && Near(*body(lower.gain), 2), "negative source calibration");
    auto capped = [](double gain) -> std::optional<double> { return std::min(2.0, 1.0+gain); };
    Check(SolveGain(3, options, capped).status == SolveStatus::unreachable, "native cap not bypassed");
    Check(SolveGain(2, options, capped).Matched(), "reachable capped result");
    auto tears = [](double gain) -> std::optional<double> {
        if (gain < 0) return std::nullopt;
        return std::min(5.0, 1.0 + std::sqrt(gain));
    };
    options = {0, 100, 0, 1, 0.004, 64};
    auto rate = SolveGain(3.7, options, tears);
    Check(rate.Matched() && Near(*tears(rate.gain), 3.7), "nonlinear rate not final-value delta");
    auto broken = [](double) -> std::optional<double> { return std::nullopt; };
    Check(SolveGain(2, options, broken).status == SolveStatus::evaluation_failed, "native evaluation failure");
    auto nan = [](double) -> std::optional<double> { return std::numeric_limits<double>::quiet_NaN(); };
    Check(SolveGain(2, options, nan).status == SolveStatus::evaluation_failed, "bad native readback");
    auto decreasing = [](double g) -> std::optional<double> { return 10-g; };
    Check(SolveGain(12, options, decreasing).status == SolveStatus::non_monotonic, "wrong stage guard");
    auto discontinuous = [](double g) -> std::optional<double> { return g < 1 ? 0 : 10; };
    Check(!SolveGain(5, options, discontinuous).Matched(), "unreachable gap never accepted");
    options.max_evaluations = 1;
    Check(SolveGain(8, options, body).status == SolveStatus::exhausted, "strict evaluation budget");
    options.minimum_gain = 200;
    Check(SolveGain(2, options, body).status == SolveStatus::invalid_options, "invalid domain rejected");
    store.Clear();
    std::puts("PASS: native gain state/calibration (synthetic formulas, no game integration)");
}
