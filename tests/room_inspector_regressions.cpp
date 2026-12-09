#include <Windows.h>
#include <CommCtrl.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include "room_entity_inspector.h"
#include "encyclopedia_controller.h"
#include "item_library_controller.h"
#include "pickup_catalog.h"

using namespace isaac_lens::controller;
namespace {
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct ListProbe { bool refuse_insert = false; unsigned writes = 0; };
LRESULT CALLBACK Probe(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& probe = *reinterpret_cast<ListProbe*>(data);
    if (message == LB_INSERTSTRING || message == LB_DELETESTRING || message == LB_RESETCONTENT)
        ++probe.writes;
    if (message == LB_INSERTSTRING && probe.refuse_insert) {
        probe.refuse_insert = false;
        return LB_ERRSPACE;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, Probe, id);
    return DefSubclassProc(window, message, wp, lp);
}
struct Fixture {
    HWND owner = CreateWindowExW(0, L"STATIC", L"isolated inspector regression", WS_POPUP,
        -30000, -30000, 900, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    room_entity_inspector::Dialog dialog;
    ItemLibraryController items;
    EncyclopediaController encyclopedia;
    pickups::Catalog pickups;
    trinkets::Catalog trinkets;
    InventorySnapshot snapshot;
    room_entity_inspector::Reference reference;
    unsigned opens = 0;
    Fixture() {
        Require(owner != nullptr, "cannot create isolated owner");
        snapshot.active = true;
        snapshot.context_flags = isaac_lens::game_context_room_entities;
        snapshot.room_entities.push_back({10, 0, 0, 1});
        snapshot.room_entities.push_back({1000, 1, 0, 1});
        for (int id = 1; id <= 48; ++id) snapshot.room_entities.push_back({5, 300, id, 1});
        snapshot.total_room_entity_types = 50;
        snapshot.total_room_entities = 50;
        Catalog(false);
    }
    ~Fixture() { dialog.Close(); DestroyWindow(owner); }
    void Catalog(bool replacement) {
        std::vector<PocketEntry> entries;
        for (int id = replacement ? 2 : 1; id <= (replacement ? 49 : 48); ++id) {
            PocketEntry entry;
            entry.id = id;
            entry.name = (replacement ? L"更新卡牌" : L"原始卡牌") + std::to_wstring(id);
            entries.push_back(std::move(entry));
        }
        Require(encyclopedia.UsePocketData(std::move(entries)) == 48, "catalog fixture incomplete");
    }
    HWND Show() {
        Require(dialog.Show(owner, snapshot, items, encyclopedia, pickups, trinkets, [] {},
            [&](const auto& opened) { reference = opened; ++opens; }), "cannot open production inspector");
        struct Search { HWND owner; HWND window = nullptr; } search{owner};
        EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM data) -> BOOL {
            auto& target = *reinterpret_cast<Search*>(data);
            wchar_t name[128]{};
            GetClassNameW(window, name, 128);
            if (GetWindow(window, GW_OWNER) == target.owner &&
                std::wstring(name) == L"IsaacLens.RoomEntityInspector") target.window = window;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        Require(search.window != nullptr, "isolated inspector HWND missing");
        ShowWindow(search.window, SW_HIDE);
        return search.window;
    }
    void Update() { dialog.Update(snapshot, items, encyclopedia, pickups, trinkets); }
};
void SelectCategory(HWND window, room_entity_inspector::Category category) {
    HWND filter = GetDlgItem(window, 1);
    SendMessageW(filter, CB_SETCURSEL, static_cast<WPARAM>(category), 0);
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(1, CBN_SELCHANGE), reinterpret_cast<LPARAM>(filter));
}
}
int main() try {
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_WIN95_CLASSES};
    Require(InitCommonControlsEx(&common) != FALSE, "common controls unavailable");
    Fixture fixture;
    HWND window = fixture.Show();
    Require(SendMessageW(GetDlgItem(window, 3), LB_GETCOUNT, 0, 0) == 50, "initial entities missing");
    SelectCategory(window, room_entity_inspector::Category::pickups);
    HWND list = GetDlgItem(window, 3);
    Require(SendMessageW(list, LB_GETCOUNT, 0, 0) == 48, "pickup filter wrong");
    SendMessageW(list, LB_SETCURSEL, 30, 0); // Stable entity 5.300.31.
    SendMessageW(list, LB_SETTOPINDEX, 20, 0);
    const auto before_top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    fixture.dialog.Close();
    // Same entity packet, same catalog size, but a different name/index mapping.
    fixture.Catalog(true);
    window = fixture.Show();
    list = GetDlgItem(window, 3);
    Require(SendMessageW(GetDlgItem(window, 1), CB_GETCURSEL, 0, 0) == 2 &&
        SendMessageW(list, LB_GETCOUNT, 0, 0) == 48, "reopened filter disagrees with rows");
    Require(SendMessageW(list, LB_GETCURSEL, 0, 0) == 30 &&
        SendMessageW(list, LB_GETTOPINDEX, 0, 0) == before_top, "reopen lost selection or scroll identity");
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(3, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(4, BN_CLICKED), 0);
    Require(fixture.opens == 1 && fixture.reference.kind == room_entity_inspector::ReferenceKind::pocket &&
        fixture.reference.id == 31 && fixture.reference.database_index == 29,
        "reopen used a stale catalog reference");
    ListProbe probe;
    Require(SetWindowSubclass(list, Probe, 1, reinterpret_cast<DWORD_PTR>(&probe)) != FALSE, "probe unavailable");
    for (int i = 0; i < 1000; ++i) fixture.Update();
    Require(probe.writes == 0, "identical snapshots rewrite inspector list");
    // Refused insertion must not leave stale list rows actionable; retrying the
    // same packet must recover instead of treating its signature as committed.
    probe.refuse_insert = true;
    fixture.snapshot.room_entities.back().count = 2;
    fixture.snapshot.total_room_entities = 51;
    fixture.Update();
    Require(!IsWindowEnabled(GetDlgItem(window, 4)), "failed list retained actionable stale reference");
    const auto previous_opens = fixture.opens;
    SendMessageW(window, WM_COMMAND, MAKEWPARAM(4, BN_CLICKED), 0);
    Require(fixture.opens == previous_opens, "failed list opened a stale reference");
    fixture.Update();
    Require(IsWindowEnabled(GetDlgItem(window, 4)), "identical packet did not recover failed list");
    fixture.dialog.Reset();
    Require(SendMessageW(list, LB_GETCOUNT, 0, 0) == 0 && !IsWindowEnabled(GetDlgItem(window, 4)),
        "reset retained actionable entities");
    fixture.dialog.Close();
    fixture.snapshot.active = false;
    window = fixture.Show();
    Require(SendMessageW(GetDlgItem(window, 3), LB_GETCOUNT, 0, 0) == 0 &&
        !IsWindowEnabled(GetDlgItem(window, 4)), "inactive reopen resurrected stale entities");
    std::cout << "inspector_lifecycle_cases=6 identical_snapshot_updates=1000 list_writes=0\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "[FAIL] " << error.what() << '\n';
    return 1;
}
