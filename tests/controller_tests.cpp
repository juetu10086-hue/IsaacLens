#include <Windows.h>
#include <CommCtrl.h>
#include "../src/agent/agent_handshake.h"
#include "agent_protocol.h"
#include "controller_command_registry.h"
#include "equipment_command_rules.h"
#include "resource_command_rules.h"
#include "health_layout_rules.h"
#include "scalar_readback.h"
#include "item_operations.h"
#include "pickup_catalog.h"
#include "trinket_catalog.h"
#include "trinket_actions.h"
#include "trinket_operation_state.h"
#include "trinket_inventory.h"
#include "game_event_tracker.h"
#include "test_checkpoint.h"
#include "boss_practice_export.h"
#include "game_state.h"
#include "command_state.h"
#include "ui_interaction_regressions.h"
#include "item_library_controls.h"
#include "ui_item_drawing.h"
#include "page_transition_regressions.h"
#include "control_commit_regressions.h"
#include "layout_geometry_regressions.h"
#include "ui_declutter_regressions.h"
#include "interaction_polish_regressions.h"
#include "library_navigation_regressions.h"
#include "room_catalog_regressions.h"
#include "functional_hardening_regressions.h"
namespace isaac_lens::controller::tests { void RunBossPracticePresetTests(); }
namespace isaac_lens::controller::tests { void RunDetailRenderingRegressions(); }
namespace isaac_lens::controller::tests {
void RunPageLayoutRegressions();
void RunEnemyHeaderDrawingBounds();
}
namespace isaac_lens::controller::tests {
void RunPortraitFocusRoutingRegression();
void RunPortraitWheelRegression();
void RunVirtualListNativeContract();
void RunVirtualListProjectionRegressions();
void RunImeInputRoutingRegressions();
void RunImagePipelineRegressions();
}

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "agent_connection.h"
#include "agent_result_router.h"
#include "agent_state_adapter.h"
#include "batch_commands.h"
#include "collectible_readback.h"
#include "command_transport.h"
#include "history_manager.h"
#include "hotkey_manager.h"
#include "hotkey_config_rules.h"
#include "json_utils.h"
#include "loadout_manager.h"
#include "mutation_service.h"
#include "mutation_rules.h"
#include "search.h"
#include "text_utils.h"
#include "ui_helpers.h"
#include "ui_quick_panel.h"
#include "item_library_controller.h"
#include "item_library_controls.h"
#include "ui_control_style.h"
#include "ui_dark_theme.h"
#include "ui_draw_router.h"
#include "ui_page_controller.h"
#include "ui_floating_motion.h"
#include "ui_refresh_scheduler.h"
#include "value_transaction.h"

namespace {

using isaac_lens::CommandResultPacket;
using isaac_lens::CommandType;
using isaac_lens::CollectibleStack;
using isaac_lens::GameStatePacket;
using isaac_lens::controller::CommandHistoryEntry;
using isaac_lens::controller::CommandResultDisposition;
using isaac_lens::controller::MutationPurpose;
using isaac_lens::controller::UiDirty;
using isaac_lens::controller::ValueMutationStep;
using isaac_lens::controller::ValueTransactionMode;
using isaac_lens::controller::ValueTransactionState;

class TestFailure final : public std::runtime_error {
public:
    explicit TestFailure(const std::string& message) : std::runtime_error(message) {}
};

void Check(bool condition, const char* expression, const char* file, int line) {
    if (condition) return;
    throw TestFailure(std::string(file) + ":" + std::to_string(line) +
                      ": check failed: " + expression);
}

#define CHECK(expression) Check((expression), #expression, __FILE__, __LINE__)

void CheckContains(const std::wstring& value, const std::wstring& token) {
    CHECK(value.find(token) != std::wstring::npos);
}

CommandResultDisposition ValueDisposition(MutationPurpose purpose,
    const ValueTransactionState& state) {
    CommandResultDisposition disposition;
    disposition.matched = true;
    disposition.payload_matches = true;
    disposition.pending.purpose = purpose;
    disposition.pending.active = true;
    disposition.pending.session_id = 1;
    disposition.pending.request_id = state.pending_request_id;
    disposition.pending.command = isaac_lens::controller::value_transaction::CommandForStep(
        state.command, state.steps[state.next_index]);
    disposition.pending.player_index = state.player_index;
    disposition.pending.item_id = state.steps[state.next_index].kind;
    disposition.pending.value = state.steps[state.next_index].target;
    disposition.pending.slot = state.steps[state.next_index].target_aux;
    disposition.pending.aux = state.steps[state.next_index].target_aux2;
    disposition.pending.undo_target_request_id = state.source_history_id;
    return disposition;
}

CommandResultPacket ValueResult(std::uint64_t request_id, CommandType command,
                                LONG status, int before_value, int after_value,
                                int before_aux = 0, int after_aux = 0,
                                int before_aux2 = 0, int after_aux2 = 0) {
    CommandResultPacket packet{};
    packet.header = isaac_lens::MakeHeader<CommandResultPacket>(
        isaac_lens::PacketType::command_result);
    packet.request_id = request_id;
    packet.command = command;
    packet.status = static_cast<std::uint32_t>(status);
    packet.before_count = before_value;
    packet.after_count = after_value;
    packet.before_aux = before_aux;
    packet.after_aux = after_aux;
    packet.before_aux2 = before_aux2;
    packet.after_aux2 = after_aux2;
    return packet;
}

GameStatePacket ValidGameState(std::uint64_t sequence) {
    GameStatePacket packet{};
    packet.header = isaac_lens::MakeHeader<GameStatePacket>(
        isaac_lens::PacketType::game_state);
    packet.game_active = 1;
    packet.player_count = 1;
    packet.selected_player_index = 0;
    packet.snapshot_sequence = sequence;
    return packet;
}

CommandResultPacket CollectibleResult(std::uint64_t request, CommandType command,
    int item, LONG status, int before, int after, int player = 0,
    std::uint32_t flags = isaac_lens::command_flag_none) {
    auto packet = ValueResult(request, command, status, before, after);
    packet.item_id = item;
    packet.player_index = player;
    packet.flags = flags;
    return packet;
}

CommandResultPacket TransactionResult(const ValueTransactionState& state, LONG status,
    int before, int after, int before_aux = 0, int after_aux = 0,
    int before_aux2 = 0, int after_aux2 = 0) {
    auto result = ValueResult(state.pending_request_id, state.command, status,
        before, after, before_aux, after_aux, before_aux2, after_aux2);
    const auto& step = state.steps[state.next_index];
    result.command = isaac_lens::controller::value_transaction::CommandForStep(state.command, step);
    result.player_index = static_cast<std::int32_t>(state.player_index);
    result.item_id = step.kind; result.value = step.target;
    result.slot = step.target_aux; result.aux = step.target_aux2;
    return result;
}

void TestSearchFilteringAndSorting() {
    using namespace isaac_lens::controller;

    const std::unordered_map<int, std::wstring> names{
        {3, L"Gamma"}, {1, L"Needle"}, {2, L"Battery"},
    };
    const std::unordered_map<int, WikiItem> english{
        {1, WikiItem{.title = L"Sharp Needle"}},
        {2, WikiItem{.title = L"Charged Battery"}},
    };
    const std::unordered_map<int, std::wstring> aliases{
        {2, L"speed boost"},
    };
    std::vector<SearchEntry> index;
    std::unordered_map<int, std::wstring> display_by_id;
    search::BuildIndex(names, english, aliases, index, display_by_id);

    CHECK(index.size() == 3);
    CHECK(index[0].id == 1);
    CHECK(index[1].id == 2);
    CHECK(index[2].id == 3);
    CHECK(display_by_id.at(2) == L"Battery  [2]");

    const std::unordered_map<int, ItemMetadata> empty_metadata;
    const std::vector<CollectibleStack> empty_collectibles;
    const std::unordered_set<int> empty_recommended;
    const search::FilterDataView empty_filter_data{
        empty_metadata, empty_collectibles, nullptr, empty_recommended, nullptr};
    const auto alias_results = search::FilterResults(
        index, L"speed", text::CompactSearchKey(L"speed"), {},
        empty_filter_data);
    CHECK(alias_results == std::vector<int>{2});

    const std::unordered_map<int, std::wstring> nickname_names{
        {4, L"柯吉猫的头"}, {38, L"塔米猫的头"},
        {145, L"嗝屁猫的头"}, {224, L"柯吉猫的身体"}};
    std::vector<SearchEntry> nickname_index;
    std::unordered_map<int, std::wstring> nickname_display;
    search::BuildIndex(nickname_names, {}, {}, nickname_index, nickname_display);
    const auto dog_head = search::FilterResults(
        nickname_index, L"狗头", text::CompactSearchKey(L"狗头"), {},
        empty_filter_data);
    CHECK(dog_head == std::vector<int>{4});
    const auto misspelled_name = search::FilterResults(
        nickname_index, L"柯基猫的头", text::CompactSearchKey(L"柯基猫的头"), {},
        empty_filter_data);
    CHECK(misspelled_name == std::vector<int>{4});
    const auto white_cat_head = search::FilterResults(
        nickname_index, L"白猫头", text::CompactSearchKey(L"白猫头"), {},
        empty_filter_data);
    CHECK(white_cat_head == std::vector<int>{38});
    const auto dog_body = search::FilterResults(
        nickname_index, L"狗身", text::CompactSearchKey(L"狗身"), {},
        empty_filter_data);
    CHECK(dog_body == std::vector<int>{224});
    std::unordered_map<int, std::wstring> local_names{{4, L"克里吉特的头"}};
    std::unordered_map<int, std::wstring> local_aliases;
    const std::unordered_map<int, std::wstring> official_names{
        {1, L"悲伤洋葱"}, {4, L"柯吉猫的头"},
    };
    const std::unordered_map<int, WikiItem> cached_wiki{
        {1, WikiItem{.title = L"伤心洋葱", .chinese = true}},
        {4, WikiItem{.title = L"克里吉特的头", .chinese = true}},
    };
    search::ApplyOfficialDisplayNames(local_names, local_aliases,
                                      official_names, cached_wiki);
    CHECK(local_names.at(1) == L"悲伤洋葱");
    CHECK(local_names.at(4) == L"柯吉猫的头");
    CHECK(local_aliases.at(4).find(L"克里吉特的头") != std::wstring::npos);
    std::vector<SearchEntry> formal_index;
    std::unordered_map<int, std::wstring> formal_display;
    search::BuildIndex(local_names, {}, local_aliases, formal_index, formal_display);
    CHECK(formal_display.at(1) == L"悲伤洋葱  [1]");
    CHECK(formal_display.at(4) == L"柯吉猫的头  [4]");
    CHECK(search::FilterResults(formal_index, L"克里吉特的头",
          text::CompactSearchKey(L"克里吉特的头"), {}, empty_filter_data) ==
          std::vector<int>{4});
    const auto imported_pinyin = search::FilterResults(
        nickname_index, L"goutou", text::CompactSearchKey(L"goutou"), {},
        empty_filter_data);
    CHECK(imported_pinyin == std::vector<int>{4});
    const auto imported_quality_word = search::FilterResults(
        nickname_index, L"quality4", text::CompactSearchKey(L"quality4"), {},
        empty_filter_data);
    CHECK(std::find(imported_quality_word.begin(), imported_quality_word.end(), 4) !=
          imported_quality_word.end());

    const std::unordered_map<int, ItemMetadata> metadata{
        {1, ItemMetadata{4, L"passive", L"offense utility", L"repentance"}},
        {2, ItemMetadata{2, L"active", L"utility", L"afterbirth"}},
        {3, ItemMetadata{1, L"passive", L"offense", L"repentance"}},
    };
    const std::vector<CollectibleStack> owned{{1, 1}};
    const std::unordered_set<int> recommended{1};
    search::FilterOptions filters;
    filters.quality_filter = 5;
    filters.type_value = L"passive";
    filters.tag_token = L"offense";
    filters.dlc_value = L"repentance";
    filters.owned_filter = 1;
    filters.recommendation_filter = 1;
    const search::FilterDataView filter_data{
        metadata, owned, nullptr, recommended, nullptr};
    const auto filtered = search::FilterResults(
        index, L"", L"", filters, filter_data);
    CHECK(filtered == std::vector<int>{1});

    const std::unordered_set<int> favorites{2};
    const std::unordered_set<int> basket{3};
    const search::FilterDataView collection_filter_data{
        metadata, owned, nullptr, recommended, nullptr, nullptr, &favorites, &basket};
    search::FilterOptions fav_filter;
    fav_filter.quality_filter = 7;
    CHECK(search::FilterResults(index, L"", L"", fav_filter, collection_filter_data) ==
          std::vector<int>{2});
    fav_filter.quality_filter = 0;
    fav_filter.owned_filter = 3;
    CHECK(search::FilterResults(index, L"", L"", fav_filter, collection_filter_data) ==
          std::vector<int>{2});
    search::FilterOptions basket_filter;
    basket_filter.quality_filter = 8;
    CHECK(search::FilterResults(index, L"", L"", basket_filter, collection_filter_data) ==
          std::vector<int>{3});
    basket_filter.quality_filter = 0;
    basket_filter.owned_filter = 4;
    CHECK(search::FilterResults(index, L"", L"", basket_filter, collection_filter_data) ==
          std::vector<int>{3});

    std::vector<int> sorted{3, 1, 2};
    const std::unordered_map<int, int> scores{{2, 10}, {3, 5}};
    search::SortItemIds(sorted, 5, search::SortDataView{
        [&](int id) { return metadata.at(id).quality; },
        [&](int id) { return names.at(id); },
        &scores,
    });
    CHECK(sorted == std::vector<int>({2, 3, 1}));

    search::SortItemIds(sorted, 3, search::SortDataView{
        [&](int id) { return metadata.at(id).quality; },
        [&](int id) { return names.at(id); },
        nullptr,
    });
    CHECK(sorted == std::vector<int>({3, 2, 1}));

    const std::unordered_map<int, std::wstring> sort_names{
        {1, L"猫"}, {2, L"苹果"}, {3, L"苹果"}, {4, L"Apple"},
    };
    std::vector<int> expected{4, 3, 1, 2};
    std::stable_sort(expected.begin(), expected.end(), [&](int a, int b) {
        const int order = search::CompareNames(sort_names.at(a), sort_names.at(b));
        return order == 0 ? a < b : order < 0;
    });
    std::unordered_map<int, int> name_reads, quality_reads;
    const search::SortDataView cached_keys{
        [&](int id) { ++quality_reads[id]; return id == 4 ? -1 : metadata.at(id).quality; },
        [&](int id) { ++name_reads[id]; return sort_names.at(id); }, &scores,
    };
    sorted = {4, 3, 1, 2};
    search::SortItemIds(sorted, 4, cached_keys);
    CHECK(sorted == expected);
    CHECK(quality_reads.empty());
    for (const int id : sorted) CHECK(name_reads.at(id) == 1);
    name_reads.clear();
    search::SortItemIds(sorted, 2, cached_keys);
    CHECK(sorted == std::vector<int>({1, 2, 3, 4}));
    CHECK(name_reads.empty());
    for (const int id : sorted) CHECK(quality_reads.at(id) == 1);
    quality_reads.clear();
    search::SortItemIds(sorted, 1, cached_keys);
    CHECK(sorted == std::vector<int>({4, 3, 2, 1}));
    CHECK(quality_reads.empty() && name_reads.empty());
}

void TestUiRefreshScheduling() {
    using namespace isaac_lens::controller;

    UiRefreshScheduler scheduler;
    CHECK(!scheduler.HasPending());
    scheduler.Hold(UiDirty::layout | UiDirty::player_selector);
    scheduler.Hold(UiDirty::runtime_log);
    CHECK(scheduler.HasPending());
    const UiDirty held = scheduler.TakePending();
    CHECK(HasDirty(held, UiDirty::layout));
    CHECK(HasDirty(held, UiDirty::player_selector));
    CHECK(HasDirty(held, UiDirty::runtime_log));
    CHECK(!scheduler.HasPending());
    scheduler.Hold(UiDirty::none);
    CHECK(!scheduler.HasPending());
    scheduler.Hold(UiDirty::state_surface);
    scheduler.Request(UiDirty::mutation_controls);
    const UiDirty held_and_requested = scheduler.TakePending();
    CHECK(HasDirty(held_and_requested, UiDirty::state_surface));
    CHECK(HasDirty(held_and_requested, UiDirty::mutation_controls));
    CHECK(!scheduler.HasPending());
    std::thread first([&] {
        for (int index = 0; index < 100; ++index)
            scheduler.Request(UiDirty::state_surface);
    });
    std::thread second([&] {
        for (int index = 0; index < 100; ++index)
            scheduler.Request(UiDirty::history);
    });
    std::thread third([&] {
        for (int index = 0; index < 100; ++index)
            scheduler.Request(UiDirty::details | UiDirty::search_results);
    });
    first.join();
    second.join();
    third.join();

    const UiDirty dirty = scheduler.TakePending();
    CHECK(HasDirty(dirty, UiDirty::state_surface));
    CHECK(HasDirty(dirty, UiDirty::history));
    CHECK(HasDirty(dirty, UiDirty::details));
    CHECK(HasDirty(dirty, UiDirty::search_results));
    CHECK(!scheduler.HasPending());
    CHECK(scheduler.TakePending() == UiDirty::none);

    scheduler.Request(UiDirty::layout);
    scheduler.Hold(UiDirty::runtime_log);
    CHECK(scheduler.HasPending());
    scheduler.Detach();
    CHECK(!scheduler.HasPending());
    CHECK(scheduler.TakePending() == UiDirty::none);
}

void TestFloatingMotion() {
    namespace motion = isaac_lens::controller::ui_floating_strip::motion;

    CHECK(motion::Ease(0.0, true) == 0.0);
    CHECK(motion::Ease(1.0, true) == 1.0);
    CHECK(motion::Ease(0.0, false) == 0.0);
    CHECK(motion::Ease(1.0, false) == 1.0);
    CHECK(motion::Ease(0.5, true) == 0.875);
    CHECK(motion::Ease(0.5, false) == 0.5);
    CHECK(motion::Height(40, 720, 0.0, true) == 40);
    CHECK(motion::Height(40, 720, 1.0, true) == 720);
    CHECK(motion::Height(40, 720, 0.5, true) == 635);
    CHECK(motion::Height(720, 40, 0.5, false) == 380);
    CHECK(motion::Height(40, 720, -0.1, true) == 40);
    CHECK(motion::Height(40, 720, 1.1, true) == 720);
    CHECK(motion::Height(720, 40, -0.1, false) == 720);
    CHECK(motion::Height(720, 40, 1.1, false) == 40);
    CHECK(motion::Height(40, 40, 0.5, true) == 40);

    int previous_open = 40;
    int previous_close = 720;
    for (int tick = -100; tick <= 1100; ++tick) {
        const double progress = static_cast<double>(tick) / 1000.0;
        const int open = motion::Height(40, 720, progress, true);
        const int close = motion::Height(720, 40, progress, false);
        CHECK(open >= 40 && open <= 720 && open >= previous_open);
        CHECK(close >= 40 && close <= 720 && close <= previous_close);
        previous_open = open;
        previous_close = close;
    }

    CHECK(motion::DurationMs(195, 680, 680) == 195);
    CHECK(motion::DurationMs(195, 680, 340) == 98);
    CHECK(motion::DurationMs(145, 680, 340) == 73);
    CHECK(motion::DurationMs(195, 680, 1) == 55);
    CHECK(motion::DurationMs(195, 680, 0) == 0);
    CHECK(motion::DurationMs(195, 680, 900) == 195);
    CHECK(motion::DurationMs(10, 680, 1) == 10);
    CHECK(motion::DurationMs(0, 680, 340) == 0);
    CHECK(motion::DurationMs(195, 0, 340) == 195);

    const int reversing_height = motion::Height(720, 40, 0.4, false);
    CHECK(motion::Height(reversing_height, 720, 0.0, true) == reversing_height);
    CHECK(motion::Height(reversing_height, 720, 1.0, true) == 720);
    const auto reversal_duration = motion::DurationMs(195, 680, 720 - reversing_height);
    CHECK(reversal_duration >= 55 && reversal_duration < 195);
    std::uint64_t previous_duration = 0;
    for (int remaining = 0; remaining <= 680; ++remaining) {
        const auto duration = motion::DurationMs(195, 680, remaining);
        CHECK(duration >= previous_duration && duration <= 195);
        previous_duration = duration;
    }
}

void TestStableListUpdates() {
    using namespace isaac_lens::controller;

    HWND list = CreateWindowExW(
        0, L"LISTBOX", L"", WS_POPUP | LBS_NOTIFY | WS_VSCROLL,
        0, 0, 240, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(list != nullptr);
    const std::vector<ui::StableListRow> initial{
        {L"一", 1}, {L"二", 2}, {L"三", 3},
    };
    CHECK(IsWindowVisible(list) == FALSE);
    CHECK((GetWindowLongPtrW(list, GWL_STYLE) & WS_VISIBLE) == 0);
    CHECK(ui::ApplyStableListRows(list, initial));
    CHECK(IsWindowVisible(list) == FALSE);
    CHECK((GetWindowLongPtrW(list, GWL_STYLE) & WS_VISIBLE) == 0);
    CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 3);
    CHECK(ui::FindStableListRow(list, 2) == 1);
    SendMessageW(list, LB_SETCURSEL, 1, 0);

    const std::vector<ui::StableListRow> reordered{
        {L"一", 1}, {L"三", 3}, {L"二（更新）", 2},
    };
    CHECK(ui::ApplyStableListRows(list, reordered));
    CHECK(ui::FindStableListRow(list, 2) == 2);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == 2);
    CHECK(!ui::ApplyStableListRows(list, reordered));

    const std::vector<ui::StableListRow> removed{
        {L"一", 1}, {L"三", 3},
    };
    CHECK(ui::ApplyStableListRows(list, removed));
    CHECK(ui::FindStableListRow(list, 2) == LB_ERR);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == LB_ERR);
    DestroyWindow(list);
}

struct StableListProbe {
    int inserts = 0, deletes = 0, resets = 0, redraws = 0;
    UINT fail_message = 0;
    bool persistent = false;
};

LRESULT CALLBACK StableListProbeProc(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR data) {
    auto& probe = *reinterpret_cast<StableListProbe*>(data);
    if (message == LB_INSERTSTRING) ++probe.inserts;
    if (message == LB_DELETESTRING) ++probe.deletes;
    if (message == LB_RESETCONTENT) ++probe.resets;
    if (message == WM_SETREDRAW) ++probe.redraws;
    if (message == probe.fail_message) {
        if (!probe.persistent) probe.fail_message = 0;
        return message == LB_INSERTSTRING ? LB_ERRSPACE : LB_ERR;
    }
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, StableListProbeProc, id);
    return DefSubclassProc(window, message, wp, lp);
}

void CheckStableRows(HWND list,
                     const std::vector<isaac_lens::controller::ui::StableListRow>& rows) {
    CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == static_cast<LRESULT>(rows.size()));
    for (std::size_t i = 0; i < rows.size(); ++i) {
        CHECK(SendMessageW(list, LB_GETITEMDATA, i, 0) == rows[i].data);
        const auto length = SendMessageW(list, LB_GETTEXTLEN, i, 0);
        CHECK(length == static_cast<LRESULT>(rows[i].text.size()));
        std::wstring text(rows[i].text.size() + 1, L'\0');
        CHECK(SendMessageW(list, LB_GETTEXT, i, reinterpret_cast<LPARAM>(text.data())) == length);
        text.resize(rows[i].text.size());
        CHECK(text == rows[i].text);
    }
}

void TestStableListDiffAndRecovery() {
    using namespace isaac_lens::controller::ui;
    const HWND list = CreateWindowExW(0, L"LISTBOX", L"", WS_POPUP | WS_VSCROLL,
        0, 0, 240, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(list != nullptr);
    StableListProbe probe;
    CHECK(SetWindowSubclass(list, StableListProbeProc, 919, reinterpret_cast<DWORD_PTR>(&probe)));
    std::vector<StableListRow> rows;
    for (int i = 0; i < 1000; ++i) rows.push_back({L"资料 " + std::to_wstring(i), i});
    CHECK(ApplyStableListRowsChecked(list, rows) == StableListUpdate::updated);
    SendMessageW(list, LB_SETCURSEL, 100, 0);
    SendMessageW(list, LB_SETTOPINDEX, 95, 0);
    auto prefixed = rows;
    prefixed.insert(prefixed.begin(), {L"新资料", 1001});
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, prefixed) == StableListUpdate::updated);
    CHECK(probe.inserts == 1 && probe.deletes == 0 && probe.resets == 0);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == 101);
    CHECK(SendMessageW(list, LB_GETTOPINDEX, 0, 0) == 96);
    CheckStableRows(list, prefixed);
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, prefixed) == StableListUpdate::unchanged);
    CHECK(probe.inserts == 0 && probe.deletes == 0 && probe.redraws == 0);
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, rows) == StableListUpdate::updated);
    CHECK(probe.inserts == 0 && probe.deletes == 1);

    auto rotated = rows;
    std::rotate(rotated.begin(), rotated.begin() + 1, rotated.end());
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, rotated) == StableListUpdate::updated);
    CHECK(probe.inserts == 1 && probe.deletes == 1 && probe.resets == 0);
    CheckStableRows(list, rotated);
    std::vector<StableListRow> filtered;
    for (const auto& row : rotated) if (row.data % 2 == 0) filtered.push_back(row);
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, filtered) == StableListUpdate::updated);
    CHECK(probe.inserts == 0 && probe.deletes == 500);
    CheckStableRows(list, filtered);

    const std::vector<StableListRow> duplicates{
        {L"同名", 7}, {L"同名", 7}, {L"空状态", LB_ERR}, {L"", 9}, {L"中文 \U0001F431", 10}};
    CHECK(ApplyStableListRowsChecked(list, duplicates) == StableListUpdate::updated);
    SendMessageW(list, LB_SETCURSEL, 1, 0);
    auto duplicate_prefix = duplicates;
    duplicate_prefix.insert(duplicate_prefix.begin(), {L"前置", 8});
    CHECK(ApplyStableListRowsChecked(list, duplicate_prefix) == StableListUpdate::updated);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == 2);
    CheckStableRows(list, duplicate_prefix);
    auto changed_label = duplicate_prefix;
    changed_label[2].text = L"同名（更新）";
    CHECK(ApplyStableListRowsChecked(list, changed_label) == StableListUpdate::updated);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == 2);

    const std::vector<StableListRow> original{{L"一", 1}, {L"二", 2}, {L"三", 3}};
    CHECK(ApplyStableListRowsChecked(list, original) == StableListUpdate::updated);
    for (UINT failure : {LB_INSERTSTRING, LB_SETITEMDATA, LB_DELETESTRING}) {
        SendMessageW(list, LB_SETCURSEL, 1, 0);
        auto changed = original;
        if (failure == LB_DELETESTRING) changed.erase(changed.begin());
        else changed.insert(changed.begin(), {L"插入", 4});
        probe = {};
        probe.fail_message = failure;
        CHECK(ApplyStableListRowsChecked(list, changed) == StableListUpdate::failed);
        CheckStableRows(list, original);
        CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == LB_ERR);
        CHECK(IsWindowVisible(list) == FALSE);
        CHECK((GetWindowLongPtrW(list, GWL_STYLE) & WS_VISIBLE) == 0);
    }
    probe = {};
    probe.fail_message = LB_GETTEXT;
    CHECK(ApplyStableListRowsChecked(list, {}) == StableListUpdate::failed);
    CHECK(probe.inserts == 0 && probe.deletes == 0 && probe.resets == 0 && probe.redraws == 0);
    CheckStableRows(list, original);
    probe = {};
    probe.fail_message = LB_INSERTSTRING;
    probe.persistent = true;
    CHECK(ApplyStableListRowsChecked(list, {{L"不能写入", 20}}) == StableListUpdate::failed);
    CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 0);
    probe = {};
    CHECK(ApplyStableListRowsChecked(list, original) == StableListUpdate::updated);
    CheckStableRows(list, original);
    CHECK(ApplyStableListRowsChecked(list, {{std::wstring(L"a\0b", 3), 0}}) == StableListUpdate::failed);
    CheckStableRows(list, original);
    CHECK(ApplyStableListRowsChecked(nullptr, original) == StableListUpdate::failed);
    DestroyWindow(list);
}

