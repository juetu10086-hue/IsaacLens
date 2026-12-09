#include "ui_refresh_scheduler.h"

namespace isaac_lens::controller {

void UiRefreshScheduler::Attach(HWND window, UINT message_id) noexcept {
    message_id_.store(message_id);
    window_.store(window);
    if (pending_.load() != 0) Request(UiDirty::none);
}

void UiRefreshScheduler::Detach() noexcept {
    window_.store(nullptr);
    message_id_.store(0);
    message_posted_.store(false);
    pending_.store(0);
}

void UiRefreshScheduler::Request(UiDirty dirty) noexcept {
    Hold(dirty);
    const HWND window = window_.load();
    const UINT message_id = message_id_.load();
    if (window == nullptr || message_id == 0) return;
    bool expected = false;
    if (!message_posted_.compare_exchange_strong(expected, true)) return;
    if (!PostMessageW(window, message_id, 0, 0)) {
        message_posted_.store(false);
    }
}

void UiRefreshScheduler::Hold(UiDirty dirty) noexcept {
    pending_.fetch_or(static_cast<std::uint32_t>(dirty));
}

bool UiRefreshScheduler::HasPending() const noexcept {
    return pending_.load() != 0;
}

UiDirty UiRefreshScheduler::TakePending() noexcept {
    // Clear the post gate first. A concurrent request either joins this batch
    // before exchange or posts the next message; neither ordering loses work.
    message_posted_.store(false);
    return static_cast<UiDirty>(pending_.exchange(0));
}

} // namespace isaac_lens::controller
