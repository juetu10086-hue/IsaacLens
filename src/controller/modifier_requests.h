#pragma once

#include <functional>
#include <string>
#include <vector>

#include "command_types.h"
#include "modifier_action.h"
#include "mutation_rules.h"
#include "ui_context.h"

namespace isaac_lens::controller::modifier_requests {

struct RequestContext {
    AppState* app = nullptr;
    ModifierRow row = ModifierRow::red_max;
    int direction = 0;
    bool apply_edit = false;
    bool life_spawn_fallback = false;
    std::uint32_t player_index = 0;
    const isaac_lens::PlayerState* player = nullptr;

    std::function<std::wstring(ModifierRow)> row_label;
    std::function<std::wstring(HWND)> read_text;
    std::function<void(HWND, const std::wstring&)> set_text;
    std::function<void(const std::wstring&)> post_log;
    std::function<std::wstring(int)> item_display_name;
    std::function<bool(std::int32_t, std::int32_t, std::int32_t&, std::int32_t&,
                       std::int32_t&)> read_mutation;
    std::function<bool(isaac_lens::CommandType, std::uint32_t, int, int, int, int,
                       std::uint32_t, MutationPurpose, std::uint64_t,
                       std::wstring&)> send_mutation;
    std::function<bool(const std::wstring&, const std::wstring&)> confirm;
    std::function<bool(isaac_lens::CommandType, const std::vector<ValueMutationStep>&,
                       const std::wstring&, const std::wstring&)> begin_transaction;

    std::function<void()> request_resource;
    std::function<void()> request_health;
    std::function<void()> request_speed;
    std::function<void()> request_charge;
    std::function<void()> request_life;
    std::function<void()> request_trinket;
    std::function<void(bool)> request_pocket;
    std::function<void()> toggle_god_mode;
    std::function<bool()> current_god_mode;
};

// Returns true when the row has a request path. A false result means the
// caller should retain its existing read-only fallback message.
bool Handle(const RequestContext& context);

} // namespace isaac_lens::controller::modifier_requests