void TestBoundedLogAppend() {
    using namespace isaac_lens::controller;
    const HWND list = CreateWindowExW(0, L"LISTBOX", L"", WS_POPUP | WS_VSCROLL,
        0, 0, 240, 80, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(list != nullptr);
    std::vector<ui::StableListRow> initial;
    for (int id = 0; id < 20; ++id) initial.push_back({std::to_wstring(id), id});
    CHECK(ui::AppendBoundedListRows(list, initial, 20));
    CHECK(!ui::AppendBoundedListRows(list, {}, 20));
    CHECK(IsWindowVisible(list) == FALSE);
    SendMessageW(list, LB_SETCURSEL, 5, 0);
    SendMessageW(list, LB_SETTOPINDEX, 4, 0);
    CHECK(ui::AppendBoundedListRows(list, {{L"20", 20}, {L"21", 21}}, 20));
    CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 20);
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == 3);
    CHECK(SendMessageW(list, LB_GETTOPINDEX, 0, 0) == 2);
    CHECK(SendMessageW(list, LB_GETITEMDATA, 3, 0) == 5);
    CHECK(SendMessageW(list, LB_GETITEMDATA, 19, 0) == 21);
    CHECK(IsWindowVisible(list) == FALSE);
    // At the bottom, additions should still follow new messages.
    SendMessageW(list, LB_SETTOPINDEX, 19, 0);
    CHECK(ui::AppendBoundedListRows(list, {{L"22", 22}}, 20));
    RECT client{}, last{};
    GetClientRect(list, &client);
    CHECK(SendMessageW(list, LB_GETITEMRECT, 19, reinterpret_cast<LPARAM>(&last)) != LB_ERR);
    CHECK(last.top < client.bottom && last.bottom > client.top);
    // A pruned selected row must become no selection, not another message.
    SendMessageW(list, LB_SETCURSEL, 0, 0);
    SendMessageW(list, LB_SETTOPINDEX, 0, 0);
    CHECK(ui::AppendBoundedListRows(list, {{L"23", 23}}, 20));
    CHECK(SendMessageW(list, LB_GETCURSEL, 0, 0) == LB_ERR);
    CHECK(SendMessageW(list, LB_GETTOPINDEX, 0, 0) == 0);
    CHECK(!ui::AppendBoundedListRows(list, {{L"unused", 99}}, 0));
    CHECK(SendMessageW(list, LB_GETCOUNT, 0, 0) == 20);
    DestroyWindow(list);
}

LRESULT CALLBACK VisibilityTestWindowProc(HWND window, UINT message,
                                          WPARAM w_param, LPARAM l_param) {
    if (message == WM_SHOWWINDOW) {
        auto* notifications = reinterpret_cast<int*>(
            GetWindowLongPtrW(window, GWLP_USERDATA));
        if (notifications != nullptr) ++*notifications;
    }
    return DefWindowProcW(window, message, w_param, l_param);
}

void TestVisibilityPlanKeepsSharedControls() {
    using isaac_lens::controller::ui::VisibilityPlan;
    WNDCLASSW window_class{};
    window_class.lpfnWndProc = VisibilityTestWindowProc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.lpszClassName = L"IsaacLens.VisibilityPlan.Test";
    CHECK(RegisterClassW(&window_class) != 0);
    HWND parent = CreateWindowExW(0, window_class.lpszClassName, L"",
                                  WS_POPUP, 0, 0, 10, 10, nullptr, nullptr,
                                  window_class.hInstance, nullptr);
    CHECK(parent != nullptr);
    HWND control = CreateWindowExW(0, window_class.lpszClassName, L"",
                                   WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                   parent, nullptr, window_class.hInstance, nullptr);
    CHECK(control != nullptr);
    int notifications = 0;
    SetWindowLongPtrW(control, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(&notifications));

    VisibilityPlan shared;
    shared.Set(control, false); // Previous tab would remove it.
    shared.Set(control, true);  // Destination tab also contains it.
    shared.Apply();
    CHECK((GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0);
    CHECK(isaac_lens::controller::ui::IsControlShown(control));
    CHECK(IsWindowVisible(control) == FALSE); // Parent redraw/visibility is independent.
    CHECK(notifications == 0);

    VisibilityPlan removed;
    removed.Set(control, false);
    removed.Apply();
    CHECK((GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) == 0);
    CHECK(!isaac_lens::controller::ui::IsControlShown(control));
    CHECK(notifications == 1);

    VisibilityPlan restored;
    restored.Set(control, true);
    restored.Apply();
    CHECK((GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0);
    CHECK(notifications == 2);
    DestroyWindow(parent);
    UnregisterClassW(window_class.lpszClassName, window_class.hInstance);
}

CommandHistoryEntry CollectibleHistory(std::uint64_t request_id,
                                       std::uint64_t session_id,
                                       int player_index, int item_id,
                                       int before_count, int after_count) {
    CommandHistoryEntry entry;
    entry.request_id = request_id;
    entry.session_id = session_id;
    entry.command = after_count > before_count ? CommandType::add_collectible
                                               : CommandType::remove_collectible;
    entry.player_index = player_index;
    entry.item_id = item_id;
    entry.before_count = before_count;
    entry.after_count = after_count;
    entry.status = ERROR_SUCCESS;
    return entry;
}

void TestHistoryUndoAndSessionFiltering() {
    using namespace isaac_lens::controller;

    history::HistoryEntries entries;
    entries.push_back(CollectibleHistory(1, 10, 0, 42, 0, 1));
    entries.push_back(CollectibleHistory(2, 11, 0, 43, 0, 1));
    CHECK(history::IsUndoable(entries.front()));

    CommandHistoryEntry latest;
    const bool found = history::FindLatestUndoable(
        entries, 10, 0,
        [](int item_id) { return item_id == 42 ? 1 : 0; }, latest);
    CHECK(found);
    CHECK(latest.request_id == 1);

    history::PendingUndoTargets pending{{900, 1}};
    bool undo_completed = false;
    CommandResultPacket result{};
    result.request_id = 900;
    result.command = CommandType::remove_collectible;
    result.item_id = 42;
    result.status = ERROR_SUCCESS;
    result.before_count = 1;
    result.after_count = 0;
    CHECK(history::RecordCommandResult(entries, pending, result, 10,
                                       undo_completed));
    CHECK(undo_completed);
    CHECK(entries.front().undone);
    CHECK(pending.empty());

    CommandResultPacket fresh{};
    fresh.request_id = 3;
    fresh.command = CommandType::add_collectible;
    fresh.status = ERROR_SUCCESS;
    fresh.player_index = 1;
    fresh.item_id = 99;
    fresh.before_count = 0;
    fresh.after_count = 1;
    CHECK(history::RecordCommandResult(entries, pending, fresh, 12,
                                       undo_completed));
    CHECK(entries.back().session_id == 12);
}

void TestValueTransactionsAndRollback() {
    using namespace isaac_lens::controller;

    ValueTransactionState apply;
    apply.active = true;
    apply.command = CommandType::set_resource;
    apply.player_index = 0;
    apply.group_id = 77;
    apply.steps.push_back(ValueMutationStep{isaac_lens::mutation_coins, 5});

    const auto send = value_transaction::PrepareSendStep(
        apply, [](CommandType, std::uint32_t, std::int32_t) { return true; });
    CHECK(send.available);
    CHECK(send.step.target == 5);
    CHECK(send.flags == isaac_lens::command_flag_none); // Resource commands cannot carry property-pin flags.

    apply.pending_request_id = 100;
    const auto completed = value_transaction::ApplyResult(
        apply, TransactionResult(apply, ERROR_SUCCESS, 2, 5),
        ValueDisposition(MutationPurpose::value_apply, apply),
        [](int) { return L"value"; });
    CHECK(completed.handled);
    CHECK(completed.completed_apply);
    CHECK(completed.group_id == 77);
    CHECK(completed.completed_steps.size() == 1);
    CHECK(!apply.active);

    ValueTransactionState interrupted;
    interrupted.active = true;
    interrupted.command = CommandType::set_resource;
    interrupted.steps = {
        ValueMutationStep{isaac_lens::mutation_coins, 5},
        ValueMutationStep{isaac_lens::mutation_bombs, 7},
    };
    interrupted.pending_request_id = 101;
    const auto first = value_transaction::ApplyResult(
        interrupted,
        TransactionResult(interrupted, ERROR_SUCCESS, 2, 5),
        ValueDisposition(MutationPurpose::value_apply, interrupted), {});
    CHECK(first.send_next);
    CHECK(interrupted.next_index == 1);

    interrupted.pending_request_id = 102;
    const auto failed = value_transaction::ApplyResult(
        interrupted,
        TransactionResult(interrupted, ERROR_INVALID_DATA, 0, 0),
        ValueDisposition(MutationPurpose::value_apply, interrupted),
        [](int) { return L"resource"; });
    CHECK(failed.handled);
    CHECK(failed.send_next);
    CHECK(interrupted.mode == ValueTransactionMode::rollback);
    CHECK(interrupted.steps.size() == 1);
    CHECK(interrupted.steps[0].target == 2);

    interrupted.pending_request_id = 103;
    const auto rolled_back = value_transaction::ApplyResult(
        interrupted,
        TransactionResult(interrupted, ERROR_SUCCESS, 5, 2),
        ValueDisposition(MutationPurpose::value_rollback, interrupted), {});
    CHECK(rolled_back.completed_rollback);
    CHECK(!interrupted.active);

    ValueTransactionState send_failure;
    send_failure.active = true;
    send_failure.command = CommandType::set_resource;
    send_failure.mode = ValueTransactionMode::apply;
    ValueMutationStep applied{isaac_lens::mutation_keys, 9};
    applied.before_value = 1;
    applied.after_value = 9;
    applied.before_aux = applied.before_aux2 = 0;
    send_failure.applied_steps.push_back(applied);
    const auto failure = value_transaction::ApplySendFailure(send_failure, L"pipe");
    CHECK(failure.retry_as_rollback);
    CHECK(send_failure.mode == ValueTransactionMode::rollback);
    CHECK(send_failure.steps.size() == 1);
    CHECK(send_failure.steps[0].target == 1);

    // Card and pill setters operate on the same physical slot. A rollback
    // must restore the former occupant's type, not clear the setter's type.
    CHECK(value_transaction::ValidPocketState(isaac_lens::mutation_card_layout, 0, 3));
    CHECK(!value_transaction::ValidPocketState(isaac_lens::mutation_card_layout, 2, 3));
    ValueTransactionState pocket_failure;
    pocket_failure.active = true;
    pocket_failure.command = CommandType::set_card;
    ValueMutationStep replaced_pill{isaac_lens::mutation_card_layout, 2, 1, 2};
    replaced_pill.before_value = 0;
    replaced_pill.before_aux = 3;
    replaced_pill.before_aux2 = 2;
    replaced_pill.after_value = 2;
    replaced_pill.after_aux = 0;
    replaced_pill.after_aux2 = 2;
    pocket_failure.applied_steps.push_back(replaced_pill);
    value_transaction::BeginRollback(pocket_failure, L"later step failed");
    const auto restore_pill = value_transaction::PrepareSendStep(pocket_failure, {});
    CHECK(restore_pill.available);
    CHECK(restore_pill.command == CommandType::set_pill);
    CHECK(restore_pill.step.target == 3);
    CHECK(restore_pill.step.target_aux == 1);
    CHECK(restore_pill.step.target_aux2 == 2);
    const auto restore_card = value_transaction::PocketRestoreStep(
        isaac_lens::mutation_pill_layout, 0, 2, 0, 2);
    CHECK(restore_card.kind == isaac_lens::mutation_card_layout);
    CHECK(restore_card.target == 2);
    CHECK(restore_card.target_aux == 0);
    CHECK(restore_card.target_aux2 == 2);

    MutationService service;
    CHECK(service.BeginValueTransaction(
        CommandType::set_resource, 0,
        {ValueMutationStep{isaac_lens::mutation_coins, 8}},
        [] { return std::uint64_t{501}; }, L"busy", L"start"));
    CHECK(!service.BeginBatchPlan(
        CommandType::add_collectible, {}, 0, {1},
        {isaac_lens::command_flag_none}, false, L"busy"));
    service.SetCommandsStopped(true);
    const auto cancelled = service.CancelActiveOperations();
    CHECK(cancelled.value_transaction_cancelled);
    CHECK(cancelled.Any());
    CHECK(!service.IsBusy());
    CHECK(service.CommandsStopped());

    service.ResetForNewSession();
    CHECK(!service.IsBusy());
    CHECK(!service.CommandsStopped());
}

void TestAgentSequenceAndSessionInvalidation() {
    using namespace isaac_lens::controller;

    agent_state::Tracker tracker;
    const auto first = tracker.Evaluate(ValidGameState(1));
    CHECK(first.accepted);
    CHECK(!first.stale);
    CHECK(!first.same_visible);

    const auto stale = tracker.Evaluate(ValidGameState(1));
    CHECK(!stale.accepted);
    CHECK(stale.stale);

    auto same = ValidGameState(2);
    same.frame_count = 1;
    const auto same_decision = tracker.Evaluate(same);
    CHECK(same_decision.accepted);
    CHECK(same_decision.same_visible);
    CHECK(same_decision.same_inventory);

    auto next_second = ValidGameState(3);
    next_second.frame_count = 30;
    const auto visible_change = tracker.Evaluate(next_second);
    CHECK(visible_change.accepted);
    CHECK(!visible_change.same_visible);
    CHECK(visible_change.same_inventory);

    auto malformed = ValidGameState(4);
    malformed.player_count = isaac_lens::kMaxPlayers + 1;
    const auto invalid = tracker.Evaluate(malformed);
    CHECK(!invalid.accepted);
    CHECK(invalid.validation_error ==
          agent_protocol::SnapshotValidationError::packet_bounds);
    CHECK(tracker.Evaluate(ValidGameState(4)).stale);

    auto entities = ValidGameState(5);
    entities.context_flags = isaac_lens::game_context_room_entities;
    entities.reported_room_entity_count = 2;
    entities.total_room_entity_types = 2;
    entities.total_room_entities = 4;
    entities.room_entities[0] = {5, 40, 7, 1};
    entities.room_entities[1] = {10, 0, 0, 3};
    CHECK(agent_protocol::ValidateGameState(entities) ==
          agent_protocol::SnapshotValidationError::none);
    const InventorySnapshot entity_snapshot =
        agent_protocol::MakeInventorySnapshot(entities, 91);
    CHECK(entity_snapshot.room_entities.size() == 2);
    CHECK(entity_snapshot.total_room_entities == 4);
    CHECK(entity_snapshot.room_entities[0].variant == 40);
    auto entity_change = entities;
    entity_change.snapshot_sequence = 6;
    entity_change.room_entities[1].count = 2;
    entity_change.total_room_entities = 3;
    CHECK(!SameInventoryGameState(entities, entity_change));
    auto invalid_entities = entities;
    invalid_entities.snapshot_sequence = 7;
    invalid_entities.room_entities[0].count = 0;
    CHECK(agent_protocol::ValidateGameState(invalid_entities) ==
          agent_protocol::SnapshotValidationError::packet_bounds);
    invalid_entities = entities;
    invalid_entities.snapshot_sequence = 8;
    invalid_entities.context_flags = 0;
    CHECK(agent_protocol::ValidateGameState(invalid_entities) ==
          agent_protocol::SnapshotValidationError::packet_bounds);

    auto native_god_mode = ValidGameState(9);
    native_god_mode.god_mode_override_active = 1;
    CHECK(agent_protocol::ValidateGameState(native_god_mode) ==
          agent_protocol::SnapshotValidationError::none);
    native_god_mode.god_mode_override_active = 2;
    CHECK(agent_protocol::ValidateGameState(native_god_mode) ==
          agent_protocol::SnapshotValidationError::packet_bounds);
    native_god_mode.god_mode_override_active = 1;
    native_god_mode.game_active = 0;
    CHECK(agent_protocol::ValidateGameState(native_god_mode) ==
          agent_protocol::SnapshotValidationError::packet_bounds);

    tracker.Reset();
    CHECK(tracker.Evaluate(ValidGameState(1)).accepted);

    AgentConnectionState connection;
    const HANDLE old_pipe = reinterpret_cast<HANDLE>(std::uintptr_t{1});
    const HANDLE new_pipe = reinterpret_cast<HANDLE>(std::uintptr_t{2});
    const std::uint64_t old_session = connection.BeginSession(old_pipe, 100);
    CHECK(connection.IsCurrentWorker(old_pipe, old_session));
    const std::uint64_t new_session = connection.BeginSession(new_pipe, 100);
    CHECK(new_session != old_session);
    CHECK(connection.phase.load() == AgentConnectionPhase::pipe_created);
    CHECK(!connection.IsCurrentWorker(old_pipe, old_session));
    CHECK(connection.IsCurrentWorker(new_pipe, new_session));
    connection.MarkWorkerStarted(new_session);
    CHECK(connection.phase.load() == AgentConnectionPhase::waiting_for_agent);
    connection.MarkTransportConnected(new_session);
    CHECK(connection.transport_connected.load());
    CHECK(!connection.pipe_connected.load());
    CHECK(!connection.IsConnectedTo(100));
    connection.MarkHelloVerified(new_session);
    CHECK(connection.pipe_connected.load());
    CHECK(connection.IsConnectedTo(100));
    CHECK(connection.phase.load() == AgentConnectionPhase::hello_verified);
    CHECK(connection.DetachPipe(old_pipe) == 0);
    CHECK(connection.IsCurrentWorker(new_pipe, new_session));
    CHECK(connection.DetachPipe(new_pipe) == new_session);
    CHECK(connection.active_session_id.load() == 0);
    CHECK(connection.phase.load() == AgentConnectionPhase::closing);
    connection.MarkWorkerStopped(new_session);
    CHECK(connection.phase.load() == AgentConnectionPhase::closed);

    const HANDLE failed_pipe = reinterpret_cast<HANDLE>(std::uintptr_t{3});
    const std::uint64_t failed_session = connection.BeginSession(failed_pipe, 101);
    connection.MarkWorkerStarted(failed_session);
    connection.MarkConnectFailed(failed_session);
    CHECK(connection.active_session_id.load() == 0);
    CHECK(connection.last_closed_session_id.load() == failed_session);
    CHECK(connection.phase.load() == AgentConnectionPhase::failed);
    CHECK(!connection.transport_connected.load());
    CHECK(!connection.pipe_connected.load());
}

void TestAgentRoutingBatchAndTimeouts() {
    using namespace isaac_lens::controller;

    PendingMutationState pending;
    pending.active = true;
    pending.request_id = 500;
    pending.session_id = 9;
    pending.command = CommandType::set_resource;
    pending.player_index = 0;
    pending.item_id = isaac_lens::mutation_coins;
    pending.value = 12;
    pending.purpose = MutationPurpose::normal;
    CommandResultPacket matching = ValueResult(
        500, CommandType::set_resource, ERROR_SUCCESS, 3, 12);
    // CommandResultPacket carries the request payload separately from the
    // before/after values; populate it so this is a genuinely matching reply.
    matching.player_index = 0;
    matching.item_id = isaac_lens::mutation_coins;
    matching.value = 12;
    const auto route = agent_result::Classify(matching, pending, 9);
    CHECK(route.kind == agent_result::CommandResultKind::mutation);
    CHECK(route.disposition.matched);
    CHECK(route.disposition.payload_matches);
    CHECK(route.consumes_pending);

    const auto stale_route = agent_result::Classify(matching, pending, 10);
    CHECK(!stale_route.disposition.matched);
    CHECK(!stale_route.consumes_pending);

    PendingMutationState refresh = pending;
    refresh.request_id = 501;
    refresh.command = CommandType::refresh_state;
    const auto refresh_route = agent_result::Classify(
        ValueResult(501, CommandType::refresh_state, ERROR_SUCCESS, 0, 0),
        refresh, 9);
    CHECK(refresh_route.kind == agent_result::CommandResultKind::refresh_state);
    CHECK(refresh_route.clears_state_refresh);

    BatchCommandState batch;
    batch_commands::BeginCollectibleBatch(
        batch, CommandType::add_collectible, 0, {1, 2},
        {isaac_lens::command_flag_none, isaac_lens::command_flag_none});
    CHECK(batch_commands::CurrentSendStep(batch).item_id == 1);
    batch_commands::SetPendingRequest(batch, 600);
    const auto first = batch_commands::ApplyResult(
        batch, CollectibleResult(600, CommandType::add_collectible, 1,
                           ERROR_SUCCESS, 0, 1), {});
    CHECK(first.matched);
    CHECK(!first.completed);
    CHECK(first.next.available);
    CHECK(first.next.item_id == 2);

    batch_commands::SetPendingRequest(batch, 601);
    const auto second = batch_commands::ApplyResult(
        batch, CollectibleResult(601, CommandType::add_collectible, 2,
                           ERROR_SUCCESS, 1, 2), {});
    CHECK(second.completed);
    CHECK(!batch.active);

    BatchCommandState loadout_batch;
    batch_commands::BeginCollectibleBatch(
        loadout_batch, CommandType::add_collectible, 0, {3, 4},
        {isaac_lens::command_flag_none, isaac_lens::command_flag_none});
    loadout_batch.loadout_apply = true;
    batch_commands::SetPendingRequest(loadout_batch, 700);
    const auto applied = batch_commands::ApplyResult(
        loadout_batch, CollectibleResult(700, CommandType::add_collectible, 3,
                                   ERROR_SUCCESS, 0, 1), {});
    CHECK(applied.next.available);
    batch_commands::SetPendingRequest(loadout_batch, 701);
    const auto rollback = batch_commands::ApplyResult(
        loadout_batch, CollectibleResult(701, CommandType::add_collectible, 4,
                                   ERROR_INVALID_DATA, 0, 0),
        [](CommandType command, int) {
            return command == CommandType::remove_collectible
                ? isaac_lens::command_flag_allow_protected_collectible
                : isaac_lens::command_flag_none;
        });
    CHECK(rollback.matched);
    CHECK(rollback.rollback_started);
    CHECK(rollback.next.available);
    CHECK(rollback.next.command == CommandType::remove_collectible);
    CHECK(rollback.next.item_id == 3);

    MutationService service;
    PendingMutationState timed;
    timed.active = true;
    timed.request_id = 800;
    timed.session_id = 21;
    timed.player_index = 1;
    timed.started_milliseconds = 100;
    std::wstring error;
    CHECK(service.BeginCollectiblePending());
    CHECK(service.RegisterPendingMutation(timed, false, error));
    const auto waiting = service.Activity();
    CHECK(waiting.phase == MutationService::ActivityPhase::waiting_readback);
    CHECK(waiting.waiting_readback);
    CHECK(waiting.request_id == 800);
    CHECK(waiting.session_id == 21);
    CHECK(waiting.player_index == 1);
    const auto not_expired = service.ExpirePendingMutation(1099, 1000);
    CHECK(!not_expired.expired);
    const auto expired = service.ExpirePendingMutation(1100, 1000);
    CHECK(expired.expired);
    CHECK(expired.pending.request_id == 800);
    CHECK(expired.collectible_pending_cleared);
    CHECK(!service.IsPendingMutationActive());
    CHECK(!service.CollectibleCommandPending());
    CHECK(!service.Activity().Busy());

    MutationService batch_service;
    CHECK(batch_service.BeginBatchPlan(
        CommandType::add_collectible, {}, 0, {1, 2},
        {isaac_lens::command_flag_none, isaac_lens::command_flag_none},
        false, L"busy"));
    PendingMutationState batch_pending;
    batch_pending.active = true;
    batch_pending.request_id = 801;
    batch_pending.session_id = 22;
    batch_pending.command = CommandType::add_collectible;
    batch_pending.item_id = 1;
    batch_pending.started_milliseconds = 100;
    batch_pending.purpose = MutationPurpose::batch;
    CHECK(batch_service.BeginCollectiblePending());
    CHECK(batch_service.RegisterPendingMutation(batch_pending, false, error));
    batch_service.SetBatchPendingRequest(801);
    const auto batch_activity = batch_service.Activity();
    CHECK(batch_activity.phase == MutationService::ActivityPhase::batch_apply);
    CHECK(batch_activity.waiting_readback);
    CHECK(batch_activity.total_steps == 2);
    const auto batch_timeout = batch_service.ExpirePendingMutation(1100, 1000);
    CHECK(batch_timeout.expired);
    CHECK(batch_timeout.batch_expired);
    CHECK(batch_timeout.activity.total_steps == 2);
    CHECK(!batch_service.IsBusy());
    CHECK(!batch_service.CollectibleCommandPending());

    MutationService value_service;
    CHECK(value_service.BeginValueTransaction(
        CommandType::set_resource, 0,
        {ValueMutationStep{isaac_lens::mutation_coins, 8}},
        [] { return std::uint64_t{900}; }, L"busy", L"start"));
    const auto value_activity = value_service.Activity();
    CHECK(value_activity.phase == MutationService::ActivityPhase::value_apply);
    CHECK(value_activity.total_steps == 1);
    PendingMutationState invalid_standalone;
    invalid_standalone.active = true;
    invalid_standalone.request_id = 901;
    invalid_standalone.session_id = 23;
    invalid_standalone.started_milliseconds = 100;
    invalid_standalone.purpose = MutationPurpose::normal;
    CHECK(!value_service.RegisterPendingMutation(invalid_standalone, false, error));
    PendingMutationState value_pending = invalid_standalone;
    value_pending.request_id = 902;
    value_pending.session_id = 23;
    value_pending.command = CommandType::set_resource;
    value_pending.item_id = isaac_lens::mutation_coins;
    value_pending.value = 8;
    value_pending.purpose = MutationPurpose::value_apply;
    PendingMutationState wrong_value_pending = value_pending;
    wrong_value_pending.player_index = 1;
    CHECK(!value_service.RegisterPendingMutation(
        wrong_value_pending, true, error));
    CHECK(value_service.RegisterPendingMutation(value_pending, true, error));
    const auto value_waiting = value_service.Activity();
    CHECK(value_waiting.waiting_readback);
    CHECK(value_waiting.request_id == 902);
    const auto value_timeout = value_service.ExpirePendingMutation(1100, 1000);
    CHECK(value_timeout.expired);
    CHECK(value_timeout.value_transaction_expired);
    CHECK(!value_service.IsBusy());

    CHECK(command_transport::ValidateMutationCommand(
        CommandType::set_resource, 0, isaac_lens::command_flag_none, error));
    CHECK(!command_transport::ValidateMutationCommand(
        CommandType::set_resource, 0, 0x80000000u, error));
    CHECK(!command_transport::ValidateMutationCommand(
        CommandType::none, 0, isaac_lens::command_flag_none, error));
}

void TestLoadoutDifferences() {
    using namespace isaac_lens::controller;

    loadout::LoadoutSnapshotData snapshot;
    snapshot.loaded = true;
    snapshot.compatible = true;
    snapshot.metadata.name = L"Target";
    snapshot.collectibles = {{1, 3}, {3, 1}};
    snapshot.resources = {9, 8, 7};
    const std::vector<CollectibleStack> current{{1, 1}, {2, 2}};

    const auto item_name = [](int id) { return L"Item" + std::to_wstring(id); };
    const auto plan = loadout::BuildCollectibleApplyPlan(
        snapshot, current, 0, item_name,
        [](CommandType, int, std::wstring&) { return true; },
        [](CommandType, int) { return isaac_lens::command_flag_none; },
        {}, [](int) { return true; });
    CHECK(plan.ready);
    CHECK(!plan.no_change);
    CHECK(plan.item_ids == std::vector<int>({1, 1, 2, 2, 3}));
    CHECK(plan.commands == std::vector<CommandType>({
        CommandType::add_collectible, CommandType::add_collectible,
        CommandType::remove_collectible, CommandType::remove_collectible,
        CommandType::add_collectible,
    }));

    const auto unchanged = loadout::BuildCollectibleApplyPlan(
        snapshot, snapshot.collectibles, 0, item_name,
        [](CommandType, int, std::wstring&) { return true; },
        [](CommandType, int) { return isaac_lens::command_flag_none; },
        {}, [](int) { return true; });
    CHECK(unchanged.no_change);
    CHECK(!unchanged.ready);

    isaac_lens::PlayerState player{};
    player.flags = isaac_lens::player_state_resources;
    player.coins = 1;
    player.bombs = 2;
    player.keys = 3;
    const std::wstring report = loadout::BuildLoadoutDiffReport(
        std::filesystem::path(L"target.json"), snapshot, current, player,
        item_name);
    CheckContains(report, L"Item1 [1]  1 \u2192 3");
    CheckContains(report, L"Item2 [2]  2 \u2192 0");
    CheckContains(report, L"Item3 [3]  0 \u2192 1");
    CheckContains(report, L"1 \u2192 9");
}

void TestStrictJsonSnapshotParsing() {
    namespace j = isaac_lens::controller::json;
    j::Value root;
    std::wstring error;
    CHECK(j::Parse(R"({"name":"\u4e2d\u6587\ud83d\ude00","n":12,"a":[1,32769]})", root, error));
    CHECK(j::ReadString(root.Find("name")) == L"中文\U0001f600");
    CHECK(j::Parse(std::string("\xef\xbb\xbf") + "{\"n\":1}", root, error));
    for (const auto invalid : {"", "{", "[1 2]", "[1,]", "{\"n\":1,}",
        "{\"n\":1,\"n\":2}", "{\"n\":01}", "{\"n\":+1}", "{\"n\":1.}",
        "{\"n\":1e}", "{\"n\":1xyz}", "{\"n\":nan}", "{\"n\":1e309}",
        "{\"name\":\"\\ud800\"}", "{\"name\":\"\\udc00\"}", "{\"name\":\"\\x20\"}",
        "{\"name\":\"unclosed}", "{} garbage", "true false"}) {
        CHECK(!j::Parse(invalid, root, error));
        CHECK(!error.empty());
        double preserved = -1;
        CHECK(j::ReadNumber(root.Find("n"), preserved) && preserved == 1);
    }
    const std::string invalid_utf8 = std::string("{\"s\":\"") + static_cast<char>(0xff) + "\"}";
    CHECK(!j::Parse(invalid_utf8, root, error));
    CHECK(!j::Parse(std::string(65, '[') + "0" + std::string(65, ']'), root, error));
    CHECK(j::Parse(std::string(64, '[') + "0" + std::string(64, ']'), root, error));
    CHECK(!j::Parse(std::string(j::kMaximumDocumentBytes + 1, ' '), root, error));
    CHECK(!j::Parse("[" + std::string(100000, ' ') + std::string("0,") + "0] junk", root, error));
    std::string too_many = "[0";
    for (int i = 0; i < 100000; ++i) too_many += ",0";
    too_many += "]";
    CHECK(!j::Parse(too_many, root, error));
    double number = 99;
    CHECK(j::Number(R"({"other":{"n":999},"n":12})", "n", number) && number == 12);
    CHECK(!j::Number(R"({"other":{"n":999}})", "n", number) && number == 12);
    CHECK(!j::Number(R"({"n":12abc})", "n", number) && number == 12);
    std::vector<int> values{8, 9};
    CHECK(j::NumberArray(R"({"a":[1,32769]})", "a", 2, values));
    CHECK(values == std::vector<int>({1, 32769}));
    for (const auto invalid : {R"({"a":[1 2]})", R"({"a":[1,2.5]})",
        R"({"a":[1,2147483648]})", R"({"a":[1]})", R"({"a":null})"}) {
        CHECK(!j::NumberArray(invalid, "a", 2, values));
        CHECK(values == std::vector<int>({1, 32769}));
    }
    for (const auto token : {"-9223372036854775808", "9223372036854775807", "9007199254740993", "1.2e1", "10e-1", "-0.0"}) {
        CHECK(j::Parse(std::string("{\"n\":") + token + "}", root, error));
        std::int64_t integer = 99;
        CHECK(j::ReadInteger(root.Find("n"), (std::numeric_limits<std::int64_t>::min)(),
            (std::numeric_limits<std::int64_t>::max)(), integer));
        if (std::string(token) == "9007199254740993") CHECK(integer == 9007199254740993ll);
        if (std::string(token) == "1.2e1") CHECK(integer == 12);
        if (std::string(token) == "10e-1") CHECK(integer == 1);
    }
    for (const auto token : {"1.0000000000000000001", "9223372036854775808", "-9223372036854775809", "1e-1"}) {
        CHECK(j::Parse(std::string("{\"n\":") + token + "}", root, error));
        std::int64_t integer = 99;
        CHECK(!j::ReadInteger(root.Find("n"), (std::numeric_limits<std::int64_t>::min)(),
            (std::numeric_limits<std::int64_t>::max)(), integer) && integer == 99);
    }
    CHECK(j::FieldString(R"({"other":{"name":"wrong"},"name":"\u4e2d\u6587"})", "name") == L"中文");
    const std::wstring original = L"备注\r\n\"中文\"\\\t\U0001f600";
    CHECK(j::Parse("{\"s\":" + j::String(original) + "}", root, error));
    CHECK(j::ReadString(root.Find("s")) == original);
}

void TestLoadoutJsonReadAndRestore() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    const auto document = [](const std::string& fields) {
        return std::string(R"({"format":"isaac_lens_loadout","schema_version":1,"player_index":0)") + fields + "}";
    };
    const auto parse = [&](const std::string& fields) {
        return loadout::ParseLoadoutSnapshot(document(fields), L"fallback");
    };
    const std::string equipment = R"(,"active_items":[1,0,0],"active_charges":[6,0,0],"cards":[1,0,0,0],"pills":[0,0,0,0],"trinkets":[32769,0],"max_trinkets":2,"max_pocket_items":4)";
    const std::string full_health = R"(,"health":{"hearts":6,"max_hearts":6,"soul_hearts":64,"black_hearts":64,"bone_hearts":0,"rotten_hearts":0,"black_heart_mask":4294967295,"bone_heart_mask":0})";
    const auto snapshot = parse(equipment + full_health + R"(,"collectibles":[ {"count":2,"id":1}, {"id" : 3,"count" : 1} ],"name":"\u4e2d\u6587","stats":{"damage":3.5,"luck":-2})");
    CHECK(snapshot.loaded && snapshot.compatible);
    CHECK(snapshot.slots_recorded && snapshot.trinkets[0] == (kTrinketGoldenFlag | 1));
    CHECK(snapshot.collectibles_recorded && snapshot.collectibles.size() == 2);
    CHECK(snapshot.collectibles[0].item_id == 1 && snapshot.collectibles[0].count == 2);
    CHECK(snapshot.metadata.name == L"中文");
    CHECK(std::isnan(snapshot.fire_rate) && std::isnan(snapshot.stats[1]));
    CHECK(snapshot.health_layout_recorded && snapshot.black_heart_mask == 0xffffffffu);
    const auto reordered = parse(R"(,"collectibles":[{"count":2,"note":"not a field: id","id":1}])");
    CHECK(reordered.compatible && reordered.collectibles_recorded && reordered.collectibles.size() == 1);
    for (const auto fields : {"", R"(,"collectibles":null)"}) {
        const auto omitted = parse(fields);
        CHECK(omitted.compatible && !omitted.collectibles_recorded && omitted.collectibles.empty());
        CHECK(!loadout::RecordedRestoreScope(omitted).collectibles);
    }
    const auto empty = parse(R"(,"collectibles":[])");
    CHECK(empty.compatible && empty.collectibles_recorded && empty.collectibles.empty());
    CHECK(loadout::RecordedRestoreScope(empty).collectibles);
    const auto nested = parse(R"(,"other":{"collectibles":[],"resources":{"coins":99}},"resources":{"coins":12},"note":"\"collectibles\":[]")");
    CHECK(nested.compatible && !nested.collectibles_recorded && nested.resources[0] == 12 && nested.resources[1] == -1);
    const auto nulls = parse(R"(,"resources":null,"health":null,"stats":{"damage":null,"fire_rate":null},"active_items":null,"trinkets":null)");
    CHECK(nulls.compatible && !nulls.slots_recorded && !nulls.health_layout_recorded);
    CHECK(nulls.resources[0] == -1 && std::isnan(nulls.stats[0]) && std::isnan(nulls.fire_rate));
    for (const auto fields : {R"(,"collectibles":{})", R"(,"collectibles":[{"id":1}])",
        R"(,"collectibles":[{"id":1,"count":0}])", R"(,"collectibles":[{"id":1.5,"count":2}])",
        R"(,"collectibles":[{"id":1,"count":1},{"id":1,"count":2}])",
        R"(,"resources":{"coins":1.25})", R"(,"resources":{"coins":1.0000000000000000001})",
        R"(,"resources":{"coins":2147483648})", R"(,"stats":{"damage":"3.5"})",
        R"(,"stats":{"fire_rate":0})", R"(,"health":{"black_heart_mask":4294967296})",
        R"(,"health":{"hearts":2,"soul_hearts":2,"rotten_hearts":2,"black_heart_mask":1,"bone_heart_mask":0})",
        R"(,"active_items":[1,0])", R"(,"trinkets":[32769,0.5])", R"(,"max_trinkets":2.5)"}) {
        const auto invalid = parse(fields);
        CHECK(!invalid.compatible && !invalid.collectibles_recorded && !invalid.slots_recorded);
        CHECK(invalid.collectibles.empty() && invalid.resources[0] == -1);
        CHECK(!invalid.compatibility_error.empty());
    }
    CHECK(!loadout::ParseLoadoutSnapshot(document(R"(,"collectibles":[])") + " trailing").compatible);
    CHECK(!loadout::ParseLoadoutSnapshot(R"({"format":"isaac_lens_loadout","schema_version":1.5,"player_index":0})").compatible);
    CHECK(!loadout::ParseLoadoutSnapshot(R"({"format":"isaac_lens_loadout","schema_version":1,"player_index":8})").compatible);
    const auto mod_ids = parse(R"(,"active_items":[1000,0,0],"active_charges":[0,0,0],"cards":[1000,0,0,0],"pills":[0,0,0,0],"trinkets":[33000,0],"collectibles":[{"id":1000,"count":1}],"resources":{"coins":12})");
    CHECK(mod_ids.compatible && mod_ids.slots_recorded && mod_ids.active_items[0] == 1000);
    CHECK(mod_ids.resources[0] == 12 && mod_ids.collectibles[0].item_id == 1000);
    const auto bone = parse(R"(,"health":{"hearts":6,"soul_hearts":62,"rotten_hearts":0,"black_heart_mask":0,"bone_heart_mask":2147483648})");
    CHECK(bone.compatible && bone.health_layout_recorded && bone.bone_heart_mask == 0x80000000u);
    GameStatePacket packet{};
    packet.game_active = 1;
    packet.player_count = 1;
    auto& live = packet.players[0];
    live.flags = player_state_health | player_state_health_layout;
    live.hearts = 6;
    live.max_hearts = 6;
    live.soul_hearts = 64;
    live.black_hearts = 64;
    live.black_heart_mask = 0xffffffffu;
    CHECK(agent_protocol::ValidateGameState(packet) == agent_protocol::SnapshotValidationError::none);
    GameStateStore live_state;
    live_state.StoreSnapshot(agent_protocol::MakeInventorySnapshot(packet, 1));
    std::int32_t value = 0, aux = 0, aux2 = 0;
    CHECK(ReadMutationValue(live_state, 0, mutation_health_layout, value, aux, aux2));
    CHECK(value == 64 && static_cast<std::uint32_t>(aux) == 0xffffffffu && aux2 == 0);
    live.soul_hearts = 62;
    live.black_hearts = 0;
    live.black_heart_mask = 0;
    live.bone_hearts = 1;
    live.bone_heart_mask = 0x80000000u;
    CHECK(agent_protocol::ValidateGameState(packet) == agent_protocol::SnapshotValidationError::none);
    live_state.StoreSnapshot(agent_protocol::MakeInventorySnapshot(packet, 2));
    CHECK(ReadMutationValue(live_state, 0, mutation_health_layout, value, aux, aux2));
    CHECK(value == 62 && static_cast<std::uint32_t>(aux2) == 0x80000000u);
    live.bone_hearts = 0; // Count and layout disagree.
    CHECK(agent_protocol::ValidateGameState(packet) == agent_protocol::SnapshotValidationError::player_state_bounds);
    live.bone_hearts = 1;
    live.black_heart_mask = 0x80000000u; // 31 soul slots cannot have a 32nd black slot.
    CHECK(agent_protocol::ValidateGameState(packet) == agent_protocol::SnapshotValidationError::player_state_bounds);
    live.black_heart_mask = 0;
    live.rotten_hearts = 4;
    CHECK(agent_protocol::ValidateGameState(packet) == agent_protocol::SnapshotValidationError::player_state_bounds);
    constexpr auto capabilities = mutation_capability_red_hearts | mutation_capability_soul_black_layout | mutation_capability_rotten_hearts;
    const loadout::MutationValueReader reader = [](std::int32_t, std::int32_t& value,
        std::int32_t& aux, std::int32_t& aux2, std::int32_t) { value = 0; aux = 0; aux2 = 0; return true; };
    const loadout::RestoreScope health_only{false, false, false, true, false};
    for (const auto& target : {snapshot, bone}) {
        const auto health = loadout::BuildHealthApplyPlan(target, capabilities, reader, 0);
        CHECK(health.ready && health.steps.size() == 2);
        CHECK(static_cast<std::uint32_t>(health.steps.back().target_aux) == target.black_heart_mask);
        CHECK(static_cast<std::uint32_t>(health.steps.back().target_aux2) == target.bone_heart_mask);
        const auto plan = loadout::BuildLoadoutValuePlan(target, {}, capabilities, {}, reader, false, false, health_only);
        CHECK(plan.groups.size() == 1 && plan.groups[0].command == CommandType::set_health);
        CHECK(plan.groups[0].steps.size() == 2);
        for (const auto& step : plan.groups[0].steps) {
            CHECK(value_transaction::ValidStep(CommandType::set_health, step));
        }
    }
    const loadout::MutationValueReader partial_reader = [](std::int32_t kind, std::int32_t& value,
        std::int32_t& aux, std::int32_t& aux2, std::int32_t) {
        value = 0; aux = 0; aux2 = 0; return kind == mutation_red_rotten_layout;
    };
    const auto partial = loadout::BuildLoadoutValuePlan(snapshot, {}, capabilities, {}, partial_reader, false, false, health_only);
    CHECK(partial.groups.empty() && !partial.skipped.empty());
    const auto partial_action = loadout::BuildHealthApplyPlan(snapshot, capabilities, partial_reader, 0);
    CHECK(!partial_action.ready && partial_action.steps.empty());
    CHECK(!loadout::BuildHealthApplyPlan(snapshot, capabilities, {}, 0).ready);
    auto invalid = snapshot;
    invalid.health[5] = 10;
    CHECK(!loadout::BuildHealthApplyPlan(invalid, capabilities, reader, 0).ready);
    CHECK(loadout::BuildLoadoutValuePlan(invalid, {}, capabilities, {}, reader, false, false, health_only).groups.empty());
}

} // namespace

