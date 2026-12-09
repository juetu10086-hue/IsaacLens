#pragma once

#include <Windows.h>

#include <cstdint>
#include <memory>

namespace isaac_lens::controller::ui_floating_strip {

// Retained screenshots for the floating-strip transition. All calls belong on
// the overlay's UI thread. The caller owns the HWND, its placement, hit testing,
// visibility and transition-completion timer; this class never resizes it.
class FloatingCompositor {
public:
    FloatingCompositor() noexcept;
    ~FloatingCompositor();

    FloatingCompositor(const FloatingCompositor&) = delete;
    FloatingCompositor& operator=(const FloatingCompositor&) = delete;

    // overlay must be a non-layered WS_POPUP with WS_EX_NOREDIRECTIONBITMAP.
    // Its client area remains at the maximum captured frame size throughout
    // the transition. Reinitializing the same healthy HWND reuses the device.
    [[nodiscard]] bool Initialize(HWND overlay);

    // The two opaque, MM_TEXT screenshot DCs have their origin at (0, 0).
    // Copies both images and commits once. Same-sized surfaces are reused.
    // The first upload reveals the full frame; subsequent uploads cancel any
    // animation at its last requested endpoint. HDCs are never retained.
    [[nodiscard]] bool Upload(HDC frame, HDC bar, int width, int height,
                              int bar_height);

    // Height is in physical pixels and is clamped to [bar_height, height].
    // SetHeight cancels animation. Animate starts at the supplied from value,
    // and stops at to without requiring per-frame UI-thread work. Call
    // SetHeight(to) at completion to replace the completed animation by static
    // properties. opening uses cubic ease-out; closing uses smoothstep.
    [[nodiscard]] bool SetHeight(float height);
    [[nodiscard]] bool Animate(float from, float to, float seconds, bool opening);

    // Absolute QueryPerformanceCounter timestamp used by both properties in
    // the most recent successful Animate. Compute elapsed seconds with the
    // caller's QueryPerformanceFrequency; no first-present delay is added.
    // Returns zero before Animate, or after Upload, SetHeight or Reset.
    // Even an immediate (zero-duration/zero-distance) Animate records its QPC
    // timestamp; a false return must not be treated as a new animation.
    [[nodiscard]] std::int64_t AnimationStartCounter() const noexcept;

    // Detaches the visual tree and releases all device resources. Does not
    // change/destroy the caller's window or screenshot DCs. A graphics failure
    // also resets the backend, allowing the caller to use its GDI fallback.
    void Reset() noexcept;

    // Device/visual readiness, not whether Upload has supplied content yet.
    // Also checks device loss, so callers may use this in WM_PAINT.
    [[nodiscard]] bool Ready() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace isaac_lens::controller::ui_floating_strip
