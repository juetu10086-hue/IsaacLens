#pragma once

#include <Windows.h>

#include <string>

namespace isaac_lens::controller::win32 {

struct UniqueHandle {
    HANDLE value = nullptr;

    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE handle) : value(handle) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    UniqueHandle(UniqueHandle&& other) noexcept : value(other.value) { other.value = nullptr; }
    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset();
            value = other.value;
            other.value = nullptr;
        }
        return *this;
    }
    void reset(HANDLE replacement = nullptr) noexcept {
        if (value != nullptr && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = replacement;
    }
    [[nodiscard]] bool valid() const noexcept {
        return value != nullptr && value != INVALID_HANDLE_VALUE;
    }
};

bool IsTargetProcessAlive(DWORD process_id);
bool CopyUnicodeTextToClipboard(HWND owner, const std::wstring& text, std::wstring& error);
std::wstring FormatWindowsError(DWORD error);
bool ReadExact(HANDLE handle, void* buffer, DWORD bytes) noexcept;
bool WriteExact(HANDLE handle, const void* buffer, DWORD bytes) noexcept;
bool ComputeSha256(const std::wstring& path, std::wstring& digest, std::wstring& error);
bool CaseInsensitiveEquals(const wchar_t* left, const wchar_t* right) noexcept;

} // namespace isaac_lens::controller::win32
