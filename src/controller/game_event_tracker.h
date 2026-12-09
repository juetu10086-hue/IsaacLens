#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "controller_types.h"
#include "game_state.h"

namespace isaac_lens::controller::game_events {

enum class Category : std::uint8_t {
    system = 0,
    collectible,
    resources,
    health,
    properties,
    equipment,
    room,
};

enum class Filter : std::uint8_t {
    all = 0,
    collectible,
    survival,
    properties,
    equipment,
    room,
    count,
};

struct Event {
    // Positive signed-32-bit values also fit list-box item data in Win32.
    // Zero is reserved for no selection; LB_ERR (-1) is never a valid ID.
    std::uint32_t id = 0;
    std::uint64_t session_id = 0;
    std::uint64_t snapshot_sequence = 0;
    std::uint32_t frame_count = 0;
    std::int32_t player_index = -1;
    Category category = Category::system;
    int item_id = 0;
    std::wstring text;
};

struct Formatters {
    std::function<std::wstring(int)> item_name;
    std::function<std::wstring(int)> room_type;
    std::function<double(float)> range_display;
};

[[nodiscard]] const wchar_t* FilterLabel(Filter filter) noexcept;
[[nodiscard]] const wchar_t* CategoryLabel(Category category) noexcept;
[[nodiscard]] bool MatchesFilter(const Event& event, Filter filter) noexcept;
[[nodiscard]] std::wstring FormatEventLine(const Event& event);

class Tracker final {
public:
    // Returns true only when a visible event was appended. The first active
    // snapshot establishes a baseline and never reports the existing inventory
    // as newly acquired.
    bool Observe(const GameStateStore& previous,
                 const InventorySnapshot& next,
                 const Formatters& formatters);
    void Clear() noexcept;

    [[nodiscard]] const std::vector<Event>& Events() const noexcept {
        return events_;
    }
    [[nodiscard]] std::vector<std::size_t> Filtered(Filter filter) const;
    [[nodiscard]] const Event* FindById(std::uint32_t id) const noexcept;

private:
    void Append(const InventorySnapshot& snapshot, Category category,
                std::int32_t player_index, std::wstring text,
                int item_id = 0);

    std::vector<Event> events_;
    std::uint32_t next_id_ = 1;
};

} // namespace isaac_lens::controller::game_events