void TestCommandRegistry() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller::commands;
    for (const auto& descriptor : registry) {
        CHECK(Find(descriptor.command) == &descriptor);
        for (int bits = 0; bits < 32; ++bits) {
            Context c;
            c.writable = (bits & 1) != 0;
            c.advanced_mode = (bits & 2) != 0;
            c.capabilities = (bits & 4) ? descriptor.capability : 0;
            c.context_flags = (bits & 8) ? descriptor.context_flags : 0;
            c.room_index = 12;
            c.previous_room_index = (bits & 16) ? 10 : 12;
            c.alive_enemies = (bits & 16) ? 3 : 0;
            bool expected = c.writable &&
                (c.capabilities & descriptor.capability) == descriptor.capability &&
                (c.context_flags & descriptor.context_flags) == descriptor.context_flags;
            if (descriptor.command == CommandType::room_previous)
                expected = expected && c.previous_room_index != c.room_index;
            if (descriptor.command == CommandType::room_clear)
                expected = expected && c.alive_enemies > 0;
            const auto actual = Evaluate(descriptor.command, c);
            CHECK(actual.allowed == expected);
            CHECK(actual.allowed == actual.reason.empty());
        }
    }
    Context c{true, true, mutation_capability_room_previous,
        game_context_floor_room | game_context_previous_room, 1, 12, 10};
    for (int previous : {-1, 12, 169}) {
        c.previous_room_index = previous;
        CHECK(!Evaluate(CommandType::room_previous, c).allowed);
    }
    CHECK(!Evaluate(static_cast<CommandType>(0xffffffffu), c).allowed);
}

void TestValueCapabilityRegistry() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    using namespace isaac_lens::controller::commands;
    const std::pair<CommandType, std::uint64_t> editors[] = {
        {CommandType::set_resource, mutation_capability_coins | mutation_capability_bombs | mutation_capability_keys},
        {CommandType::set_health, mutation_capability_red_hearts | mutation_capability_soul_black_layout | mutation_capability_rotten_hearts},
        {CommandType::set_active_charge, mutation_capability_active_charge},
        {CommandType::set_trinket, mutation_capability_trinket_layout},
        {CommandType::set_card, mutation_capability_card_layout},
        {CommandType::set_pill, mutation_capability_pill_layout},
    };
    for (const auto& [command, required] : editors) {
        CHECK(EditorCapability(command) == required);
        CHECK(EditorAllowed(command, true, required));
        CHECK(!EditorAllowed(command, false, ~std::uint64_t{0}));
        CHECK(!EditorAllowed(command, true, 0));
        for (int bit = 0; bit < 64; ++bit) {
            const auto partial = required & ~(std::uint64_t{1} << bit);
            CHECK(EditorAllowed(command, true, partial) == (partial == required));
        }
    }
    CHECK(!EditorAllowed(CommandType::none, true, ~std::uint64_t{0}));
    CHECK(!HasAll(~std::uint64_t{0}, 0));
    CHECK(ValueCapability(mutation_coins) == mutation_capability_coins);
    CHECK(ValueCapability(mutation_health_layout) == mutation_capability_soul_black_layout);
    CHECK(ValueCapability(mutation_red_rotten_layout) ==
        (mutation_capability_red_hearts | mutation_capability_rotten_hearts));
    // These kinds are deliberately not direct reversible value operations.
    const int unsupported[] = {-1, 0, mutation_soul_hearts, mutation_black_hearts,
                               mutation_broken_hearts, 999};
    for (int kind : unsupported)
        CHECK(ValueCapability(kind) == 0);
    std::unordered_set<int> kinds;
    for (const auto& entry : value_registry) {
        CHECK(kinds.insert(entry.kind).second);
        CHECK(entry.capability != 0);
        CHECK(mutation_rules::MutationCapabilityForKind(entry.kind) == entry.capability);
    }
    CHECK(kinds.size() == 23);
    mutation_rules::ModifierWriteContext c;
    c.writable = true;
    c.capabilities = ~std::uint64_t{0};
    PlayerState player{};
    c.selected_player = &player;
    c.player_count = 1;
    for (int capacity : {0, 1, 2, 3}) {
        player.max_trinkets = capacity;
        player.max_pocket_items = capacity;
        for (bool advanced : {false, true}) {
            c.advanced_mode = advanced;
            CHECK(mutation_rules::SupportsWrite(ModifierRow::coins, c));
            CHECK(mutation_rules::SupportsWrite(ModifierRow::active_charge, c));
            CHECK(mutation_rules::SupportsWrite(ModifierRow::trinket_slot_one, c));
            CHECK(mutation_rules::SupportsWrite(ModifierRow::trinket_slot_two, c) == (capacity >= 2));
            CHECK(mutation_rules::SupportsWrite(ModifierRow::card_slot_two, c) == (capacity >= 2));
            CHECK(mutation_rules::SupportsWrite(ModifierRow::pill_slot_two, c) == (capacity >= 2));
            for (bool slots : {false, true}) {
                player.flags = slots ? player_state_slots : 0;
                CHECK(mutation_rules::SupportsWrite(ModifierRow::active_slot_one, c) == slots);
                CHECK(mutation_rules::SupportsWrite(ModifierRow::active_slot_two, c) == slots);
                CHECK(mutation_rules::SupportsWrite(ModifierRow::active_slot_three, c) == slots);
            }
        }
    }
    c.selected_player_index = 1;
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::card_slot_two, c));
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::active_slot_one, c));
    c.selected_player_index = 0;
    c.selected_player = nullptr;
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::trinket_slot_two, c));
    c.selected_player = &player;
    c.writable = false;
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::coins, c));
    c.writable = true;
    c.capabilities = mutation_capability_coins;
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::coins, c));
    CHECK(HasAll(c.capabilities, ValueCapability(mutation_coins)));
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::active_charge, c));
    c.capabilities = mutation_capability_red_hearts;
    CHECK(!mutation_rules::SupportsWrite(ModifierRow::red_hearts, c));
    c.capabilities = mutation_capability_player_pickup_spawn;
    CHECK(mutation_rules::SupportsWrite(ModifierRow::red_hearts, c));
}

