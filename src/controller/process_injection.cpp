#include "process_injection.h"

#include <filesystem>
#include <algorithm>
#include <cwctype>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <shellapi.h>
#include <TlHelp32.h>

#include "win32_utils.h"

namespace isaac_lens::controller::process {

using isaac_lens::controller::win32::CaseInsensitiveEquals;
using isaac_lens::controller::win32::FormatWindowsError;
using isaac_lens::controller::win32::UniqueHandle;

namespace {

UniqueHandle ModuleSnapshot(DWORD process_id) {
    for (int attempt = 0; attempt != 4; ++attempt) {
        UniqueHandle snapshot(CreateToolhelp32Snapshot(
            TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, process_id));
        if (snapshot.valid() || GetLastError() != ERROR_BAD_LENGTH) return snapshot;
        Sleep(10);
    }
    return {};
}

bool SameFile(const std::wstring& left, const std::wstring& right) {
    if (CaseInsensitiveEquals(left.c_str(), right.c_str())) return true;
    UniqueHandle left_file(CreateFileW(left.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    UniqueHandle right_file(CreateFileW(right.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    BY_HANDLE_FILE_INFORMATION left_info{}, right_info{};
    return left_file.valid() && right_file.valid() &&
        GetFileInformationByHandle(left_file.value, &left_info) &&
        GetFileInformationByHandle(right_file.value, &right_info) &&
        left_info.dwVolumeSerialNumber == right_info.dwVolumeSerialNumber &&
        left_info.nFileIndexHigh == right_info.nFileIndexHigh &&
        left_info.nFileIndexLow == right_info.nFileIndexLow;
}

void ReleaseRemoteArgumentAfterLoader(UniqueHandle process_handle,
                                    UniqueHandle loader_thread,
                                    void* remote_path) noexcept {
    try {
        std::thread([process = std::move(process_handle),
                     thread = std::move(loader_thread), remote_path]() mutable {
            if (WaitForSingleObject(thread.value, INFINITE) == WAIT_OBJECT_0) {
                VirtualFreeEx(process.value, remote_path, 0, MEM_RELEASE);
            }
        }).detach();
    } catch (...) {
    }
}

std::wstring LowerName(std::wstring_view input) {
    std::wstring out(input);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return out;
}

// Matches renamed standalone / 学习版 / localized Isaac executables while
// strictly excluding IsaacLens itself (`isaaclens*.exe`).
bool IsAlternativeIsaacExeName(std::wstring_view exe_name) {
    const std::wstring lower = LowerName(exe_name);
    if (!lower.ends_with(L".exe")) return false;
    if (lower.find(L"isaaclens") != std::wstring::npos ||
        lower.find(L"isaac_lens") != std::wstring::npos ||
        lower.find(L"setup") != std::wstring::npos ||
        lower.find(L"unins") != std::wstring::npos) {
        return false;
    }
    return lower.starts_with(L"isaac-ng") ||
           lower.starts_with(L"isaac_ng") ||
           lower.starts_with(L"isaac_cn") ||
           lower.starts_with(L"isaac_rep") ||
           lower.starts_with(L"isaac-rep") ||
           lower == L"isaac.exe" ||
           lower.starts_with(L"binding of isaac") ||
           lower.starts_with(L"the binding of isaac");
}

std::vector<DWORD> CollectIsaacEngineWindowPids() {
    std::vector<DWORD> pids;
    EnumWindows([](HWND hwnd, LPARAM lparam) -> BOOL {
        if (!IsWindowVisible(hwnd)) return TRUE;
        wchar_t cls[64]{};
        if (GetClassNameW(hwnd, cls, static_cast<int>(std::size(cls))) <= 0) return TRUE;
        if (_wcsicmp(cls, L"GLFW30") != 0 && _wcsicmp(cls, L"Isaac") != 0) return TRUE;
        wchar_t title[256]{};
        if (GetWindowTextW(hwnd, title, static_cast<int>(std::size(title))) <= 0) return TRUE;
        const std::wstring lower = LowerName(title);
        if (lower.find(L"binding of isaac") == std::wstring::npos &&
            lower.find(L"以撒的结合") == std::wstring::npos) {
            return TRUE;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != 0 && pid != GetCurrentProcessId()) {
            auto& out = *reinterpret_cast<std::vector<DWORD>*>(lparam);
            if (std::find(out.begin(), out.end(), pid) == out.end()) out.push_back(pid);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&pids));
    return pids;
}

std::wstring FormatProcessOpenError(DWORD code) {
    std::wstring base = FormatWindowsError(code);
    if (code == ERROR_ACCESS_DENIED && !IsCurrentProcessElevated()) {
        base += L"（权限不足：目标游戏以管理员身份运行，请右键以管理员身份启动 Isaac Lens 或在连接自检点击“管理员重启”）";
    }
    return base;
}

} // namespace

bool IsCurrentProcessElevated() noexcept {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok != FALSE && elevation.TokenIsElevated != 0;
}

bool RelaunchCurrentProcessElevated(HWND owner) noexcept {
    wchar_t exe_path[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return false;
    SHELLEXECUTEINFOW sei{sizeof(sei)};
    sei.lpVerb = L"runas";
    sei.lpFile = exe_path;
    sei.hwnd = owner;
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) != FALSE;
}

std::vector<TargetProcess> ListTargetProcesses(const wchar_t* executable_name) {
    std::vector<TargetProcess> exact_matches;
    std::vector<TargetProcess> alt_matches;
    if (executable_name == nullptr || *executable_name == L'\0') return exact_matches;
    const bool allow_extended = CaseInsensitiveEquals(executable_name, L"isaac-ng.exe");
    const std::vector<DWORD> window_pids = allow_extended
        ? CollectIsaacEngineWindowPids() : std::vector<DWORD>{};

    UniqueHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return exact_matches;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot.value, &entry)) return exact_matches;
    const DWORD self_pid = GetCurrentProcessId();
    do {
        if (entry.th32ProcessID == 0 || entry.th32ProcessID == self_pid) continue;
        const bool is_exact = CaseInsensitiveEquals(entry.szExeFile, executable_name);
        const bool is_alt = !is_exact && allow_extended && (
            IsAlternativeIsaacExeName(entry.szExeFile) ||
            std::find(window_pids.begin(), window_pids.end(), entry.th32ProcessID) != window_pids.end());
        if (!is_exact && !is_alt) continue;
        TargetProcess target;
        target.process_id = entry.th32ProcessID;
        target.executable_name = entry.szExeFile;
        if (!GetProcessPath(target.process_id, target.path, target.path_error)) {
            target.access_denied = GetLastError() == ERROR_ACCESS_DENIED;
        }
        if (is_exact) exact_matches.push_back(std::move(target));
        else alt_matches.push_back(std::move(target));
    } while (Process32NextW(snapshot.value, &entry));

    auto by_pid = [](const auto& left, const auto& right) {
        return left.process_id < right.process_id;
    };
    std::sort(exact_matches.begin(), exact_matches.end(), by_pid);
    std::sort(alt_matches.begin(), alt_matches.end(), by_pid);
    exact_matches.insert(exact_matches.end(),
        std::make_move_iterator(alt_matches.begin()),
        std::make_move_iterator(alt_matches.end()));
    return exact_matches;
}

DWORD FindTargetProcess(const wchar_t* executable_name) {
    const auto targets = ListTargetProcesses(executable_name);
    return targets.empty() ? 0 : targets.front().process_id;
}

bool GetProcessPath(DWORD process_id, std::wstring& path, std::wstring& error) {
    UniqueHandle process_handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id));
    if (!process_handle.valid()) {
        const DWORD last_err = GetLastError();
        error = FormatProcessOpenError(last_err);
        SetLastError(last_err);
        return false;
    }
    std::vector<wchar_t> buffer(32768);
    DWORD size = static_cast<DWORD>(buffer.size());
    if (!QueryFullProcessImageNameW(process_handle.value, 0, buffer.data(), &size)) {
        const DWORD last_err = GetLastError();
        error = FormatProcessOpenError(last_err);
        SetLastError(last_err);
        return false;
    }
    path.assign(buffer.data(), size);
    return true;
}

std::uintptr_t FindRemoteModuleBase(DWORD process_id, const wchar_t* module_name) {
    if (module_name == nullptr || *module_name == L'\0') return 0;
    UniqueHandle snapshot = ModuleSnapshot(process_id);
    if (!snapshot.valid()) return 0;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot.value, &entry)) return 0;
    do {
        if (CaseInsensitiveEquals(entry.szModule, module_name)) {
            return reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
        }
    } while (Module32NextW(snapshot.value, &entry));
    return 0;
}

