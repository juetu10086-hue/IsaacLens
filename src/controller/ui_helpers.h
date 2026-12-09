#pragma once

#include <Windows.h>

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace isaac_lens::controller::ui {

void SetText(HWND control, const std::wstring& text);
void SetControlEnabled(HWND control, bool enabled);
// Do not turn an IME candidate-confirmation key into a dialog action.
bool IsImeComposing(HWND control) noexcept;
// Pretranslation must not turn candidate navigation/confirmation into page
// shortcuts or dialog actions. VK_PROCESSKEY also covers the first/last key
// when the input method has not exposed (or has already cleared) its text.
[[nodiscard]] constexpr bool ImeOwnsKeyboardMessage(
    UINT message, WPARAM key, bool composing) noexcept {
    if (message < WM_KEYFIRST || message > WM_KEYLAST) return false;
    const bool virtual_key = message == WM_KEYDOWN || message == WM_KEYUP ||
        message == WM_SYSKEYDOWN || message == WM_SYSKEYUP;
    return composing || (virtual_key && key == VK_PROCESSKEY);
}
// Call once, before modeless dialogs, accelerators, and focus-navigation code.
// Returns true only after delivering the message to its original HWND.
[[nodiscard]] bool DispatchImeKeyboardMessage(MSG& message) noexcept;
bool IsControlShown(HWND control) noexcept;
void ShowControl(HWND control, bool visible);
void MoveWindowIfChanged(HWND control, int x, int y, int width, int height, BOOL repaint);
// Setting an unchanged scrollbar still repaints its non-client surface and can
// trigger WM_SIZE. Keep ordinary data refreshes out of the layout path.
bool SetScrollInfoIfChanged(HWND window, int bar, const SCROLLINFO& requested);

// Resolve a page's final visibility before touching any HWND. A control that
// belongs to both the old and new views is never hidden and shown again.
class VisibilityPlan {
public:
    void Set(HWND control, bool visible);
    void Apply() const;

private:
    std::vector<std::pair<HWND, bool>> controls_;
    std::unordered_map<HWND, std::size_t> indices_;
};

// WM_SETREDRAW(TRUE) can add WS_VISIBLE back to a hidden Win32 control.
// Suspend only controls that are actually visible, then restore/redraw only
// those same controls so background data refreshes cannot surface another page.
bool SuspendRedrawIfVisible(HWND control) noexcept;
void ResumeRedrawIfSuspended(HWND control, bool suspended,
                             bool invalidate = true) noexcept;

struct StableListRow {
    std::wstring text;
    LPARAM data = LB_ERR;
};

enum class StableListUpdate { unchanged, updated, failed };

// Single-selection LBS_NODATA list with positive, unique stable item IDs.
// Commit the mapping only after the native count succeeds. Same-size changes
// never resend LB_SETCOUNT. On failure retain the old mapping when possible,
// otherwise clear it so partially updated rows cannot resolve to an item.
[[nodiscard]] StableListUpdate ApplyVirtualListProjectionChecked(
    HWND list, std::vector<int>& current_ids, std::vector<int> next_ids);

// Single-selection string listboxes only. Plans retained rows before disabling
// redraw; no C++ allocations occur during native edits. Native edit failure
// restores old contents where possible and clears selection; preflight failure
// leaves the original control untouched.
// Callers must commit their new projection/cache only after a non-failed result.
[[nodiscard]] StableListUpdate ApplyStableListRowsChecked(
    HWND list, const std::vector<StableListRow>& rows);
// Legacy "changed" result; false is NOT a success indication. New callers
// should use the checked API above, especially when storing a row projection.
bool ApplyStableListRows(HWND list, const std::vector<StableListRow>& rows);
LRESULT FindStableListRow(HWND list, LPARAM data);
// Append a coalesced log batch without stealing a reader's scroll position.
// Follow new rows only when the old last row was visible; trim oldest rows
// while preserving a still-retained selection and top row.
bool AppendBoundedListRows(HWND list, const std::vector<StableListRow>& rows,
                           LRESULT maximum_rows = 1000);

// 统一搜索框键盘导航：↑/↓/PageUp/PageDown 切换关联列表并触发选中通知，
// Esc 清空非空搜索词，Enter 可选触发默认操作按钮（输入法组字期间自动放行）。
bool HandleSearchEditNavigation(HWND edit, HWND list, WPARAM vk,
                                HWND default_button = nullptr) noexcept;

} // namespace isaac_lens::controller::ui