void TestEquipmentPacketRules() {
    using namespace isaac_lens;
    using namespace equipment_commands;
    // Independent copy of the old Agent's pure parameter predicates. Keep
    // live API pointers/capacity reads outside this equivalence comparison.
    const auto old_valid = [](CommandType command, int kind, int value,
                              int slot, int aux, std::uint32_t flags) {
        if (command == CommandType::set_trinket)
            return kind == mutation_trinket_layout && flags == command_flag_none &&
                IsValidTrinketValue(value) && IsValidTrinketValue(slot) &&
                !(value == 0 && slot != 0) && aux >= 1 && aux <= static_cast<int>(kTrinketSlotCount);
        const bool card = command == CommandType::set_card && kind == mutation_card_layout;
        const bool pill = command == CommandType::set_pill && kind == mutation_pill_layout;
        const bool effect = pill && (flags & command_flag_pill_effect) != 0;
        return (effect ? flags == command_flag_pill_effect : flags == command_flag_none) &&
            (card || pill) && slot >= 0 && slot < static_cast<int>(kPocketSlotCount) &&
            (!card || IsValidCardValue(value)) &&
            (!pill || effect || IsValidPillValue(value)) &&
            (!effect || IsValidPillEffect(value)) && aux >= 1 && aux <= static_cast<int>(kPocketSlotCount);
    };
    const int kinds[] = {mutation_trinket_layout, mutation_card_layout, mutation_pill_layout, -1};
    const int values[] = {-1, 0, 1, 14, 15, 49, 50, 97, 98, 189, 190, 2049, 2062, 2063, 32769, 32957};
    const int slots[] = {-1, 0, 1, 2, 3, 189, 190, 32769};
    for (auto command : {CommandType::set_trinket, CommandType::set_card, CommandType::set_pill})
        for (int kind : kinds) for (int value : values) for (int slot : slots)
            for (int capacity : {-1, 0, 1, 2, 3}) for (std::uint32_t flags = 0; flags < 8; ++flags) {
                const auto result = Validate(command, kind, value, slot, capacity, flags);
                CHECK((result == Error::none) == old_valid(command, kind, value, slot, capacity, flags));
                CHECK((result == Error::none) == std::wstring(Message(result)).empty());
            }
    CHECK(!Handles(CommandType::set_health));
    CHECK(Validate(CommandType::set_health, -1, -1, -1, -1, 99) == Error::none);
    // A pill effect of zero is valid, and must not be mistaken for clearing
    // the colour slot. Giant colours and golden trinkets remain accepted.
    CHECK(Validate(CommandType::set_pill, mutation_pill_layout, 0, 0, 1, command_flag_pill_effect) == Error::none);
    CHECK(Validate(CommandType::set_pill, mutation_pill_layout, 2062, 1, 2, 0) == Error::none);
    CHECK(Validate(CommandType::set_trinket, mutation_trinket_layout, 32769, 0, 1, 0) == Error::none);
    CHECK(Validate(CommandType::run_use_active_item, mutation_active_item_one,
                   105, 0, 3, command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_full_charge_active, mutation_active_item_three,
                   489, 2, 0, command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_use_active_item, mutation_active_item_one,
                   105, 1, 3, command_flag_none) == Error::layout);
    CHECK(Validate(CommandType::run_use_card, 42, 0, 1, 2,
                   command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_use_pill, 2062, 0, 0, 1,
                   command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_drop_pocket_item, 42, 0, 1, 2,
                   command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_drop_pocket_item, 2062, 1, 0, 1,
                   command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_drop_trinket, 32769, 21, 0, 2,
                   command_flag_none) == Error::none);
    CHECK(Validate(CommandType::run_drop_trinket, 0, 21, 0, 2,
                   command_flag_none) == Error::value);
    // Static packet checks must not read UI mode or pending-transaction state.
    // The same packet is valid for apply, undo and recovery.
    using namespace isaac_lens::controller;
    for (auto mode : {ValueTransactionMode::apply, ValueTransactionMode::undo, ValueTransactionMode::rollback}) {
        ValueTransactionState state;
        state.active = true;
        state.mode = mode;
        state.command = CommandType::set_card;
        state.steps.push_back(ValueMutationStep{mutation_card_layout, 42, 1, 2});
        const auto step = value_transaction::PrepareSendStep(state, {});
        CHECK(step.available);
        CHECK(step.purpose == value_transaction::PurposeForMode(mode));
        CHECK(Validate(step.command, step.step.kind, step.step.target,
            step.step.target_aux, step.step.target_aux2, step.flags) == Error::none);
    }
}

void TestResourcePacketRules() {
    using namespace isaac_lens;
    using namespace resource_commands;
    const int kinds[] = {mutation_coins, mutation_bombs, mutation_keys, mutation_active_charge, mutation_health_layout, -1};
    for (auto command : {CommandType::set_resource, CommandType::set_active_charge})
        for (int kind : kinds) for (int value : {-1, 0, 99, 100, 9999, 10000})
            for (int slot : {-1, 0, 1, 2, 3}) for (int aux : {-1, 0, 1})
                for (std::uint32_t flags = 0; flags < 8; ++flags) {
                    const bool resource = command == CommandType::set_resource;
                    const bool expected = flags == 0 && aux == 0 && value >= 0 && value <= 9999 &&
                        (resource ? ((kind == mutation_coins || kind == mutation_bombs || kind == mutation_keys) && slot == 0)
                                  : (kind == mutation_active_charge && slot >= 0 && slot < static_cast<int>(kActiveSlotCount)));
                    const auto result = Validate(command, kind, value, slot, aux, flags);
                    CHECK((result == Error::none) == expected);
                    CHECK((result == Error::none) == std::wstring(Message(result)).empty());
                }
    CHECK(!Handles(CommandType::set_health));
    CHECK(Validate(CommandType::set_health, mutation_health_layout, 12, 3, 0, 0) == Error::none);
    using namespace isaac_lens::controller;
    for (int kind : {static_cast<int>(mutation_coins), static_cast<int>(mutation_active_charge)}) {
        ValueTransactionState state;
        state.active = true;
        state.command = kind == mutation_coins ? CommandType::set_resource : CommandType::set_active_charge;
        ValueMutationStep applied{kind, 50, kind == mutation_coins ? 0 : 2, 0};
        applied.before_value = 120; // Recovery must not inherit the editor's 99 cap.
        applied.before_aux = applied.target_aux;
        applied.before_aux2 = 0;
        state.applied_steps.push_back(applied);
        value_transaction::BeginRollback(state, L"test failure");
        const auto step = value_transaction::PrepareSendStep(state, {});
        CHECK(step.available);
        CHECK(step.step.target == 120);
        CHECK(step.step.target_aux == applied.target_aux);
        CHECK(Validate(step.command, step.step.kind, step.step.target,
            step.step.target_aux, step.step.target_aux2, step.flags) == Error::none);
    }
}

void TestHealthLayoutRecovery() {
    using namespace isaac_lens;
    using namespace health_layout;
    CHECK(NonRedValid(64, 0xffffffffu, 0));
    CHECK(NonRedValid(0, 0, 0xffffffffu));
    CHECK(!NonRedValid(64, 0, 1));
    CHECK(!NonRedValid(1, 2, 0));
    CHECK(!NonRedValid(-1, 0, 0));
    CHECK(!NonRedValid(65, 0, 0));
    CHECK(!NonRedValid(2, 0, 4));
    CHECK(RedValid(5, 2));
    CHECK(!RedValid(3, 2));
    CHECK(Validate(CommandType::set_health, mutation_health_layout, 64, -1, 0, 0));
    CHECK(!Validate(CommandType::set_health, mutation_red_rotten_layout, 4, 2, 1, 0));
    const Snapshot before{6, 1, 4, 1, 2};
    auto target = before;
    target.soul = 6;
    target.black = 3;
    for (int scenario = 0; scenario < 5; ++scenario) {
        auto current = before;
        Snapshot after;
        int writes = 0, reads = 0;
        const auto outcome = Apply(before, target, after,
            [&](Snapshot& s) {
                ++reads;
                if (scenario == 4) return false;
                s = current;
                return true;
            },
            [&](const Snapshot& s) {
                ++writes;
                current = s;
                if (writes == 1 && scenario != 0) {
                    current.red = 0; // Bone rebuild collateral must be checked.
                    return scenario == 1; // Also test a lying success result.
                }
                if (writes == 2 && scenario == 3) { current.red = 0; return false; }
                return true;
            });
        CHECK(outcome == (scenario == 0 ? Outcome::success : scenario <= 2 ? Outcome::restored : Outcome::recovery_failed));
        CHECK(writes == (scenario == 0 ? 1 : 2));
        if (scenario == 1 || scenario == 2) CHECK(after == before);
        CHECK(reads == writes);
    }
    Snapshot after;
    int noop_writes = 0;
    CHECK(Apply(before, before, after, [](Snapshot&) { return false; },
        [&](const Snapshot&) { ++noop_writes; return false; }) == Outcome::success);
    CHECK(noop_writes == 0);
    using namespace isaac_lens::controller;
    for (DWORD status : {static_cast<DWORD>(ERROR_PARTIAL_COPY), static_cast<DWORD>(ERROR_EXCEPTION_IN_SERVICE)}) {
        ValueTransactionState state;
        state.active = true;
        state.command = CommandType::set_health;
        state.pending_request_id = 12;
        state.steps.push_back(ValueMutationStep{mutation_health_layout, 6, 3, 2});
        auto packet = TransactionResult(state, status, 4, -1);
        const auto result = value_transaction::ApplyResult(state, packet,
            ValueDisposition(MutationPurpose::value_apply, state), {});
        CHECK(result.critical_failure);
        CHECK(!state.active);
        CHECK(!result.send_next);
    }
}

void TestScalarLifeReadback() {
    using namespace isaac_lens;
    for (int value : {-1, 0, 1, 1000, 1001}) {
        CHECK((resource_commands::Validate(CommandType::run_add_life,
            mutation_extra_lives, value, 0, 0, 0) == resource_commands::Error::none) ==
            (value >= 0 && value <= 1000));
    }
    CHECK(resource_commands::Validate(CommandType::run_add_life, mutation_coins, 1, 0, 0, 0) != resource_commands::Error::none);
    CHECK(resource_commands::Validate(CommandType::run_add_life, mutation_extra_lives, 1, 1, 0, 0) != resource_commands::Error::none);
    CHECK(resource_commands::Validate(CommandType::run_add_life, mutation_extra_lives, 1, 0, 1, 0) != resource_commands::Error::none);
    CHECK(resource_commands::Validate(CommandType::run_add_life, mutation_extra_lives, 1, 0, 0, command_flag_pin_property) != resource_commands::Error::none);
    for (int target : {0, 1, 5, 1000}) {
        int current = 5, before = -1, after = -1, writes = 0;
        CHECK(scalar_readback::Apply(target, 1000, before, after,
            [&] { return current; }, [&](int delta) { current += delta; ++writes; }) == ERROR_SUCCESS);
        CHECK(before == 5 && after == target);
        CHECK(writes == (target == 5 ? 0 : 1));
    }
    int before = -1, after = -1, writes = 0;
    CHECK(scalar_readback::Apply(1001, 1000, before, after,
        [] { return 5; }, [&](int) { ++writes; }) == ERROR_INVALID_PARAMETER);
    CHECK(writes == 0 && before == -1 && after == -1);
    CHECK(scalar_readback::Apply(6, 1000, before, after,
        [] { return -1; }, [&](int) { ++writes; }) == ERROR_NOT_SUPPORTED);
    CHECK(writes == 0);
    CHECK(scalar_readback::Apply(6, 1000, before, after,
        [] { return 5; }, [&](int) { ++writes; }) == ERROR_INVALID_DATA);
    CHECK(before == 5 && after == 5 && writes == 1);
    int reads = 0;
    CHECK(scalar_readback::Apply(6, 1000, before, after,
        [&] { return ++reads == 1 ? 5 : -1; }, [&](int) { ++writes; }) == ERROR_INVALID_DATA);
    CHECK(before == 5 && after == -1);
}

void TestLifeTransactions() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    GameStateStore game;
    game.active = true;
    game.player_count = 1;
    game.player_states[0].flags = player_state_combat;
    game.player_states[0].extra_lives = 3;
    int value = -1, aux = -1, aux2 = -1;
    CHECK(ReadMutationValue(game, 0, mutation_extra_lives, value, aux, aux2, 0));
    CHECK(value == 3 && aux == 0 && aux2 == 0);
    CHECK(!ReadMutationValue(game, 1, mutation_extra_lives, value, aux, aux2, 0));
    game.player_states[0].flags = 0;
    CHECK(!ReadMutationValue(game, 0, mutation_extra_lives, value, aux, aux2, 0));
    CommandHistoryEntry entry{};
    entry.command = CommandType::run_add_life;
    entry.player_index = 0;
    entry.status = ERROR_SUCCESS;
    CHECK(!CanUndoHistoryEntry(entry)); // Older unstructured history stays locked.
    entry.value_changes.push_back({mutation_extra_lives, 2, 5, 0, 0, 0, 0});
    CHECK(CanUndoHistoryEntry(entry));
    entry.value_changes[0].before_aux = -1;
    CHECK(!CanUndoHistoryEntry(entry));
    entry.value_changes[0].before_aux = 0;
    MutationService service;
    const auto capability = [](int kind) { return commands::ValueCapability(kind); };
    auto plan = service.BuildUndoValuePlan(entry, mutation_capability_extra_lives, 0, 0, capability);
    CHECK(plan.valid && plan.steps.size() == 1 && plan.steps[0].target == 2);
    CHECK(plan.steps[0].target_aux == 0 && plan.steps[0].target_aux2 == 0);
    CHECK(!service.BuildUndoValuePlan(entry, 0, 0, 0, capability).valid);
    CHECK(!service.BuildUndoValuePlan(entry, mutation_capability_extra_lives, 1, 0, capability).valid);
    ValueTransactionState state;
    state.active = true;
    state.command = CommandType::run_add_life;
    state.pending_request_id = 300;
    state.steps.push_back({mutation_extra_lives, 5, 0, 0});
    auto packet = TransactionResult(state, ERROR_SUCCESS, 2, 5);
    auto result = value_transaction::ApplyResult(state, packet, ValueDisposition(MutationPurpose::value_apply, state), {});
    CHECK(result.completed_apply && result.completed_steps.size() == 1);
    CHECK(result.completed_steps[0].before_value == 2);
    state = {};
    state.active = true;
    state.command = CommandType::run_add_life;
    state.pending_request_id = 301;
    state.steps.push_back({mutation_extra_lives, 5, 0, 0});
    packet = TransactionResult(state, ERROR_INVALID_DATA, 2, 4);
    result = value_transaction::ApplyResult(state, packet, ValueDisposition(MutationPurpose::value_apply, state), {});
    CHECK(result.send_next && state.mode == ValueTransactionMode::rollback);
    CHECK(state.steps[0].target == 2);
    state.pending_request_id = 302;
    packet = TransactionResult(state, ERROR_INVALID_DATA, 4, -1);
    result = value_transaction::ApplyResult(state, packet, ValueDisposition(MutationPurpose::value_rollback, state), {});
    CHECK(result.critical_failure && !state.active);
}

void TestMoveSpeedUndoAndTypedHistory() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    CommandHistoryEntry entry{};
    entry.request_id = 410;
    entry.session_id = 8;
    entry.command = CommandType::run_set_speed;
    entry.player_index = 1;
    entry.status = ERROR_SUCCESS;
    CHECK(!CanUndoHistoryEntry(entry)); // An unstructured legacy edit is unsafe.
    entry.value_changes.push_back({0, 100, 175, 0, 0, 0, 0});
    CHECK(CanUndoHistoryEntry(entry));

    int generic_reads = 0;
    const history::MutationValueReader generic = [&](int, int, int, int&, int&, int&) {
        ++generic_reads;
        return true;
    };
    int live_speed = 175, read_player = -1;
    const history::MoveSpeedReader speed = [&](int player, int& value) {
        read_player = player;
        value = live_speed;
        return true;
    };
    CHECK(!history::MatchesCurrentState(entry, 8, 1, mutation_capability_run_speed,
        {}, generic)); // No speed reader must not fall through to kind 0.
    CHECK(history::MatchesCurrentState(entry, 8, 1, mutation_capability_run_speed,
        {}, generic, speed));
    CHECK(read_player == 1 && generic_reads == 0);
    live_speed = 176;
    CHECK(!history::MatchesCurrentState(entry, 8, 1, mutation_capability_run_speed,
        {}, generic, speed));
    live_speed = 175;
    CHECK(!history::MatchesCurrentState(entry, 9, 1, mutation_capability_run_speed,
        {}, generic, speed));
    CHECK(!history::MatchesCurrentState(entry, 8, 0, mutation_capability_run_speed,
        {}, generic, speed));
    CHECK(!history::MatchesCurrentState(entry, 8, 1, 0, {}, generic, speed));
    CHECK(!history::MatchesCurrentState(entry, 8, 1, mutation_capability_run_speed,
        {}, generic, [](int, int&) { return false; }));

    MutationService service;
    int kind_capability_reads = 0;
    const auto capability = [&](int kind) {
        ++kind_capability_reads;
        return commands::ValueCapability(kind);
    };
    const auto plan = service.BuildUndoValuePlan(entry, mutation_capability_run_speed,
        1, 0, capability);
    CHECK(plan.valid && plan.steps.size() == 1);
    CHECK(plan.steps.front().kind == 0 && plan.steps.front().target == 100);
    CHECK(plan.steps.front().target_aux == 0 && plan.steps.front().target_aux2 == 0);
    CHECK(kind_capability_reads == 0);
    CHECK(!service.BuildUndoValuePlan(entry, 0, 1, 0, capability).valid);
    CHECK(!service.BuildUndoValuePlan(entry, mutation_capability_run_speed, 0, 0, capability).valid);
    for (int bad : {-1, 0, 9, 501}) {
        auto invalid = entry;
        invalid.value_changes.front().before_value = bad;
        CHECK(!CanUndoHistoryEntry(invalid));
        CHECK(!service.BuildUndoValuePlan(invalid, mutation_capability_run_speed,
            1, 0, capability).valid);
        invalid = entry;
        invalid.value_changes.front().after_value = bad;
        CHECK(!CanUndoHistoryEntry(invalid));
    }
    auto invalid = entry;
    invalid.value_changes.front().kind = mutation_coins;
    CHECK(!CanUndoHistoryEntry(invalid));
    invalid = entry;
    invalid.value_changes.front().after_aux2 = -1;
    CHECK(!CanUndoHistoryEntry(invalid));
    invalid = entry;
    invalid.value_changes.push_back(entry.value_changes.front());
    CHECK(!CanUndoHistoryEntry(invalid));
    auto legacy_speed = entry;
    auto& legacy_change = legacy_speed.value_changes.front();
    legacy_change.before_aux = legacy_change.after_aux = -1;
    legacy_change.before_aux2 = legacy_change.after_aux2 = -1;
    CHECK(CanUndoHistoryEntry(legacy_speed));
    CHECK(history::MatchesCurrentState(legacy_speed, 8, 1, mutation_capability_run_speed,
        {}, generic, speed));
    const auto legacy_plan = service.BuildUndoValuePlan(legacy_speed,
        mutation_capability_run_speed, 1, 0, capability);
    CHECK(legacy_plan.valid);
    CHECK(legacy_plan.steps.front().target_aux == 0 &&
        legacy_plan.steps.front().target_aux2 == 0);

    ValueTransactionState state;
    state.active = true;
    state.command = CommandType::run_set_speed;
    state.player_index = 1;
    state.pending_request_id = 411;
    state.steps = plan.steps;
    state.mode = ValueTransactionMode::undo;
    const auto result = value_transaction::ApplyResult(state,
        TransactionResult(state, ERROR_SUCCESS, 175, 100),
        ValueDisposition(MutationPurpose::value_undo, state), {});
    CHECK(result.completed_undo && result.completed_command == CommandType::run_set_speed);
    CHECK(result.completed_steps.front().after_value == 100);

    state = {};
    state.active = true;
    state.command = CommandType::run_set_property;
    state.pending_request_id = 412;
    state.steps = {{mutation_luck, 50, 0, 0}};
    const auto negative_luck = value_transaction::ApplyResult(state,
        TransactionResult(state, ERROR_SUCCESS, -150, 50),
        ValueDisposition(MutationPurpose::value_apply, state), {});
    CHECK(negative_luck.completed_apply);
    CHECK(negative_luck.completed_steps.front().before_value == -150);
    state = {};
    state.active = true;
    state.command = CommandType::run_set_property;
    state.pending_request_id = 413;
    state.steps = {{mutation_luck, 50, 0, 0}};
    const auto unknown_luck = value_transaction::ApplyResult(state,
        TransactionResult(state, ERROR_NOT_SUPPORTED, -1, -1),
        ValueDisposition(MutationPurpose::value_apply, state), {});
    CHECK(!unknown_luck.completed_apply && !state.active);
    state = {};
    state.command = CommandType::run_set_property;
    state.applied_steps = {{mutation_luck, 50, 0, 0, -150, 50, -1, -1, -1, -1}};
    value_transaction::BeginRollback(state, L"后续发送失败");
    CHECK(state.steps.front().target == -150 && state.steps.front().target_aux == 0 &&
          state.steps.front().target_aux2 == 0);

    CHECK(history::ValueLabel(CommandType::run_set_speed, 0) == L"移速");
    CHECK(history::FormatValue(CommandType::run_set_speed, 0, 175) == L"1.75");
    CHECK(history::FormatValue(CommandType::run_set_property, mutation_damage, 375) == L"3.75");
    CHECK(history::FormatValue(CommandType::run_set_property, mutation_range, 650) == L"6.5");
    CHECK(history::FormatValue(CommandType::run_set_property, mutation_luck, -150) == L"-1.5");
    CHECK(history::FormatValue(CommandType::run_set_max_hearts, mutation_red_max, 5) == L"2.5");
    CHECK(history::FormatValue(CommandType::set_health, mutation_red_hearts, 5) == L"2.5");
    CHECK(history::FormatValue(CommandType::run_add_life, mutation_extra_lives, 3) == L"3");
    history::FormatCallbacks callbacks;
    callbacks.item_display_name = [](int id) { return id == 1 ? L"测试主动道具" : L"未知"; };
    CHECK(history::FormatValue(CommandType::run_set_active_item, mutation_active_item_one,
        1, callbacks) == L"测试主动道具");
    CHECK(history::FormatValue(CommandType::run_set_active_item, mutation_active_item_one,
        0, callbacks) == L"空");
    const auto lines = history::FormatEntries({entry}, callbacks);
    CHECK(lines.size() == 1);
    CheckContains(lines.front(), L"移速");
    CheckContains(lines.front(), L"1→1.75");
    CHECK(lines.front().find(L"100→175") == std::wstring::npos);
    auto property = entry;
    property.command = CommandType::run_set_property;
    property.value_changes = {{mutation_damage, 350, 725, 0, 0, 0, 0}};
    const auto property_lines = history::FormatEntries({property}, {});
    CheckContains(property_lines.front(), L"伤害 3.5→7.25");
    CHECK(property_lines.front().find(L"命令") == std::wstring::npos);

    // Agent 36 scalar replies leave unused fields at -1. Do not compare them
    // to the snapshot's zeroes or send them back as actual slot parameters.
    property.value_changes = {{mutation_luck, -150, -50, -1, -1, -1, -1}};
    CHECK(CanUndoHistoryEntry(property));
    const auto property_reader = [](int player, int kind, int slot,
                                    int& value, int& aux, int& aux2) {
        if (player != 1 || kind != mutation_luck || slot != 0) return false;
        value = -50;
        aux = aux2 = 0;
        return true;
    };
    CHECK(history::MatchesCurrentState(property, 8, 1, mutation_capability_run_properties,
        {}, property_reader));
    const auto property_plan = service.BuildUndoValuePlan(property,
        mutation_capability_run_properties, 1, 0, capability);
    CHECK(property_plan.valid && property_plan.steps.front().target == -150);
    CHECK(property_plan.steps.front().target_aux == 0 &&
        property_plan.steps.front().target_aux2 == 0);
    property.value_changes.front().before_value = -10000001;
    CHECK(!CanUndoHistoryEntry(property));
    property.value_changes.front() = {mutation_fire_rate, 3001, 300, -1, -1, -1, -1};
    CHECK(!CanUndoHistoryEntry(property));
    property.value_changes.front() = {mutation_fire_rate, 100, 300, -1, -1, -1, -1};
    CHECK(CanUndoHistoryEntry(property));
    property.value_changes.front().after_aux = 1;
    CHECK(!CanUndoHistoryEntry(property));

    auto max_hearts = entry;
    max_hearts.command = CommandType::run_set_max_hearts;
    max_hearts.value_changes = {{mutation_red_max, 4, 6, -1, -1, -1, -1}};
    CHECK(CanUndoHistoryEntry(max_hearts));
    const auto max_plan = service.BuildUndoValuePlan(max_hearts,
        mutation_capability_max_hearts, 1, 0, capability);
    CHECK(max_plan.valid && max_plan.steps.front().target == 4);
    CHECK(max_plan.steps.front().target_aux == 0 && max_plan.steps.front().target_aux2 == 0);
    max_hearts.value_changes.front().before_value = 4097;
    CHECK(!CanUndoHistoryEntry(max_hearts));
}

void TestBatchFirstItemAndTransportFlags() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    std::wstring error;
    MutationService service;
    CHECK(service.BeginBatchPlan(CommandType::add_collectible, {}, 1, {1, 2},
        {command_flag_allow_protected_collectible, command_flag_none}, false, L"busy"));
    const auto first = service.CurrentBatchSendStep();
    CHECK(first.available && first.item_id == 1 && first.player_index == 1);
    CHECK(first.flags == command_flag_allow_protected_collectible);
    PendingMutationState pending{};
    pending.active = true;
    pending.request_id = 412;
    pending.session_id = 8;
    pending.command = first.command;
    pending.player_index = first.player_index;
    pending.item_id = first.item_id;
    pending.flags = first.flags;
    pending.purpose = MutationPurpose::normal;
    CHECK(!service.RegisterPendingMutation(pending, false, error));
    pending.purpose = MutationPurpose::batch;
    pending.flags = command_flag_none;
    CHECK(!service.RegisterPendingMutation(pending, false, error));
    pending.flags = first.flags;
    CHECK(service.RegisterPendingMutation(pending, false, error));

    CHECK(command_transport::ValidateMutationCommand(CommandType::set_resource,
        1, command_flag_resource_delta, error));
    CHECK(!command_transport::ValidateMutationCommand(CommandType::set_resource,
        kMaxPlayers, command_flag_resource_delta, error));
    CHECK(!command_transport::ValidateMutationCommand(CommandType::set_resource,
        1, command_flag_resource_delta | command_flag_pin_property, error));
    const CommandType other_commands[] = {CommandType::set_health,
        CommandType::set_active_charge, CommandType::set_pill, CommandType::set_card,
        CommandType::add_collectible, CommandType::run_set_speed,
        CommandType::room_spawn_basic_pickup, CommandType::room_spawn_player_pickup};
    for (auto command : other_commands) {
        CHECK(!command_transport::ValidateMutationCommand(command, 1,
            command_flag_resource_delta, error));
    }
    CHECK(command_transport::ValidateMutationCommand(CommandType::run_set_speed,
        1, command_flag_pin_property, error));
    CHECK(command_transport::ValidateMutationCommand(CommandType::set_pill,
        1, command_flag_pill_effect, error));
}

