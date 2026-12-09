#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::library_collection {

// Persist identity, never a position in a particular database projection.
enum class Kind : unsigned char { item, enemy, pocket, pickup };
struct Key {
    Kind kind = Kind::item;
    int id = 0;
    int variant = 0;
    int subtype = 0;
    int pocket_kind = 0;
    bool operator==(const Key&) const = default;
};

struct KeyHash {
    std::size_t operator()(const Key& key) const noexcept {
        std::size_t value = 2166136261u;
        for (int part : {static_cast<int>(key.kind), key.id, key.variant,
                         key.subtype, key.pocket_kind}) {
            value ^= static_cast<std::uint32_t>(part);
            value *= 16777619u;
        }
        return value;
    }
};

[[nodiscard]] bool Valid(const Key& key) noexcept;
[[nodiscard]] std::string Encode(const Key& key);
[[nodiscard]] std::optional<Key> Decode(std::string_view encoded) noexcept;

// UI-thread owned. Failed reads/appends preserve the last complete preference.
// The separate append-only journal is never truncated. Another instance's
// appended records are replayed under a writer-exclusive handle before saving.
class Store final {
public:
    static constexpr std::size_t kRecentLimit = 100;
    bool Load(const std::filesystem::path& path, std::wstring& error);
    [[nodiscard]] bool IsFavorite(const Key& key) const noexcept;
    bool SetFavorite(const Key& key, bool favorite, std::wstring& error);
    bool ToggleFavorite(const Key& key, std::wstring& error);
    bool RecordVisit(const Key& key, std::wstring& error);
    [[nodiscard]] const std::vector<Key>& Favorites() const noexcept { return favorites_; }
    [[nodiscard]] const std::vector<Key>& Recent() const noexcept { return recent_; }
    [[nodiscard]] const std::filesystem::path& Path() const noexcept { return path_; }

private:
    bool Append(char operation, const Key& key, std::wstring& error);
    void Commit(Store& candidate) noexcept;
    std::filesystem::path path_;
    std::vector<Key> favorites_;
    std::vector<Key> recent_;
    std::uint64_t revision_ = 0;
    bool writable_ = false;
    std::uint64_t observed_bytes_ = 0;
    std::uint64_t file_index_ = 0;
    std::uint32_t volume_serial_ = 0;
    std::array<char, 64> observed_tail_{};
    std::size_t observed_tail_size_ = 0;
    bool identity_known_ = false;
};

} // namespace isaac_lens::controller::library_collection
