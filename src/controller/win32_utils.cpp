#include "win32_utils.h"

#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <memory>
#include <sstream>
#include <vector>

namespace isaac_lens::controller::win32 {

bool IsTargetProcessAlive(DWORD process_id) {
    if (process_id == 0) return false;
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                 FALSE, process_id);
    if (process == nullptr) return false;
    const bool alive = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return alive;
}

bool CopyUnicodeTextToClipboard(HWND owner, const std::wstring& text,
                                std::wstring& error) {
    if (text.empty()) {
        error = L"来源地址为空";
        return false;
    }
    if (!OpenClipboard(owner)) {
        error = L"剪贴板正被其他程序占用";
        return false;
    }
    EmptyClipboard();
    const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory == nullptr) {
        CloseClipboard();
        error = L"无法分配剪贴板内存";
        return false;
    }
    void* target = GlobalLock(memory);
    if (target == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        error = L"无法写入剪贴板内存";
        return false;
    }
    std::memcpy(target, text.c_str(), bytes);
    GlobalUnlock(memory);
    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        CloseClipboard();
        error = L"Windows 拒绝写入剪贴板";
        return false;
    }
    CloseClipboard();
    return true;
}

std::wstring FormatWindowsError(DWORD error) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring result = length != 0 ? std::wstring(buffer, length)
                                      : L"未知的 Windows 错误";
    if (buffer != nullptr) LocalFree(buffer);
    while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n')) {
        result.pop_back();
    }
    return result;
}

bool ReadExact(HANDLE handle, void* buffer, DWORD bytes) noexcept {
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE || buffer == nullptr) return false;
    auto* target = static_cast<std::uint8_t*>(buffer);
    DWORD remaining = bytes;
    while (remaining != 0) {
        DWORD read = 0;
        if (!ReadFile(handle, target, remaining, &read, nullptr) || read == 0) return false;
        target += read;
        remaining -= read;
    }
    return true;
}

bool WriteExact(HANDLE handle, const void* buffer, DWORD bytes) noexcept {
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE || buffer == nullptr) return false;
    const auto* source = static_cast<const std::uint8_t*>(buffer);
    DWORD remaining = bytes;
    if (GetFileType(handle) == FILE_TYPE_PIPE) {
        struct PipeEvent {
            HANDLE event = nullptr;
            ~PipeEvent() { if (event != nullptr) CloseHandle(event); }
            HANDLE Get() noexcept {
                if (event == nullptr) event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                return event;
            }
        };
        thread_local PipeEvent pipe_event;
        HANDLE ev = pipe_event.Get();
        if (ev == nullptr) return false;
        while (remaining != 0) {
            ResetEvent(ev);
            OVERLAPPED ov{};
            ov.hEvent = ev;
            DWORD written = 0;
            if (!WriteFile(handle, source, remaining, &written, &ov)) {
                const DWORD err = GetLastError();
                if (err != ERROR_IO_PENDING) return false;
                const DWORD wait = WaitForSingleObject(ev, 5000);
                if (wait != WAIT_OBJECT_0) {
                    CancelIoEx(handle, &ov);
                    DWORD dummy = 0;
                    GetOverlappedResult(handle, &ov, &dummy, TRUE);
                    SetLastError(wait == WAIT_TIMEOUT ? ERROR_TIMEOUT : err);
                    return false;
                }
                if (!GetOverlappedResult(handle, &ov, &written, FALSE)) return false;
            }
            if (written == 0) return false;
            source += written;
            remaining -= written;
        }
        return true;
    }
    while (remaining != 0) {
        DWORD written = 0;
        if (!WriteFile(handle, source, remaining, &written, nullptr) || written == 0) return false;
        source += written;
        remaining -= written;
    }
    return true;
}

bool ComputeSha256(const std::wstring& path, std::wstring& digest, std::wstring& error) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = FormatWindowsError(GetLastError());
        return false;
    }

    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    DWORD object_length = 0;
    DWORD hash_length = 0;
    DWORD copied = 0;
    if (status >= 0) {
        status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                                   reinterpret_cast<PUCHAR>(&object_length), sizeof(object_length), &copied, 0);
    }
    if (status >= 0) {
        status = BCryptGetProperty(algorithm, BCRYPT_HASH_LENGTH,
                                   reinterpret_cast<PUCHAR>(&hash_length), sizeof(hash_length), &copied, 0);
    }
    std::vector<std::uint8_t> object(object_length);
    std::vector<std::uint8_t> result(hash_length);
    if (status >= 0) {
        status = BCryptCreateHash(algorithm, &hash, object.data(), object_length, nullptr, 0, 0);
    }
    std::array<std::uint8_t, 64 * 1024> buffer{};
    while (status >= 0) {
        DWORD read = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            error = FormatWindowsError(GetLastError());
            status = static_cast<NTSTATUS>(0xC0000001L);
            break;
        }
        if (read == 0) break;
        status = BCryptHashData(hash, buffer.data(), read, 0);
    }
    if (status >= 0) status = BCryptFinishHash(hash, result.data(), hash_length, 0);
    if (hash != nullptr) BCryptDestroyHash(hash);
    if (algorithm != nullptr) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    if (status < 0) {
        if (error.empty()) error = L"SHA-256 计算失败";
        return false;
    }
    std::wostringstream stream;
    stream << std::uppercase << std::hex << std::setfill(L'0');
    for (const std::uint8_t byte : result) stream << std::setw(2) << static_cast<unsigned int>(byte);
    digest = stream.str();
    return true;
}

bool CaseInsensitiveEquals(const wchar_t* left, const wchar_t* right) noexcept {
    return left != nullptr && right != nullptr && _wcsicmp(left, right) == 0;
}

} // namespace isaac_lens::controller::win32
