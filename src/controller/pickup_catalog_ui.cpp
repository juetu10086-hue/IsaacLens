#include "pickup_catalog_ui.h"

#include <algorithm>
#include <cwchar>
#include <string>

#include "ui_helpers.h"

namespace isaac_lens::controller::pickup_catalog_ui {
namespace {

std::wstring ControlText(HWND control) {
    if (control == nullptr) return {};
    const int length = GetWindowTextLengthW(control);
    if (length <= 0 || length > 256) return {};
    std::wstring result(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, result.data(), length + 1);
    result.resize(std::wcslen(result.c_str()));
    return result;
}

void FillMethods(AppState& app, const pickups::Entry* entry) {
    if (app.pickup_method == nullptr) return;
    const auto previous_method = SelectedMethod(app);
    const bool redraw_suspended =
        ui::SuspendRedrawIfVisible(app.pickup_method);
    SendMessageW(app.pickup_method, CB_RESETCONTENT, 0, 0);
    const auto add = [&](pickups::SpawnMethod method) {
        const LRESULT index = SendMessageW(
            app.pickup_method, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(pickups::SpawnMethodLabel(method)));
        if (index != CB_ERR && index != CB_ERRSPACE) {
            SendMessageW(app.pickup_method, CB_SETITEMDATA,
                         static_cast<WPARAM>(index),
                         static_cast<LPARAM>(method));
        }
    };
    if (entry == nullptr || entry->methods == 0) {
        add(pickups::SpawnMethod::none);
    } else {
        if (pickups::SupportsMethod(*entry, pickups::SpawnMethod::room))
            add(pickups::SpawnMethod::room);
        if (pickups::SupportsMethod(*entry, pickups::SpawnMethod::player))
            add(pickups::SpawnMethod::player);
        if (pickups::SupportsMethod(*entry, pickups::SpawnMethod::resource))
            add(pickups::SpawnMethod::resource);
    }
    // Filtering the catalog or changing a compatible entry must not silently
    // turn "direct resource" / "at player" into room spawning.
    LRESULT selection = 0;
    const LRESULT count = SendMessageW(app.pickup_method, CB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        if (SendMessageW(app.pickup_method, CB_GETITEMDATA,
                static_cast<WPARAM>(index), 0) == static_cast<LRESULT>(previous_method)) {
            selection = index;
            break;
        }
    }
    SendMessageW(app.pickup_method, CB_SETCURSEL, static_cast<WPARAM>(selection), 0);
    ui::ResumeRedrawIfSuspended(app.pickup_method, redraw_suspended);
}

void SyncManualText(AppState& app, const pickups::Catalog& catalog, State& state) {
    const pickups::Entry* entry = SelectedEntry(app, catalog);
    const int count = SelectedCount(app);
    if (entry == nullptr || count < 1 || count > 16 || app.room_pickup_edit == nullptr)
        return;
    state.syncing_manual_text = true;
    ui::SetText(app.room_pickup_edit, pickups::ManualParameters(*entry, count));
    state.syncing_manual_text = false;
}

void RefreshPresentation(AppState& app, const pickups::Catalog& catalog,
                         const State& state) {
    const pickups::Entry* entry = SelectedEntry(app, catalog);
    const pickups::SpawnMethod method = SelectedMethod(app);
    const int count = SelectedCount(app);
    const bool catalog_mode = !state.manual_override;

    if (!catalog_mode) {
        ui::SetText(app.pickup_status,
            L"手动参数 · 玩家右侧生成\r\n"
            L"格式：变体,子类型,数量\r\n"
            L"重新选择条目可返回目录。");
        ui::SetText(GetDlgItem(app.window, id_room_spawn_pickup), L"按参数生成");
        ui::SetControlEnabled(app.pickup_method, false);
        ui::SetControlEnabled(app.pickup_count, false);
    } else if (entry == nullptr) {
        const std::wstring message = state.query.empty()
            ? L"当前分类没有可用条目。\r\n可使用下方手动参数输入。\r\n"
            : L"当前分类没有匹配结果。\r\n请缩短关键词或改用实体编号搜索。\r\n下方手动参数仍可使用。";
        ui::SetText(app.pickup_status, message);
        ui::SetText(GetDlgItem(app.window, id_room_spawn_pickup), L"生成掉落");
        ui::SetControlEnabled(app.pickup_method, false);
        ui::SetControlEnabled(app.pickup_count, false);
    } else {
        std::wstring status = L"实体 " + pickups::EntityNumber(*entry);
        if (entry->safety != pickups::Safety::safe)
            status += entry->safety == pickups::Safety::blocked ? L"\r\n流程实体 · 不提供生成" :
                entry->subtype == 0 ? L"\r\n随机内容，由游戏决定" : L"\r\n留意：可能造成伤害或特殊交互";
        else if (entry->category == pickups::Category::pills)
            status += L"\r\n按外观生成，实际效果由本局决定。";
        if (count < 1 || count > 16)
            status = L"数量无效 · 请输入 1–16。\r\n" + status;
        ui::SetText(app.pickup_status, status);
        ui::SetText(GetDlgItem(app.window, id_room_spawn_pickup),
            method == pickups::SpawnMethod::resource ? L"直接增加资源" :
            method == pickups::SpawnMethod::none ? L"此项不可生成" : L"生成掉落");
        ui::SetControlEnabled(app.pickup_method, true);
        ui::SetControlEnabled(app.pickup_count, method != pickups::SpawnMethod::none);
    }
    if (app.pickup_preview != nullptr) InvalidateRect(app.pickup_preview, nullptr, FALSE);
}

void FillEntries(AppState& app, const pickups::Catalog& catalog, State& state,
                 bool reset_selection, bool activate_catalog_mode) {
    if (app.pickup_item == nullptr || app.pickup_category == nullptr) return;
    LRESULT previous_global_index = CB_ERR;
    const LRESULT previous_selection = SendMessageW(
        app.pickup_item, CB_GETCURSEL, 0, 0);
    if (previous_selection != CB_ERR) {
        previous_global_index = SendMessageW(
            app.pickup_item, CB_GETITEMDATA,
            static_cast<WPARAM>(previous_selection), 0);
    }
    LRESULT selected = SendMessageW(app.pickup_category, CB_GETCURSEL, 0, 0);
    if (selected == CB_ERR || selected < 0 ||
        selected >= static_cast<LRESULT>(pickups::Category::count)) selected = 0;
    const auto category = static_cast<pickups::Category>(selected);
    const auto entries = catalog.EntriesFor(category, state.query);
    // A different query can produce the exact same rows. Preserve the native
    // popup, selection, scroll and preview instead of clearing it again.
    if (!reset_selection && entries == state.visible_entries) return;
    state.visible_entries = entries;
    const bool redraw_suspended =
        ui::SuspendRedrawIfVisible(app.pickup_item);
    SendMessageW(app.pickup_item, CB_RESETCONTENT, 0, 0);
    for (std::size_t global_index : state.visible_entries) {
        const auto& entry = catalog.Entries()[global_index];
        const std::wstring label = entry.name;
        const LRESULT item = SendMessageW(app.pickup_item, CB_ADDSTRING, 0,
                                          reinterpret_cast<LPARAM>(label.c_str()));
        if (item != CB_ERR && item != CB_ERRSPACE) {
            SendMessageW(app.pickup_item, CB_SETITEMDATA,
                         static_cast<WPARAM>(item),
                         static_cast<LPARAM>(global_index));
        }
    }
    LRESULT next_selection = state.visible_entries.empty() ? -1 : 0;
    if (!reset_selection && previous_global_index != CB_ERR) {
        const auto previous = std::find(
            state.visible_entries.begin(), state.visible_entries.end(),
            static_cast<std::size_t>(previous_global_index));
        if (previous != state.visible_entries.end()) {
            next_selection = static_cast<LRESULT>(
                std::distance(state.visible_entries.begin(), previous));
        }
    }
    SendMessageW(app.pickup_item, CB_SETCURSEL,
                 static_cast<WPARAM>(next_selection), 0);
    ui::ResumeRedrawIfSuspended(app.pickup_item, redraw_suspended);
    FillMethods(app, SelectedEntry(app, catalog));
    if (activate_catalog_mode) state.manual_override = false;
    if (!state.manual_override) SyncManualText(app, catalog, state);
    RefreshPresentation(app, catalog, state);
}

} // namespace

void Initialize(AppState& app, const pickups::Catalog& catalog, State& state) {
    if (app.pickup_category == nullptr) return;
    SendMessageW(app.pickup_category, CB_RESETCONTENT, 0, 0);
    for (int value = 0; value < static_cast<int>(pickups::Category::count); ++value) {
        const auto category = static_cast<pickups::Category>(value);
        SendMessageW(app.pickup_category, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(pickups::CategoryLabel(category)));
    }
    // Bombs are the most useful first view and include the formerly missing
    // double/golden/giga mappings that motivated this catalog.
    SendMessageW(app.pickup_category, CB_SETCURSEL,
                 static_cast<WPARAM>(pickups::Category::bombs), 0);
    state.query.clear();
    if (app.pickup_search != nullptr) ui::SetText(app.pickup_search, L"");
    if (app.pickup_count != nullptr && ControlText(app.pickup_count).empty())
        ui::SetText(app.pickup_count, L"1");
    FillEntries(app, catalog, state, true, true);
}

void CategoryChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    state.syncing_search_text = true;
    state.query.clear();
    ui::SetText(app.pickup_search, L"");
    state.syncing_search_text = false;
    FillEntries(app, catalog, state, true, true);
}

void SearchChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    if (state.syncing_search_text) return;
    const auto query = ControlText(app.pickup_search);
    if (query == state.query) return;
    state.query = query;
    FillEntries(app, catalog, state, false, false);
}

void EntryChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    FillMethods(app, SelectedEntry(app, catalog));
    state.manual_override = false;
    SyncManualText(app, catalog, state);
    RefreshPresentation(app, catalog, state);
}

void MethodChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    if (!state.manual_override) SyncManualText(app, catalog, state);
    RefreshPresentation(app, catalog, state);
}

void CountChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    if (!state.manual_override) SyncManualText(app, catalog, state);
    RefreshPresentation(app, catalog, state);
}

void ManualTextChanged(AppState& app, const pickups::Catalog& catalog, State& state) {
    if (state.syncing_manual_text) return;
    const pickups::Entry* entry = SelectedEntry(app, catalog);
    const int count = SelectedCount(app);
    const std::wstring expected = entry != nullptr && count >= 1 && count <= 16
        ? pickups::ManualParameters(*entry, count) : std::wstring{};
    state.manual_override = ControlText(app.room_pickup_edit) != expected;
    RefreshPresentation(app, catalog, state);
}

const pickups::Entry* SelectedEntry(
    const AppState& app, const pickups::Catalog& catalog) noexcept {
    if (app.pickup_item == nullptr) return nullptr;
    const LRESULT selected = SendMessageW(app.pickup_item, CB_GETCURSEL, 0, 0);
    if (selected == CB_ERR) return nullptr;
    const LRESULT data = SendMessageW(app.pickup_item, CB_GETITEMDATA,
                                     static_cast<WPARAM>(selected), 0);
    if (data == CB_ERR || data < 0 ||
        static_cast<std::size_t>(data) >= catalog.Entries().size()) return nullptr;
    return &catalog.Entries()[static_cast<std::size_t>(data)];
}

