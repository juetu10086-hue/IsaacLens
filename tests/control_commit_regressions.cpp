#include "control_commit_regressions.h"

#include <Windows.h>
#include <CommCtrl.h>

#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "controller_command_registry.h"
#include "modifier_ui.h"
#include "ui_helpers.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Counter {
    unsigned changes = 0;
    unsigned enables = 0;
};
LRESULT CALLBACK CountEnabled(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                             UINT_PTR, DWORD_PTR data) {
    if (message == WM_ENABLE) {
        auto& counter = *reinterpret_cast<Counter*>(data);
        ++counter.changes;
        if (wparam) ++counter.enables;
    }
    return DefSubclassProc(window, message, wparam, lparam);
}
struct Fixture {
    AppState app;
    std::array<Counter, 11> counters{};
    std::array<HWND, 11> buttons{};
    bool has_selection = false;
    bool has_player = true;
    modifier_ui::ControlUpdateContext context;
    Fixture() {
        app.window = CreateWindowExW(0, L"STATIC", L"isolated control commit fixture",
            WS_POPUP | WS_VISIBLE, -30000, -30000, 600, 550,
            nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create control fixture host");
        std::array<HWND*, 11> handles{&app.loadout_apply_resources, &app.loadout_apply_health,
            &app.loadout_apply_charge, &app.loadout_apply_trinkets, &app.loadout_apply_cards,
            &app.loadout_apply_pills, &app.loadout_apply_values, &app.loadout_save,
            &app.loadout_diff, &app.loadout_apply, &buttons[10]};
        for (std::size_t i = 0; i < handles.size(); ++i) {
            const int id = i == 10 ? id_loadout_delete : 22000 + static_cast<int>(i);
            buttons[i] = CreateWindowExW(0, L"BUTTON", L"状态保持",
                WS_CHILD | WS_VISIBLE | WS_DISABLED, 8, 8 + static_cast<int>(i) * 36,
                170, 30, app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                GetModuleHandleW(nullptr), nullptr);
            Require(buttons[i] != nullptr, "cannot create fixture button");
            *handles[i] = buttons[i];
            Require(SetWindowSubclass(buttons[i], CountEnabled, 1,
                reinterpret_cast<DWORD_PTR>(&counters[i])) != FALSE, "cannot attach message counter");
        }
        app.resource_edit = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE, 200, 8, 100, 30, app.window, nullptr, nullptr, nullptr);
        Require(app.resource_edit != nullptr, "cannot create unrelated editor");
        context.writable = true;
        context.capabilities = commands::resource_capabilities | commands::health_capabilities |
            isaac_lens::mutation_capability_active_charge | isaac_lens::mutation_capability_trinket_layout |
            isaac_lens::mutation_capability_card_layout | isaac_lens::mutation_capability_pill_layout;
    }
    ~Fixture() { if (app.window) DestroyWindow(app.window); }
    void Refresh() {
#if !defined(ISAAC_LENS_LEGACY_CONTROL_COMMIT)
        context.loadout_has_selection = has_selection;
        context.loadout_has_player = has_player;
#endif
        modifier_ui::UpdateControls(app, context);
#if defined(ISAAC_LENS_LEGACY_CONTROL_COMMIT)
        // Exact final gate from the pre-fix main.cpp, after UpdateControls.
        ui::SetControlEnabled(app.loadout_save, has_player);
        ui::SetControlEnabled(buttons[10], has_selection);
        ui::SetControlEnabled(app.loadout_diff, has_selection && has_player);
        ui::SetControlEnabled(app.loadout_apply, has_selection && context.writable);
        for (std::size_t i = 0; i < 7; ++i)
            ui::SetControlEnabled(buttons[i], has_selection && IsWindowEnabled(buttons[i]));
#endif
    }
    void Clear() { for (auto& value : counters) value = {}; }
    unsigned Changes() const { unsigned count = 0; for (const auto& value : counters) count += value.changes; return count; }
    void CheckFinalState() const {
        const std::array<isaac_lens::CommandType, 6> commands_to_check{
            isaac_lens::CommandType::set_resource, isaac_lens::CommandType::set_health,
            isaac_lens::CommandType::set_active_charge, isaac_lens::CommandType::set_trinket,
            isaac_lens::CommandType::set_card, isaac_lens::CommandType::set_pill};
        for (std::size_t i = 0; i < commands_to_check.size(); ++i) {
            const bool capability = commands::EditorAllowed(commands_to_check[i], context.writable, context.capabilities);
            Require((IsWindowEnabled(buttons[i]) != FALSE) == (has_selection && capability),
                "loadout final capability/selection gate changed");
        }
        // The combined action supports partial groups, unlike an individual
        // resource/health editor which requires its entire capability group.
        const auto value_capabilities = commands::resource_capabilities | commands::health_capabilities |
            isaac_lens::mutation_capability_active_charge | isaac_lens::mutation_capability_trinket_layout |
            isaac_lens::mutation_capability_card_layout | isaac_lens::mutation_capability_pill_layout;
        const bool any_value = context.writable && (context.capabilities & value_capabilities) != 0;
        const std::array<bool, 5> final{has_selection && any_value, has_player,
            has_selection && has_player, has_selection && context.writable, has_selection};
        for (std::size_t i = 0; i < final.size(); ++i) {
            if ((IsWindowEnabled(buttons[i + 6]) != FALSE) != final[i])
                std::cerr << "base_index=" << i << " caps=" << context.capabilities
                    << " writable=" << context.writable << " selected=" << has_selection
                    << " player=" << has_player << '\n';
            Require((IsWindowEnabled(buttons[i + 6]) != FALSE) == final[i], "loadout final base gate changed");
        }
        Require((IsWindowEnabled(app.resource_edit) != FALSE) == commands::EditorAllowed(
            isaac_lens::CommandType::set_resource, context.writable, context.capabilities),
            "loadout selection must not disable direct resource editor");
    }
};
}
void RunControlCommitRegressions() {
    Fixture fixture;
    fixture.Refresh();
    fixture.CheckFinalState();
    fixture.Clear();
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) fixture.Refresh();
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    std::cout << "  identical_refreshes=100 enable_messages=" << fixture.Changes()
              << " total_ms=" << ms << '\n';
    Require(fixture.Changes() == 0, "unchanged snapshot-less loadout buttons oscillate enabled state");

    constexpr std::array<std::uint64_t, 7> capabilities{
        commands::resource_capabilities, commands::health_capabilities,
        isaac_lens::mutation_capability_active_charge, isaac_lens::mutation_capability_trinket_layout,
        isaac_lens::mutation_capability_card_layout, isaac_lens::mutation_capability_pill_layout,
        isaac_lens::mutation_capability_coins};
    unsigned cases = 0;
    for (unsigned mask = 0; mask < 128; ++mask) {
        fixture.context.capabilities = 0;
        for (std::size_t i = 0; i < capabilities.size(); ++i)
            if (mask & (1u << i)) fixture.context.capabilities |= capabilities[i];
        for (unsigned flags = 0; flags < 8; ++flags) {
            fixture.context.writable = (flags & 1) != 0;
            fixture.has_selection = (flags & 2) != 0;
            fixture.has_player = (flags & 4) != 0;
            fixture.Clear();
            fixture.Refresh();
            fixture.CheckFinalState();
            for (const auto& counter : fixture.counters)
                Require(counter.changes <= 1, "one update made an intermediate enabled-state change");
            fixture.Clear();
            fixture.Refresh();
            Require(fixture.Changes() == 0, "identical control projection must not send WM_ENABLE");
            ++cases;
        }
    }
    std::cout << "  final_control_state_cases=" << cases << " failures=0\n";
}
}

#if defined(ISAAC_LENS_CONTROL_COMMIT_PROBE)
int main() {
    try { isaac_lens::controller::tests::RunControlCommitRegressions(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
