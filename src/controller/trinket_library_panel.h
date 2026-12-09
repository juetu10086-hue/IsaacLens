#pragma once
#include <Windows.h>
#include <gdiplus.h>
#include <functional>
#include "trinket_catalog.h"
#include "trinket_actions.h"
#include "trinket_operation_state.h"

namespace isaac_lens::controller::trinket_panel {
struct Callbacks {
    std::function<ViewState()> read;
    std::function<bool(trinket_actions::Action, int, std::uint32_t,
        std::uint64_t, std::wstring&, std::uint64_t*)> send;
    std::function<Gdiplus::Image*(const trinkets::Entry&)> image;
    std::function<void(const std::wstring&)> log;
    std::function<void(int)> visit;
};
HWND Create(HWND owner);
void Configure(HWND panel, const trinkets::Catalog* catalog, Callbacks callbacks);
void DataChanged(HWND panel);
void DataLoadFailed(HWND panel, const std::wstring& diagnostic);
void RefreshDpi(HWND panel);
void FocusSearch(HWND panel);
// Browse only: never equips, smelts or spawns. Accepts ordinary/golden IDs.
[[nodiscard]] bool SelectTrinket(HWND panel, int value);
void OperationCancelled(HWND panel, std::uint64_t request, const std::wstring& reason);
void HandleCommandResult(HWND panel, const CommandResultPacket& packet,
                         bool payload_matches = true);
} // namespace isaac_lens::controller::trinket_panel
