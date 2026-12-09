#pragma once

#include <Windows.h>

#include "ui_floating_compositor.h"

namespace isaac_lens::controller::ui_floating_strip {

// A compositor popup reveals a cached frame without resizing native children.
// The layered GDI path is retained as a fallback for unavailable devices.
class FloatingStrip {
public:
    void Enable(HWND window, UINT_PTR timer_id);
    void Disable(HWND window, UINT_PTR timer_id);
    void Shutdown(HWND window, UINT_PTR timer_id);
    void Tick(HWND window, UINT dpi, bool in_size_move);
    // Call before dialog-key handling. Never consumes/reposts the message and
    // ignores WM_HOTKEY; true means the host was restored before normal dispatch.
    [[nodiscard]] bool PrepareKeyboardInput(HWND window, const MSG& message);

    [[nodiscard]] bool Enabled() const noexcept { return enabled_; }
    [[nodiscard]] bool Collapsed() const noexcept { return collapsed_; }
    [[nodiscard]] bool Animating() const noexcept { return motion_ != Motion::none; }
    [[nodiscard]] bool VisualsDeferred() const noexcept {
        return enabled_ && (collapsed_ || Animating());
    }

private:
    enum class Motion { none, closing, opening };
    static LRESULT CALLBACK StripProc(HWND window, UINT message, WPARAM w_param,
                                      LPARAM l_param);
    LRESULT HandleStripMessage(HWND window, UINT message, WPARAM w_param,
                               LPARAM l_param);
    bool EnsureStrip(HWND window, UINT dpi);
    bool PlaceStrip(HWND window, UINT dpi, int height);
    bool CaptureFrame(HWND window);
    void ReleaseFrame();
    void AdvanceMotion(HWND window, UINT dpi);
    void BeginMotion(Motion direction, int from_height, int to_height);
    double ElapsedMilliseconds() const;
    int CurrentHeight() const;
    void FinishOpen(HWND window);
    void FinishRestore(HWND window);
    void Collapse(HWND window, UINT dpi);
    void Expand(HWND window);
    void Restore(HWND window, bool immediate = false);

    HWND host_ = nullptr;
    HWND strip_ = nullptr;
    bool enabled_ = false;
    bool collapsed_ = false;
    bool dragging_ = false;
    bool dragged_ = false;
    bool suppress_hover_until_leave_ = false;
    bool restoring_ = false;
    bool composition_active_ = false;
    ULONGLONG outside_since_ = 0;
    ULONGLONG hover_since_ = 0;
    ULONGLONG keyboard_since_ = 0;
    ULONGLONG motion_started_ = 0;
    LARGE_INTEGER motion_counter_{};
    LARGE_INTEGER counter_frequency_{};
    ULONGLONG motion_duration_ = 0;
    ULONGLONG restore_started_ = 0;
    POINT drag_cursor_{};
    POINT drag_window_{};
    HDC frame_dc_ = nullptr;
    HBITMAP frame_bitmap_ = nullptr;
    HGDIOBJ frame_old_bitmap_ = nullptr;
    HDC render_dc_ = nullptr;
    HBITMAP render_bitmap_ = nullptr;
    HGDIOBJ render_old_bitmap_ = nullptr;
    HDC bar_dc_ = nullptr;
    HBITMAP bar_bitmap_ = nullptr;
    HGDIOBJ bar_old_bitmap_ = nullptr;
    Motion motion_ = Motion::none;
    UINT_PTR timer_id_ = 0;
    int strip_width_ = 0;
    int strip_height_ = 0;
    int frame_width_ = 0;
    int frame_height_ = 0;
    int bar_height_ = 0;
    UINT capture_dpi_ = 0;
    FloatingCompositor compositor_;
    ULONGLONG opened_at_ = 0;
    int motion_from_height_ = 0;
    int motion_to_height_ = 0;
    int motion_height_ = 0;
    int frame_inset_left_ = 0;
    int frame_inset_top_ = 0;
    int frame_inset_right_ = 0;
    int frame_inset_bottom_ = 0;
};

} // namespace isaac_lens::controller::ui_floating_strip
