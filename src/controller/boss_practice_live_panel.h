#pragma once

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "../shared/protocol.h"

namespace isaac_lens::controller::boss_practice_live_panel {

struct ViewState {
    bool connected = false, active = false, advanced = false;
    bool teleport_ready = false, add_ready = false, spawn_ready = false, busy = false;
    int stage = 0, stage_type = 0, room = 0, room_type = 0, difficulty = 0;
    std::uint32_t player = 0;
    std::uint32_t context_flags = 0;
    std::uint64_t session = 0, sequence = 0;
};
struct Item { int id = 0; std::wstring name; };
struct Enemy { int type = 0, variant = 0, subtype = 0; std::wstring name; };
using ReadState = std::function<ViewState()>;
using SendTeleport = std::function<bool(int, int, int, int, std::wstring&, std::uint64_t*)>;
using SendItem = std::function<bool(int, bool, std::wstring&, std::uint64_t*)>;
using SendEnemy = std::function<bool(int, int, int, int, std::wstring&)>;
using ReadItemCount = std::function<bool(std::uint64_t, std::uint32_t, int, int&)>;

void Configure(const std::filesystem::path& room_catalog, ReadState read,
               SendTeleport teleport, SendItem item, SendEnemy enemy,
               std::vector<Item> items, std::vector<Enemy> enemies,
               ReadItemCount read_item_count);
// UI-thread-only catalog replacement. Existing queue, arrival confirmation,
// and in-flight request tracking are retained while names become available.
void UpdateCatalog(std::vector<Item> items, std::vector<Enemy> enemies);
// Called from the controller's UI-thread result route for both success and
// failure. payload_matches is the router's complete request-payload check;
// an invalid result must stop the matching workflow, never advance it.
void HandleCommandResult(const isaac_lens::CommandResultPacket& packet, bool payload_matches);
// UI-thread-only notification of an authoritative run/session boundary.
// Retires all pending work and arrival confirmation, even between requests;
// keeps the visible selections and checklist as an explicitly applied draft.
void NotifyRunBoundary();
void Show(HWND owner);
bool HandleMessage(MSG& message);

} // namespace isaac_lens::controller::boss_practice_live_panel
