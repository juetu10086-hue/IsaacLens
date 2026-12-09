#include <Windows.h>
#include <CommCtrl.h>
#include <algorithm>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <vector>
#include "ui_helpers.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct CountProbe {
    int counts = 0, redraws = 0;
    bool fail_once = false, persistent = false, partial = false, false_success = false;
    LRESULT failure = LB_ERRSPACE;
};
LRESULT CALLBACK ProbeProc(HWND window, UINT message, WPARAM wp, LPARAM lp,
                          UINT_PTR, DWORD_PTR reference) {
    auto& probe = *reinterpret_cast<CountProbe*>(reference);
    if (message == WM_SETREDRAW) ++probe.redraws;
    if (message == LB_SETCOUNT) {
        ++probe.counts;
        if (probe.fail_once || probe.persistent) {
            probe.fail_once = false;
            if (probe.partial) DefSubclassProc(window, message, wp / 2, lp);
            return probe.false_success ? 0 : probe.failure;
        }
    }
    return DefSubclassProc(window, message, wp, lp);
}
struct VirtualList {
    HWND window = CreateWindowExW(0, L"LISTBOX", nullptr,
        WS_POPUP | WS_VSCROLL | LBS_NODATA | LBS_OWNERDRAWFIXED | LBS_NOINTEGRALHEIGHT,
        0, 0, 240, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    std::vector<int> ids = std::vector<int>(24);
    CountProbe probe;
    VirtualList() {
        Require(window != nullptr, "Cannot create hidden virtual list");
        std::iota(ids.begin(), ids.end(), 100);
        Require(SendMessageW(window, LB_SETCOUNT, ids.size(), 0) == 0, "Cannot seed list count");
        SendMessageW(window, LB_SETCURSEL, 8, 0);
        SendMessageW(window, LB_SETTOPINDEX, 5, 0);
        Require(SetWindowSubclass(window, ProbeProc, 6601,
            reinterpret_cast<DWORD_PTR>(&probe)) != FALSE, "Cannot install count probe");
    }
    ~VirtualList() {
        RemoveWindowSubclass(window, ProbeProc, 6601);
        DestroyWindow(window);
    }
    LRESULT Count() const { return SendMessageW(window, LB_GETCOUNT, 0, 0); }
    LRESULT Selected() const { return SendMessageW(window, LB_GETCURSEL, 0, 0); }
    LRESULT Top() const { return SendMessageW(window, LB_GETTOPINDEX, 0, 0); }
};
std::vector<int> MoreIds() {
    std::vector<int> ids(30);
    std::iota(ids.begin(), ids.end(), 100);
    return ids;
}
} // namespace

void RunVirtualListNativeContract() {
    VirtualList list;
    list.probe.fail_once = true;
    const auto result = SendMessageW(list.window, LB_SETCOUNT, 30, 0);
    Require(result == LB_ERRSPACE && list.Count() == 24 && list.Selected() == 8,
            "Native count refusal changed the existing row count or selection");
    std::cout << "Native refusal: result=" << result << ", rows=" << list.Count()
              << ", selected=" << list.Selected() << "\n";
    list.probe.counts = 0;
    for (int i = 0; i < 10; ++i) SendMessageW(list.window, LB_SETCOUNT, 24, 0);
    Require(list.probe.counts == 10, "Unexpected native same-size message count");
    std::cout << "Unconditional count path: 10 same-size requests, 10 native count calls\n";
}