void TestResolverCommandRequirements() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    const std::pair<CommandType, std::uint32_t> expected[] = {
        {CommandType::add_collectible, resolver_add_collectible | resolver_get_collectible_num},
        {CommandType::remove_collectible, resolver_remove_collectible | resolver_get_collectible_num},
        {CommandType::set_resource, 0},
        {CommandType::set_health, 0},
        {CommandType::set_active_charge, resolver_set_active_charge},
        {CommandType::set_trinket, resolver_trinket_mutation},
        {CommandType::set_card, resolver_card_pill_mutation},
        {CommandType::set_pill, resolver_card_pill_mutation},
        {CommandType::room_clear, resolver_room_clear},
        {CommandType::room_previous, resolver_room_previous},
        {CommandType::room_open_doors, resolver_room_doors},
        {CommandType::room_reset, resolver_room_change},
        {CommandType::room_spawn_enemy, resolver_room_change},
        {CommandType::run_set_speed, resolver_player_properties},
        {CommandType::run_set_property, resolver_player_properties},
        {CommandType::run_add_life, resolver_player_combat},
        {CommandType::run_set_god_mode, 0},
    };
    for (const auto& [command, flag] : expected) CHECK(RequiredResolverFlagForCommand(command) == flag);
    CHECK(RequiredResolverFlagForCommand(CommandType::none) == 0);
    CHECK(RequiredResolverFlagForCommand(CommandType::shutdown) == 0);
    CHECK(RequiredResolverFlagForCommand(CommandType::room_spawn_player_pickup) == 0);
}

void TestPartialRuntimeWriteGates() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;

    WriteGateContext context;
    context.pipe_connected_to_target = true;
    context.supported_build = true;
    context.resolver_report_received = true;
    context.dispatcher_ready = true;
    context.inventory_active = true;
    context.player_count = 1;
    context.resolver_flags = runtime_resolver::kRequiredSnapshotResolvers |
                             resolver_get_num_coins;
    context.capabilities = mutation_capability_coins;

    WriteGateRequirement resource;
    resource.resolver_flags = RequiredResolverFlagForCommand(CommandType::set_resource);
    resource.capabilities = mutation_capability_coins;
    resource.require_inventory = true;
    resource.require_player = true;
    CHECK((context.resolver_flags & resolver_add_resources) == 0);
    CHECK(EvaluateWriteGate(context, resource).allowed);
    context.capabilities = mutation_capability_none;
    const auto missing_coins = EvaluateWriteGate(context, resource);
    CHECK(!missing_coins.allowed);
    CHECK(missing_coins.state == WriteGateState::capability_missing);
    context.capabilities = mutation_capability_coins;
    resource.capabilities = mutation_capability_bombs;
    CHECK(!EvaluateWriteGate(context, resource).allowed);
    CHECK(EvaluateWriteGate(context, resource).state == WriteGateState::capability_missing);

    // Red-heart editing likewise depends on its paired native methods, not
    // on all unrelated soul/bone/rotten-heart methods being present.
    WriteGateRequirement health = resource;
    health.resolver_flags = RequiredResolverFlagForCommand(CommandType::set_health);
    health.capabilities = mutation_capability_red_hearts;
    context.capabilities = mutation_capability_red_hearts;
    CHECK((context.resolver_flags & resolver_add_health) == 0);
    CHECK(EvaluateWriteGate(context, health).allowed);
    context.capabilities = mutation_capability_none;
    CHECK(!EvaluateWriteGate(context, health).allowed);

    // A collectible writer alone is deliberately insufficient: preserve
    // readback verification even when partial resource editing is available.
    WriteGateRequirement item = resource;
    item.capabilities = mutation_capability_none;
    item.resolver_flags = RequiredResolverFlagForCommand(CommandType::add_collectible);
    context.resolver_flags = runtime_resolver::kRequiredSnapshotResolvers |
                             resolver_add_collectible | resolver_remove_collectible;
    CHECK(!EvaluateWriteGate(context, item).allowed);
    CHECK(EvaluateWriteGate(context, item).state == WriteGateState::resolver_missing);
    item.resolver_flags = RequiredResolverFlagForCommand(CommandType::remove_collectible);
    CHECK(!EvaluateWriteGate(context, item).allowed);
    context.resolver_flags |= resolver_get_collectible_num;
    CHECK(EvaluateWriteGate(context, item).allowed);
    item.resolver_flags = RequiredResolverFlagForCommand(CommandType::add_collectible);
    CHECK(EvaluateWriteGate(context, item).allowed);
}

void TestPartialRuntimeResolvers() {
    using namespace isaac_lens;
    using agent_handshake::HasRequiredDispatcherResolvers;
    using runtime_resolver::kRequiredSnapshotResolvers;

    // A build with usable health/resource getters must keep reading the run
    // even if every collectible writer, getter and unused marker is absent.
    const std::uint32_t readable = kRequiredSnapshotResolvers |
        resolver_get_num_coins | resolver_get_num_bombs | resolver_get_num_keys |
        resolver_get_hearts | resolver_get_max_hearts;
    CHECK(HasRequiredDispatcherResolvers(kRequiredSnapshotResolvers));
    CHECK(HasRequiredDispatcherResolvers(readable));
    CHECK(runtime_resolver::MissingSnapshotResolvers(readable) == 0);
    CHECK(!HasRequiredDispatcherResolvers(0));
    CHECK(!HasRequiredDispatcherResolvers(resolver_game_global));
    CHECK(!HasRequiredDispatcherResolvers(resolver_get_num_players));
    CHECK(runtime_resolver::MissingSnapshotResolvers(resolver_game_global) ==
          resolver_get_num_players);
    CHECK(runtime_resolver::MissingSnapshotResolvers(resolver_get_num_players) ==
          resolver_game_global);

    const std::uint32_t optional[] = {
        resolver_get_player, resolver_has_collectible, resolver_add_collectible,
        resolver_remove_collectible, resolver_get_collectible_num,
    };
    std::uint32_t full = readable;
    for (const auto flag : optional) full |= flag;
    for (const auto flag : optional) {
        CHECK(HasRequiredDispatcherResolvers(full & ~flag));
    }
    const auto report = agent_handshake::BuildResolverReport(readable, 0x400000, 0);
    CHECK(report.resolved_flags == readable);

    // Partial player groups are already legal on the wire. Do not invent
    // role/health/inventory values just to keep a resource-only run visible.
    GameStatePacket packet{};
    packet.game_active = 1;
    packet.player_count = 1;
    packet.players[0].flags = player_state_resources;
    packet.players[0].coins = 12;
    packet.players[0].bombs = 3;
    packet.players[0].keys = 4;
    CHECK(controller::agent_protocol::ValidateGameState(packet) ==
          controller::agent_protocol::SnapshotValidationError::none);
    const auto inventory = controller::agent_protocol::MakeInventorySnapshot(packet, 5);
    CHECK(inventory.active);
    CHECK(!inventory.collectibles_available);
    CHECK(inventory.players[0].flags == player_state_resources);
    CHECK(inventory.players[0].coins == 12);
    auto empty_but_read = packet;
    empty_but_read.total_collectible_types = kMaxSupportedCollectibleId + 1;
    const auto confirmed_empty = controller::agent_protocol::MakeInventorySnapshot(empty_but_read, 5);
    CHECK(confirmed_empty.collectibles_available);
    CHECK(confirmed_empty.collectibles.empty());
    packet.players[0].coins = -1;
    CHECK(controller::agent_protocol::ValidateGameState(packet) ==
          controller::agent_protocol::SnapshotValidationError::player_state_bounds);
}

void TestRuntimeReadReportProtocol() {
    using namespace isaac_lens;

    // This new packet has a fixed 12-byte header plus four 32-bit fields.
    // Controller and agent must agree on its layout before reporting a fault.
    CHECK(kProtocolVersion == 37);
    CHECK(sizeof(PacketHeader) == 12);
    CHECK(sizeof(RuntimeReadReportPacket) == 28);
    CHECK(offsetof(RuntimeReadReportPacket, status) == sizeof(PacketHeader));
    CHECK(offsetof(RuntimeReadReportPacket, available_groups) == 16);
    CHECK(offsetof(RuntimeReadReportPacket, failed_groups) == 20);
    CHECK(offsetof(RuntimeReadReportPacket, exception_code) == 24);

    RuntimeReadReportPacket report{};
    report.header = MakeHeader<RuntimeReadReportPacket>(PacketType::runtime_read_report);
    report.status = ERROR_PARTIAL_COPY;
    report.available_groups = runtime_read_players | runtime_read_health |
                              runtime_read_resources;
    report.failed_groups = runtime_read_slots | runtime_read_collectibles;
    report.exception_code = EXCEPTION_ACCESS_VIOLATION;
    CHECK(IsValidHeader(report.header));
    CHECK(report.header.packet_type == PacketType::runtime_read_report);
    CHECK(report.header.packet_size == sizeof(RuntimeReadReportPacket));
    CHECK(report.header.protocol_version == kProtocolVersion);

    std::array<unsigned char, sizeof(RuntimeReadReportPacket)> wire{};
    std::memcpy(wire.data(), &report, wire.size());
    RuntimeReadReportPacket received{};
    std::memcpy(&received, wire.data(), wire.size());
    CHECK(IsValidHeader(received.header));
    CHECK(received.status == ERROR_PARTIAL_COPY);
    CHECK(received.available_groups == report.available_groups);
    CHECK(received.failed_groups == report.failed_groups);
    CHECK(received.exception_code == EXCEPTION_ACCESS_VIOLATION);

    // A version-34 peer cannot accept the new packet through a valid header.
    auto previous_header = report.header;
    previous_header.protocol_version = 34;
    CHECK(!IsValidHeader(previous_header));
    auto invalid_header = report.header;
    invalid_header.packet_size = sizeof(PacketHeader) - 1;
    CHECK(!IsValidHeader(invalid_header));

    // Report the true missing snapshot entry point without conflating it with
    // absent collectible writers or unrelated health/resource accessors.
    const auto partial = agent_handshake::BuildResolverReport(
        resolver_game_global | resolver_get_num_coins | resolver_get_hearts,
        0x400000, mutation_capability_none);
    CHECK(runtime_resolver::MissingSnapshotResolvers(partial.resolved_flags) ==
          resolver_get_num_players);
    CHECK(!agent_handshake::HasRequiredDispatcherResolvers(partial.resolved_flags));
    const auto complete = agent_handshake::BuildResolverReport(
        partial.resolved_flags | resolver_get_num_players, 0x400000,
        mutation_capability_none);
    CHECK(runtime_resolver::MissingSnapshotResolvers(complete.resolved_flags) == 0);
    CHECK(agent_handshake::HasRequiredDispatcherResolvers(complete.resolved_flags));
    CHECK(complete.mutation_capabilities == mutation_capability_none);
}

void TestBasicPickupPresets() {
    using namespace isaac_lens::controller::items;
    int variant = 0, subtype = 0, count = 0;
    CHECK(ParseBasicPickupPreset(L"大炸弹", variant, subtype, count));
    CHECK(variant == 40 && subtype == 7 && count == 1);
    CHECK(ParseBasicPickupPreset(L"巨型炸弹", variant, subtype, count));
    CHECK(variant == 40 && subtype == 7);
    CHECK(ParseBasicPickupPreset(L"金炸弹", variant, subtype, count));
    CHECK(variant == 40 && subtype == 4);
    CHECK(ParseBasicPickupPreset(L"双倍炸弹", variant, subtype, count));
    CHECK(variant == 40 && subtype == 2);
    CHECK(ParseBasicPickupPreset(L"巨型电池", variant, subtype, count));
    CHECK(variant == 90 && subtype == 3);
    CHECK(!ParseBasicPickupPreset(L"未知掉落", variant, subtype, count));
    CHECK(ParseBasicPickupParameters(L"40,4,3", variant, subtype, count));
    CHECK(variant == 40 && subtype == 4 && count == 3);
}

void TestPickupCatalogFallback() {
    using namespace isaac_lens::controller::pickups;
    Catalog catalog;
    CHECK(catalog.Entries().size() >= 350);
    CHECK(catalog.EntriesFor(Category::hearts).size() == 13);
    CHECK(catalog.EntriesFor(Category::coins).size() == 8);
    CHECK(catalog.EntriesFor(Category::bombs).size() == 9);
    CHECK(catalog.EntriesFor(Category::trinkets).size() == 189);
    CHECK(catalog.EntriesFor(Category::bombs, L"金炸弹").size() == 1);
    CHECK(catalog.EntriesFor(Category::bombs, L"5.40.7").size() == 1);
    CHECK(catalog.EntriesFor(Category::bombs, L"40,2").size() == 1);
    CHECK(catalog.EntriesFor(Category::bombs, L"不存在").empty());

    const Entry* giga = catalog.Find(40, 7);
    CHECK(giga != nullptr);
    CHECK(giga->name == L"巨型炸弹");
    CHECK(giga->safety == Safety::caution);
    CHECK(SupportsMethod(*giga, SpawnMethod::room));

    const Entry* coin = catalog.Find(20, 2);
    CHECK(coin != nullptr);
    CHECK(coin->resource_kind == isaac_lens::mutation_coins);
    CHECK(coin->resource_amount == 5);
    CHECK(SupportsMethod(*coin, SpawnMethod::resource));

    const Entry* progression = catalog.Find(110, 0);
    CHECK(progression != nullptr);
    CHECK(progression->safety == Safety::caution);
    CHECK(SupportsMethod(*progression, SpawnMethod::room));

    const Entry* crime_weapon = catalog.Find(420, 0);
    CHECK(crime_weapon != nullptr && SupportsMethod(*crime_weapon, SpawnMethod::room));
    const Entry* crime_ammo = catalog.Find(421, 1);
    CHECK(crime_ammo != nullptr && SupportsMethod(*crime_ammo, SpawnMethod::room));
}

void TestGameEventTracker() {
    using namespace isaac_lens::controller;
    using namespace isaac_lens::controller::game_events;

    GameStateStore previous;
    InventorySnapshot baseline;
    baseline.session_id = 42;
    baseline.snapshot_sequence = 1;
    baseline.active = true;
    baseline.player_count = 1;
    baseline.room_index = 3;
    baseline.room_type = 1;
    baseline.alive_enemies = 2;
    baseline.players[0].flags = isaac_lens::player_state_resources |
        isaac_lens::player_state_health | isaac_lens::player_state_properties |
        isaac_lens::player_state_slots | isaac_lens::player_state_combat;
    baseline.players[0].coins = 4;
    baseline.players[0].bombs = 1;
    baseline.players[0].keys = 2;
    baseline.players[0].hearts = 4;
    baseline.players[0].max_hearts = 6;
    baseline.players[0].damage = 3.5f;
    baseline.players[0].move_speed = 1.0f;
    baseline.players[0].tear_range = 260.0f;
    baseline.players[0].shot_speed = 1.0f;
    baseline.players[0].max_fire_delay = 9.0f;
    baseline.collectibles.push_back({1, 1});

    const Formatters formatters{
        [](int id) { return L"道具" + std::to_wstring(id); },
        [](int type) { return L"房型" + std::to_wstring(type); },
        [](float value) { return static_cast<double>(value) / 40.0; },
    };
    Tracker tracker;
    CHECK(tracker.Observe(previous, baseline, formatters));
    CHECK(tracker.Events().size() == 1);
    CHECK(tracker.Events().front().category == Category::system);
    CHECK(tracker.Filtered(Filter::collectible).empty());
    previous.StoreSnapshot(baseline);

    InventorySnapshot changed = baseline;
    changed.snapshot_sequence = 2;
    changed.frame_count = 300;
    changed.room_index = 4;
    changed.alive_enemies = 0;
    changed.players[0].coins = 9;
    changed.players[0].hearts = 2;
    changed.players[0].damage = 4.0f;
    changed.players[0].active_items[0] = 105;
    changed.collectibles.push_back({182, 1});
    CHECK(tracker.Observe(previous, changed, formatters));
    CHECK(tracker.Filtered(Filter::collectible).size() == 1);
    CHECK(tracker.Filtered(Filter::survival).size() == 2);
    CHECK(tracker.Filtered(Filter::properties).size() == 1);
    CHECK(tracker.Filtered(Filter::equipment).size() == 1);
    CHECK(tracker.Filtered(Filter::room).size() == 2);
    const auto collectible_index = tracker.Filtered(Filter::collectible).front();
    CHECK(tracker.Events()[collectible_index].item_id == 182);
    CheckContains(FormatEventLine(tracker.Events()[collectible_index]), L"00:00:10");
    CheckContains(FormatEventLine(tracker.Events()[collectible_index]), L"道具182");

    previous.StoreSnapshot(changed);
    InventorySnapshot switched = changed;
    switched.snapshot_sequence = 3;
    switched.player_count = 2;
    switched.selected_player_index = 1;
    switched.players[1] = changed.players[0];
    switched.players[1].coins = 99;
    const std::size_t before_switch = tracker.Events().size();
    CHECK(tracker.Observe(previous, switched, formatters));
    CHECK(tracker.Events().size() == before_switch + 1);
    CHECK(tracker.Events().back().category == Category::system);

    const auto retired_id = tracker.Events().front().id;
    previous.StoreSnapshot(switched);
    for (int index = 0; index < 505; ++index) {
        ++switched.snapshot_sequence;
        switched.players[1].coins = (index % 2 == 0) ? 98 : 99;
        CHECK(tracker.Observe(previous, switched, formatters));
        previous.StoreSnapshot(switched);
    }
    CHECK(tracker.Events().size() == 500);
    CHECK(tracker.FindById(retired_id) == nullptr);
    const auto latest_id = tracker.Events().back().id;
    CHECK(tracker.FindById(latest_id) == &tracker.Events().back());
    tracker.Clear();
    CHECK(tracker.FindById(latest_id) == nullptr);
    ++switched.snapshot_sequence;
    switched.players[1].coins = 97;
    CHECK(tracker.Observe(previous, switched, formatters));
    CHECK(tracker.Events().back().id != latest_id);
}

void TestParameterizedHotkeyPresets() {
    using namespace isaac_lens::controller;

    CHECK(IsPresetAction(HotkeyAction::preset_1));
    CHECK(!IsPresetAction(HotkeyAction::spawn_enemy));
    CHECK(PresetIndexForAction(HotkeyAction::preset_8).value() == 7);
    CHECK(PresetActionAt(3) == HotkeyAction::preset_4);

    HotkeyPreset pickup;
    pickup.name = L"脚边巨型炸弹";
    pickup.type = HotkeyPresetType::spawn_basic_pickup;
    pickup.option = static_cast<int>(HotkeyPresetOption::player);
    pickup.values = {40, 7, 1, 0};
    std::wstring error;
    CHECK(ValidateHotkeyPreset(pickup, error));
    CheckContains(DescribeHotkeyPreset(pickup), L"5.40.7");
    CheckContains(DescribeHotkeyPreset(pickup), L"玩家脚边");

    HotkeyPreset loadout;
    loadout.name = L"测试配装";
    loadout.type = HotkeyPresetType::apply_loadout_items;
    loadout.text = L"example.json";
    CHECK(ValidateHotkeyPreset(loadout, error));
    loadout.text = L"..\\example.json";
    CHECK(!ValidateHotkeyPreset(loadout, error));

    HotkeyPreset active;
    active.name = L"使用副主动槽";
    active.type = HotkeyPresetType::use_active_slot;
    active.values[0] = 2;
    CHECK(ValidateHotkeyPreset(active, error));
    CheckContains(DescribeHotkeyPreset(active), L"主动道具槽 2");
    active.values[0] = 4;
    CHECK(!ValidateHotkeyPreset(active, error));

    HotkeyPreset pocket;
    pocket.name = L"丢弃第二口袋槽";
    pocket.type = HotkeyPresetType::drop_pocket_slot;
    pocket.values[0] = 2;
    CHECK(ValidateHotkeyPreset(pocket, error));
    CheckContains(DescribeHotkeyPreset(pocket), L"口袋槽 2");
    pocket.values[0] = 0;
    CHECK(!ValidateHotkeyPreset(pocket, error));

    HotkeyPreset trinket;
    trinket.name = L"丢弃第二饰品槽";
    trinket.type = HotkeyPresetType::drop_trinket_slot;
    trinket.values[0] = 2;
    CHECK(ValidateHotkeyPreset(trinket, error));
    CheckContains(DescribeHotkeyPreset(trinket), L"饰品槽 2");

    HotkeyManager manager;
    CHECK(manager.BindingCount() == 43 + kHotkeyPresetSlotCount);
    CHECK(manager.SetPreset(0, pickup, error));
    CHECK(manager.PresetForAction(HotkeyAction::preset_1).has_value());
    CHECK(manager.BindingAt(43).display_name == L"脚边巨型炸弹");
}

void TestTemporaryCheckpoint() {
    using namespace isaac_lens::controller;
    using namespace isaac_lens::controller::test_checkpoint;

    GameStateStore game;
    game.active = true;
    game.session_id = 77;
    game.player_count = 1;
    game.stage = 4;
    game.room_index = 12;
    game.collectibles = {{1, 2}, {105, 1}};
    game.collectibles_available = true;
    game.selected_player = 0;
    auto& player = game.player_states[0];
    player.flags = isaac_lens::player_state_type |
        isaac_lens::player_state_resources |
        isaac_lens::player_state_health |
        isaac_lens::player_state_health_layout |
        isaac_lens::player_state_properties |
        isaac_lens::player_state_slots |
        isaac_lens::player_state_trinket_capacity |
        isaac_lens::player_state_pocket_capacity;
    player.player_type = 3;
    player.coins = 19;
    player.bombs = 7;
    player.keys = 4;
    player.hearts = 4;
    player.max_hearts = 6;
    player.soul_hearts = 2;
    player.rotten_hearts = 1;
    player.black_heart_mask = 1;
    player.bone_heart_mask = 0;
    player.damage = 4.25f;
    player.move_speed = 1.15f;
    player.tear_range = 260.0f;
    player.shot_speed = 1.05f;
    player.luck = 2.0f;
    player.max_fire_delay = 9.0f;
    player.active_items[0] = 105;
    player.active_charges[0] = 4;
    player.trinkets[0] = 1;
    player.cards[0] = 2;
    player.pills[1] = 3;
    player.max_trinkets = 2;
    player.max_pocket_items = 2;

    State state;
    const auto captured = Capture(state, game, 0, L"HASH", Origin::manual);
    CHECK(captured.captured);
    CHECK(state.valid);
    CHECK(state.session_id == 77);
    CHECK(state.snapshot.collectibles_recorded);
    CHECK(state.snapshot.collectibles.size() == game.collectibles.size());
    CHECK(state.snapshot.collectibles[0].item_id == 1);
    CHECK(state.snapshot.collectibles[0].count == 2);
    CHECK(state.snapshot.resources[0] == 19);
    CHECK(state.snapshot.health_layout_recorded);
    CHECK(state.snapshot.slots_recorded);
    CHECK(state.snapshot.fire_rate == 3.0);
    CheckContains(CoverageText(state), L"属性");
    CheckContains(CoverageText(state), L"房间实体");

    game.player_states[0].coins = 99;
    const auto automatic = Capture(state, game, 0, L"HASH", Origin::automatic);
    CHECK(!automatic.captured);
    CHECK(automatic.preserved_manual);
    CHECK(state.snapshot.resources[0] == 19);

    std::wstring error;
    CHECK(ValidateRestoreTarget(state, game, 0, error));
    game.session_id = 78;
    CHECK(!ValidateRestoreTarget(state, game, 0, error));
    SynchronizeSession(state, 78, true);
    CHECK(!state.valid);
    CHECK(state.automatic_capture);

    game.session_id = 79;
    game.player_states[0].coins = 19;
    CHECK(Capture(state, game, 0, L"HASH", Origin::automatic).captured);
    constexpr std::uint64_t capabilities =
        isaac_lens::mutation_capability_coins |
        isaac_lens::mutation_capability_bombs |
        isaac_lens::mutation_capability_keys |
        isaac_lens::mutation_capability_red_hearts |
        isaac_lens::mutation_capability_soul_black_layout |
        isaac_lens::mutation_capability_rotten_hearts |
        isaac_lens::mutation_capability_max_hearts |
        isaac_lens::mutation_capability_run_properties |
        isaac_lens::mutation_capability_run_speed |
        isaac_lens::mutation_capability_active_items |
        isaac_lens::mutation_capability_active_charge |
        isaac_lens::mutation_capability_trinket_layout |
        isaac_lens::mutation_capability_card_layout |
        isaac_lens::mutation_capability_pill_layout;
    const auto plan = loadout::BuildLoadoutValuePlan(
        state.snapshot, game.player_states[0], capabilities,
        [&](std::int32_t kind) { return ResourceValue(game, 0, kind); },
        [&](std::int32_t kind, std::int32_t& value, std::int32_t& aux,
            std::int32_t& aux2, std::int32_t slot) {
            return ReadMutationValue(game, 0, kind, value, aux, aux2, slot);
        }, true, true);
    const auto has_command = [&](CommandType command) {
        return std::any_of(plan.groups.begin(), plan.groups.end(),
            [command](const LoadoutValuePlanGroup& group) {
                return group.command == command;
            });
    };
    CHECK(has_command(CommandType::set_resource));
    CHECK(has_command(CommandType::run_set_max_hearts));
    CHECK(has_command(CommandType::set_health));
    CHECK(has_command(CommandType::run_set_property));
    CHECK(has_command(CommandType::run_set_speed));
    CHECK(has_command(CommandType::run_set_active_item));
    CHECK(has_command(CommandType::set_active_charge));
    CHECK(has_command(CommandType::set_trinket));
    CHECK(has_command(CommandType::set_card));
    CHECK(has_command(CommandType::set_pill));
    std::array<int, isaac_lens::kPocketSlotCount> pocket_writes{};
    for (const auto& group : plan.groups) {
        if (group.command != CommandType::set_card &&
            group.command != CommandType::set_pill) continue;
        for (const auto& step : group.steps) {
            CHECK(step.target_aux >= 0 &&
                  step.target_aux < static_cast<int>(pocket_writes.size()));
            ++pocket_writes[static_cast<std::size_t>(step.target_aux)];
        }
    }
    CHECK(pocket_writes[0] == 1);
    CHECK(pocket_writes[1] == 1);

    // A cached inventory is not a successful readback. Only the confirmed
    // selected player's inventory may be included in a restoration snapshot.
    State unavailable;
    game.collectibles_available = false;
    CHECK(Capture(unavailable, game, 0, L"HASH", Origin::manual).captured);
    CHECK(!unavailable.snapshot.collectibles_recorded);
    CHECK(unavailable.snapshot.collectibles.empty());
    CHECK(unavailable.snapshot.resources[0] == game.player_states[0].coins);
    State another_player;
    game.collectibles_available = true;
    game.selected_player = 1;
    CHECK(Capture(another_player, game, 0, L"HASH", Origin::manual).captured);
    CHECK(!another_player.snapshot.collectibles_recorded);
    CHECK(another_player.snapshot.collectibles.empty());
}

