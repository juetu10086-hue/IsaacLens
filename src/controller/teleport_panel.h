#pragma once
#include <Windows.h>
#include <filesystem>
#include <functional>
#include <string>
#include <cstdint>
#include "../shared/protocol.h"

namespace isaac_lens::controller::teleport_panel {
struct ViewState {
 bool connected=false, active=false, advanced=false, ready=false, busy=false;
 int stage=0, stage_type=0, room=0, room_type=0, difficulty=0;
 std::uint32_t context_flags=0;
 std::uint64_t session=0,sequence=0;
};
using ReadState=std::function<ViewState()>;
using Send=std::function<bool(int,int,int,int,std::wstring&,std::uint64_t*)>;
HWND Create(HWND owner);
void Configure(HWND panel,const std::filesystem::path& catalog,ReadState read,Send send);
// Keyboard navigation only; never starts a teleport.
[[nodiscard]] bool FocusSearch(HWND panel);
void HandleCommandResult(HWND panel,const isaac_lens::CommandResultPacket& packet,
                         bool payload_matches);
// Call only on a confirmed run/session boundary, not on ordinary snapshot gaps.
// A boundary retires pending requests and never resends their later steps.
void NotifyRunBoundary(HWND panel);
}