std::uintptr_t FindRemoteModuleBaseByPath(DWORD process_id,
                                        const std::wstring& module_path) {
    if (module_path.empty()) return 0;
    UniqueHandle snapshot = ModuleSnapshot(process_id);
    if (!snapshot.valid()) return 0;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Module32FirstW(snapshot.value, &entry)) return 0;
    do {
        if (SameFile(entry.szExePath, module_path)) {
            return reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
        }
    } while (Module32NextW(snapshot.value, &entry));
    return 0;
}

std::uintptr_t FindRemoteProcedure(DWORD process_id, const wchar_t* module_name,
                                    const char* procedure_name) {
    if (module_name == nullptr || procedure_name == nullptr) return 0;
    HMODULE local_module = GetModuleHandleW(module_name);
    if (local_module == nullptr) return 0;
    FARPROC local_procedure = GetProcAddress(local_module, procedure_name);
    if (local_procedure == nullptr) return 0;
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(local_procedure), &owner)) return 0;
    MEMORY_BASIC_INFORMATION region{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(local_procedure), &region,
                     sizeof(region)) != sizeof(region) ||
        region.Type != MEM_IMAGE || region.AllocationBase != owner) return 0;
    std::vector<wchar_t> owner_path(32768);
    const DWORD owner_length = GetModuleFileNameW(owner, owner_path.data(),
        static_cast<DWORD>(owner_path.size()));
    if (owner_length == 0 || owner_length >= owner_path.size()) return 0;
    const std::wstring owner_name = std::filesystem::path(
        std::wstring(owner_path.data(), owner_length)).filename().wstring();
    const std::uintptr_t remote_base = FindRemoteModuleBase(process_id, owner_name.c_str());
    if (remote_base == 0) return 0;
    const auto offset = reinterpret_cast<std::uintptr_t>(local_procedure) -
        reinterpret_cast<std::uintptr_t>(owner);
    return remote_base + offset;
}

