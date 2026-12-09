#include "ui_helpers.h"
#include "ui_types.h"

#include <imm.h>

#pragma comment(lib, "Imm32.lib")

#include <algorithm>
#include <cwchar>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::ui {

namespace {

bool ReadListRow(HWND list, LRESULT index, StableListRow& row) {
    const LRESULT length = SendMessageW(
        list, LB_GETTEXTLEN, static_cast<WPARAM>(index), 0);
    if (length < 0 || length >= (std::numeric_limits<int>::max)()) return false;
    row.text.resize(static_cast<std::size_t>(length) + 1);
    if (SendMessageW(list, LB_GETTEXT, static_cast<WPARAM>(index),
                     reinterpret_cast<LPARAM>(row.text.data())) != length) {
        return false;
    }
    row.text.resize(static_cast<std::size_t>(length));
    row.data = SendMessageW(list, LB_GETITEMDATA, static_cast<WPARAM>(index), 0);
    return true; // LB_ERR is also the valid sentinel for non-actionable rows.
}

bool SameRow(const StableListRow& left, const StableListRow& right) {
    return left.data == right.data && left.text == right.text;
}

bool SameIdentity(const StableListRow& left, const StableListRow& right) {
    if (right.data != LB_ERR) return left.data == right.data;
    return left.data == LB_ERR && left.text == right.text;
}

constexpr std::size_t kNoRow = (std::numeric_limits<std::size_t>::max)();
struct RowKey {
    std::wstring_view text;
    LPARAM data;
    bool operator==(const RowKey& other) const noexcept {
        return data == other.data && text == other.text;
    }
};
struct RowHash {
    std::size_t operator()(const RowKey& key) const noexcept {
        return std::hash<std::wstring_view>{}(key.text) ^
            (std::hash<LPARAM>{}(key.data) + 0x9e3779b9u);
    }
};
struct RowOccurrences {
    std::vector<std::size_t> indices;
    std::size_t used = 0;
};
struct RowPlan {
    std::vector<std::size_t> source;
    std::vector<bool> keep_old, keep_new;
};

RowPlan PlanRows(const std::vector<StableListRow>& before,
                 const std::vector<StableListRow>& after) {
    // Views point into the immutable snapshot; neither strings nor vectors
    // are shifted/copied for each edit. Duplicate full rows consume distinct
    // old occurrences in order, rather than accidentally retaining one twice.
    std::unordered_map<RowKey, RowOccurrences, RowHash> occurrences;
    occurrences.reserve(before.size());
    for (std::size_t i = 0; i < before.size(); ++i)
        occurrences[{before[i].text, before[i].data}].indices.push_back(i);
    RowPlan plan{{}, std::vector<bool>(before.size()), std::vector<bool>(after.size())};
    plan.source.assign(after.size(), kNoRow);
    std::vector<std::size_t> tails, previous(after.size(), kNoRow);
    tails.reserve((std::min)(before.size(), after.size()));
    for (std::size_t i = 0; i < after.size(); ++i) {
        const auto found = occurrences.find({after[i].text, after[i].data});
        if (found == occurrences.end()) continue;
        auto& matches = found->second;
        if (matches.used == matches.indices.size()) continue;
        plan.source[i] = matches.indices[matches.used++];
        const auto tail = std::lower_bound(tails.begin(), tails.end(), plan.source[i],
            [&](std::size_t target, std::size_t source) { return plan.source[target] < source; });
        const auto length = static_cast<std::size_t>(tail - tails.begin());
        if (length != 0) previous[i] = tails[length - 1];
        if (tail == tails.end()) tails.push_back(i);
        else *tail = i;
    }
    // The increasing anchors can stay in the native list without moving.
    // For the usual unique item identities this is a longest common subsequence.
    for (std::size_t i = tails.empty() ? kNoRow : tails.back();
         i != kNoRow; i = previous[i]) {
        plan.keep_new[i] = true;
        plan.keep_old[plan.source[i]] = true;
    }
    return plan;
}

LRESULT ProjectPosition(LRESULT old_index, const std::vector<StableListRow>& before,
                        const std::vector<StableListRow>& after, const RowPlan& plan) {
    if (old_index < 0 || static_cast<std::size_t>(old_index) >= before.size()) return LB_ERR;
    const auto index = static_cast<std::size_t>(old_index);
    for (std::size_t i = 0; i < after.size(); ++i)
        if (plan.source[i] == index) return static_cast<LRESULT>(i);
    // A changed label can still represent the same item. Preserve duplicate
    // identity occurrence where possible, not just the first matching ID.
    std::size_t occurrence = 0;
    for (std::size_t i = 0; i < index; ++i)
        if (SameIdentity(before[i], before[index])) ++occurrence;
    LRESULT first = LB_ERR;
    for (std::size_t i = 0; i < after.size(); ++i) {
        if (!SameIdentity(after[i], before[index])) continue;
        if (first == LB_ERR) first = static_cast<LRESULT>(i);
        if (occurrence-- == 0) return static_cast<LRESULT>(i);
    }
    return first;
}

struct ListRedrawScope {
    HWND list;
    bool suspended;
    explicit ListRedrawScope(HWND control) noexcept
        : list(control), suspended(SuspendRedrawIfVisible(control)) {}
    ~ListRedrawScope() { ResumeRedrawIfSuspended(list, suspended); }
};

bool InsertListRow(HWND list, std::size_t index, const StableListRow& row) noexcept {
    const LRESULT inserted = SendMessageW(list, LB_INSERTSTRING, index,
        reinterpret_cast<LPARAM>(row.text.c_str()));
    return inserted == static_cast<LRESULT>(index) &&
        SendMessageW(list, LB_SETITEMDATA, index, row.data) != LB_ERR;
}

void RestoreListRows(HWND list, const std::vector<StableListRow>& before,
                     LRESULT top) noexcept {
    // Exceptional path only. If the native control cannot even restore the
    // snapshot, leave it empty/non-selected rather than exposing partial rows.
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    bool restored = SendMessageW(list, LB_GETCOUNT, 0, 0) == 0;
    for (std::size_t i = 0; restored && i < before.size(); ++i)
        restored = InsertListRow(list, i, before[i]);
    if (!restored) SendMessageW(list, LB_RESETCONTENT, 0, 0);
    SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
    if (restored && top >= 0 && static_cast<std::size_t>(top) < before.size())
        SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
}

} // namespace

