#include "modifier_action.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <cerrno>
#include <iomanip>
#include <limits>
#include <sstream>

#include "mutation_rules.h"

namespace isaac_lens::controller::modifier_action {
namespace {

bool ParseDoubleText(std::wstring_view text, double& value) {
    if (text.empty() || text.size() > 256) return false;
    std::wstring copy(text);
    wchar_t* end = nullptr;
    errno = 0;
    value = std::wcstod(copy.c_str(), &end);
    if (end == copy.c_str() || errno == ERANGE || !std::isfinite(value)) return false;
    while (end < copy.c_str() + copy.size() && std::iswspace(*end)) ++end;
    return end == copy.c_str() + copy.size();
}

} // namespace

bool ReadDouble(HWND edit, double& value) {
    if (edit == nullptr) return false;
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0 || length > 256) return false;
    std::wstring buffer(static_cast<std::size_t>(length) + 1, L'\0');
    if (GetWindowTextW(edit, buffer.data(), length + 1) != length) return false;
    buffer.resize(static_cast<std::size_t>(length));
    return ParseDoubleText(buffer, value);
}

bool ReadInt(HWND edit, int& value) {
    double parsed = 0.0;
    if (!ReadDouble(edit, parsed)) return false;
    if (parsed < static_cast<double>(std::numeric_limits<int>::min()) ||
        parsed > static_cast<double>(std::numeric_limits<int>::max())) return false;
    value = static_cast<int>(std::llround(parsed));
    return true;
}

NumericTarget ParseNumericTarget(std::wstring_view text, double current,
                                 double step, double minimum, double maximum,
                                 int decimals, int direction) {
    NumericTarget result;
    double target = current;
    if (direction != 0) {
        if (!std::isfinite(current) || !std::isfinite(step)) return result;
        target += step * static_cast<double>(direction);
    } else if (!ParseDoubleText(text, target)) {
        return result;
    }
    if (!std::isfinite(target)) return result;
    result.value = std::clamp(target, minimum, maximum);
    result.formatted = mutation_rules::FormatModifierNumber(result.value, decimals);
    result.valid = true;
    return result;
}

IntegerTarget ParseIntegerTarget(std::wstring_view text, int current, int step,
                                 int minimum, int maximum, int direction) {
    IntegerTarget result;
    int target = current;
    if (direction != 0) {
        const auto delta = static_cast<std::int64_t>(current) + static_cast<std::int64_t>(step) * direction;
        target = static_cast<int>(std::clamp(delta, static_cast<std::int64_t>(minimum),
            static_cast<std::int64_t>(maximum)));
    } else {
        double parsed = 0.0;
        if (!ParseDoubleText(text, parsed) ||
            parsed < static_cast<double>(std::numeric_limits<int>::min()) ||
            parsed > static_cast<double>(std::numeric_limits<int>::max())) return result;
        target = static_cast<int>(std::llround(parsed));
    }
    result.value = std::clamp(target, minimum, maximum);
    result.formatted = std::to_wstring(result.value);
    result.valid = true;
    return result;
}

ResourcePlan BuildResourcePlan(ModifierRow row,
                               const isaac_lens::PlayerState& player,
                               std::wstring_view text, int direction) {
    ResourcePlan result;
    if (row != ModifierRow::coins && row != ModifierRow::bombs &&
        row != ModifierRow::keys) return result;
    result.values = {player.coins, player.bombs, player.keys};
    result.index = row == ModifierRow::coins ? 0 : row == ModifierRow::bombs ? 1 : 2;
    const int maximum = result.index == 0 ? 999 : 99;
    const IntegerTarget target = ParseIntegerTarget(
        text, result.values[result.index], 1, 0, maximum, direction);
    if (!target.valid) return result;
    result.values[result.index] = target.value;
    result.formatted = target.formatted;
    result.valid = true;
    return result;
}

HealthPlan BuildHealthPlan(ModifierRow row,
                           const isaac_lens::PlayerState& player,
                           std::wstring_view text, int direction) {
    HealthPlan result;
    if (row != ModifierRow::red_hearts && row != ModifierRow::soul_hearts &&
        row != ModifierRow::black_hearts && row != ModifierRow::bone_hearts &&
        row != ModifierRow::rotten_hearts) return result;
    result.red = player.hearts;
    result.soul = player.soul_hearts;
    result.black = player.black_hearts;
    result.bones = player.bone_hearts;
    result.rotten = player.rotten_hearts;
    if (row == ModifierRow::red_hearts) {
        const NumericTarget target = ParseNumericTarget(
            text, result.red / 2.0, 0.5, 0.0, 2048.0, 1, direction);
        if (!target.valid) return result;
        result.red = static_cast<int>(std::llround(target.value * 2.0));
        result.formatted = target.formatted;
    } else if (row == ModifierRow::soul_hearts) {
        const int pure_soul = std::max(0, result.soul - result.black);
        const NumericTarget target = ParseNumericTarget(
            text, pure_soul / 2.0, 0.5, 0.0, 32.0, 1, direction);
        if (!target.valid) return result;
        result.soul = std::min(64, static_cast<int>(std::llround(target.value * 2.0)) + result.black);
        result.formatted = target.formatted;
    } else if (row == ModifierRow::black_hearts) {
        const NumericTarget target = ParseNumericTarget(
            text, result.black / 2.0, 0.5, 0.0, 32.0, 1, direction);
        if (!target.valid) return result;
        const int pure_soul = std::max(0, result.soul - result.black);
        result.black = static_cast<int>(std::llround(target.value * 2.0));
        result.soul = std::min(64, pure_soul + result.black);
        result.black = std::min(result.black, result.soul);
        result.formatted = target.formatted;
    } else if (row == ModifierRow::bone_hearts) {
        result.integer_input = true;
        const IntegerTarget target = ParseIntegerTarget(
            text, result.bones, 1, 0, 32, direction);
        if (!target.valid) return result;
        result.bones = target.value;
        result.formatted = target.formatted;
    } else {
        result.integer_input = true;
        const IntegerTarget target = ParseIntegerTarget(
            text, result.rotten, 1, 0, 64, direction);
        if (!target.valid) return result;
        result.rotten = target.value;
        result.formatted = target.formatted;
    }
    result.valid = true;
    return result;
}

PropertySpec BuildPropertySpec(ModifierRow row,
                               const isaac_lens::PlayerState& player) {
    PropertySpec result;
    switch (row) {
    case ModifierRow::damage:
        result.kind = isaac_lens::mutation_damage;
        result.current = player.damage;
        result.step = 0.5;
        result.maximum = 1000.0;
        break;
    case ModifierRow::fire_rate:
        result.kind = isaac_lens::mutation_fire_rate;
        result.current = 30.0 / (static_cast<double>(player.max_fire_delay) + 1.0);
        result.step = 0.1;
        result.minimum = 0.1;
        result.maximum = 30.0;
        break;
    case ModifierRow::range:
        result.kind = isaac_lens::mutation_range;
        result.current = mutation_rules::TearRangeDisplayValue(player.tear_range);
        result.step = 0.5;
        result.maximum = 1000.0;
        break;
    case ModifierRow::shot_speed:
        result.kind = isaac_lens::mutation_shot_speed;
        result.current = player.shot_speed;
        result.step = 0.1;
        result.maximum = 10.0;
        break;
    case ModifierRow::luck:
        result.kind = isaac_lens::mutation_luck;
        result.current = player.luck;
        result.minimum = -100.0;
        result.maximum = 100.0;
        break;
    default:
        return result;
    }
    result.valid = true;
    return result;
}

} // namespace isaac_lens::controller::modifier_action