bool InjectLibrary(DWORD process_id, const std::wstring& dll_path, std::wstring& error) {
    error.clear();
    UniqueHandle process_handle(OpenProcess(
        PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
        PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, process_id));
    if (!process_handle.valid()) {
        error = FormatProcessOpenError(GetLastError());
        return false;
    }

    const std::uintptr_t remote_load_library =
        FindRemoteProcedure(process_id, L"kernel32.dll", "LoadLibraryW");
    if (remote_load_library == 0) {
        error = L"无法解析远程 LoadLibraryW 地址";
        return false;
    }

    const SIZE_T byte_count = (dll_path.size() + 1) * sizeof(wchar_t);
    void* remote_path = VirtualAllocEx(process_handle.value, nullptr, byte_count,
                                       MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (remote_path == nullptr) {
        error = FormatWindowsError(GetLastError());
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(process_handle.value, remote_path, dll_path.c_str(),
                            byte_count, &written) || written != byte_count) {
        error = FormatWindowsError(GetLastError());
        VirtualFreeEx(process_handle.value, remote_path, 0, MEM_RELEASE);
        return false;
    }
    UniqueHandle thread(CreateRemoteThread(
        process_handle.value, nullptr, 0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(remote_load_library),
        remote_path, 0, nullptr));
    if (!thread.valid()) {
        error = FormatWindowsError(GetLastError());
        VirtualFreeEx(process_handle.value, remote_path, 0, MEM_RELEASE);
        return false;
    }
    const DWORD wait = WaitForSingleObject(thread.value, 10000);
    if (wait != WAIT_OBJECT_0) {
        error = wait == WAIT_TIMEOUT
            ? L"代理加载超时（10 秒）：加载线程仍可能运行，已保留参数并安排结束后清理。"
            : L"无法等待代理加载线程：" + FormatWindowsError(GetLastError());
        ReleaseRemoteArgumentAfterLoader(std::move(process_handle),
                                        std::move(thread), remote_path);
        return false;
    }
    DWORD module_handle = 0;
    const bool exit_available = GetExitCodeThread(thread.value, &module_handle) != FALSE;
    const DWORD exit_error = exit_available ? ERROR_SUCCESS : GetLastError();
    VirtualFreeEx(process_handle.value, remote_path, 0, MEM_RELEASE);
    if (!exit_available) {
        error = L"无法读取代理加载结果：" + FormatWindowsError(exit_error);
        return false;
    }
    const std::uintptr_t actual_module = FindRemoteModuleBaseByPath(process_id, dll_path);
    if (module_handle == 0 || actual_module == 0 ||
        actual_module != static_cast<std::uintptr_t>(module_handle)) {
        error = L"代理加载未确认：线程退出码 " + std::to_wstring(module_handle) +
            L"，未找到与本次代理文件一致的已加载模块。";
        return false;
    }
    return true;
}

} // namespace isaac_lens::controller::process
