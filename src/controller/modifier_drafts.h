#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "command_types.h"
#include "ui_types.h"

namespace isaac_lens::controller::modifier_drafts {

struct Entry {
    std::wstring text;
    bool dirty = false;
    std::uint64_t revision = 0;
    std::uint64_t submitted_revision = 0;
};

// UI-thread only. A draft is never a game-state value and never crosses targets.
struct State {
    std::uint64_t session = 0;
    std::uint32_t player = 0;
    bool updating_controls = false;
    bool batch_active = false;
    std::array<Entry, kModifierRowCount> entries{};

    bool Bind(std::uint64_t next_session, std::uint32_t next_player);
    void Edit(ModifierRow row, std::wstring text, const std::wstring& live_text);
    void Clear(ModifierRow row);
    void ClearAll();
    std::size_t Count() const noexcept;
    void Submit(const std::vector<ModifierRow>& rows);
    void Finish(bool success);
};

class ControlUpdate final {
public:
    explicit ControlUpdate(State& state) : state_(state), previous_(state.updating_controls) {
        state_.updating_controls = true;
    }
    ~ControlUpdate() { state_.updating_controls = previous_; }
private:
    State& state_;
    bool previous_;
};

bool Batchable(ModifierRow row) noexcept;

struct Plan {
    bool valid = false;
    std::wstring error;
    std::wstring preview;
    std::vector<ModifierRow> rows;
    std::vector<LoadoutValuePlanGroup> groups;
};

using ValueReader = std::function<bool(int, int&, int&, int&)>;
Plan BuildPlan(const State& state, const isaac_lens::PlayerState& player,
               const std::function<bool(ModifierRow)>& allowed,
               const ValueReader& read_value,
               const std::function<bool(ModifierRow)>& pinned,
               int only_row = -1);

} // namespace isaac_lens::controller::modifier_drafts