void TestBossPracticeExport() {
    namespace practice = isaac_lens::controller::boss_practice;
    CHECK(practice::Bosses().size() >= 12);
    CHECK(practice::Characters().size() >= 30);
    practice::Options options;
    std::vector<int> items;
    std::wstring error;
    CHECK(practice::Validate(options, items, error));
    CHECK(items.size() == 1 && items.front() == 1);
    options.kit = 3;
    options.custom_items = L"1,4,25";
    CHECK(practice::Validate(options, items, error));
    CHECK(items.size() == 3 && items.back() == 25);
    options.custom_items = L"1,4,4";
    CHECK(!practice::Validate(options, items, error));
    options.custom_items = L"1,4,25";
    options.boss_index = 100;
    CHECK(!practice::Validate(options, items, error));
    options.boss_index = 0;
    const auto base = std::filesystem::current_path() / L"generated_artifacts" /
        L"BossPracticeTestExports";
    std::filesystem::path first, second;
    CHECK(practice::Export(base, options, first, error));
    CHECK(std::filesystem::exists(first / L"metadata.xml"));
    CHECK(std::filesystem::exists(first / L"content" / L"challenges.xml"));
    CHECK(std::filesystem::exists(first / L"main.lua"));
    CHECK(std::filesystem::exists(first / L"使用说明.txt"));
    CHECK(practice::Export(base, options, second, error));
    CHECK(first != second);
    std::ifstream script(first / L"main.lua", std::ios::binary);
    std::string contents((std::istreambuf_iterator<char>(script)),
                         std::istreambuf_iterator<char>());
    CHECK(contents.find("MC_PRE_SPAWN_CLEAN_AWARD") != std::string::npos);
    CHECK(contents.find("goto s.boss.1060") != std::string::npos);
}

void TestBatchPlanAndReplyIntegrity() {
    using namespace isaac_lens::controller;
    constexpr auto add = CommandType::add_collectible;
    constexpr auto remove = CommandType::remove_collectible;
    CHECK(!batch_commands::ValidatePlan(add, {}, 0, {}, {}));
    CHECK(!batch_commands::ValidatePlan(add, {}, 8, {25}, {0}));
    CHECK(!batch_commands::ValidatePlan(add, {}, 0, {733}, {0}));
    CHECK(!batch_commands::ValidatePlan(add, {}, 0, {25, 26}, {0}));
    CHECK(!batch_commands::ValidatePlan(add, {add}, 0, {25, 26}, {0, 0}));
    CHECK(!batch_commands::ValidatePlan(add, {CommandType::set_resource}, 0, {25}, {0}));
    CHECK(!batch_commands::ValidatePlan(add, {}, 0, {25}, {isaac_lens::command_flag_pin_property}));
    CHECK(batch_commands::ValidatePlan(add, {add, remove}, 1, {25, 26}, {0, 0}));
    std::vector<int> ids{99};
    std::wstring error = L"旧错误";
    CHECK(!batch_commands::ParseCollectibleIds(L"25，26；bad", ids, error));
    CHECK(ids == std::vector<int>{99});
    CHECK(!batch_commands::ParseCollectibleIds(L"25 999999999999999999999", ids, error));
    CHECK(ids == std::vector<int>{99});
    CHECK(batch_commands::ParseCollectibleIds(L" 25，26；25\n", ids, error));
    CHECK((ids == std::vector<int>{25, 26, 25}) && error.empty());
    MutationService service;
    CHECK(!service.BeginBatchPlan(add, {}, 0, {25, 26}, {0}, false, L"busy"));
    CHECK(!service.IsBusy());
    CHECK(service.BeginBatchPlan(add, {add, remove}, 1, {25, 26}, {0, 0}, false, L"busy"));
    service.SetBatchPendingRequest(61);
    const auto first = CollectibleResult(61, add, 25, ERROR_SUCCESS, 0, 1, 1);
    for (int field = 0; field < 7; ++field) {
        auto wrong = first;
        switch (field) {
        case 0: wrong.item_id = 26; break;
        case 1: wrong.player_index = 0; break;
        case 2: wrong.command = remove; break;
        case 3: wrong.flags = isaac_lens::command_flag_allow_protected_collectible; break;
        case 4: wrong.value = 1; break;
        case 5: wrong.slot = 1; break;
        case 6: wrong.aux = 1; break;
        }
        CHECK(!service.ApplyBatchResult(wrong, {}).matched);
        CHECK(service.Activity().completed_steps == 0 && service.IsBatchActive());
    }
    auto progress = first;
    progress.status = ERROR_IO_PENDING;
    CHECK(!service.ApplyBatchResult(progress, {}).matched);
    CHECK(service.Activity().completed_steps == 0);
    const auto applied = service.ApplyBatchResult(first, {});
    CHECK(applied.matched && applied.completed_steps == 1 && applied.total_steps == 2);
    CHECK(applied.next.available && applied.next.command == remove && applied.next.item_id == 26);
    CHECK(!service.ApplyBatchResult(first, {}).matched);
    service.SetBatchPendingRequest(62);
    CHECK(!service.ApplyBatchResult(first, {}).matched);
    CHECK(service.ApplyBatchResult(CollectibleResult(62, remove, 26, ERROR_SUCCESS, 1, 0, 1), {}).completed);
    CHECK(!service.IsBatchActive());
    CHECK(!isaac_lens::collectible_readback::Verified(add, (std::numeric_limits<int>::max)(), 0));
    CHECK(!isaac_lens::collectible_readback::Verified(remove, 0, (std::numeric_limits<int>::max)()));
    auto overflow = CollectibleHistory(1, 1, 0, 25, (std::numeric_limits<int>::max)(), 0);
    overflow.command = add;
    CHECK(!CanUndoHistoryEntry(overflow));
}

void TestUndoResultAndReservationIntegrity() {
    using namespace isaac_lens::controller;
    history::HistoryEntries entries{CollectibleHistory(10, 4, 1, 25, 0, 1)};
    history::PendingUndoTargets pending{{11, 10}};
    auto reply = CollectibleResult(11, CommandType::remove_collectible, 25, ERROR_SUCCESS, 1, 0, 1);
    bool undone = true;
    for (int field = 0; field < 4; ++field) {
        auto wrong = reply;
        switch (field) {
        case 0: wrong.item_id = 26; break;
        case 1: wrong.player_index = 0; break;
        case 2: wrong.command = CommandType::add_collectible; break;
        case 3: wrong.status = ERROR_IO_PENDING; break;
        }
        CHECK(!history::RecordCommandResult(entries, pending, wrong, 4, undone));
        CHECK(!undone && !entries.front().undone && pending.size() == 1);
    }
    CHECK(!history::RecordCommandResult(entries, pending, reply, 5, undone));
    CHECK(pending.size() == 1 && !entries.front().undone);
    CHECK(history::RecordCommandResult(entries, pending, reply, 4, undone));
    CHECK(undone && entries.front().undone && pending.empty());
    auto invalid = CollectibleResult(12, CommandType::add_collectible, 25, ERROR_SUCCESS, 0, 0, 1);
    CHECK(!history::RecordCommandResult(entries, pending, invalid, 4, undone) && !undone);
    CHECK(entries.size() == 1);
    auto fresh = CollectibleResult(13, CommandType::add_collectible, 25, ERROR_SUCCESS, 0, 1, 1);
    CHECK(history::RecordCommandResult(entries, pending, fresh, 4, undone));
    CHECK(!history::RecordCommandResult(entries, pending, fresh, 4, undone));
    CHECK(entries.size() == 2);
    pending.emplace(14, 13);
    auto failed = CollectibleResult(14, CommandType::remove_collectible, 25, ERROR_INVALID_DATA, 1, 1, 1);
    CHECK(history::RecordCommandResult(entries, pending, failed, 4, undone));
    CHECK(!undone && !entries.back().undone && pending.empty());

    MutationService service;
    PendingMutationState request{};
    request.active = true; request.request_id = 21; request.session_id = 4;
    request.command = CommandType::room_spawn_pickup;
    request.player_index = 1; request.item_id = 25;
    std::wstring error;
    CHECK(service.BeginCollectiblePending());
    CHECK(service.RegisterPendingMutation(request, false, error));
    auto result = ValueResult(21, request.command, ERROR_IO_PENDING, -1, -1);
    result.player_index = 1; result.item_id = 25;
    CHECK(service.RouteCommandResult(result, 4).in_progress && service.CollectibleCommandPending());
    result.status = ERROR_SUCCESS;
    CHECK(!service.RouteCommandResult(result, 5).consumes_pending && service.CollectibleCommandPending());
    CHECK(!service.RecordCommandResult(result, 4, undone));
    CHECK(service.CollectibleCommandPending());
    CHECK(service.RouteCommandResult(result, 4).consumes_pending);
    CHECK(!service.CollectibleCommandPending());
    request.request_id = 22;
    CHECK(service.BeginCollectiblePending() && service.RegisterPendingMutation(request, false, error));
    CHECK(!service.RouteCommandResult(result, 4).consumes_pending && service.CollectibleCommandPending());
    service.ClearPendingMutation(21, false);
    CHECK(service.CollectibleCommandPending() && service.IsPendingMutationActive());
    service.ClearPendingMutation(22, false);
    CHECK(!service.CollectibleCommandPending() && !service.IsPendingMutationActive());
    service.AppendHistory(CollectibleHistory(30, 4, 1, 25, 0, 1));
    auto snapshot = service.HistorySnapshot();
    snapshot.front().undone = true;
    snapshot.clear();
    CHECK(service.HistorySnapshot().size() == 1 && !service.HistorySnapshot().front().undone);
}

void TestValuePlanReplyAndRecoveryContracts() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    CHECK(!value_transaction::ValidPlan(CommandType::set_resource, 8, {{mutation_coins, 8}}));
    CHECK(!value_transaction::ValidPlan(CommandType::set_resource, 0, {{mutation_coins, 8}, {mutation_damage, 500}}));
    CHECK(!value_transaction::ValidPlan(CommandType::set_card, 0, {{mutation_card_layout, 2, 1, 1}}));
    CHECK(!value_transaction::ValidPlan(CommandType::set_health, 0, {{mutation_red_rotten_layout, 1, 2, 0}}));
    CHECK(!value_transaction::ValidPlan(CommandType::run_set_active_item, 0, {{mutation_active_item_two, 25, 0, 0}}));
    CHECK(value_transaction::ValidPlan(CommandType::run_set_active_item, 0, {{mutation_active_item_two, 0, 1, 0}}));
    CHECK(value_transaction::ValidPlan(CommandType::set_card, 0,
        {{mutation_card_layout, 2, 0, 2}, {mutation_pill_layout, 3, 1, 2}}));
    CHECK(value_transaction::ValidStep(CommandType::run_set_property, {mutation_luck, -150}));
    CHECK(value_transaction::ValidStep(CommandType::run_set_property, {mutation_range, 250000}));
    CHECK(!value_transaction::ValidStep(CommandType::run_set_property, {mutation_range, 250001}));
    MutationService admission;
    int ids = 0;
    const auto next = [&] { ++ids; return std::uint64_t{101}; };
    CHECK(!admission.BeginValueTransaction(CommandType::set_resource, 0,
        {{mutation_coins, 8}, {mutation_damage, 500}}, next, L"busy", L"start"));
    CHECK(!admission.BeginValueTransaction(CommandType::set_resource, 0, {{mutation_coins, 8}},
        next, L"busy", L"start", 0, {{mutation_coins, -1}}));
    CHECK(!admission.IsBusy() && ids == 0);
    CHECK(!admission.BeginValueTransaction(CommandType::set_resource, 0, {{mutation_coins, 8}},
        [] { return std::uint64_t{0}; }, L"busy", L"start"));
    CHECK(!admission.IsBusy());
    CHECK(!admission.BeginLoadoutPlan({{CommandType::set_resource, L"资源", {{mutation_coins, 8}}, {}},
        {CommandType::set_card, L"口袋", {{mutation_card_layout, 2, 1, 1}}, {}}}, 0, L"preset"));
    CHECK(!admission.IsBusy());

    ValueTransactionState state;
    state.active = true; state.command = CommandType::set_resource;
    state.player_index = 1; state.group_id = 71; state.pending_request_id = 72;
    state.steps = {{mutation_coins, 8}, {mutation_bombs, 9}};
    const auto good = TransactionResult(state, ERROR_SUCCESS, 3, 8);
    const auto disposition = ValueDisposition(MutationPurpose::value_apply, state);
    for (int field = 0; field < 7; ++field) {
        auto wrong = good;
        switch (field) {
        case 0: wrong.player_index = 0; break;
        case 1: wrong.command = CommandType::set_health; break;
        case 2: wrong.item_id = mutation_bombs; break;
        case 3: wrong.value = 9; break;
        case 4: wrong.slot = 1; break;
        case 5: wrong.aux = 1; break;
        case 6: wrong.flags = command_flag_resource_delta; break;
        }
        CHECK(!value_transaction::ApplyResult(state, wrong, disposition, {}).handled);
        CHECK(state.pending_request_id == 72 && state.next_index == 0 && state.applied_steps.empty());
    }
    auto wrong_owner = disposition;
    wrong_owner.pending.purpose = MutationPurpose::value_undo;
    CHECK(!value_transaction::ApplyResult(state, good, wrong_owner, {}).handled);
    wrong_owner = disposition;
    wrong_owner.pending.request_id = 70;
    CHECK(!value_transaction::ApplyResult(state, good, wrong_owner, {}).handled);
    auto progress = good; progress.status = ERROR_IO_PENDING;
    CHECK(!value_transaction::ApplyResult(state, progress, disposition, {}).handled);
    CHECK(!value_transaction::ApplySendFailure(state, L"旧发送失败").handled);
    CHECK(state.pending_request_id == 72 && state.next_index == 0);
    CHECK(value_transaction::ApplyResult(state, good, disposition, {}).send_next);
    CHECK(state.next_index == 1 && state.pending_request_id == 0);
    CHECK(!value_transaction::ApplyResult(state, good, disposition, {}).handled);
    state.pending_request_id = 73;
    CHECK(!value_transaction::ApplyResult(state, good, disposition, {}).handled);
    CHECK(value_transaction::ApplyResult(state, TransactionResult(state, ERROR_SUCCESS, 1, 9),
        ValueDisposition(MutationPurpose::value_apply, state), {}).completed_apply);

    for (auto command : {CommandType::set_active_charge, CommandType::run_set_active_item}) {
        for (int incorrect = 0; incorrect < 2; ++incorrect) {
            state = {}; state.active = true; state.command = command;
            state.pending_request_id = 80;
            state.steps = {{command == CommandType::set_active_charge ? mutation_active_charge : mutation_active_item_two,
                5, 1, 0}};
            auto reply = TransactionResult(state, ERROR_SUCCESS, 2, 5, 1, 1);
            if (incorrect == 0) reply.before_aux = 0;
            else reply.after_aux = 0;
            const auto outcome = value_transaction::ApplyResult(state, reply,
                ValueDisposition(MutationPurpose::value_apply, state), {});
            CHECK(outcome.critical_failure && !outcome.completed_apply && !outcome.send_next && !state.active);
        }
        state = {}; state.active = true; state.command = command;
        state.pending_request_id = 81;
        state.steps = {{command == CommandType::set_active_charge ? mutation_active_charge : mutation_active_item_two, 5, 1, 0}};
        CHECK(value_transaction::ApplyResult(state, TransactionResult(state, ERROR_SUCCESS, 2, 5, 1, 1),
            ValueDisposition(MutationPurpose::value_apply, state), {}).completed_apply);
    }
    state = {}; state.active = true; state.command = CommandType::run_set_property;
    state.pending_request_id = 90; state.steps = {{mutation_luck, 50}};
    const auto recover = value_transaction::ApplyResult(state,
        TransactionResult(state, ERROR_INVALID_DATA, -150, -50, -1, -1, -1, -1),
        ValueDisposition(MutationPurpose::value_apply, state), {});
    CHECK(recover.send_next && state.mode == ValueTransactionMode::rollback && state.steps.size() == 1);
    CHECK(state.steps.front().target == -150 && state.steps.front().target_aux == 0 && state.steps.front().target_aux2 == 0);
    state.pending_request_id = 91;
    CHECK(value_transaction::ApplyResult(state,
        TransactionResult(state, ERROR_SUCCESS, -50, -150, -1, -1, -1, -1),
        ValueDisposition(MutationPurpose::value_rollback, state), {}).completed_rollback);
    state = {}; state.active = true; state.command = CommandType::run_set_property;
    state.pending_request_id = 92; state.steps = {{mutation_luck, 50}};
    CHECK(value_transaction::ApplyResult(state, TransactionResult(state, ERROR_INVALID_DATA, -150, -1),
        ValueDisposition(MutationPurpose::value_apply, state), {}).critical_failure);
    CHECK(!state.active);
    for (auto status : {ERROR_PARTIAL_COPY, ERROR_EXCEPTION_IN_SERVICE}) {
        state = {}; state.active = true; state.command = CommandType::run_set_property;
        state.pending_request_id = 93; state.steps = {{mutation_luck, 50}};
        const auto unknown = value_transaction::ApplyResult(state, TransactionResult(state, status, -150, -1),
            ValueDisposition(MutationPurpose::value_apply, state), {});
        CHECK(unknown.critical_failure && !unknown.send_next && !state.active);
    }
}

void TestCrossGroupRestoreAndScopedCancellation() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    for (const auto command : {CommandType::run_set_property, CommandType::run_set_speed, CommandType::run_set_max_hearts}) {
        const int kind = command == CommandType::run_set_property ? mutation_luck :
            command == CommandType::run_set_speed ? 0 : mutation_red_max;
        const int before = command == CommandType::run_set_property ? -150 :
            command == CommandType::run_set_speed ? 100 : 6;
        ValueMutationStep applied{kind, 150, 0, 0, before, 150, -1, -1, -1, -1};
        const auto restore = value_transaction::RestoreStep(command, applied);
        CHECK(restore.target == before && restore.target_aux == 0 && restore.target_aux2 == 0);
        MutationService service;
        CHECK(service.BeginLoadoutPlan({{command, L"属性", {{kind, 150}}, {}}}, 0, L"preset"));
        loadout::LoadoutTransactionContext context;
        service.PopulateLoadoutTransactionContext(context);
        context.next_request_id = [] { return std::uint64_t{101}; };
        context.plan->groups.front().applied_steps = {applied};
        context.plan->recovering = true;
        bool sent = false;
        context.send_next_value_step = [&] {
            const auto planned = service.PrepareValueSendStep({});
            sent = planned.available && planned.purpose == MutationPurpose::value_rollback &&
                planned.step.target == before && planned.step.target_aux == 0 && planned.step.target_aux2 == 0;
        };
        loadout::StartLoadoutValuePlanGroup(context, 0, true);
        CHECK(sent && service.IsValueTransactionActive());
        CHECK(!service.CancelBatch() && service.IsValueTransactionActive());
        static_cast<void>(service.CancelActiveOperations());
    }
    MutationService service;
    PendingMutationState pending{};
    pending.active = true; pending.request_id = 111; pending.session_id = 1;
    pending.command = CommandType::add_collectible; pending.item_id = 25;
    pending.started_milliseconds = 100;
    std::wstring error;
    CHECK(service.BeginCollectiblePending() && service.RegisterPendingMutation(pending, false, error));
    CHECK(!service.CancelBatch() && !service.CancelValueTransaction());
    CHECK(service.IsPendingMutationActive() && service.CollectibleCommandPending());
    CHECK(!service.ExpirePendingMutation(99, 1000).expired);
    CHECK(service.IsPendingMutationActive() && service.CollectibleCommandPending());
    service.ClearPendingMutation(111, false);
    CHECK(!service.IsBusy() && !service.CollectibleCommandPending());
    CHECK(service.BeginBatchPlan(CommandType::add_collectible, {}, 0, {25}, {0}, false, L"busy"));
    pending.request_id = 112; pending.purpose = MutationPurpose::batch;
    CHECK(service.BeginCollectiblePending() && service.RegisterPendingMutation(pending, false, error));
    service.SetBatchPendingRequest(112);
    CHECK(!service.CancelValueTransaction() && service.CollectibleCommandPending());
    CHECK(service.CancelBatch() && !service.IsBusy() && !service.CollectibleCommandPending());
    CHECK(service.BeginValueTransaction(CommandType::set_resource, 0, {{mutation_coins, 8}},
        [] { return std::uint64_t{120}; }, L"busy", L"start"));
    pending.request_id = 121; pending.command = CommandType::set_resource; pending.item_id = mutation_coins;
    pending.value = 8; pending.purpose = MutationPurpose::value_apply;
    auto wrong = pending; wrong.flags = command_flag_resource_delta;
    CHECK(!service.RegisterPendingMutation(wrong, true, error));
    CHECK(service.BeginCollectiblePending() && service.RegisterPendingMutation(pending, true, error));
    CHECK(!service.CancelBatch() && service.CollectibleCommandPending() && service.IsValueTransactionActive());
    CHECK(service.CancelValueTransaction() && !service.IsBusy() && !service.CollectibleCommandPending());
}

void TestProgressResultOwnership() {
    using namespace isaac_lens::controller;
    MutationService service;
    PendingMutationState pending{};
    pending.active = true; pending.request_id = 77; pending.session_id = 4;
    pending.command = isaac_lens::CommandType::set_resource;
    pending.item_id = isaac_lens::mutation_coins; pending.value = 12;
    pending.started_milliseconds = 1;
    std::wstring error;
    CHECK(service.RegisterPendingMutation(pending, false, error));
    isaac_lens::CommandResultPacket reply{};
    reply.request_id = 77; reply.command = pending.command;
    reply.player_index = 0; reply.item_id = pending.item_id; reply.value = 12;
    reply.status = ERROR_IO_PENDING;
    const auto progress = service.PeekCommandResult(reply, 4);
    CHECK(progress.in_progress && !progress.consumes_pending);
    CHECK(service.IsPendingMutationActive());
    CHECK(!service.ExpirePendingMutation(30000, 5000).expired);
    CHECK(service.RouteCommandResult(reply, 4).in_progress);
    reply.status = ERROR_SUCCESS;
    CHECK(service.PeekCommandResult(reply, 4).consumes_pending);
    CHECK(service.IsPendingMutationActive()); // UI has not handled it yet.
    CHECK(service.RouteCommandResult(reply, 4).consumes_pending);
    CHECK(!service.IsPendingMutationActive());
    CHECK(!service.RouteCommandResult(reply, 4).consumes_pending);

    CommandHistoryEntry entry{};
    entry.session_id = 4; entry.player_index = 0; entry.status = ERROR_SUCCESS;
    entry.command = isaac_lens::CommandType::set_resource;
    entry.value_changes.push_back({isaac_lens::mutation_coins, 3, 12, 0, 0, 0, 0});
    int live = 12;
    const history::MutationValueReader reader = [&live](int, int, int, int& v, int& a, int& b) {
        v = live; a = b = 0; return true;
    };
    const auto caps = mutation_rules::MutationCapabilityForKind(isaac_lens::mutation_coins);
    CHECK(history::MatchesCurrentState(entry, 4, 0, caps, {}, reader));
    live = 13;
    CHECK(!history::MatchesCurrentState(entry, 4, 0, caps, {}, reader));
    live = 12;
    CHECK(!history::MatchesCurrentState(entry, 5, 0, caps, {}, reader));
    CHECK(!history::MatchesCurrentState(entry, 4, 1, caps, {}, reader));
    history::HistoryEntries records;
    history::PendingUndoTargets undo;
    bool undone = false;
    reply.before_count = 3; reply.after_count = 12;
    CHECK(history::RecordCommandResult(records, undo, reply, 4, undone));
    CHECK(records.size() == 1 && records.front().value_changes.size() == 1);
    CHECK(history::MatchesCurrentState(records.front(), 4, 0, caps, {}, reader));

    WriteGateContext gate{};
    gate.pipe_connected_to_target = gate.supported_build = true;
    gate.resolver_report_received = gate.dispatcher_ready = true;
    gate.snapshot_usable = false;
    CHECK(EvaluateWriteGate(gate).state == WriteGateState::snapshot_unavailable);
    gate.snapshot_usable = true;
    CHECK(EvaluateWriteGate(gate).allowed);
}

