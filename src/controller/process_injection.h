#pragma once

#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace isaac_lens::controller::process {

struct TargetProcess {
    DWORD process_id = 0;
    std::wstring executable_name;
    // Local UI only: diagnostic exports must not include installation paths.
    std::wstring path;
    std::wstring path_error;
    bool access_denied = false;
};

// Read-only enumeration; never starts, attaches to, or injects into a process.
// Discovers standard `isaac-ng.exe`, common localized / standalone 学习版 EXE
// variants, and running processes owning an Isaac `GLFW30` engine window.
std::vector<TargetProcess> ListTargetProcesses(const wchar_t* executable_name);
DWORD FindTargetProcess(const wchar_t* executable_name);
bool GetProcessPath(DWORD process_id, std::wstring& path, std::wstring& error);
bool IsCurrentProcessElevated() noexcept;
bool RelaunchCurrentProcessElevated(HWND owner) noexcept;
std::uintptr_t FindRemoteModuleBase(DWORD process_id, const wchar_t* module_name);
std::uintptr_t FindRemoteModuleBaseByPath(DWORD process_id,
                                        const std::wstring& module_path);
std::uintptr_t FindRemoteProcedure(DWORD process_id, const wchar_t* module_name,
                                    const char* procedure_name);
bool InjectLibrary(DWORD process_id, const std::wstring& dll_path, std::wstring& error);
// InjectLibrary waits for the loader, so invoke it on a background thread.
// On timeout it retains the remote argument until that loader has exited.

} // namespace isaac_lens::controller::process
