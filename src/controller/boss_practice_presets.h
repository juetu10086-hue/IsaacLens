#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::boss_practice_presets {

struct Layout {
    std::string boss;
    int route = 0, file = 0, type = 0, variant = 0;
};
struct Enemy {
    int type = 0, variant = 0, subtype = 0;
    bool operator==(const Enemy&) const = default;
};
struct Plan {
    std::wstring name;
    Layout layout;
    std::vector<int> items;
    Enemy enemy;
    int quantity = 1;
};
struct Catalog {
    std::vector<Layout> layouts;
    std::vector<int> items;
    std::vector<Enemy> enemies;
};
struct SavedPlan {
    std::filesystem::path path;
    Plan plan;
};

// Plans contain stable game identifiers, never list positions. Loading and
// saving only manipulates a draft; this module has no game-command callbacks.
bool Validate(const Plan& plan, const Catalog& catalog, std::wstring& error);
bool Serialize(const Plan& plan, std::string& bytes, std::wstring& error);
bool Parse(std::string_view bytes, Plan& plan, std::wstring& error);
bool SaveNew(const std::filesystem::path& directory, const Plan& plan,
             const Catalog& catalog, std::filesystem::path& saved, std::wstring& error);
bool Load(const std::filesystem::path& path, const Catalog& catalog,
          Plan& plan, std::wstring& error);
std::vector<SavedPlan> List(const std::filesystem::path& directory,
                            const Catalog& catalog, std::wstring& error,
                            bool* enumeration_complete = nullptr);

} // namespace isaac_lens::controller::boss_practice_presets
