#pragma once

#include <Windows.h>
#include <functional>
#include <string>
#include <vector>

#include "process_injection.h"

namespace isaac_lens::controller::connection_diagnostics {

// This is a read-only presentation of controller observations, not a second
// connection policy. The controller remains responsible for target validation.
struct State {
    std::vector<process::TargetProcess> targets;
    DWORD selected_pid = 0;
    bool selection_confirmed = false;
    bool agent_matches = false;
    bool communicating = false;
    bool interface_known = false;
    bool active_snapshot = false;
    bool features_available = false;
    bool busy = false;
    std::wstring agent_detail;
    std::wstring communication_detail;
    std::wstring interface_detail;
    std::wstring snapshot_detail;
    std::wstring feature_detail;
};

using ReadState = std::function<State()>;
using SelectTarget = std::function<bool(DWORD, std::wstring&)>;

// Export delegates to the existing controller diagnostic report. No local
// process path or other window text is passed to that callback.
void Configure(ReadState read, SelectTarget select_target,
               std::function<void()> export_report);
void Show(HWND owner);
void Refresh();
void Close();
bool HandleMessage(MSG& message);

} // namespace isaac_lens::controller::connection_diagnostics
