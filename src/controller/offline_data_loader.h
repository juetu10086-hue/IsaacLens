#pragma once

#include <Windows.h>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace isaac_lens::controller {
struct ControllerContext;
namespace offline_data {

// Owns isolated, HWND-free parsing work. Only the UI thread may adopt Result.
class BackgroundLoader final {
public:
    struct Result {
        std::uint64_t generation = 0;
        std::filesystem::path root, game_root;
        std::wstring identity, error;
        bool trinkets_loaded = false;
        std::wstring trinket_diagnostic;
        std::vector<std::wstring> messages;
        std::unique_ptr<ControllerContext> data;
        ULONGLONG elapsed_ms = 0;
        Result();
        ~Result();
    };
    BackgroundLoader() = default;
    ~BackgroundLoader();
    BackgroundLoader(const BackgroundLoader&) = delete;
    BackgroundLoader& operator=(const BackgroundLoader&) = delete;
    void Attach(HWND window, UINT start_message, UINT done_message);
    bool Request(const std::filesystem::path& root,
                 const std::filesystem::path& game_root);
    void StartPending();
    std::unique_ptr<Result> TakeReady();
    bool IsCurrent(const Result& result) const noexcept;
    bool Busy() const noexcept;
    void MarkApplied(const Result& result);
    void Stop() noexcept;
private:
    struct RequestData {
        std::uint64_t generation = 0;
        std::filesystem::path root, game_root;
        std::wstring identity;
    };
    static std::wstring Identity(const std::filesystem::path& root,
                                 const std::filesystem::path& game_root);
    HWND window_ = nullptr;
    UINT start_message_ = 0, done_message_ = 0;
    std::uint64_t generation_ = 0;
    std::wstring applied_identity_, requested_identity_;
    std::optional<RequestData> pending_;
    std::thread worker_;
    mutable std::mutex delivery_mutex_;
    std::unique_ptr<Result> ready_;
    bool stopping_ = false;
};
} // namespace offline_data
} // namespace isaac_lens::controller
