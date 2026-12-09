#include "logging.h"

#include <memory>

namespace isaac_lens::controller {

void Logger::Attach(HWND window, UINT message_id) noexcept {
    window_ = window;
    message_id_ = message_id;
}

void Logger::Detach() noexcept {
    window_ = nullptr;
    message_id_ = 0;
}

void Logger::Post(const std::wstring& message, LogSeverity severity) const {
    if (window_ == nullptr || message_id_ == 0) return;
    auto copy = std::make_unique<LogEntry>(LogEntry{message, severity});
    if (PostMessageW(window_, message_id_, 0,
                     reinterpret_cast<LPARAM>(copy.get())) != FALSE) {
        copy.release();
    }
}

} // namespace isaac_lens::controller