void TestResourceDeltaAndSpecialRoomBounds() {
    using namespace isaac_lens;
    using resource_commands::Error;
    // Resource deltas require the v66+ implementation and protocol 37; a
    // presentation-only agent revision must not invalidate this contract.
    CHECK(kAgentVersion >= 66 && kProtocolVersion == 37);
    int target = 0;
    CHECK(resource_commands::ResolveResourceTarget(10, 5, command_flag_resource_delta, target));
    CHECK(target == 15);
    CHECK(resource_commands::ResolveResourceTarget(10, 5, command_flag_none, target));
    CHECK(target == 5);
    CHECK(!resource_commands::ResolveResourceTarget(9999, 1, command_flag_resource_delta, target));
    CHECK(!resource_commands::ResolveResourceTarget(-1, 5, command_flag_resource_delta, target));
    CHECK(resource_commands::Validate(CommandType::set_resource, mutation_coins,
        1, 0, 0, command_flag_resource_delta) == Error::none);
    CHECK(resource_commands::Validate(CommandType::set_resource, mutation_bombs,
        9999, 0, 0, command_flag_resource_delta) == Error::none);
    CHECK(resource_commands::Validate(CommandType::set_resource, mutation_keys,
        0, 0, 0, command_flag_resource_delta) == Error::value);
    CHECK(resource_commands::Validate(CommandType::set_resource, mutation_coins,
        -1, 0, 0, command_flag_resource_delta) == Error::value);
    CHECK(resource_commands::Validate(CommandType::set_resource, mutation_coins,
        1, 0, 0, command_flag_resource_delta | command_flag_pin_property) == Error::reserved);
    CHECK(resource_commands::Validate(CommandType::set_active_charge, mutation_active_charge,
        1, 0, 0, command_flag_resource_delta) == Error::reserved);
    GameStatePacket packet{};
    packet.context_flags = game_context_floor_room | game_context_previous_room;
    packet.stage = 1; packet.room_index = -3; packet.previous_room_index = -20;
    CHECK(controller::agent_protocol::ValidateGameState(packet) ==
        controller::agent_protocol::SnapshotValidationError::none);
    packet.previous_room_index = -21;
    CHECK(controller::agent_protocol::ValidateGameState(packet) ==
        controller::agent_protocol::SnapshotValidationError::packet_bounds);
    packet.previous_room_index = 168; packet.room_index = 169;
    CHECK(controller::agent_protocol::ValidateGameState(packet) ==
        controller::agent_protocol::SnapshotValidationError::packet_bounds);
}

void TestTrinketWarehouse() {
    using namespace isaac_lens;
    using namespace controller;
    CHECK(trinket_inventory::RowId(trinket_inventory::RowKey(1)) == 1);
    CHECK(trinket_inventory::RowId(trinket_inventory::RowKey(189)) == 189);
    CHECK(trinket_inventory::RowId(1) == 0);
    CHECK(trinket_inventory::RowId(-1) == 0);
    const auto query = trinket_inventory::ReadScript(0);
    CHECK(query.size() < 4096 && query.find("AddTrinket") == std::string::npos);
    CHECK(query.find("TryRemove") == std::string::npos && query.find("UseActiveItem") == std::string::npos);
    CHECK(trinket_inventory::ReadScript(kMaxPlayers).empty());
    PlayerState owned{};
    CHECK(trinket_inventory::Parse("ILTRINKETS:E|1,2,1;189,0,1:ENDTRINKETS", owned));
    CHECK((owned.flags & player_state_smelted_exact) != 0);
    CHECK(owned.smelted_trinkets[1] == (2 | (1 << 8)));
    const auto saved = owned;
    CHECK(!trinket_inventory::Parse("ILTRINKETS:E|1,256,0:ENDTRINKETS", owned));
    CHECK(std::memcmp(&saved, &owned, sizeof(owned)) == 0);
    CHECK(!trinket_inventory::Parse("ILTRINKETS:W|47,1,0:ENDTRINKETS", owned));
    CHECK(!trinket_inventory::Parse("ILTRINKETS:W|2,1,0;1,1,0:ENDTRINKETS", owned));
    CHECK(trinket_inventory::Parse("ILTRINKETS:W|1,2,0:ENDTRINKETS", owned));
    CHECK((owned.flags & player_state_smelted_exact) == 0);
    CHECK(trinket_inventory::Description(owned, 1).find(L"效果份数 2") != std::wstring::npos);
    CHECK(trinket_inventory::Parse("ILTRINKETS:E|:ENDTRINKETS", owned));
    CHECK(owned.smelted_trinkets[1] == 0 && owned.smelted_trinkets[189] == 0);
    CHECK(trinket_actions::ValidId(1));
    CHECK(trinket_actions::ValidId(189 | kTrinketGoldenFlag));
    CHECK(!trinket_actions::ValidId(0));
    CHECK(!trinket_actions::ValidId(47));
    CHECK(!trinket_actions::ValidId(47 | kTrinketGoldenFlag));
    CHECK(!trinket_actions::ValidId(190));
    CHECK(!trinket_actions::Validate(1, 3, 0, 0, 0));
    CHECK(!trinket_actions::Validate(1, 1, 1, 0, 0));
    CHECK(!trinket_actions::Validate(1, 1, 0, 0, command_flag_pin_property));
    CHECK(trinket_actions::BuildLua(kMaxPlayers, 1, 1).empty());
    const auto smelt = trinket_actions::BuildLua(1, 53 | kTrinketGoldenFlag, 1);
    CHECK(smelt.starts_with("l local p=Isaac.GetPlayer(1)"));
    CHECK(smelt.size() <= 4096);
    CHECK(smelt.find("p:UseActiveItem(479,2307,-1)") != std::string::npos);
    CHECK(smelt.find("p:AddTrinket(c,false)") != std::string::npos);
    CHECK(smelt.find("assert(p:GetTrinket(0)==a and p:GetTrinket(1)==c)") != std::string::npos);
    CHECK(smelt.find("AddCollectible") == std::string::npos);
    trinkets::Entry first; first.id=1;first.name=L"被吞下的硬币";first.aliases=L"掉钱";first.effect=L"受伤时掉落硬币";
    trinkets::Entry tick; tick.id=53;tick.name=L"血虱";tick.effect=L"示例资料";
    pickups::Catalog pickups;
    trinkets::Catalog catalog;
    catalog.Adopt({first,tick},pickups);
    CHECK(catalog.Find(1)->name==L"被吞下的硬币");
    CHECK(catalog.Search(L"掉钱",false,0,0,false)==std::vector<int>{1});
    CHECK(catalog.Search(L"T53",false,0,0,false)==std::vector<int>{53});
    CHECK(catalog.Search(L"",true,1|kTrinketGoldenFlag,0,false)==std::vector<int>{1});
    CHECK(catalog.Details(1,0)==first.effect);
    CHECK(trinkets::WikiSection(L"==注意==\n*{{N}}不占槽。\n==协同效应==\n其他",L"注意",L"饰品").find(L"饰品不占槽")!=std::wstring::npos);
    CHECK(commands::Find(CommandType::run_trinket_action)->capability==mutation_capability_trinket_actions);
    // Optional difficulty/time and unrelated pocket/active-slot readers must
    // not hide valid trinket actions. The room requirement still applies.
    CHECK(commands::Evaluate(CommandType::run_trinket_action,
        {true, true, mutation_capability_trinket_actions, game_context_floor_room}).allowed);
    CHECK(!commands::Evaluate(CommandType::run_trinket_action,
        {true, true, mutation_capability_trinket_actions, 0}).allowed);
    trinket_panel::ViewState state;
    state.connected = state.active = state.advanced = state.writable = true;
    state.capabilities = mutation_capability_trinket_actions;
    const auto available = [&](trinket_actions::Action action) {
        return trinket_panel::EvaluateOperation(state, action, true, false).allowed;
    };
    CHECK(available(trinket_actions::Action::spawn));
    CHECK(available(trinket_actions::Action::smelt));
    CHECK(!available(trinket_actions::Action::equip));
    PlayerState slots{};
    slots.flags = player_state_trinket_capacity;
    slots.max_trinkets = 1;
    CHECK(trinket_panel::HasTrinketLayout(slots));
    slots.trinkets[1] = 2;
    CHECK(!trinket_panel::HasTrinketLayout(slots));
    slots.trinkets[1] = 0;
    state.slots_valid = trinket_panel::HasTrinketLayout(slots); state.capacity = 1;
    CHECK(available(trinket_actions::Action::equip));
    state.slot_zero = 1;
    CHECK(!available(trinket_actions::Action::equip));
    CHECK(available(trinket_actions::Action::smelt));
    CHECK(available(trinket_actions::Action::spawn));
    state.commands_stopped = true;
    CHECK(!available(trinket_actions::Action::spawn));
    state.commands_stopped = false; state.writable = false;
    state.write_block_reason = L"当前选中的玩家不可用";
    CHECK(trinket_panel::EvaluateOperation(state, trinket_actions::Action::spawn, true, false).reason == state.write_block_reason);
    state.writable = true; state.capabilities = 0;
    CHECK(!available(trinket_actions::Action::smelt));
    state.capabilities = mutation_capability_trinket_actions;
    CHECK(!trinket_panel::EvaluateOperation(state, trinket_actions::Action::spawn, true, true).allowed);
    CHECK(!trinket_panel::EvaluateOperation(state, trinket_actions::Action::spawn, false, false).allowed);
}

void TestResourceSnapshotScopeAndBounds() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    loadout::LoadoutSnapshotData snapshot;
    snapshot.resources = {12, -1, -1};
    int reads = 0;
    const loadout::ResourceValueReader coins = [&](std::int32_t kind) {
        CHECK(kind == mutation_coins); ++reads; return 5;
    };
    const auto partial = loadout::BuildResourceApplyPlan(snapshot, 0, mutation_capability_coins, coins);
    CHECK(partial.ready && partial.steps.size() == 1 && partial.steps.front().kind == mutation_coins);
    CHECK(partial.observed_values.size() == 1 && reads == 1);
    CheckContains(partial.preview, L"未记录，保留当前值");
    const loadout::RestoreScope only_resources{false, true, false, false, false};
    const auto combined = loadout::BuildLoadoutValuePlan(snapshot, {}, mutation_capability_coins, coins,
        {}, false, false, only_resources);
    CHECK(combined.groups.size() == 1 && combined.groups[0].steps.size() == 1);
    const auto unchanged = loadout::BuildResourceApplyPlan(snapshot, 0, mutation_capability_coins,
        [](std::int32_t) { return 12; });
    CHECK(!unchanged.ready && unchanged.no_change);
    const auto forced = loadout::BuildLoadoutValuePlan(snapshot, {}, mutation_capability_coins,
        [](std::int32_t) { return 12; }, {}, true, false, only_resources);
    CHECK(forced.groups.size() == 1 && forced.groups[0].steps.size() == 1);
    snapshot.resources = {9999, 9999, 9999};
    constexpr auto caps = commands::resource_capabilities;
    const auto all = loadout::BuildResourceApplyPlan(snapshot, 0, caps,
        [](std::int32_t) { return 100; });
    CHECK(all.ready && all.steps.size() == 3);
    CHECK(std::all_of(all.steps.begin(), all.steps.end(), [](const auto& step) { return step.target == 9999; }));
    CHECK(loadout::BuildLoadoutValuePlan(snapshot, {}, caps, [](std::int32_t) { return 100; },
        {}, false, false, only_resources).groups.size() == 1);
    for (const auto invalid : {-2, 10000}) {
        snapshot.resources[2] = invalid;
        const auto bad = loadout::BuildResourceApplyPlan(snapshot, 0, caps, [](std::int32_t) { return 0; });
        CHECK(!bad.ready && !bad.no_change && bad.steps.empty());
        const auto bad_combined = loadout::BuildLoadoutValuePlan(snapshot, {}, caps,
            [](std::int32_t) { return 0; }, {}, false, false, only_resources);
        CHECK(bad_combined.groups.empty() && !bad_combined.skipped.empty());
    }
    snapshot.resources = {12, 2, 3};
    for (const auto unreadable : {-1, 10000}) {
        const auto bad = loadout::BuildResourceApplyPlan(snapshot, 0, caps,
            [unreadable](std::int32_t kind) { return kind == mutation_keys ? unreadable : 0; });
        CHECK(!bad.ready && bad.steps.empty());
    }
    CHECK(!loadout::BuildResourceApplyPlan(snapshot, 0, mutation_capability_coins, coins).ready);
    CHECK(!loadout::BuildResourceApplyPlan(snapshot, 0, caps, {}).ready);
    snapshot.resources.fill(-1);
    CHECK(loadout::BuildResourceApplyPlan(snapshot, 0, 0, {}).no_change);
}

void TestSingleGroupConfirmationFreshness() {
    using namespace isaac_lens;
    using namespace isaac_lens::controller;
    GameStateStore game;
    game.active = true;
    game.player_count = 1;
    auto& player = game.player_states[0];
    player.flags = player_state_resources | player_state_health | player_state_health_layout |
        player_state_slots | player_state_trinket_capacity | player_state_pocket_capacity;
    player.coins = 2; player.bombs = 3; player.keys = 4;
    player.hearts = 4; player.max_hearts = 6; player.soul_hearts = 2;
    player.black_hearts = 2; player.black_heart_mask = 1;
    player.active_items[0] = 1; player.trinkets[0] = 1;
    player.max_trinkets = 2; player.max_pocket_items = 4;
    player.pills[0] = 1;
    loadout::LoadoutSnapshotData snapshot;
    snapshot.resources = {12, 13, 14};
    snapshot.health = {6, 6, 4, 2, 0, 1};
    snapshot.health_layout_recorded = true;
    snapshot.black_heart_mask = 1;
    snapshot.slots_recorded = true;
    snapshot.active_items = {1, 0, 0}; snapshot.active_charges = {6, 0, 0};
    snapshot.trinkets = {kTrinketGoldenFlag | 1, 0};
    snapshot.cards = {2, 0, 0, 0}; snapshot.pills = {0, 0, 0, 0};
    constexpr auto caps = commands::resource_capabilities | commands::health_capabilities |
        mutation_capability_active_charge | mutation_capability_trinket_layout |
        mutation_capability_card_layout | mutation_capability_pill_layout;
    const loadout::MutationValueReader reader = [&](std::int32_t kind, std::int32_t& value,
        std::int32_t& aux, std::int32_t& aux2, std::int32_t slot) {
        return ReadMutationValue(game, 0, kind, value, aux, aux2, slot);
    };
    const auto label = [](int value) { return std::to_wstring(value); };
    const auto make_resource = [&] { return loadout::BuildResourceApplyPlan(snapshot, 0, caps,
        [&](std::int32_t kind) { return ResourceValue(game, 0, kind); }); };
    const auto make_health = [&] { return loadout::BuildHealthApplyPlan(snapshot, caps, reader, 0); };
    const auto make_charge = [&] { return loadout::BuildActiveChargeApplyPlan(snapshot, player, caps, reader); };
    const auto make_trinket = [&] { return loadout::BuildTrinketApplyPlan(snapshot, caps, reader, label); };
    const auto make_card = [&] { return loadout::BuildPocketApplyPlan(snapshot, player, true, caps, reader); };
    const auto make_pill = [&] { return loadout::BuildPocketApplyPlan(snapshot, player, false, caps, reader); };
    for (const auto& plan : {make_resource(), make_health(), make_charge(), make_trinket(), make_card(), make_pill()})
        CHECK(plan.ready && loadout::SameConfirmedAction(plan, plan));
    const auto resource = make_resource();
    ++player.coins;
    CHECK(!loadout::SameConfirmedAction(resource, make_resource()));
    --player.coins;
    const auto health = make_health();
    player.hearts = 2;
    const auto changed_health = make_health();
    CHECK(changed_health.ready && health.preview == changed_health.preview);
    CHECK(health.steps.size() == changed_health.steps.size());
    CHECK(!loadout::SameConfirmedAction(health, changed_health));
    player.hearts = 4;
    const auto charge = make_charge();
    player.active_items[0] = 2;
    CHECK(!loadout::SameConfirmedAction(charge, make_charge()));
    player.active_items[0] = 1;
    player.active_charges[1] = 1; // Previously unchanged slot now differs.
    CHECK(!loadout::SameConfirmedAction(charge, make_charge()));
    player.active_charges[1] = 0;
    const auto trinket = make_trinket();
    player.max_trinkets = 1;
    CHECK(!loadout::SameConfirmedAction(trinket, make_trinket()));
    player.max_trinkets = 2;
    const auto pocket = make_card();
    player.pills[0] = 2;
    CHECK(!loadout::SameConfirmedAction(pocket, make_card()));
    player.pills[0] = 1;
    player.max_pocket_items = 1;
    CHECK(!loadout::SameConfirmedAction(pocket, make_card()));
    player.max_pocket_items = 4;
    CHECK(!loadout::SameConfirmedAction(charge,
        loadout::BuildActiveChargeApplyPlan(snapshot, player, 0, reader)));
    CHECK(!loadout::BuildActiveChargeApplyPlan(snapshot, player, caps, {}).ready);
    CHECK(!loadout::BuildTrinketApplyPlan(snapshot, caps, {}, label).ready);
    const auto wrong_slot = loadout::BuildActiveChargeApplyPlan(snapshot, player, caps,
        [](std::int32_t, std::int32_t& value, std::int32_t& aux, std::int32_t& aux2, std::int32_t) {
            value = 0; aux = 99; aux2 = 0; return true;
        });
    CHECK(!wrong_slot.ready && wrong_slot.steps.empty());
    auto changed_step = resource;
    ++changed_step.steps[0].target;
    CHECK(!loadout::SameConfirmedAction(resource, changed_step));
    changed_step = resource;
    changed_step.observed_values.clear();
    CHECK(!loadout::SameConfirmedAction(resource, changed_step));
}

void TestCollectibleCountAggregationBounds() {
    using namespace isaac_lens::controller;
    loadout::LoadoutSnapshotData snapshot;
    snapshot.loaded = true; snapshot.compatible = true;
    const auto name = [](int id) { return L"Item" + std::to_wstring(id); };
    const auto make = [&](const std::vector<CollectibleStack>& current) {
        return loadout::BuildCollectibleApplyPlan(snapshot, current, 0, name,
            [](CommandType, int, std::wstring&) { return true; },
            [](CommandType, int) { return isaac_lens::command_flag_none; }, {}, {});
    };
    snapshot.collectibles = {{1, 3}};
    const auto merged = make({{1, 1}, {1, 1}});
    CHECK(merged.ready && merged.item_ids == std::vector<int>({1}));
    CHECK(merged.commands.front() == CommandType::add_collectible);
    const int maximum = (std::numeric_limits<int>::max)();
    snapshot.collectibles = {{1, maximum - 1}};
    const auto near_limit = make({{1, maximum}});
    CHECK(near_limit.ready && near_limit.item_ids.size() == 1 && near_limit.commands.front() == CommandType::remove_collectible);
    for (const auto& invalid : {std::vector<CollectibleStack>{{1, maximum}, {1, 1}},
        std::vector<CollectibleStack>{{0, 1}}, std::vector<CollectibleStack>{{1, -1}},
        std::vector<CollectibleStack>{{1, 0}}}) {
        CHECK(!make(invalid).ready);
        const auto report = loadout::BuildLoadoutDiffReport({}, snapshot, invalid, {}, name);
        CheckContains(report, L"未计算差异");
    }
    snapshot.collectibles = {{1, maximum}, {1, 1}};
    CHECK(!make({}).ready);
    snapshot.collectibles = {{1, maximum}};
    CHECK(!make({}).ready); // Existing 64-per-item/128-total batch limit stays in force.
}

void TestHotkeyConfigurationContracts() {
    using namespace isaac_lens::controller;
    namespace config = hotkey_config;
    int integer = 99;
    for (const auto text : {L"0", L"-20", L"+12", L" 2147483647 ", L"-2147483648"})
        CHECK(config::Integer(text, integer));
    for (const auto text : {L"", L" ", L"-", L"1.5", L"1 2", L"2147483648", L"-2147483649",
        L"1abc", L"999999999999999999999999999999"}) {
        integer = 99;
        CHECK(!config::Integer(text, integer) && integer == 99);
    }
    config::BindingFields binding{9, 9, true};
    CHECK(config::ParseBinding(L"5,76,1", false, binding));
    CHECK(binding.modifiers == 5 && binding.key == L'L' && binding.enabled);
    CHECK(config::ParseBinding(L"5,76", false, binding) && !binding.enabled);
    CHECK(config::ParseBinding(L"0,0,0", true, binding) && binding.key == 0 && !binding.enabled);
    for (const auto text : {L"", L"5", L"5,", L"5,76,", L"5,76,1,0", L"16,76,1", L"-1,76,1",
        L"5,256,1", L"5,17,1", L"5,18,1", L"5,16,1", L"0,0,1", L"5,0,0", L"5,76,2", L"5,76,abc"}) {
        const auto old = binding;
        CHECK(!config::ParseBinding(text, true, binding));
        CHECK(binding.modifiers == old.modifiers && binding.key == old.key && binding.enabled == old.enabled);
    }
    config::PresetFields fields;
    HotkeyPreset defaults;
    defaults.name = L"默认快捷操作";
    HotkeyPreset parsed;
    std::wstring error;
    CHECK(config::ParsePreset(fields, defaults, parsed, error) && parsed.type == HotkeyPresetType::none);
    fields.type = std::to_wstring(static_cast<int>(HotkeyPresetType::teleport_room));
    parsed.name = L"preserve";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error) && parsed.name == L"preserve");
    CheckContains(error, L"缺失");
    fields.values[0] = L"0";
    CHECK(config::ParsePreset(fields, defaults, parsed, error));
    CHECK(parsed.type == HotkeyPresetType::teleport_room && parsed.values[0] == 0);
    fields.values[0] = L"";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.values[0] = L"-20";
    CHECK(config::ParsePreset(fields, defaults, parsed, error) && parsed.values[0] == -20);
    fields.values[0] = L"169";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.values[0] = L"12abc";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.type = L"255";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields = {};
    fields.name = L"有名却没动作";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.type = L"0";
    CHECK(config::ParsePreset(fields, defaults, parsed, error) && parsed.type == HotkeyPresetType::none);
    fields.name = L"  ";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields = {};
    fields.type = std::to_wstring(static_cast<int>(HotkeyPresetType::spawn_enemy));
    fields.values = {L"10", L"0", L"0", L"1"};
    CHECK(config::ParsePreset(fields, defaults, parsed, error));
    fields.values[1].reset();
    CHECK(!config::ParsePreset(fields, defaults, parsed, error)); // A real zero subtype must be recorded explicitly.
    fields = {};
    fields.type = std::to_wstring(static_cast<int>(HotkeyPresetType::add_resource));
    fields.values[0] = L"10";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.option = L"0";
    CHECK(config::ParsePreset(fields, defaults, parsed, error));
    fields.option = L"abc";
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields = {};
    fields.type = std::to_wstring(static_cast<int>(HotkeyPresetType::apply_loadout_items));
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.text = L"中文配装.json";
    CHECK(config::ParsePreset(fields, defaults, parsed, error) && parsed.text == L"中文配装.json");
    fields.complete_read = false;
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    fields.complete_read = true;
    fields.values[3] = L"invalid"; // Present malformed fields never silently default.
    CHECK(!config::ParsePreset(fields, defaults, parsed, error));
    HotkeyManager manager;
    CHECK(!manager.SetBinding(HotkeyAction::preset_1, VK_F24, 0, error));
    HotkeyPreset preset;
    preset.name = L"测试传送"; preset.type = HotkeyPresetType::teleport_room;
    preset.values[0] = 12;
    CHECK(manager.SetPreset(0, preset, error));
    CHECK(manager.SetBinding(HotkeyAction::preset_1, VK_F24, 0, error) && error.empty());
    preset.type = HotkeyPresetType::none;
    CHECK(manager.SetPreset(0, preset, error));
    CHECK(!manager.BindingAt(43).enabled);
    CHECK(!manager.SetEnabled(HotkeyAction::preset_1, true));
    CHECK(!manager.Resolve(44).has_value());
    CHECK(!manager.Resolve(44, MAKELPARAM(0, VK_F24)).has_value());
    CHECK(!manager.TryConsumeCooldown(44, error));
    CHECK(config::MatchesMessage(L'L', 5, MAKELPARAM(MOD_CONTROL | MOD_ALT, L'L')));
    CHECK(!config::MatchesMessage(L'L', 5, MAKELPARAM(MOD_CONTROL | MOD_ALT, L'F')));
    CHECK(!config::MatchesMessage(L'L', 5, MAKELPARAM(MOD_CONTROL, L'L')));
    CHECK(!config::MatchesMessage(L'L', 5, MAKELPARAM(MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, L'L')));
    CHECK(!config::MatchesMessage(0, 0, 0));
    CHECK(!config::MatchesMessage(L'L', 16, MAKELPARAM(0, L'L')));
}

void TestMultiVersionSearchAndQuickPanel() {
    using namespace isaac_lens::controller;
    CHECK(text::PinyinInitials(L"悲伤洋葱") == L"bsyc");
    CHECK(text::PinyinInitials(L"圣心") == L"sx");
    CHECK(text::PinyinInitials(L"精神错乱") == L"jscl");
    CHECK(text::PinyinInitials(L"重做") == L"cz");
    CHECK(text::PinyinInitials(L"双重") == L"sc");
    CHECK(text::PinyinInitials(L"心脏") == L"xz");
    CHECK(text::PinyinInitials(L"钥匙") == L"ys");
    CHECK(text::MatchesMultiTokenSearch(L"圣心 sacred heart sx [182]", L"sx 182"));
    CHECK(text::MatchesMultiTokenSearch(L"精神错乱 虚空 jscl xk", L"jscl 虚空"));
    CHECK(!text::MatchesMultiTokenSearch(L"圣心 sacred heart sx [182]", L"sx 999"));

    std::unordered_map<int, std::wstring> names{{1, L"悲伤洋葱"}, {118, L"硫磺火"}, {182, L"圣心"}};
    std::unordered_map<int, WikiItem> english;
    english[1].title = L"The Sad Onion";
    english[118].title = L"Brimstone";
    english[182].title = L"Sacred Heart";
    std::unordered_map<int, std::wstring> aliases{{118, L"血激光"}};
    std::vector<SearchEntry> index;
    std::unordered_map<int, std::wstring> display;
    ItemPoolLabels pools{{182, L"天使房"}};
    search::BuildIndex(names, english, aliases, index, display, &pools);
    CHECK(index.size() == std::size_t{3});

    std::unordered_map<int, ItemMetadata> meta;
    std::vector<isaac_lens::CollectibleStack> owned;
    std::unordered_set<int> rec;
    const search::FilterDataView view{meta, owned, nullptr, rec, nullptr, nullptr};
    const auto py_onion = search::FilterResults(index, L"bsyc", L"bsyc", {}, view);
    CHECK(py_onion == std::vector<int>{1});
    const auto multi_sacred = search::FilterResults(index, L"tsf sx", L"tsfsx", {}, view);
    CHECK(multi_sacred == std::vector<int>{182});
    const auto alias_brim = search::FilterResults(index, L"xjg 118", L"xjg118", {}, view);
    CHECK(alias_brim == std::vector<int>{118});

    AppState app;
    CHECK(ui_quick_panel::Rows(app, 0).size() == ui_quick_panel::common_rows.size());
    const auto temp_cfg = std::filesystem::temp_directory_path() / L"isaac_lens_quick_rows_test.cfg";
    std::error_code ec;
    std::filesystem::remove(temp_cfg, ec);
    const std::vector<ModifierRow> custom_input{
        ModifierRow::damage, ModifierRow::luck, ModifierRow::damage, ModifierRow::god_mode};
    CHECK(ui_quick_panel::SaveCustomRows(temp_cfg, custom_input));
    ui_quick_panel::LoadCustomRows(temp_cfg, app.custom_quick_rows);
    const std::vector<ModifierRow> expected{
        ModifierRow::damage, ModifierRow::luck, ModifierRow::god_mode};
    CHECK(app.custom_quick_rows == expected);
    const auto active_rows = ui_quick_panel::Rows(app, 0);
    CHECK(active_rows.size() == std::size_t{3});
    CHECK(active_rows[0] == ModifierRow::damage && active_rows[2] == ModifierRow::god_mode);
    CHECK(ui_quick_panel::SaveCustomRows(temp_cfg, {}));
    ui_quick_panel::LoadCustomRows(temp_cfg, app.custom_quick_rows);
    CHECK(app.custom_quick_rows.empty());
    std::filesystem::remove(temp_cfg, ec);

    ItemLibraryController library;
    CHECK(library.ActiveGameFamily() == isaac_lens::game_build::Family::repentance_plus);
    CHECK(library.SetActiveGameFamily(isaac_lens::game_build::Family::repentance));
    CHECK(library.ActiveGameFamily() == isaac_lens::game_build::Family::repentance);
    CHECK(!library.SetActiveGameFamily(isaac_lens::game_build::Family::repentance));
    CHECK(library.SetActiveGameFamily(isaac_lens::game_build::Family::afterbirth_plus));
    CHECK(library.ActiveGameFamily() == isaac_lens::game_build::Family::afterbirth_plus);
}