void SetText(HWND control, const std::wstring& text) {
    if (control == nullptr) return;
    const int length = GetWindowTextLengthW(control);
    if (length == static_cast<int>(text.size())) {
        std::vector<wchar_t> current(static_cast<std::size_t>(length) + 1, L'\0');
        GetWindowTextW(control, current.data(), static_cast<int>(current.size()));
        if (text == current.data()) return;
    }
    wchar_t class_name[32]{};
    const bool is_static = GetClassNameW(control, class_name, 32) != 0 &&
        _wcsicmp(class_name, L"STATIC") == 0;
    const bool is_owner_draw_button = _wcsicmp(class_name, L"BUTTON") == 0 &&
        (GetWindowLongPtrW(control, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW;
    const bool plain_static = is_static &&
        (GetWindowLongPtrW(control, GWL_STYLE) & SS_TYPEMASK) != SS_OWNERDRAW;
    // A plain STATIC can paint immediately inside WM_SETTEXT. Keep the old
    // text on screen until the complete new text/background is painted, rather
    // than exposing its native erase pass during a command/result update.
    const bool suspended = plain_static && SuspendRedrawIfVisible(control);
    SetWindowTextW(control, text.c_str());
    ResumeRedrawIfSuspended(control, suspended);
    if (((is_static && !plain_static) || is_owner_draw_button) && IsWindowVisible(control)) {
        InvalidateRect(control, nullptr, FALSE);
    }
}

void SetControlEnabled(HWND control, bool enabled) {
    if (control == nullptr) return;
    if ((IsWindowEnabled(control) != FALSE) == enabled) return;
    EnableWindow(control, enabled ? TRUE : FALSE);
    if (IsWindowVisible(control)) {
        InvalidateRect(control, nullptr, FALSE);
    }
}

bool IsImeComposing(HWND control) noexcept {
    if (control == nullptr) return false;
    const HIMC context = ImmGetContext(control);
    if (context == nullptr) return false;
    const bool composing = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0) > 0;
    ImmReleaseContext(control, context);
    return composing;
}

bool DispatchImeKeyboardMessage(MSG& message) noexcept {
    // Do not inspect IMM state for polling, paint, mouse, or IME lifecycle
    // messages. Those must keep their normal delivery/order.
    if (message.message < WM_KEYFIRST || message.message > WM_KEYLAST ||
        message.hwnd == nullptr || !IsWindow(message.hwnd)) return false;
    if (!ImeOwnsKeyboardMessage(message.message, message.wParam,
                               IsImeComposing(message.hwnd))) return false;
    TranslateMessage(&message);
    DispatchMessageW(&message);
    return true;
}

namespace {

bool IsGroupPanelControlId(int control_id) noexcept {
    switch (control_id) {
    case id_nav_group:
    case id_search_group:
    case id_owned_group:
    case id_info_group:
    case id_rec_group:
    case id_log_group:
    case id_modifier_items_group:
    case id_modifier_values_group:
    case id_room_group:
    case id_enemy_group:
    case id_pocket_group:
        return true;
    default:
        return false;
    }
}

void InvalidateBackingSurfaces(HWND parent, HWND changed_child,
                               const RECT& parent_rect) noexcept {
    if (parent == nullptr || !IsWindowVisible(parent) || IsRectEmpty(&parent_rect)) return;
    InvalidateRect(parent, &parent_rect, FALSE);
    for (HWND sibling = GetWindow(parent, GW_CHILD);
         sibling != nullptr;
         sibling = GetWindow(sibling, GW_HWNDNEXT)) {
        if (sibling == changed_child ||
            (GetWindowLongPtrW(sibling, GWL_STYLE) & WS_VISIBLE) == 0) continue;
        if (!IsGroupPanelControlId(GetDlgCtrlID(sibling))) continue;
        RECT group_rc{};
        if (!GetWindowRect(sibling, &group_rc)) continue;
        MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&group_rc), 2);
        RECT overlap{};
        if (IntersectRect(&overlap, &parent_rect, &group_rc)) {
            OffsetRect(&overlap, -group_rc.left, -group_rc.top);
            InvalidateRect(sibling, &overlap, FALSE);
        }
    }
}

} // namespace

