#pragma once

#include <cstddef>
#include <filesystem>
#include <istream>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::room_catalog {
// Safety budgets, not version/fingerprint restrictions. The shipped catalog
// has 28,464 records; its longest line is 3,215 bytes.
inline constexpr std::size_t kMaxLineBytes = 65536;
inline constexpr std::size_t kMaxLines = 200000;
inline constexpr std::size_t kMaxFileBytes = 256 * 1024 * 1024;

struct Point {
    int x = 0, y = 0, type = 0;
    bool operator==(const Point&) const = default;
};
struct Record {
    int file = 0, type = 0, variant = 0, subtype = 0, shape = 1;
    int width = 15, height = 9, difficulty = 0;
    bool greed = false;
    std::wstring enemies, source;
    std::vector<Point> points;
};
enum class Error { none, unavailable, io, line_limit, file_limit, changed };
struct ReadResult {
    std::vector<Record> records;
    std::size_t rejected = 0;
    bool complete = false;
    Error error = Error::none;
    std::filesystem::file_time_type stamp{};
    std::uintmax_t file_bytes = 0;
    bool CanCommit() const { return complete && error == Error::none && !records.empty(); }
};
// Rejects trailing junk/overflow/invalid UTF-8 and leaves destination untouched.
// Eleven-column legacy records retain a deliberately empty preview.
bool Parse(std::string_view line, Record& destination);
ReadResult Read(std::istream& input);
// Also checks that size/timestamp remain stable during the read.
ReadResult ReadFile(const std::filesystem::path& path);
}
