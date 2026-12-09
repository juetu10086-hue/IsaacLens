#pragma once

#include <Windows.h>

namespace isaac_lens::controller::ui::controls {

// Native controls retain their input/capture behavior. These tokens own only
// the appearance and local interaction feedback, never a game operation.
inline constexpr COLORREF background = RGB(24, 19, 18);
inline constexpr COLORREF field = RGB(27, 23, 22);
inline constexpr COLORREF surface = RGB(39, 30, 27);
inline constexpr COLORREF raised = RGB(69, 50, 41);
inline constexpr COLORREF hairline = RGB(75, 55, 46);
inline constexpr COLORREF border = RGB(111, 82, 62);
inline constexpr COLORREF ink = RGB(246, 235, 214);
inline constexpr COLORREF muted = RGB(190, 161, 126);
inline constexpr COLORREF focus = RGB(229, 210, 169);
inline constexpr COLORREF accent = RGB(145, 48, 39);
inline constexpr COLORREF accent_edge = RGB(190, 69, 50);

enum class ButtonRole { neutral, utility, primary, danger, warning };
enum class ButtonSurface { action, navigation, tab };

struct ButtonState {
    bool disabled = false;
    bool pressed = false;
    bool hot = false;
    bool focused = false;
    bool selected = false;
};
struct ButtonPalette { COLORREF fill, outline, text; };

[[nodiscard]] ButtonPalette ResolveButtonPalette(ButtonRole role, ButtonState state) noexcept;
[[nodiscard]] ButtonPalette ResolveNavigationPalette(ButtonState state,
    COLORREF backdrop = surface) noexcept;
[[nodiscard]] bool IsButtonHot(HWND control) noexcept;
[[nodiscard]] ButtonState ReadButtonState(const DRAWITEMSTRUCT& item, bool selected = false) noexcept;

// No polling or animation timers: only enter/leave/focus/state changes repaint
// the affected control. Standard edits/lists receive a flat non-client edge;
// combobox popup painting remains owned by the incumbent combo implementation.
// Shared owner-draw buttons suppress native erase and commit a complete buffered
// frame. Mouse capture/occlusion never leaves a stale visual hover state.
void InstallControlFeedback(HWND control, bool keyboard_stop = false) noexcept;
void InstallControlFeedbackTree(HWND parent) noexcept;

void DrawButtonSurface(HDC dc, const RECT& area, ButtonPalette palette, UINT dpi) noexcept;
void DrawNavigationSurface(HDC dc, const RECT& area, ButtonState state, UINT dpi,
    ButtonSurface kind, COLORREF backdrop = surface) noexcept;
void DrawControlButton(const DRAWITEMSTRUCT& item, HFONT font,
                       ButtonRole role = ButtonRole::neutral,
                       bool selected = false, UINT dpi = 0,
                       ButtonSurface kind = ButtonSurface::action) noexcept;

} // namespace isaac_lens::controller::ui::controls
