#pragma once

#include <Windows.h>

#include <cstdint>
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "controller_types.h"
#include "trinket_catalog.h"
#include "trinket_actions.h"

namespace isaac_lens::controller {

class EncyclopediaController;
class ItemLibraryController;
namespace pickups { class Catalog; }

namespace room_entity_inspector {

enum class Category : std::uint8_t {
    all = 0,
    enemies,
    pickups,
    effects_other,
};

enum class ReferenceKind : std::uint8_t {
    none = 0,
    collectible,
    enemy,
    pocket,
    pickup_catalog,
    trinket,
};

struct Reference {
    ReferenceKind kind = ReferenceKind::none;
    int id = 0;
    int variant = 0;
    int subtype = 0;
    std::size_t database_index = 0;
    PocketKind pocket_kind = PocketKind::card;
};

// Preserve the golden bit for the warehouse selector, but match the ordinary
// offline identity. Random, removed or unrecorded trinkets remain unmatched.
[[nodiscard]] inline Reference TrinketReference(const trinkets::Catalog& catalog,
                                                int value) noexcept {
    if (!trinket_actions::ValidId(value) ||
        catalog.Find(value & kTrinketIdMask) == nullptr) return {};
    Reference reference;
    reference.kind = ReferenceKind::trinket;
    reference.id = value;
    return reference;
}

struct Row {
    isaac_lens::RoomEntityStack entity{};
    Category category = Category::effects_other;
    std::wstring name;
    std::wstring source;
    std::wstring safety;
    Reference reference;
};

[[nodiscard]] Category Classify(std::int32_t type) noexcept;
[[nodiscard]] const wchar_t* CategoryLabel(Category category) noexcept;

[[nodiscard]] std::vector<Row> BuildRows(
    const InventorySnapshot& snapshot,
    const ItemLibraryController& items,
    const EncyclopediaController& encyclopedia,
    const pickups::Catalog& pickups,
    const trinkets::Catalog& trinkets);

class Dialog final {
public:
    Dialog() = default;
    Dialog(const Dialog&) = delete;
    Dialog& operator=(const Dialog&) = delete;
    ~Dialog() noexcept;

    // Rehydrate before showing: catalog indices may change while closed, even
    // when the entity packet is byte-identical to the previous one.
    bool Show(HWND owner, const InventorySnapshot& snapshot,
              const ItemLibraryController& items,
              const EncyclopediaController& encyclopedia,
              const pickups::Catalog& pickups, const trinkets::Catalog& trinkets,
              std::function<void()> request_refresh,
              std::function<void(const Reference&)> open_reference);
    void Update(const InventorySnapshot& snapshot,
                const ItemLibraryController& items,
                const EncyclopediaController& encyclopedia,
                const pickups::Catalog& pickups, const trinkets::Catalog& trinkets,
                bool force_catalog_refresh = false);
    void Reset() noexcept;
    void Close() noexcept;
    bool HandleDialogMessage(MSG& message) noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return window_ != nullptr; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message,
                                       WPARAM w_param, LPARAM l_param);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM w_param,
                          LPARAM l_param);
    void CreateControls(HWND window);
    void RecreateFonts();
    void Layout(int width, int height);
    void RememberPosition() noexcept;
    void RefreshList(bool preserve_position);
    void UpdateSelection();
    void OpenSelection();
    void CloseFromWindow() noexcept;
    [[nodiscard]] std::size_t SelectedRowIndex() const noexcept;

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HWND summary_ = nullptr;
    HWND filter_ = nullptr;
    HWND refresh_ = nullptr;
    HWND header_ = nullptr;
    HWND list_ = nullptr;
    HWND detail_ = nullptr;
    HWND open_ = nullptr;
    HWND close_ = nullptr;
    HFONT body_font_ = nullptr;
    HFONT heading_font_ = nullptr;
    UINT dpi_ = 96;
    std::vector<Row> rows_;
    std::vector<std::size_t> visible_rows_;
    std::optional<std::array<std::int32_t, 3>> selected_key_;
    std::optional<std::array<std::int32_t, 3>> top_key_;
    std::wstring signature_;
    std::uint32_t total_types_ = 0;
    std::uint32_t total_entities_ = 0;
    bool available_ = false;
    bool truncated_ = false;
    bool list_valid_ = false;
    Category category_ = Category::all;
    std::function<void()> request_refresh_;
    std::function<void(const Reference&)> open_reference_;
};

} // namespace room_entity_inspector
} // namespace isaac_lens::controller
