#pragma once

#include <Windows.h>

namespace isaac_lens::controller {

// 基于内核句柄等待（RegisterWaitForSingleObject）监听目标游戏进程退出；
// 当目标进程结束时立即向主窗口投递退出消息，权限受限时自动回退到 1 秒定时轮询。
class ProcessExitWatcher final {
public:
    ProcessExitWatcher() noexcept = default;
    ~ProcessExitWatcher() { Reset(); }
    ProcessExitWatcher(const ProcessExitWatcher&) = delete;
    ProcessExitWatcher& operator=(const ProcessExitWatcher&) = delete;

    void Reset() noexcept {
        if (wait_handle_ != nullptr) {
            static_cast<void>(UnregisterWaitEx(wait_handle_, INVALID_HANDLE_VALUE));
            wait_handle_ = nullptr;
        }
        if (process_handle_ != nullptr) {
            CloseHandle(process_handle_);
            process_handle_ = nullptr;
        }
        if (window_ != nullptr && fallback_timer_id_ != 0) {
            KillTimer(window_, fallback_timer_id_);
        }
        watched_pid_ = 0;
        window_ = nullptr;
        exit_message_ = 0;
        fallback_timer_id_ = 0;
    }

    void Watch(HWND window, DWORD pid, UINT exit_message,
               UINT_PTR fallback_timer_id) noexcept {
        if (window == nullptr || pid == 0) {
            Reset();
            return;
        }
        if (watched_pid_ == pid && window_ == window && wait_handle_ != nullptr) return;
        Reset();
        window_ = window;
        watched_pid_ = pid;
        exit_message_ = exit_message;
        fallback_timer_id_ = fallback_timer_id;
        process_handle_ = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (process_handle_ != nullptr &&
            RegisterWaitForSingleObject(&wait_handle_, process_handle_, &OnExited,
                                        this, INFINITE, WT_EXECUTEONLYONCE) != FALSE) {
            if (fallback_timer_id != 0) KillTimer(window, fallback_timer_id);
            return;
        }
        if (process_handle_ != nullptr) {
            CloseHandle(process_handle_);
            process_handle_ = nullptr;
        }
        if (fallback_timer_id != 0) {
            SetTimer(window, fallback_timer_id, 1000, nullptr);
        }
    }

private:
    static VOID CALLBACK OnExited(PVOID context, BOOLEAN) noexcept {
        auto* self = static_cast<ProcessExitWatcher*>(context);
        if (self != nullptr && self->window_ != nullptr &&
            self->exit_message_ != 0 && IsWindow(self->window_)) {
            PostMessageW(self->window_, self->exit_message_, 0, 0);
        }
    }

    HWND window_ = nullptr;
    DWORD watched_pid_ = 0;
    UINT exit_message_ = 0;
    UINT_PTR fallback_timer_id_ = 0;
    HANDLE process_handle_ = nullptr;
    HANDLE wait_handle_ = nullptr;
};

} // namespace isaac_lens::controller
