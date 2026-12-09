#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cwctype>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "hotkey_manager.h"

namespace isaac_lens::controller::hotkey_config {

inline constexpr std::uint32_t kMaximumFileBytes = 128u * 1024u;

inline bool Integer(std::wstring_view text, int& result) noexcept {
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\t')) text.remove_suffix(1);
    if (text.empty()) return false;
    const bool negative = text.front() == L'-';
    if (negative || text.front() == L'+') text.remove_prefix(1);
    if (text.empty()) return false;
    const std::uint64_t maximum = negative ? 2147483648ull : 2147483647ull;
    std::uint64_t value = 0;
    for (const wchar_t c : text) {
        if (c < L'0' || c > L'9' || value > (maximum - static_cast<unsigned>(c - L'0')) / 10u)
            return false;
        value = value * 10u + static_cast<unsigned>(c - L'0');
    }
    result = negative ? static_cast<int>(-static_cast<std::int64_t>(value)) : static_cast<int>(value);
    return true;
}

struct PresetFields {
    std::optional<std::wstring> name;
    std::optional<std::wstring> type;
    std::optional<std::wstring> option;
    std::array<std::optional<std::wstring>, 4> values;
    std::optional<std::wstring> text;
    bool complete_read = true;
};

struct BindingFields {
    UINT modifiers = 0;
    UINT key = 0;
    bool enabled = false;
};

inline bool ParseBinding(std::wstring_view text, bool default_enabled, BindingFields& output) noexcept {
    const auto first = text.find(L',');
    if (first == std::wstring_view::npos) return false;
    const auto second = text.find(L',', first + 1);
    if (second != std::wstring_view::npos && text.find(L',', second + 1) != std::wstring_view::npos) return false;
    int modifiers = 0, key = 0, enabled = default_enabled ? 1 : 0;
    if (!Integer(text.substr(0, first), modifiers) ||
        !Integer(text.substr(first + 1, second == std::wstring_view::npos ? text.size() - first - 1 : second - first - 1), key) ||
        (second != std::wstring_view::npos && !Integer(text.substr(second + 1), enabled)) ||
        modifiers < 0 || modifiers > 15 || key < 0 || key > 255 || enabled < 0 || enabled > 1 ||
        (key == 0 && (enabled != 0 || modifiers != 0)) ||
        key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN || key == VK_RWIN ||
        key == VK_LCONTROL || key == VK_RCONTROL || key == VK_LSHIFT || key == VK_RSHIFT ||
        key == VK_LMENU || key == VK_RMENU) return false;
    output = {static_cast<UINT>(modifiers), static_cast<UINT>(key), enabled != 0};
    return true;
}

// Absent optional fields differ from an explicitly empty/malformed field.
// In particular a missing teleport room must not become the valid room zero.
inline bool ParsePreset(const PresetFields& fields, const HotkeyPreset& defaults,
    HotkeyPreset& result, std::wstring& error) {
    const bool present = fields.name || fields.type || fields.option || fields.text ||
        std::any_of(fields.values.begin(), fields.values.end(), [](const auto& value) { return value.has_value(); });
    if (!fields.complete_read) { error = L"配置字段过长或无法完整读取。"; return false; }
    if (!present) { result = defaults; error.clear(); return true; }
    HotkeyPreset candidate = defaults;
    if (fields.name) candidate.name = *fields.name;
    int type = 0;
    if (!fields.type || !Integer(*fields.type, type) || type < 0 ||
        type > static_cast<int>(HotkeyPresetType::drop_trinket_slot)) {
        error = L"动作类型缺失或无效。"; return false;
    }
    candidate.type = static_cast<HotkeyPresetType>(type);
    if (fields.option && !Integer(*fields.option, candidate.option)) {
        error = L"选项不是完整整数。"; return false;
    }
    for (std::size_t i = 0; i < fields.values.size(); ++i) {
        if (fields.values[i] && !Integer(*fields.values[i], candidate.values[i])) {
            error = L"参数 " + std::to_wstring(i + 1) + L" 不是完整整数。"; return false;
        }
    }
    if (fields.text) candidate.text = *fields.text;
    std::size_t required_values = 0;
    bool required_option = false, required_text = false;
    switch (candidate.type) {
    case HotkeyPresetType::none: break;
    case HotkeyPresetType::add_collectible:
    case HotkeyPresetType::remove_collectible:
    case HotkeyPresetType::spawn_collectible: required_values = 2; break;
    case HotkeyPresetType::spawn_basic_pickup: required_values = 3; required_option = true; break;
    case HotkeyPresetType::spawn_enemy: required_values = 4; break;
    case HotkeyPresetType::add_resource: required_values = 1; required_option = true; break;
    case HotkeyPresetType::apply_loadout_items:
    case HotkeyPresetType::apply_loadout_values: required_text = true; break;
    default: required_values = 1; break;
    }
    for (std::size_t i = 0; i < required_values; ++i)
        if (!fields.values[i]) { error = L"必填参数 " + std::to_wstring(i + 1) + L" 缺失。"; return false; }
    if ((required_option && !fields.option) || (required_text && !fields.text)) {
        error = L"必填选项或配装文件名缺失。"; return false;
    }
    if (candidate.type == HotkeyPresetType::none) {
        if (candidate.name.empty() || candidate.name.size() > 32 ||
            std::any_of(candidate.name.begin(), candidate.name.end(), [](wchar_t c) { return c < L' '; }) ||
            std::all_of(candidate.name.begin(), candidate.name.end(), [](wchar_t c) { return std::iswspace(c) != 0; })) {
            error = L"未配置槽的名称无效。"; return false;
        }
        candidate.values = {}; candidate.option = 0; candidate.text.clear();
    } else if (!ValidateHotkeyPreset(candidate, error)) return false;
    result = std::move(candidate); error.clear(); return true;
}

inline bool MatchesMessage(UINT key, UINT modifiers, LPARAM payload) noexcept {
    UINT windows = 0;
    if ((modifiers & 1u) != 0) windows |= MOD_CONTROL;
    if ((modifiers & 2u) != 0) windows |= MOD_SHIFT;
    if ((modifiers & 4u) != 0) windows |= MOD_ALT;
    if ((modifiers & 8u) != 0) windows |= MOD_WIN;
    const auto bits = static_cast<std::uint64_t>(static_cast<std::uintptr_t>(payload));
    return key != 0 && key <= 255 && modifiers <= 15 && (bits >> 32) == 0 &&
        static_cast<UINT>((bits >> 16) & 0xffffu) == key &&
        static_cast<UINT>(bits & 0xffffu) == windows;
}

} // namespace isaac_lens::controller::hotkey_config
