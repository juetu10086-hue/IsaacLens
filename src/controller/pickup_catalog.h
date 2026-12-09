#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::pickups {

enum class Category : std::uint8_t {
    hearts = 0,
    coins,
    keys,
    bombs,
    batteries,
    chests,
    sacks,
    pills,
    cards,
    runes,
    souls,
    trinkets,
    special,
    count,
};

enum class Safety : std::uint8_t {
    safe = 0,
    caution,
    blocked,
};

enum class SpawnMethod : std::uint8_t {
    none = 0,
    room,
    player,
    resource,
};

inline constexpr std::uint32_t kSpawnRoom = 1u << 0;
inline constexpr std::uint32_t kSpawnPlayer = 1u << 1;
inline constexpr std::uint32_t kDirectResource = 1u << 2;

struct Entry {
    Category category = Category::special;
    Safety safety = Safety::safe;
    int variant = 0;
    int subtype = 0;
    std::wstring name;
    std::wstring english_name;
    std::wstring image_relative_path;
    std::array<int, 4> image_frame{}; // x, y, width, height; zero = whole icon
    std::wstring source;
    std::wstring icon_key;
    std::wstring warning;
    std::uint32_t methods = 0;
    int resource_kind = 0;
    int resource_amount = 0;
};

struct SpawnRequest {
    SpawnMethod method = SpawnMethod::none;
    Safety safety = Safety::safe;
    int variant = 0;
    int subtype = 0;
    int count = 1;
    int resource_kind = 0;
    int resource_amount = 0;
    std::wstring name;
    std::wstring warning;
};

[[nodiscard]] const wchar_t* CategoryLabel(Category category) noexcept;
[[nodiscard]] const wchar_t* SafetyLabel(Safety safety) noexcept;
[[nodiscard]] const wchar_t* SpawnMethodLabel(SpawnMethod method) noexcept;
[[nodiscard]] bool SupportsMethod(const Entry& entry, SpawnMethod method) noexcept;
[[nodiscard]] std::wstring EntityNumber(const Entry& entry);
[[nodiscard]] std::wstring ManualParameters(const Entry& entry, int count);
[[nodiscard]] bool EntryMatchesQuery(const Entry& entry,
                                     std::wstring_view query);

// Applies the authoritative safety/method rules shared by database rows and
// the static fallback. Unknown or progression entities remain visible but
// are never exposed as ordinary safe pickups.
void FinalizeEntry(Entry& entry);

class Catalog final {
public:
    Catalog();

    void ResetToFallback();
    void MergeDatabaseEntries(std::vector<Entry> entries,
                              std::wstring diagnostic);
    void ResolveLocalImages(const std::filesystem::path& offline_root) noexcept;

    [[nodiscard]] const std::vector<Entry>& Entries() const noexcept {
        return entries_;
    }
    [[nodiscard]] std::vector<std::size_t> EntriesFor(
        Category category, std::wstring_view query = {}) const;
    [[nodiscard]] const Entry* Find(int variant, int subtype) const noexcept;
    [[nodiscard]] bool LoadedFromDatabase() const noexcept {
        return loaded_from_database_;
    }
    [[nodiscard]] const std::wstring& Diagnostic() const noexcept {
        return diagnostic_;
    }

private:
    std::vector<Entry> entries_;
    bool loaded_from_database_ = false;
    std::wstring diagnostic_;
};

} // namespace isaac_lens::controller::pickups
