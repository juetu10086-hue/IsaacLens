#pragma once

#include "ui_context.h"

namespace isaac_lens::controller::ui {

void LayoutQuickPanel(AppState& app, HWND window, UINT dpi);
// Clear temporary operation-area clipping before laying out any full page.
void ResetQuickPanelClipping(AppState& app);
// Used by the window router; only operation rows move, never the top controls.
void ScrollQuickPanel(AppState& app, HWND window, UINT dpi, int requested);
// Call after keyboard focus changes to bring a clipped operation into view.
void EnsureQuickPanelFocusVisible(AppState& app, HWND focus, UINT dpi);

} // namespace isaac_lens::controller::ui
