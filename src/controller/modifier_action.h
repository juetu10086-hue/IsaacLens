#pragma once

#include <Windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "protocol.h"
#include "ui_types.h"

namespace isaac_lens::controller::modifier_action {

struct NumericTarget {
    bool valid = false;
    double value = 0.0;
    std::wstring formatted;
};

struct IntegerTarget {
    bool valid = false;
    int value = 0;
    std::wstring formatted;
};

bool ReadDouble(HWND edit, double& value);
bool ReadInt(HWND edit, int& value);

NumericTarget ParseNumericTarget(std::wstring_view text, double current,
                                 double step, double minimum, double maximum,
                                 int decimals, int direction);

IntegerTarget ParseIntegerTarget(std::wstring_view text, int current, int step,
                                 int minimum, int maximum, int direction);

struct ResourcePlan {
    bool valid = false;
    std::array<int, 3> values{};
    std::size_t index = 0;
    std::wstring formatted;
};

ResourcePlan BuildResourcePlan(ModifierRow row,
                               const isaac_lens::PlayerState& player,
                               std::wstring_view text, int direction);

struct HealthPlan {
    bool valid = false;
    bool integer_input = false;
    int red = 0;
    int soul = 0;
    int black = 0;
    int bones = 0;
    int rotten = 0;
    std::wstring formatted;
};

HealthPlan BuildHealthPlan(ModifierRow row,
                           const isaac_lens::PlayerState& player,
                           std::wstring_view text, int direction);

struct PropertySpec {
    bool valid = false;
    std::int32_t kind = 0;
    double current = 0.0;
    double step = 1.0;
    double minimum = 0.0;
    double maximum = 100.0;
    int decimals = 2;
};

PropertySpec BuildPropertySpec(ModifierRow row,
                               const isaac_lens::PlayerState& player);

} // namespace isaac_lens::controller::modifier_action