bool IsControlShown(HWND control) noexcept {
    return control != nullptr &&
        (GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0;
}

void ShowControl(HWND control, bool visible) {
    if (control == nullptr || IsControlShown(control) == visible) return;
    const HWND parent = GetParent(control);
    RECT old_rect{};
    const bool had_old_rect = !visible && parent != nullptr &&
        GetWindowRect(control, &old_rect) != FALSE;
    if (had_old_rect) {
        MapWindowPoints(HWND_DESKTOP, parent, reinterpret_cast<POINT*>(&old_rect), 2);
    }
    ShowWindow(control, visible ? SW_SHOWNA : SW_HIDE);
    if (visible) {
        RedrawWindow(control, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_FRAME | RDW_ALLCHILDREN);
    } else if (had_old_rect) {
        InvalidateBackingSurfaces(parent, control, old_rect);
    }
}

void VisibilityPlan::Set(HWND control, bool visible) {
    if (control == nullptr) return;
    const auto [it, inserted] = indices_.emplace(control, controls_.size());
    if (inserted) controls_.emplace_back(control, visible);
    else controls_[it->second].second = visible;
}

void VisibilityPlan::Apply() const {
    // Hide only controls absent from the destination, then reveal newcomers.
    // Retained controls never pass through an empty frame or lose input focus.
    for (const auto& [control, visible] : controls_) {
        if (!visible) ShowControl(control, false);
    }
    for (const auto& [control, visible] : controls_) {
        if (visible) ShowControl(control, true);
    }
}

bool SuspendRedrawIfVisible(HWND control) noexcept {
    if (control == nullptr || IsWindowVisible(control) == FALSE) return false;
    SendMessageW(control, WM_SETREDRAW, FALSE, 0);
    return true;
}

void ResumeRedrawIfSuspended(HWND control, bool suspended,
                             bool invalidate) noexcept {
    if (control == nullptr || !suspended) return;
    SendMessageW(control, WM_SETREDRAW, TRUE, 0);
    if (invalidate) {
        RedrawWindow(control, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

void MoveWindowIfChanged(HWND control, int x, int y, int width, int height, BOOL repaint) {
    if (control == nullptr) return;
    constexpr wchar_t kRequestedDropHeight[] = L"IsaacLens.Layout.RequestedDropHeight";
    constexpr wchar_t kActualDropHeight[] = L"IsaacLens.Layout.ActualDropHeight";
    wchar_t class_name[32]{};
    const bool drop_combo = GetClassNameW(control, class_name, 32) != 0 &&
        _wcsicmp(class_name, L"COMBOBOX") == 0 &&
        (GetWindowLongPtrW(control, GWL_STYLE) & 3) != CBS_SIMPLE;
    const HWND parent = GetParent(control);
    RECT current{};
    const bool had_old_rect = GetWindowRect(control, &current) != FALSE;
    if (had_old_rect) {
        MapWindowPoints(HWND_DESKTOP, parent,
                        reinterpret_cast<POINT*>(&current), 2);
        if (current.left == x && current.top == y && current.right - current.left == width) {
            if (current.bottom - current.top == height) return;
            // The visible combo HWND excludes its popup; MoveWindow receives
            // a combined height that Win32 rounds to whole dropdown rows.
            RECT dropped{};
            if (drop_combo && SendMessageW(control, CB_GETDROPPEDCONTROLRECT, 0,
                reinterpret_cast<LPARAM>(&dropped)) != 0 &&
                reinterpret_cast<INT_PTR>(GetPropW(control, kRequestedDropHeight)) == height &&
                reinterpret_cast<INT_PTR>(GetPropW(control, kActualDropHeight)) == dropped.bottom - dropped.top)
                return;
        }
    }
    // MoveWindow(..., FALSE) avoids synchronous per-child paint storms, while
    // explicit backing-surface + RDW_FRAME invalidation ensures vacated parent
    // and group-box pixels plus dark non-client borders always repaint cleanly.
    MoveWindow(control, x, y, width, height, FALSE);
    if (drop_combo) {
        RECT dropped{};
        if (SendMessageW(control, CB_GETDROPPEDCONTROLRECT, 0,
            reinterpret_cast<LPARAM>(&dropped)) != 0) {
            SetPropW(control, kRequestedDropHeight, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(height)));
            SetPropW(control, kActualDropHeight,
                reinterpret_cast<HANDLE>(static_cast<INT_PTR>(dropped.bottom - dropped.top)));
        }
    }
    if (repaint && IsControlShown(control)) {
        if (had_old_rect && parent != nullptr) {
            InvalidateBackingSurfaces(parent, control, current);
        }
        RedrawWindow(control, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE | RDW_FRAME | RDW_ALLCHILDREN);
    }
}

bool SetScrollInfoIfChanged(HWND window, int bar, const SCROLLINFO& requested) {
    if (window == nullptr) return false;
    SCROLLINFO current{sizeof(current), SIF_RANGE | SIF_PAGE | SIF_POS};
    const bool has_current = GetScrollInfo(window, bar, &current) != FALSE;
    SCROLLINFO next = requested;
    // Win32 clamps page size to the range and position to the last scrollable
    // page. Compare that effective value, not the oversized viewport requested
    // by a short document, or the hidden scrollbar is reset on every layout.
    if ((next.fMask & SIF_RANGE) != 0 || has_current) {
        const int minimum = (next.fMask & SIF_RANGE) != 0 ? next.nMin : current.nMin;
        const int maximum = (next.fMask & SIF_RANGE) != 0 ? next.nMax : current.nMax;
        const auto range = std::max<std::int64_t>(0,
            static_cast<std::int64_t>(maximum) - minimum + 1);
        if ((next.fMask & SIF_PAGE) != 0)
            next.nPage = static_cast<UINT>(std::min<std::int64_t>(next.nPage, range));
        if ((next.fMask & SIF_POS) != 0 &&
            ((next.fMask & SIF_PAGE) != 0 || has_current)) {
            const UINT page = (next.fMask & SIF_PAGE) != 0 ? next.nPage : current.nPage;
            const auto last = std::max<std::int64_t>(minimum,
                static_cast<std::int64_t>(maximum) - (page > 0 ? page - 1 : 0));
            next.nPos = static_cast<int>(std::clamp<std::int64_t>(
                next.nPos, minimum, last));
        }
    }
    if (has_current &&
        ((next.fMask & SIF_RANGE) == 0 ||
         (current.nMin == next.nMin && current.nMax == next.nMax)) &&
        ((next.fMask & SIF_PAGE) == 0 || current.nPage == next.nPage) &&
        ((next.fMask & SIF_POS) == 0 || current.nPos == next.nPos))
        return false;
    SetScrollInfo(window, bar, &next, TRUE);
    return true;
}

LRESULT FindStableListRow(HWND list, LPARAM data) {
    if (list == nullptr) return LB_ERR;
    const LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    if (count == LB_ERR) return LB_ERR;
    for (LRESULT index = 0; index < count; ++index) {
        if (SendMessageW(list, LB_GETITEMDATA,
                         static_cast<WPARAM>(index), 0) == data) {
            return index;
        }
    }
    return LB_ERR;
}

StableListUpdate ApplyVirtualListProjectionChecked(
    HWND list, std::vector<int>& current_ids, std::vector<int> next_ids) {
    if (!list || !IsWindow(list) || next_ids.size() >
        static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        return StableListUpdate::failed;
    const auto style = GetWindowLongPtrW(list, GWL_STYLE);
    if ((style & (LBS_NODATA | LBS_OWNERDRAWFIXED)) != (LBS_NODATA | LBS_OWNERDRAWFIXED) ||
        (style & (LBS_SORT | LBS_HASSTRINGS | LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 ||
        std::any_of(next_ids.begin(), next_ids.end(), [](int id) { return id <= 0; }))
        return StableListUpdate::failed;
    const LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    if (count < 0) return StableListUpdate::failed;
    if (current_ids == next_ids && static_cast<std::size_t>(count) == next_ids.size())
        return StableListUpdate::unchanged;
    const LRESULT selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const LRESULT top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    const bool old_mapping_valid = static_cast<std::size_t>(count) == current_ids.size();
    const auto identity = [&](LRESULT row) {
        return old_mapping_valid && row >= 0 && static_cast<std::size_t>(row) < current_ids.size()
            ? current_ids[static_cast<std::size_t>(row)] : 0;
    };
    const auto row_for_id = [&](int id) -> LRESULT {
        if (id <= 0) return LB_ERR;
        const auto found = std::find(next_ids.begin(), next_ids.end(), id);
        return found == next_ids.end() ? LB_ERR : std::distance(next_ids.begin(), found);
    };
    const LRESULT next_selected = row_for_id(identity(selected));
    LRESULT next_top = row_for_id(identity(top));
    if (next_top == LB_ERR && !next_ids.empty())
        next_top = std::clamp<LRESULT>(old_mapping_valid ? top : 0, 0,
            static_cast<LRESULT>(next_ids.size() - 1));
    // All planning/allocation precedes this scope. No callbacks or C++ string
    // construction may leave the control suspended after its count changes.
    ListRedrawScope redraw(list);
    if (static_cast<std::size_t>(count) != next_ids.size()) {
        const LRESULT result = SendMessageW(list, LB_SETCOUNT, next_ids.size(), 0);
        const LRESULT actual = SendMessageW(list, LB_GETCOUNT, 0, 0);
        if (result == LB_ERR || result == LB_ERRSPACE ||
            actual != static_cast<LRESULT>(next_ids.size())) {
            if (actual != count) SendMessageW(list, LB_SETCOUNT, static_cast<WPARAM>(count), 0);
            if (old_mapping_valid && SendMessageW(list, LB_GETCOUNT, 0, 0) == count) {
                SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(selected), 0);
                if (top >= 0 && count > 0) SendMessageW(list, LB_SETTOPINDEX, top, 0);
            } else {
                // If even rollback is rejected, an empty projection makes
                // every residual native row non-actionable for all readers.
                SendMessageW(list, LB_SETCOUNT, 0, 0);
                current_ids.clear();
                SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
            }
            return StableListUpdate::failed;
        }
    }
    current_ids.swap(next_ids); // noexcept; the native count is now confirmed.
    SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(next_selected), 0);
    if (next_top != LB_ERR) SendMessageW(list, LB_SETTOPINDEX, next_top, 0);
    return StableListUpdate::updated;
}

StableListUpdate ApplyStableListRowsChecked(HWND list, const std::vector<StableListRow>& rows) {
    const auto style = GetWindowLongPtrW(list, GWL_STYLE);
    if (list == nullptr || !IsWindow(list) ||
        rows.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()) ||
        (style & (LBS_NODATA | LBS_MULTIPLESEL | LBS_EXTENDEDSEL)) != 0 ||
        ((style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) != 0 &&
            (style & LBS_HASSTRINGS) == 0))
        return StableListUpdate::failed;
    for (const auto& row : rows)
        if (row.text.size() >= static_cast<std::size_t>((std::numeric_limits<int>::max)()) ||
            row.text.find(L'\0') != std::wstring::npos) return StableListUpdate::failed;
    const LRESULT original_count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    if (original_count < 0) return StableListUpdate::failed;
    std::vector<StableListRow> current_rows;
    RowPlan plan;
    // All allocations (including the diff) finish before WM_SETREDRAW(FALSE).
    // Allocation/read failures leave the original native contents untouched.
    try {
        current_rows.resize(static_cast<std::size_t>(original_count));
        for (LRESULT i = 0; i < original_count; ++i)
            if (!ReadListRow(list, i, current_rows[static_cast<std::size_t>(i)]))
                return StableListUpdate::failed;
        if (current_rows.size() == rows.size() &&
            std::equal(current_rows.begin(), current_rows.end(), rows.begin(), SameRow))
            return StableListUpdate::unchanged;
        plan = PlanRows(current_rows, rows);
    } catch (const std::bad_alloc&) {
        return StableListUpdate::failed;
    } catch (const std::length_error&) {
        return StableListUpdate::failed;
    }
    const LRESULT selected_index = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const LRESULT top_index = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    const LRESULT selected = ProjectPosition(selected_index, current_rows, rows, plan);
    LRESULT top = ProjectPosition(top_index, current_rows, rows, plan);
    if (top == LB_ERR && !rows.empty() && top_index >= 0)
        top = (std::min)(top_index, static_cast<LRESULT>(rows.size() - 1));
    ListRedrawScope redraw(list);
    LRESULT remaining = original_count;
    bool applied = true;
    // Reverse deletions keep the old indices valid. Forward insertions then
    // fill only gaps between anchors: adding one row never rewrites the rest.
    for (std::size_t i = current_rows.size(); applied && i > 0; --i) {
        if (!plan.keep_old[i - 1]) {
            --remaining;
            applied = SendMessageW(list, LB_DELETESTRING, i - 1, 0) == remaining;
        }
    }
    for (std::size_t i = 0; applied && i < rows.size(); ++i)
        if (!plan.keep_new[i]) applied = InsertListRow(list, i, rows[i]);
    applied = applied && SendMessageW(list, LB_GETCOUNT, 0, 0) ==
        static_cast<LRESULT>(rows.size());
    if (!applied) {
        RestoreListRows(list, current_rows, top_index);
        return StableListUpdate::failed;
    }
    SendMessageW(list, LB_SETCURSEL, selected == LB_ERR ? static_cast<WPARAM>(-1)
        : static_cast<WPARAM>(selected), 0);
    if (top != LB_ERR) SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
    return StableListUpdate::updated;
}

bool ApplyStableListRows(HWND list, const std::vector<StableListRow>& rows) {
    return ApplyStableListRowsChecked(list, rows) == StableListUpdate::updated;
}

bool AppendBoundedListRows(HWND list, const std::vector<StableListRow>& rows,
                           LRESULT maximum_rows) {
    if (list == nullptr || rows.empty() || maximum_rows < 1) return false;
    const LRESULT before_count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    if (before_count == LB_ERR) return false;
    const LRESULT before_top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    const LRESULT before_selected = SendMessageW(list, LB_GETCURSEL, 0, 0);
    RECT client{}, last_row{};
    GetClientRect(list, &client);
    // Checking the last row's rectangle also handles a partly visible bottom
    // row; comparing only LB_GETTOPINDEX with count-1 does not.
    const bool follow = before_count == 0 || (before_top >= before_count - 1) ||
        (SendMessageW(list, LB_GETITEMRECT, static_cast<WPARAM>(before_count - 1),
            reinterpret_cast<LPARAM>(&last_row)) != LB_ERR &&
         last_row.top < client.bottom && last_row.bottom > client.top);
    const bool suspended = SuspendRedrawIfVisible(list);
    bool appended = false;
    for (const auto& row : rows) {
        const LRESULT index = SendMessageW(list, LB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(row.text.c_str()));
        if (index == LB_ERR || index == LB_ERRSPACE) continue;
        SendMessageW(list, LB_SETITEMDATA, static_cast<WPARAM>(index), row.data);
        appended = true;
    }
    LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    LRESULT removed = 0;
    while (count > maximum_rows) {
        if (SendMessageW(list, LB_DELETESTRING, 0, 0) == LB_ERR) break;
        --count;
        ++removed;
    }
    // Deleting the selected oldest row must not silently select a new entry.
    const LRESULT selected = before_selected >= removed
        ? before_selected - removed : LB_ERR;
    SendMessageW(list, LB_SETCURSEL, selected == LB_ERR ? static_cast<WPARAM>(-1)
        : static_cast<WPARAM>(selected), 0);
    if (count > 0) {
        const LRESULT top = follow ? count - 1 : std::clamp<LRESULT>(
            before_top - removed, 0, count - 1);
        SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
    }
    ResumeRedrawIfSuspended(list, suspended, appended || removed != 0);
    return appended;
}

bool HandleSearchEditNavigation(HWND edit, HWND list, WPARAM vk,
                                HWND default_button) noexcept {
    if (edit == nullptr || !IsWindow(edit) || IsImeComposing(edit)) return false;
    if (vk == VK_ESCAPE) {
        if (GetWindowTextLengthW(edit) > 0) {
            SetWindowTextW(edit, L"");
            return true;
        }
        return false;
    }
    if (vk == VK_RETURN) {
        if (default_button != nullptr && IsWindow(default_button) &&
            IsWindowEnabled(default_button)) {
            SendMessageW(default_button, BM_CLICK, 0, 0);
            return true;
        }
        return false;
    }
    if (vk != VK_DOWN && vk != VK_UP && vk != VK_NEXT && vk != VK_PRIOR) return false;
    if (list == nullptr || !IsWindow(list)) return false;
    const LRESULT count = SendMessageW(list, LB_GETCOUNT, 0, 0);
    if (count <= 0) return true;
    const LRESULT current = SendMessageW(list, LB_GETCURSEL, 0, 0);
    const LRESULT delta = vk == VK_DOWN ? 1 : vk == VK_UP ? -1 : vk == VK_NEXT ? 8 : -8;
    const LRESULT next = std::clamp<LRESULT>(
        current == LB_ERR ? 0 : current + delta, 0, count - 1);
    if (next != current) {
        SendMessageW(list, LB_SETCURSEL, static_cast<WPARAM>(next), 0);
        if (HWND parent = GetParent(list); parent != nullptr) {
            SendMessageW(parent, WM_COMMAND,
                         MAKEWPARAM(GetDlgCtrlID(list), LBN_SELCHANGE),
                         reinterpret_cast<LPARAM>(list));
        }
    }
    return true;
}

} // namespace isaac_lens::controller::ui
