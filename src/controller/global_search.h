#pragma once

#include <Windows.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "controller_types.h"
#include "library_collection.h"
#include "pickup_catalog.h"
#include "room_entity_inspector.h"

namespace isaac_lens::controller::global_search {

struct Entry {
    std::wstring kind;
    std::wstring name;
    std::wstring number;
    std::wstring search_text;
    std::wstring compact_search_text;
    room_entity_inspector::Reference reference;
    library_collection::Key key;
    std::wstring normalized_name;
};

[[nodiscard]] std::vector<Entry> BuildEntries(
    const std::vector<SearchEntry>& items,
    const std::vector<EnemyEntry>& enemies,
    const std::vector<PocketEntry>& pockets,
    const pickups::Catalog& pickups,
    const trinkets::Catalog& trinkets);

[[nodiscard]] std::vector<std::size_t> Find(
    const std::vector<Entry>& entries, std::wstring_view query,
    std::size_t limit = 200);

// Keeps a collection's saved order and ignores IDs absent from this catalogue.
[[nodiscard]] std::vector<std::size_t> FindCollection(
    const std::vector<Entry>& entries, std::wstring_view query,
    const std::vector<library_collection::Key>& keys, std::size_t limit = 200);

struct QuickActionCallbacks {
    std::function<std::wstring(const room_entity_inspector::Reference&)> label;
    std::function<void(const room_entity_inspector::Reference&)> execute;
};

class Dialog final {
public:
    Dialog() = default;
    Dialog(const Dialog&) = delete;
    Dialog& operator=(const Dialog&) = delete;
    ~Dialog() noexcept;

    bool Show(HWND owner, std::vector<Entry> entries,
              std::function<void(const room_entity_inspector::Reference&)> open_reference,
              library_collection::Store* collection = nullptr,
              QuickActionCallbacks quick_action = {});
    void Close() noexcept;
    void UpdateEntries(std::vector<Entry> entries);
    [[nodiscard]] bool IsOpen() const noexcept { return window_ != nullptr; }
    bool HandleDialogMessage(MSG& message) noexcept;

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message,
                                       WPARAM w_param, LPARAM l_param);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM w_param, LPARAM l_param);
    void CreateControls(HWND window);
    void RecreateFonts();
    void Layout(int width, int height);
    void RefreshResults(std::optional<library_collection::Key> selected_hint = {},
                        std::optional<library_collection::Key> top_hint = {});
    void ScheduleSearch();
    bool FlushPendingSearch();
    void OpenSelection();
    void ExecuteQuickAction();
    void ToggleFavorite();
    void UpdateSelectionActions();
    void DrawResultRow(const DRAWITEMSTRUCT& item) const;
    void CloseFromWindow() noexcept;

    HWND window_ = nullptr;
    HWND search_ = nullptr;
    HWND status_ = nullptr;
    HWND results_ = nullptr;
    HWND hint_ = nullptr;
    HWND open_ = nullptr;
    HWND quick_action_button_ = nullptr;
    HWND close_ = nullptr;
    HWND favorite_ = nullptr;
    HWND views_[3]{};
    HWND kind_buttons_[5]{};
    HFONT font_ = nullptr;
    HFONT heading_font_ = nullptr;
    HFONT small_font_ = nullptr;
    UINT dpi_ = 96;
    std::vector<Entry> entries_;
    std::vector<std::size_t> visible_;
    std::function<void(const room_entity_inspector::Reference&)> open_reference_;
    QuickActionCallbacks quick_action_;
    library_collection::Store* collection_ = nullptr;
    int view_ = 0;
    int kind_filter_ = 0;
    std::wstring last_query_;
    int rendered_view_ = -1;
    int rendered_kind_filter_ = -1;
    bool labels_dirty_ = true;
    bool search_pending_ = false;
    bool results_valid_ = false;
};

} // namespace isaac_lens::controller::global_search
