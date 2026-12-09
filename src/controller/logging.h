#pragma once

#include <Windows.h>

#include <string>

namespace isaac_lens::controller {

enum class LogSeverity { information = 0, success, warning, error };

struct LogEntry {
    std::wstring text;
    LogSeverity severity = LogSeverity::information;
};

// UI-thread log delivery is kept behind this small boundary so callers do not
// need to know which window message carries a log entry.
class Logger {
public:
    Logger() = default;
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void Attach(HWND window, UINT message_id) noexcept;
    void Detach() noexcept;
    void Post(const std::wstring& message,
              LogSeverity severity = LogSeverity::information) const;

private:
    HWND window_ = nullptr;
    UINT message_id_ = 0;
};

} // namespace isaac_lens::controller
