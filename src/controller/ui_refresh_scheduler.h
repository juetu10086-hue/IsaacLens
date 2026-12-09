#pragma once

#include <Windows.h>

#include <atomic>
#include <cstdint>

namespace isaac_lens::controller {

enum class UiDirty : std::uint32_t {
    none = 0,
    state_surface = 1u << 0,
    mutation_controls = 1u << 1,
    owned_items = 1u << 2,
    search_results = 1u << 3,
    recommendations = 1u << 4,
    enemy_results = 1u << 5,
    pocket_results = 1u << 6,
    history = 1u << 7,
    details = 1u << 8,
    layout = 1u << 9,
    visibility = 1u << 10,
    settings = 1u << 11,
    loadouts = 1u << 12,
    game_events = 1u << 13,
    player_selector = 1u << 14,
    runtime_log = 1u << 15,
};

[[nodiscard]] constexpr UiDirty operator|(UiDirty left, UiDirty right) noexcept {
    return static_cast<UiDirty>(
        static_cast<std::uint32_t>(left) | static_cast<std::uint32_t>(right));
}

constexpr UiDirty& operator|=(UiDirty& left, UiDirty right) noexcept {
    left = left | right;
    return left;
}

[[nodiscard]] constexpr bool HasDirty(UiDirty value, UiDirty flag) noexcept {
    return (static_cast<std::uint32_t>(value) &
            static_cast<std::uint32_t>(flag)) != 0;
}

// Thread-safe one-message coalescer. Requests only carry intent; all Win32
// control access remains on the UI thread when TakePending() is handled.
class UiRefreshScheduler final {
public:
    UiRefreshScheduler() = default;
    UiRefreshScheduler(const UiRefreshScheduler&) = delete;
    UiRefreshScheduler& operator=(const UiRefreshScheduler&) = delete;

    void Attach(HWND window, UINT message_id) noexcept;
    void Detach() noexcept;
    void Request(UiDirty dirty) noexcept;
    // Preserve visual work without scheduling a message while an animation
    // owns the presentation. The UI thread explicitly wakes it on restoration.
    void Hold(UiDirty dirty) noexcept;
    [[nodiscard]] bool HasPending() const noexcept;
    [[nodiscard]] UiDirty TakePending() noexcept;

private:
    std::atomic<HWND> window_{nullptr};
    std::atomic<UINT> message_id_{0};
    std::atomic<std::uint32_t> pending_{0};
    std::atomic<bool> message_posted_{false};
};

} // namespace isaac_lens::controller