LRESULT CALLBACK ControlNotificationProc(HWND window, UINT message, WPARAM wp, LPARAM lp,
                                        UINT_PTR, DWORD_PTR data) {
    if (message == WM_COMMAND && LOWORD(wp) == 1 && HIWORD(wp) == BN_CLICKED)
        ++*reinterpret_cast<unsigned*>(data);
    return DefSubclassProc(window, message, wp, lp);
}

void TestControlPaletteAndNativeFeedback() {
    namespace controls = isaac_lens::controller::ui::controls;
    const auto luminance = [](COLORREF color) {
        const auto channel = [](BYTE value) {
            const double unit = value / 255.0;
            return unit <= 0.04045 ? unit / 12.92 : std::pow((unit + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * channel(GetRValue(color)) + 0.7152 * channel(GetGValue(color)) +
            0.0722 * channel(GetBValue(color));
    };
    for (const auto role : {controls::ButtonRole::neutral, controls::ButtonRole::utility,
            controls::ButtonRole::primary, controls::ButtonRole::danger, controls::ButtonRole::warning}) {
        const auto idle = controls::ResolveButtonPalette(role, {});
        for (unsigned bits = 0; bits < 32; ++bits) {
            const controls::ButtonState state{(bits & 1) != 0, (bits & 2) != 0,
                (bits & 4) != 0, (bits & 8) != 0, (bits & 16) != 0};
            const auto palette = controls::ResolveButtonPalette(role, state);
            const double a = luminance(palette.fill), b = luminance(palette.text);
            CHECK((std::max(a, b) + 0.05) / (std::min(a, b) + 0.05) >= 4.5);
            if (state.disabled) {
                const auto disabled = controls::ResolveButtonPalette(role, {true});
                CHECK(palette.fill == disabled.fill && palette.outline == disabled.outline &&
                    palette.text == disabled.text);
            } else {
                CHECK(palette.text == idle.text);
                if (state.focused) CHECK(palette.outline == controls::focus);
                if (state.hot && !state.pressed) CHECK(palette.fill != idle.fill || state.selected);
            }
        }
    }
    CHECK(controls::ResolveButtonPalette(controls::ButtonRole::utility, {false,false,false,false,true}).fill
        == controls::raised);
    // BUTTON/EDIT/STATIC are USER32 controls; feedback subclassing also works
    // with the shipped non-v6 common-controls activation context. Do not make
    // this test require ICC_STANDARD_CLASSES (v6) without a v6 manifest.
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_WIN95_CLASSES};
    CHECK(InitCommonControlsEx(&common));
    struct Window {
        HWND handle;
        ~Window() { if (handle) DestroyWindow(handle); }
    } parent{CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 200, 200, nullptr, nullptr,
        GetModuleHandleW(nullptr), nullptr)};
    CHECK(parent.handle != nullptr);
    const HWND button = CreateWindowExW(0, L"BUTTON", L"操作", WS_CHILD | BS_OWNERDRAW,
        0, 0, 90, 32, parent.handle, reinterpret_cast<HMENU>(1), GetModuleHandleW(nullptr), nullptr);
    const HWND group = CreateWindowExW(0, L"BUTTON", L"分组", WS_CHILD | BS_GROUPBOX,
        0, 40, 100, 60, parent.handle, nullptr, GetModuleHandleW(nullptr), nullptr);
    const HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL,
        0, 110, 100, 28, parent.handle, nullptr, GetModuleHandleW(nullptr), nullptr);
    CHECK(button && group && edit);
    controls::InstallControlFeedback(button, true);
    controls::InstallControlFeedback(button, true); // Idempotent, never duplicate click delivery.
    controls::InstallControlFeedback(group, true);
    controls::InstallControlFeedback(edit, true);
    CHECK(GetWindowLongPtrW(button, GWL_STYLE) & WS_TABSTOP);
    CHECK(GetWindowLongPtrW(edit, GWL_STYLE) & WS_TABSTOP);
    CHECK(!(GetWindowLongPtrW(group, GWL_STYLE) & WS_TABSTOP));
    unsigned clicks = 0;
    // Remove the callback before its stack-owned notification counter expires.
    CHECK(SetWindowSubclass(parent.handle, ControlNotificationProc, 61, reinterpret_cast<DWORD_PTR>(&clicks)));
    SendMessageW(button, BM_CLICK, 0, 0);
    CHECK(clicks == 1);
    CHECK(RemoveWindowSubclass(parent.handle, ControlNotificationProc, 61));
    CHECK(SetWindowTextW(edit, L"12.5"));
    wchar_t value[16]{};
    GetWindowTextW(edit, value, 16);
    CHECK(std::wstring(value) == L"12.5");
    DRAWITEMSTRUCT item{};
    item.hwndItem = button; item.itemState = ODS_FOCUS | ODS_NOFOCUSRECT;
    CHECK(!controls::ReadButtonState(item).focused);
    item.itemState = ODS_FOCUS | ODS_DISABLED;
    CHECK(controls::ReadButtonState(item).disabled && controls::ReadButtonState(item).focused);
    // Simulate the property left by enter tracking; terminal states must clear it locally.
    for (const UINT message : {WM_MOUSELEAVE, WM_CANCELMODE, WM_SHOWWINDOW, WM_ENABLE,
                               WM_CAPTURECHANGED, WM_WINDOWPOSCHANGED}) {
        CHECK(SetPropW(button, L"IsaacLens.Control.Hot", reinterpret_cast<HANDLE>(1)));
        WINDOWPOS position{}; position.hwnd = button;
        position.flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
        SendMessageW(button, message, 0,
            message == WM_WINDOWPOSCHANGED ? reinterpret_cast<LPARAM>(&position) : 0);
        CHECK(GetPropW(button, L"IsaacLens.Control.Hot") == nullptr);
    }
    // A hidden managed button must ignore stale native hover bits/properties.
    item.itemState = ODS_HOTLIGHT;
    CHECK(SetPropW(button, L"IsaacLens.Control.Hot", reinterpret_cast<HANDLE>(1)));
    CHECK(!controls::IsButtonHot(button) && !controls::ReadButtonState(item).hot);
    RemovePropW(button, L"IsaacLens.Control.Hot");
    item.hwndItem = nullptr;
    CHECK(controls::ReadButtonState(item).hot); // Unmanaged caller still owns its native flags.
    CHECK(SendMessageW(button, WM_ERASEBKGND, 0, 0) == 1);
    CHECK(DestroyWindow(button));
    controls::InstallControlFeedback(nullptr);
    controls::InstallControlFeedbackTree(nullptr);
}

void TestDarkUiZeroWhiteAndSiblingClip() {
    namespace controls = isaac_lens::controller::ui::controls;
    namespace dark = isaac_lens::controller::ui::dark;
    namespace item_controls = isaac_lens::controller::item_library_controls;
    namespace ui_draw = isaac_lens::controller::ui_draw;

    INITCOMMONCONTROLSEX common{
        sizeof(common), ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES};
    CHECK(InitCommonControlsEx(&common));

    struct Window {
        HWND handle;
        ~Window() { if (handle) DestroyWindow(handle); }
    } host{CreateWindowExW(0, L"STATIC", L"", WS_POPUP, -30000, -30000, 320, 260,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)};
    CHECK(host.handle != nullptr);

    // 1. Dark ComboBox: 剥离 WS_EX_CLIENTEDGE / WS_BORDER，拦截背景擦除与非客户区白边
    const HWND combo = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_BORDER | WS_VSCROLL,
        12, 12, 180, 120, host.handle,
        reinterpret_cast<HMENU>(101), GetModuleHandleW(nullptr), nullptr);
    CHECK(combo != nullptr);
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"品质：全部"));
    SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"品质：4"));
    SendMessageW(combo, CB_SETCURSEL, 0, 0);
    item_controls::InstallDarkPopupCombo(combo, 91);
    CHECK((GetWindowLongPtrW(combo, GWL_EXSTYLE) & WS_EX_CLIENTEDGE) == 0);
    CHECK((GetWindowLongPtrW(combo, GWL_STYLE) & WS_BORDER) == 0);
    CHECK(SendMessageW(combo, WM_ERASEBKGND, 0, 0) == 1);
    CHECK(SendMessageW(combo, WM_NCPAINT, 0, 0) == 0);

    // 2. Dark ListView: 自动注入暗色底色与文字色
    const HWND list_view = CreateWindowExW(
        0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | LVS_REPORT,
        12, 56, 180, 90, host.handle,
        reinterpret_cast<HMENU>(102), GetModuleHandleW(nullptr), nullptr);
    CHECK(list_view != nullptr);
    controls::InstallControlFeedback(list_view, true);
    CHECK(ListView_GetBkColor(list_view) == controls::field);
    CHECK(ListView_GetTextBkColor(list_view) == controls::field);
    CHECK(ListView_GetTextColor(list_view) == controls::ink);

    // 3. Dark Action Menu: 自带暗色菜单背景刷，消除右键菜单白框
    const std::array<item_controls::PopupAction, 2> actions{{
        {1, L"加入批量清单", true, true},
        {2, L"清空清单", false, false},
    }};
    HMENU menu = item_controls::CreateDarkActionMenu(actions);
    CHECK(menu != nullptr);
    MENUINFO menu_info{sizeof(menu_info)};
    menu_info.fMask = MIM_BACKGROUND;
    CHECK(GetMenuInfo(menu, &menu_info) != FALSE);
    CHECK(menu_info.hbrBack != nullptr);
    DestroyMenu(menu);

    // 4. 分组面板（GroupBox）重绘时自动抠除内部可见兄弟子控件，移除 WS_EX_COMPOSITED 后不覆盖内部像素
    const HWND group = CreateWindowExW(
        0, L"BUTTON", L"测试分组", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        10, 150, 200, 90, host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_search_group),
        GetModuleHandleW(nullptr), nullptr);
    const HWND inner = CreateWindowExW(
        0, L"BUTTON", L"内部按钮", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        30, 175, 80, 30, host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_add_item),
        GetModuleHandleW(nullptr), nullptr);
    CHECK(group != nullptr && inner != nullptr);
    CHECK(dark::IsControlInsideVisibleGroup(host.handle, inner));

    HDC mem_dc = CreateCompatibleDC(nullptr);
    CHECK(mem_dc != nullptr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 200;
    bmi.bmiHeader.biHeight = -90;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem_dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    CHECK(bmp != nullptr);
    const HGDIOBJ old_bmp = SelectObject(mem_dc, bmp);

    // 先在 inner 对应区域（group 相对坐标 [20..100, 25..55]）涂上鲜明标记色
    const COLORREF sentinel = RGB(12, 222, 98);
    SetDCBrushColor(mem_dc, sentinel);
    const RECT inner_in_group{20, 25, 100, 55};
    FillRect(mem_dc, &inner_in_group, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));

    ui_draw::Context draw_ctx;
    HBRUSH panel_brush = CreateSolidBrush(RGB(39, 30, 27));
    draw_ctx.prepare_background = [&](const DRAWITEMSTRUCT&) { return panel_brush; };
    draw_ctx.draw_button = [](const DRAWITEMSTRUCT& di) {
        SetDCBrushColor(di.hDC, RGB(39, 30, 27));
        FillRect(di.hDC, &di.rcItem, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    };
    DRAWITEMSTRUCT group_item{};
    group_item.CtlType = ODT_BUTTON;
    group_item.CtlID = isaac_lens::controller::id_search_group;
    group_item.hwndItem = group;
    group_item.hDC = mem_dc;
    group_item.rcItem = {0, 0, 200, 90};
    CHECK(ui_draw::Handle(reinterpret_cast<LPARAM>(&group_item), draw_ctx));
    // GroupBox 空白区已被刷成面板色，而内部子控件区域保持原像素未被覆盖
    CHECK(GetPixel(mem_dc, 5, 5) == RGB(39, 30, 27));
    CHECK(GetPixel(mem_dc, 40, 35) == sentinel);

    DeleteObject(panel_brush);
    SelectObject(mem_dc, old_bmp);
    DeleteObject(bmp);
    DeleteDC(mem_dc);

    // 5. 无 WS_EX_COMPOSITED 的 WS_CLIPCHILDREN 宿主在切页与子控件位移/隐藏时必须立即标脏全部新控件与底层分组面板
    struct VisibleHost {
        HWND handle;
        ~VisibleHost() { if (handle) DestroyWindow(handle); }
    } page_host{CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
        -30000, -30000, 900, 620,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)};
    CHECK(page_host.handle != nullptr);

    isaac_lens::controller::AppState page_app{};
    page_app.window = page_host.handle;
    page_app.page_title = CreateWindowExW(
        0, L"STATIC", L"局内概览", WS_CHILD | WS_VISIBLE,
        220, 120, 640, 44, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_page_title), nullptr, nullptr);
    const HWND search_grp = CreateWindowExW(
        0, L"BUTTON", L"道具搜索", WS_CHILD | BS_OWNERDRAW,
        220, 180, 300, 400, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_search_group), nullptr, nullptr);
    page_app.search_results = CreateWindowExW(
        0, L"LISTBOX", nullptr, WS_CHILD | LBS_OWNERDRAWFIXED | LBS_NODATA,
        230, 260, 280, 300, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_search_results), nullptr, nullptr);
    const HWND info_grp = CreateWindowExW(
        0, L"BUTTON", L"资料详情", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        530, 180, 340, 400, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_info_group), nullptr, nullptr);
    page_app.item_details = CreateWindowExW(
        0, L"EDIT", L"空白提示", WS_CHILD | WS_VISIBLE | ES_MULTILINE,
        540, 220, 320, 340, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_item_details), nullptr, nullptr);
    CHECK(page_app.page_title && search_grp && page_app.search_results &&
          info_grp && page_app.item_details);

    ValidateRect(page_host.handle, nullptr);
    ValidateRect(page_app.page_title, nullptr);
    ValidateRect(info_grp, nullptr);
    ValidateRect(page_app.item_details, nullptr);

    bool page_initialized = true;
    bool batch_active = false;
    isaac_lens::controller::ui_page::Hooks page_hooks{};
    page_hooks.page_title = [](isaac_lens::controller::PageId) { return L"道具仓库"; };
    page_hooks.apply_visibility = [](HWND h) {
        isaac_lens::controller::ui::ShowControl(
            GetDlgItem(h, isaac_lens::controller::id_search_group), true);
        isaac_lens::controller::ui::ShowControl(
            GetDlgItem(h, isaac_lens::controller::id_search_results), true);
    };
    page_hooks.layout = [](HWND h) {
        isaac_lens::controller::ui::MoveWindowIfChanged(
            GetDlgItem(h, isaac_lens::controller::id_search_results),
            230, 260, 280, 300, TRUE);
    };
    isaac_lens::controller::ui_page::Activate(
        page_app, page_host.handle, isaac_lens::controller::PageId::library,
        page_initialized, batch_active, 0, page_hooks);

    // 切页完成后，无需鼠标悬停，标题、分组框、列表均必须立即处于待重绘状态
    CHECK(GetUpdateRect(page_app.page_title, nullptr, FALSE) != FALSE);
    CHECK(GetUpdateRect(search_grp, nullptr, FALSE) != FALSE);
    CHECK(GetUpdateRect(page_app.search_results, nullptr, FALSE) != FALSE);

    // 非事务状态下子控件下移（如选中道具展示详情头与标签栏），腾出的旧区域必须自动标脏底层分组面板
    ValidateRect(info_grp, nullptr);
    ValidateRect(page_app.item_details, nullptr);
    isaac_lens::controller::ui::MoveWindowIfChanged(
        page_app.item_details, 540, 340, 320, 220, TRUE);
    RECT vacated{};
    CHECK(GetUpdateRect(info_grp, &vacated, FALSE) != FALSE);
    CHECK(vacated.top <= 45);

    // 验证详情头直达操作胶囊（+给予 / +清单 / ☆收藏）几何无重叠且点击精确派发对应命令
    const RECT header_bounds{0, 0, 480, 96};
    const auto header_actions =
        isaac_lens::controller::ui::ComputeDetailHeaderActionRects(header_bounds, 96);
    CHECK(header_actions.visible);
    CHECK(header_actions.favorite.right < header_actions.basket.left);
    CHECK(header_actions.basket.right < header_actions.give.left);
    CHECK(header_actions.give.right <= header_bounds.right - 48);

    page_app.detail_has_selection = true;
    page_app.item_header = CreateWindowExW(
        0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY,
        540, 120, 480, 96, page_host.handle,
        reinterpret_cast<HMENU>(isaac_lens::controller::id_item_header), nullptr, nullptr);
    CHECK(page_app.item_header != nullptr);
    isaac_lens::controller::item_library_controls::InstallItemHeaderActions(
        page_app.item_header, &page_app);
    UINT dispatched_cmd = 0;
    struct HeaderCmdSink {
        static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM wp, LPARAM lp,
                                     UINT_PTR sid, DWORD_PTR data) {
            if (m == WM_COMMAND) *reinterpret_cast<UINT*>(data) = LOWORD(wp);
            if (m == WM_NCDESTROY) RemoveWindowSubclass(h, Proc, sid);
            return DefSubclassProc(h, m, wp, lp);
        }
    };
    SetWindowSubclass(page_host.handle, HeaderCmdSink::Proc, 77,
                      reinterpret_cast<DWORD_PTR>(&dispatched_cmd));
    const auto click_pill = [&](const RECT& rc) {
        const LPARAM pt = MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
        SendMessageW(page_app.item_header, WM_LBUTTONDOWN, MK_LBUTTON, pt);
        SendMessageW(page_app.item_header, WM_LBUTTONUP, 0, pt);
    };
    click_pill(header_actions.favorite);
    CHECK(dispatched_cmd == isaac_lens::controller::id_detail_header_fav);
    click_pill(header_actions.basket);
    CHECK(dispatched_cmd == isaac_lens::controller::id_detail_header_basket);
    click_pill(header_actions.give);
    CHECK(dispatched_cmd == isaac_lens::controller::id_detail_header_give);
}

int main(int argc, char** argv) {
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    const std::vector<std::pair<const char*, std::function<void()>>> tests{
        {"control palette and native feedback contracts", TestControlPaletteAndNativeFeedback},
        {"trinket warehouse and permanent-action rules", TestTrinketWarehouse},
        {"UI interaction regressions", isaac_lens::controller::tests::RunUiInteractionRegressions},
        {"library collections and detail navigation", isaac_lens::controller::tests::RunLibraryNavigationRegressions},
        {"offline room catalog boundaries and icon identity", isaac_lens::controller::tests::RunRoomCatalogRegressions},
        {"functional input and rollback hardening", isaac_lens::controller::tests::RunFunctionalHardeningRegressions},
        {"boss practice saved plans", isaac_lens::controller::tests::RunBossPracticePresetTests},
        {"progress result ownership and undo matching", TestProgressResultOwnership},
        {"batch plans and exact final reply ownership", TestBatchPlanAndReplyIntegrity},
        {"undo target identity and reservation lifecycle", TestUndoResultAndReservationIntegrity},
        {"value plan and typed reply contracts", TestValuePlanReplyAndRecoveryContracts},
        {"cross-group recovery and scoped cancellation", TestCrossGroupRestoreAndScopedCancellation},
        {"resource delta and special room bounds", TestResourceDeltaAndSpecialRoomBounds},
        {"command capability registry", TestCommandRegistry},
        {"value capability registry and equipment slots", TestValueCapabilityRegistry},
        {"shared equipment packet validation", TestEquipmentPacketRules},
        {"shared resource and charge validation", TestResourcePacketRules},
        {"health layouts and verified recovery", TestHealthLayoutRecovery},
        {"scalar life target and readback", TestScalarLifeReadback},
        {"life transactions and history eligibility", TestLifeTransactions},
        {"move speed undo and typed history", TestMoveSpeedUndoAndTypedHistory},
        {"batch first item and resource transport flags", TestBatchFirstItemAndTransportFlags},
        {"resolver command requirements", TestResolverCommandRequirements},
        {"partial runtime write gates", TestPartialRuntimeWriteGates},
        {"partial runtime resolver readiness", TestPartialRuntimeResolvers},
        {"runtime read report protocol", TestRuntimeReadReportProtocol},
        {"basic pickup presets", TestBasicPickupPresets},
        {"complete pickup catalog fallback", TestPickupCatalogFallback},
        {"live game event tracking", TestGameEventTracker},
        {"parameterized hotkey presets", TestParameterizedHotkeyPresets},
        {"temporary checkpoint capture and restore plan", TestTemporaryCheckpoint},
        {"boss practice challenge export", TestBossPracticeExport},
        {"search filtering and sorting", TestSearchFilteringAndSorting},
        {"UI refresh scheduling", TestUiRefreshScheduling},
        {"floating strip motion math", TestFloatingMotion},
        {"stable list updates", TestStableListUpdates},
        {"stable list diff and recovery", TestStableListDiffAndRecovery},
        {"rich text detail rendering", isaac_lens::controller::tests::RunDetailRenderingRegressions},
        {"native page geometry", isaac_lens::controller::tests::RunPageLayoutRegressions},
        {"native enemy header drawing bounds", isaac_lens::controller::tests::RunEnemyHeaderDrawingBounds},
        {"portrait focus routing", isaac_lens::controller::tests::RunPortraitFocusRoutingRegression},
        {"portrait precision wheel", isaac_lens::controller::tests::RunPortraitWheelRegression},
        {"virtual list native count contract", isaac_lens::controller::tests::RunVirtualListNativeContract},
        {"virtual item projection recovery", isaac_lens::controller::tests::RunVirtualListProjectionRegressions},
        {"IME input routing", isaac_lens::controller::tests::RunImeInputRoutingRegressions},
        {"asynchronous image pipeline", isaac_lens::controller::tests::RunImagePipelineRegressions},
        {"native page transitions", isaac_lens::controller::tests::RunPageTransitionRegressions},
        {"native final control state commits", isaac_lens::controller::tests::RunControlCommitRegressions},
        {"native detail toolbar geometry", isaac_lens::controller::tests::RunDetailToolbarGeometryRegressions},
        {"native detail overflow menu", isaac_lens::controller::tests::RunDetailOverflowRegressions},
        {"native declutter visibility", isaac_lens::controller::tests::RunDeclutterVisibilityRegressions},
        {"native flat navigation surfaces", isaac_lens::controller::tests::RunNavigationSurfaceRegressions},
        {"interaction feedback, empty states and disabled reasons", isaac_lens::controller::tests::RunInteractionPolishRegressions},
        {"bounded log append", TestBoundedLogAppend},
        {"visibility plan retains shared controls", TestVisibilityPlanKeepsSharedControls},
        {"history undo and session filtering", TestHistoryUndoAndSessionFiltering},
        {"value transactions and rollback", TestValueTransactionsAndRollback},
        {"agent sequence and session invalidation", TestAgentSequenceAndSessionInvalidation},
        {"agent routing, batch and timeouts", TestAgentRoutingBatchAndTimeouts},
        {"loadout differences", TestLoadoutDifferences},
        {"strict JSON parsing and exact integer conversion", TestStrictJsonSnapshotParsing},
        {"snapshot golden trinket and full health restoration", TestLoadoutJsonReadAndRestore},
        {"resource snapshot scope and native bounds", TestResourceSnapshotScopeAndBounds},
        {"single-group snapshot confirmation freshness", TestSingleGroupConfirmationFreshness},
        {"checked collectible count aggregation", TestCollectibleCountAggregationBounds},
        {"hotkey configuration presence and stale payload", TestHotkeyConfigurationContracts},
        {"multi-version family, pinyin search and custom quick panel", TestMultiVersionSearchAndQuickPanel},
        {"dark UI combo, listview, menu border and group sibling clipping", TestDarkUiZeroWhiteAndSiblingClip},
    };

    std::size_t passed = 0;
    std::size_t selected = 0;
    for (const auto& [name, test] : tests) {
        if (argc > 1 && std::string(argv[1]) != name) continue;
        ++selected;
        std::cout << "[RUN] " << name << '\n';
        try {
            test();
            ++passed;
            std::cout << "[PASS] " << name << '\n';
        } catch (const std::exception& error) {
            std::cerr << "[FAIL] " << name << ": " << error.what() << '\n';
        } catch (...) {
            std::cerr << "[FAIL] " << name << ": unknown exception\n";
        }
    }
    std::cout << passed << "/" << selected << " test groups passed\n";
    return selected != 0 && passed == selected ? 0 : 1;
}
