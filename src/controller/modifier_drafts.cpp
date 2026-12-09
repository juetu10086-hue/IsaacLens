#include "modifier_drafts.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <cwctype>
#include <sstream>

#include "modifier_action.h"
#include "modifier_ui.h"
#include "mutation_rules.h"

namespace isaac_lens::controller::modifier_drafts {

bool State::Bind(std::uint64_t next_session, std::uint32_t next_player) {
    if (session == next_session && player == next_player) return false;
    const bool had_drafts = Count() != 0;
    ClearAll();
    session = next_session;
    player = next_player;
    return had_drafts;
}

void State::Edit(ModifierRow row, std::wstring text, const std::wstring& live_text) {
    if (updating_controls || static_cast<std::size_t>(row) >= entries.size()) return;
    auto& entry = entries[static_cast<std::size_t>(row)];
    // Editing an in-flight target back to the old live value is still intent:
    // the submitted command may shortly replace that live value.
    const bool dirty = text != live_text || entry.submitted_revision != 0;
    if (entry.text == text && entry.dirty == dirty) return;
    entry.text = std::move(text);
    entry.dirty = dirty;
    ++entry.revision;
}

void State::Clear(ModifierRow row) {
    auto& entry = entries[static_cast<std::size_t>(row)];
    entry.text.clear();
    entry.dirty = false;
    entry.submitted_revision = 0;
    ++entry.revision;
}

void State::ClearAll() {
    for (std::size_t index = 0; index < entries.size(); ++index)
        Clear(static_cast<ModifierRow>(index));
    batch_active = false;
}

std::size_t State::Count() const noexcept {
    return static_cast<std::size_t>(std::count_if(entries.begin(), entries.end(),
        [](const Entry& entry) { return entry.dirty; }));
}

void State::Submit(const std::vector<ModifierRow>& rows) {
    for (ModifierRow row : rows) {
        auto& entry = entries[static_cast<std::size_t>(row)];
        entry.submitted_revision = entry.revision;
    }
    batch_active = true;
}

void State::Finish(bool success) {
    for (std::size_t index = 0; index < entries.size(); ++index) {
        auto& entry = entries[index];
        if (success && entry.submitted_revision != 0 &&
            entry.revision == entry.submitted_revision) Clear(static_cast<ModifierRow>(index));
        entry.submitted_revision = 0;
    }
    batch_active = false;
}

bool Batchable(ModifierRow row) noexcept {
    return row == ModifierRow::red_max ||
        (row >= ModifierRow::coins && row <= ModifierRow::keys) ||
        (row >= ModifierRow::damage && row <= ModifierRow::extra_lives);
}

Plan BuildPlan(const State& state, const isaac_lens::PlayerState& player,
               const std::function<bool(ModifierRow)>& allowed,
               const ValueReader& read_value,
               const std::function<bool(ModifierRow)>& pinned, int only_row) {
    Plan result;
    std::wostringstream preview;
    preview << L"目标：玩家 " << state.player + 1 << L"\r\n\r\n";
    std::vector<std::wstring> separate;
    for (std::size_t index = 0; index < state.entries.size(); ++index) {
        const auto row = static_cast<ModifierRow>(index);
        const auto& entry = state.entries[index];
        if (!entry.dirty || (only_row >= 0 && only_row != static_cast<int>(index))) continue;
        const std::wstring label = modifier_ui::RowInfo(row).label;
        if (!Batchable(row)) { separate.push_back(label); continue; }
        if (!allowed || !allowed(row)) {
            result.error = label + L"：当前不可写入，草稿已保留。";
            return result;
        }
        double minimum = 0, maximum = 0, scale = 1, granularity = 1;
        int decimals = 0, kind = 0;
        auto command = isaac_lens::CommandType::none;
        double current_shown = 0;
        bool property = false;
        if (row >= ModifierRow::coins && row <= ModifierRow::keys) {
            kind = row == ModifierRow::coins ? isaac_lens::mutation_coins :
                row == ModifierRow::bombs ? isaac_lens::mutation_bombs : isaac_lens::mutation_keys;
            maximum = row == ModifierRow::coins ? 9999 : 99;
            command = isaac_lens::CommandType::set_resource;
        } else if (row == ModifierRow::red_max) {
            kind = isaac_lens::mutation_red_max;
            maximum = 2048; scale = 2; granularity = 0.5; decimals = 1;
            command = isaac_lens::CommandType::run_set_max_hearts;
        } else if (row == ModifierRow::active_charge) {
            kind = isaac_lens::mutation_active_charge; maximum = 9999;
            command = isaac_lens::CommandType::set_active_charge;
        } else if (row == ModifierRow::extra_lives) {
            kind = isaac_lens::mutation_extra_lives; maximum = 1000;
            command = isaac_lens::CommandType::run_add_life;
        } else if (row == ModifierRow::move_speed) {
            minimum = 0.1; maximum = 5; scale = 100; granularity = 0.01; decimals = 2;
            command = isaac_lens::CommandType::run_set_speed;
            current_shown = player.move_speed;
            property = true;
        } else {
            const auto spec = modifier_action::BuildPropertySpec(row, player);
            if (!spec.valid || !std::isfinite(spec.current)) {
                result.error = label + L"：当前属性未读取。"; return result;
            }
            kind = spec.kind; minimum = spec.minimum; maximum = spec.maximum;
            scale = 100; granularity = 0.01; decimals = 2;
            command = isaac_lens::CommandType::run_set_property;
            property = true;
        }
        wchar_t* end = nullptr;
        const double target = std::wcstod(entry.text.c_str(), &end);
        const bool converted = end != nullptr && end != entry.text.c_str();
        while (end != nullptr && std::iswspace(*end)) ++end;
        if (!converted || end == nullptr || *end != L'\0' ||
            !std::isfinite(target) || target < minimum || target > maximum ||
            std::abs(target / granularity - std::round(target / granularity)) > 0.00001) {
            result.error = label + L"：请输入 " +
                mutation_rules::FormatModifierNumber(minimum, decimals) + L"～" +
                mutation_rules::FormatModifierNumber(maximum, decimals) +
                (granularity == 1 ? L" 的整数" : granularity == 0.5 ? L"，以半颗心为单位" : L"，最多两位小数") +
                L"。所有草稿保留，本次未发送。";
            return result;
        }
        int before = 0, aux = 0, aux2 = 0;
        if (command == isaac_lens::CommandType::run_set_speed) {
            if ((player.flags & isaac_lens::player_state_properties) == 0 || !std::isfinite(current_shown)) {
                result.error = L"移速尚未读取。"; return result;
            }
            before = static_cast<int>(std::lround(current_shown * scale));
        } else if (!read_value || !read_value(kind, before, aux, aux2)) {
            result.error = label + L"：当前值未读取，草稿已保留。"; return result;
        }
        current_shown = static_cast<double>(before) / scale;
        const int encoded = static_cast<int>(std::lround(target * scale));
        preview << label << L"：" << mutation_rules::FormatModifierNumber(current_shown, decimals)
            << L" → " << mutation_rules::FormatModifierNumber(target, decimals);
        if (row == ModifierRow::red_max) preview << L" 颗心";
        if (property) preview << (pinned && pinned(row) ? L"（当前已固定）" : L"（调整量随道具正常叠加）");
        if (encoded == before) preview << L"（无需写入）";
        preview << L"\r\n";
        result.rows.push_back(row);
        if (encoded != before) {
            auto group = std::find_if(result.groups.begin(), result.groups.end(),
                [command](const auto& value) { return value.command == command; });
            if (group == result.groups.end()) {
                result.groups.push_back({command, property ? L"玩家属性" : label, {}, {}});
                group = result.groups.end() - 1;
            }
            group->steps.push_back(ValueMutationStep{kind, encoded, 0, 0});
        }
    }
    if (result.rows.empty()) {
        result.error = separate.empty() ? L"没有未应用的数值草稿。" :
            L"这些输入属于生成或槽位操作，请在对应输入框按 Enter 单独执行；草稿不会丢失。";
        return result;
    }
    if (!separate.empty()) {
        preview << L"\r\n以下生成/槽位输入不参与批量，继续保留：";
        for (const auto& label : separate) preview << label << L" ";
        preview << L"\r\n";
    }
    preview << L"\r\n仅应用上述数值，逐项回读；失败停止并使用现有事务恢复机制。\r\n"
        L"不会生成掉落、改变房间或操作未列出的槽位。";
    result.preview = preview.str();
    result.valid = true;
    return result;
}

} // namespace isaac_lens::controller::modifier_drafts
