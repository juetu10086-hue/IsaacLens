#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ui_context.h"

namespace isaac_lens::controller::ui_quick_panel {

inline bool ShouldDisplayStatus(std::wstring_view status) noexcept {
    if (status.empty()) return false;
    return status != L"可修改" && status != L"可操作" &&
           status != L"可修改 · 关 / 开" && status != L"可修改 · 可固定" &&
           status != L"可操作 · 查看菜单";
}

inline bool ShouldDisplayStatus(HWND control) noexcept {
    if (control == nullptr) return false;
    wchar_t text[128]{};
    GetWindowTextW(control, text, static_cast<int>(std::size(text)));
    return ShouldDisplayStatus(std::wstring_view(text));
}

constexpr std::array<ModifierRow, 6> common_rows{
    ModifierRow::god_mode, ModifierRow::coins, ModifierRow::bombs, ModifierRow::keys,
    ModifierRow::damage, ModifierRow::fire_rate,
};
constexpr std::array<ModifierRow, 6> resource_rows{
    ModifierRow::coins, ModifierRow::bombs, ModifierRow::keys,
    ModifierRow::golden_bombs, ModifierRow::golden_keys, ModifierRow::active_charge,
};
constexpr std::array<ModifierRow, 6> stat_rows{
    ModifierRow::damage, ModifierRow::fire_rate, ModifierRow::range,
    ModifierRow::shot_speed, ModifierRow::move_speed, ModifierRow::luck,
};

inline std::span<const ModifierRow> Rows(int tab) noexcept {
    switch (tab) {
    case 0: return common_rows;
    case 1: return resource_rows;
    case 2: return stat_rows;
    default: return {};
    }
}

inline std::span<const ModifierRow> Rows(const AppState& app, int tab) noexcept {
    if (tab == 0 && !app.custom_quick_rows.empty()) {
        return std::span<const ModifierRow>(app.custom_quick_rows);
    }
    return Rows(tab);
}

inline std::span<const ModifierRow> Rows(const AppState& app) noexcept {
    return Rows(app, app.quick_tab);
}

inline std::vector<ModifierRow> SanitizeCustomRows(const std::vector<int>& raw) {
    std::vector<ModifierRow> clean;
    for (int id : raw) {
        if (id < 0 || id >= static_cast<int>(kModifierRowCount)) continue;
        const auto row = static_cast<ModifierRow>(id);
        if (std::find(clean.begin(), clean.end(), row) == clean.end()) {
            clean.push_back(row);
            if (clean.size() >= 12) break;
        }
    }
    return clean;
}

inline std::vector<ModifierRow> SanitizeCustomRows(std::span<const ModifierRow> rows) {
    std::vector<int> raw;
    raw.reserve(rows.size());
    for (ModifierRow row : rows) raw.push_back(static_cast<int>(row));
    return SanitizeCustomRows(raw);
}

inline void LoadCustomRows(const std::filesystem::path& file_path,
                           std::vector<ModifierRow>& destination) {
    destination.clear();
    std::ifstream in(file_path);
    if (!in) return;
    std::string header;
    if (!std::getline(in, header) || header.find("ISAAC_LENS_QUICK_ROWS 1") == std::string::npos)
        return;
    std::vector<int> raw;
    int value = -1;
    while (in >> value) raw.push_back(value);
    destination = SanitizeCustomRows(raw);
}

inline bool SaveCustomRows(const std::filesystem::path& file_path,
                           const std::vector<ModifierRow>& rows) {
    std::error_code ec;
    if (!file_path.parent_path().empty())
        std::filesystem::create_directories(file_path.parent_path(), ec);
    std::ofstream out(file_path, std::ios::trunc);
    if (!out) return false;
    out << "ISAAC_LENS_QUICK_ROWS 1\n";
    for (ModifierRow r : rows) out << static_cast<int>(r) << '\n';
    return static_cast<bool>(out);
}

inline const wchar_t* Hint(int tab) noexcept {
    switch (tab) {
    case 0: return L"常用操作 · 右键任意属性标签可增减常用项或调整顺序";
    case 1: return L"加减可连续点击（按住 Shift 大步长）· 输入目标后按 Enter";
    case 2: return L"输入后按 Enter · 固定后不随道具改变 · Shift+加减快调";
    default: return L"房间动作 · 高风险操作请到完整界面查看说明";
    }
}

} // namespace isaac_lens::controller::ui_quick_panel