#ifndef ISAACLENS_NATIVE_LIST_CONTRACT_ONLY
void RunVirtualListProjectionRegressions() {
    using ui::ApplyVirtualListProjectionChecked;
    using ui::StableListUpdate;
    {
        VirtualList list;
        auto next = list.ids;
        std::rotate(next.begin(), next.begin() + 4, next.end());
        const auto expected = next;
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, std::move(next)) ==
            StableListUpdate::updated, "Cannot reorder virtual projection");
        Require(list.ids == expected && list.Count() == 24 && list.Selected() == 4 && list.Top() == 1,
                "Reorder lost selected/top item identity");
        for (int i = 0; i < 10; ++i) {
            auto reordered = list.ids;
            std::rotate(reordered.begin(), reordered.begin() + 1, reordered.end());
            Require(ApplyVirtualListProjectionChecked(list.window, list.ids, std::move(reordered)) ==
                StableListUpdate::updated, "Same-size update was rejected");
        }
        Require(list.probe.counts == 0, "Same-size projection reset native row count");
        Require(list.probe.redraws == 0 && !IsWindowVisible(list.window) &&
            (GetWindowLongPtrW(list.window, GWL_STYLE) & WS_VISIBLE) == 0,
                "Hidden catalogue was revealed by a background update");
        const auto selected = list.Selected(), top = list.Top();
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, list.ids) ==
            StableListUpdate::unchanged && list.Selected() == selected && list.Top() == top &&
            list.probe.counts == 0, "Identical projection touched native contents");
        std::cout << "10 same-size projection changes: zero LB_SETCOUNT calls\n";
    }
    for (const auto failure : {static_cast<LRESULT>(LB_ERR), static_cast<LRESULT>(LB_ERRSPACE)}) {
        VirtualList list;
        const auto before = list.ids;
        list.probe.fail_once = true;
        list.probe.failure = failure;
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::failed, "Native refusal was reported as success");
        Require(list.ids == before && list.Count() == 24 && list.Selected() == 8 && list.Top() == 5,
                "Native refusal published new IDs over old rows");
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::updated && list.ids == MoreIds() && list.Count() == 30 &&
            list.Selected() == 8 && list.Top() == 5, "Same request could not recover after native refusal");
    }
    for (bool false_success : {false, true}) {
        VirtualList list;
        const auto before = list.ids;
        list.probe.fail_once = true;
        list.probe.partial = true;
        list.probe.false_success = false_success;
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::failed && list.ids == before && list.Count() == 24 &&
            list.Selected() == 8 && list.Top() == 5,
                "Partial native update or mismatched success did not restore old rows");
    }
    {
        VirtualList list;
        list.probe.persistent = list.probe.partial = true;
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::failed && list.ids.empty() && list.Selected() == LB_ERR,
                "Failed rollback left partial rows mapped to actionable items");
        list.probe.persistent = false;
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::updated && list.Count() == 30 && list.Selected() == LB_ERR,
                "Catalogue did not recover from failed rollback");
    }
    {
        VirtualList list;
        list.ids.clear(); // Offline-data handoff invalidates old IDs.
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, MoreIds()) ==
            StableListUpdate::updated && list.Count() == 30 && list.Selected() == LB_ERR,
                "Offline-data handoff reused an old row's selection identity");
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, {100, 101, 102}) ==
            StableListUpdate::updated && list.Count() == 3 && list.Selected() == LB_ERR,
                "Shrinking list retained a missing selection");
        Require(ApplyVirtualListProjectionChecked(list.window, list.ids, {}) ==
            StableListUpdate::updated && list.ids.empty() && list.Count() == 0,
                "Empty result retained old rows");
    }
    {
        VirtualList list;
        const auto before = list.ids;
        for (const auto& ids : {std::vector<int>{0}, std::vector<int>{-1}})
            Require(ApplyVirtualListProjectionChecked(list.window, list.ids, ids) ==
                StableListUpdate::failed && list.ids == before && list.probe.counts == 0,
                    "Invalid projection changed the native list");
        Require(ApplyVirtualListProjectionChecked(nullptr, list.ids, MoreIds()) ==
            StableListUpdate::failed && list.ids == before, "Invalid HWND changed projection");
        HWND strings = CreateWindowExW(0, L"LISTBOX", nullptr, WS_POPUP,
            0, 0, 120, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(strings != nullptr, "Cannot create wrong-style fixture");
        const auto result = ApplyVirtualListProjectionChecked(strings, list.ids, MoreIds());
        DestroyWindow(strings);
        Require(result == StableListUpdate::failed && list.ids == before,
                "String list accepted a NODATA-only update");
    }
    std::cout << "Native failure, retry, rollback, identity, hidden-page and empty-result checks passed\n";
}
#endif
} // namespace isaac_lens::controller::tests

#ifdef ISAACLENS_NATIVE_LIST_CONTRACT_ONLY
int main() {
    try { isaac_lens::controller::tests::RunVirtualListNativeContract(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
