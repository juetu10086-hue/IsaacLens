#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace isaac_lens::controller::boss_practice {

struct Boss {
    const wchar_t* name;
    const wchar_t* area;
    const wchar_t* note;
    const char* stage_command;
    int stage;
    int stage_type;
    const char* room_command;
    bool experimental;
};

struct Character {
    const wchar_t* name;
    int id;
};

struct Options {
    int boss_index = 0;
    int character_index = 0;
    int difficulty = 0;
    int kit = 1;
    std::wstring custom_items;
};

const std::vector<Boss>& Bosses();
const std::vector<Character>& Characters();
bool Validate(const Options& options, std::vector<int>& items, std::wstring& error);
bool Export(const std::filesystem::path& parent, const Options& options,
            std::filesystem::path& result, std::wstring& error);

} // namespace isaac_lens::controller::boss_practice
