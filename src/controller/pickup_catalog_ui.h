#pragma once

#include <Windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "pickup_catalog.h"
#include "ui_context.h"

namespace isaac_lens::controller::pickup_catalog_ui {

struct State {
    std::vector<std::size_t> visible_entries;
    bool syncing_manual_text = false;
    bool syncing_search_text = false;
    bool manual_override = false;
    std::wstring query;
};

void Initialize(AppState& app, const pickups::Catalog& catalog, State& state);
void CategoryChanged(AppState& app, const pickups::Catalog& catalog, State& state);
void SearchChanged(AppState& app, const pickups::Catalog& catalog, State& state);
void EntryChanged(AppState& app, const pickups::Catalog& catalog, State& state);
void MethodChanged(AppState& app, const pickups::Catalog& catalog, State& state);
void CountChanged(AppState& app, const pickups::Catalog& catalog, State& state);
void ManualTextChanged(AppState& app, const pickups::Catalog& catalog, State& state);

[[nodiscard]] const pickups::Entry* SelectedEntry(
    const AppState& app, const pickups::Catalog& catalog) noexcept;
[[nodiscard]] pickups::SpawnMethod SelectedMethod(const AppState& app) noexcept;
[[nodiscard]] int SelectedCount(const AppState& app) noexcept;
[[nodiscard]] std::optional<pickups::SpawnRequest> CurrentRequest(
    const AppState& app, const pickups::Catalog& catalog,
    const State& state);

} // namespace isaac_lens::controller::pickup_catalog_ui