pickups::SpawnMethod SelectedMethod(const AppState& app) noexcept {
    if (app.pickup_method == nullptr) return pickups::SpawnMethod::none;
    const LRESULT selected = SendMessageW(app.pickup_method, CB_GETCURSEL, 0, 0);
    if (selected == CB_ERR) return pickups::SpawnMethod::none;
    const LRESULT data = SendMessageW(app.pickup_method, CB_GETITEMDATA,
                                     static_cast<WPARAM>(selected), 0);
    if (data < static_cast<LRESULT>(pickups::SpawnMethod::none) ||
        data > static_cast<LRESULT>(pickups::SpawnMethod::resource))
        return pickups::SpawnMethod::none;
    return static_cast<pickups::SpawnMethod>(data);
}

int SelectedCount(const AppState& app) noexcept {
    const std::wstring text = ControlText(app.pickup_count);
    if (text.empty()) return 0;
    wchar_t* end = nullptr;
    const long value = std::wcstol(text.c_str(), &end, 10);
    if (end == text.c_str() || *end != L'\0' || value < 1 || value > 16) return 0;
    return static_cast<int>(value);
}

std::optional<pickups::SpawnRequest> CurrentRequest(
    const AppState& app, const pickups::Catalog& catalog,
    const State& state) {
    if (state.manual_override) return std::nullopt;
    const pickups::Entry* entry = SelectedEntry(app, catalog);
    const pickups::SpawnMethod method = SelectedMethod(app);
    const int count = SelectedCount(app);
    if (entry == nullptr || count < 1 || count > 16) return std::nullopt;
    pickups::SpawnRequest request;
    request.method = method;
    request.safety = entry->safety;
    request.variant = entry->variant;
    request.subtype = entry->subtype;
    request.count = count;
    request.resource_kind = entry->resource_kind;
    request.resource_amount = entry->resource_amount;
    request.name = entry->name;
    request.warning = entry->warning;
    return request;
}

} // namespace isaac_lens::controller::pickup_catalog_ui
