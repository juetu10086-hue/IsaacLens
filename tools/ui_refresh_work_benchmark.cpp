#include <Windows.h>
#include <CommCtrl.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "room_entity_inspector.h"
#include "encyclopedia_controller.h"
#include "item_library_controller.h"
#include "pickup_catalog.h"
#include "modifier_ui.h"

using namespace isaac_lens::controller;
namespace {
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void Sample(const char* name, int count, Action action) {
    std::vector<double> times;
    times.reserve(static_cast<std::size_t>(count));
    double total = 0;
    for (int i = 0; i < count; ++i) {
        const auto before = std::chrono::steady_clock::now();
        action(i);
        const auto elapsed = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-before).count();
        total += elapsed; times.push_back(elapsed);
    }
    std::sort(times.begin(), times.end());
    std::cout << name << " count=" << count << " total_ms=" << total
        << " p50_ms=" << times[times.size()/2] << " p95_ms=" << times[times.size()*95/100]
        << " max_ms=" << times.back() << '\n';
}
struct RowsFixture {
    AppState app;
    isaac_lens::PlayerState player{};
    modifier_ui::RowUpdateContext context;
    RowsFixture() {
        app.window = CreateWindowExW(0,L"STATIC",L"isolated refresh work",WS_POPUP,
            -30000,-30000,900,700,nullptr,nullptr,nullptr,nullptr);
        Require(app.window != nullptr, "cannot create row fixture");
        player.flags = isaac_lens::player_state_resources | isaac_lens::player_state_properties |
            isaac_lens::player_state_health | isaac_lens::player_state_slots;
        player.damage = 3.5f; player.max_fire_delay = 10.f;
        player.move_speed = 1.f; player.tear_range = 260.f; player.hearts=6; player.max_hearts=6;
        context.player = &player;
        for (auto& row : app.modifier_rows) {
            for (HWND* control : {&row.label,&row.edit,&row.minus,&row.plus,&row.pin,&row.status}) {
                *control = CreateWindowExW(0, control == &row.edit ? L"EDIT" : L"BUTTON",L"",
                    WS_CHILD,0,0,80,30,app.window,nullptr,nullptr,nullptr);
                Require(*control != nullptr,"cannot create modifier control");
            }
        }
    }
    ~RowsFixture() { DestroyWindow(app.window); }
};
}
int wmain(int argc, wchar_t** argv) try {
    if (argc != 2) return 2;
    const auto root = std::filesystem::absolute(argv[1]);
    ItemLibraryController items;
    EncyclopediaController encyclopedia;
    pickups::Catalog pickups;
    trinkets::Catalog trinkets;
    Require(items.LoadRichDatabase(root/L"isaac_lens.db") >= 720,"incomplete item database");
    Require(encyclopedia.LoadEnemies(root/L"wiki_enemies_zh.tsv") >= 670,"incomplete enemy database");
    Require(encyclopedia.LoadPockets(root/L"wiki_pocket_zh.tsv") > 100,"incomplete pocket database");
    InventorySnapshot snapshot;
    snapshot.active=true;snapshot.context_flags=isaac_lens::game_context_room_entities;
    snapshot.total_room_entity_types=64;
    for (std::size_t i = 0; i < 64; ++i) {
        const auto& enemy = encyclopedia.Enemies()[encyclopedia.Enemies().size()-1-i];
        snapshot.room_entities.push_back({enemy.type,enemy.variant,enemy.subtype,1});
    }
    std::cout << std::fixed << std::setprecision(6);
    room_entity_inspector::Dialog inspector;
    Sample("closed_inspector_changed",2000,[&](int i) {
        snapshot.room_entities[0].count=i%10+1;
        snapshot.total_room_entities=static_cast<unsigned>(63+snapshot.room_entities[0].count);
        inspector.Update(snapshot,items,encyclopedia,pickups,trinkets);
    });
    Sample("closed_inspector_identical",2000,[&](int) {
        inspector.Update(snapshot,items,encyclopedia,pickups,trinkets);
    });
    RowsFixture fixture;
    Sample("hidden_modifier_rows_changed",500,[&](int i) {
        fixture.player.coins=i%99;
        modifier_ui::UpdateRows(fixture.app,fixture.context);
    });
    Sample("hidden_modifier_rows_identical",500,[&](int) {
        modifier_ui::UpdateRows(fixture.app,fixture.context);
    });
    return 0;
} catch (const std::exception& error) { std::cerr << error.what() << '\n';return 1; }
