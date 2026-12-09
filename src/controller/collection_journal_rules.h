#pragma once

#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>

#include "library_collection.h"

namespace isaac_lens::controller::library_collection::journal {

inline constexpr std::string_view kHeader = "ISAAC_LENS_COLLECTION 1";
inline constexpr std::uint64_t kMaximumBytes = 32ull * 1024ull * 1024ull;
inline constexpr std::size_t kMaximumLineBytes = 256;

struct Record {
    std::uint64_t revision = 0;
    char operation = 0;
    Key key;
};

inline bool Space(char value) noexcept { return value == ' ' || value == '\t' || value == '\r'; }

inline bool Parse(std::string_view line, std::uint64_t previous, Record& output) noexcept {
    if (line.size() > kMaximumLineBytes) return false;
    const auto take = [&line]() noexcept {
        while (!line.empty() && Space(line.front())) line.remove_prefix(1);
        std::size_t length = 0;
        while (length < line.size() && !Space(line[length])) ++length;
        const auto token = line.substr(0, length);
        line.remove_prefix(length);
        return token;
    };
    const auto revision_text = take();
    const auto operation_text = take();
    const auto key_text = take();
    if (revision_text.empty() || operation_text.size() != 1 || key_text.empty() || !take().empty())
        return false;
    std::uint64_t revision = 0;
    const auto number = std::from_chars(revision_text.data(), revision_text.data() + revision_text.size(), revision);
    if (number.ec != std::errc{} || number.ptr != revision_text.data() + revision_text.size() ||
        revision <= previous || revision == (std::numeric_limits<std::uint64_t>::max)()) return false;
    const char operation = operation_text.front();
    if (operation != '+' && operation != '-' && operation != 'v') return false;
    const auto key = Decode(key_text);
    if (!key) return false;
    output = {revision, operation, *key};
    return true;
}

inline bool FitsAppend(std::uint64_t bytes, std::uint64_t addition, std::uint64_t revision) noexcept {
    return bytes <= kMaximumBytes && addition <= kMaximumBytes - bytes &&
        revision < (std::numeric_limits<std::uint64_t>::max)() - 1;
}

} // namespace isaac_lens::controller::library_collection::journal
