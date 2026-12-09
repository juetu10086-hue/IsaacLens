#include "room_catalog.h"
#include "text_utils.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <utility>

namespace isaac_lens::controller::room_catalog {
namespace {
bool Number(std::string_view value, int& result) {
    if (value.empty() || value.front() < '0' || value.front() > '9') return false;
    const auto converted = std::from_chars(value.data(), value.data() + value.size(), result);
    return converted.ec == std::errc{} && converted.ptr == value.data() + value.size() && result >= 0;
}
bool Wide(std::string_view bytes, std::wstring& result) {
    if (std::any_of(bytes.begin(), bytes.end(), [](unsigned char c) { return c < 32 || c == 127; })) return false;
    result = text::Utf8ToWide(std::string(bytes));
    return bytes.empty() || !result.empty();
}
}

bool Parse(std::string_view line, Record& destination) {
    if (line.size() > kMaxLineBytes) return false;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    std::array<std::string_view, 12> fields{};
    std::size_t count = 0;
    for (;;) {
        if (count == fields.size()) return false;
        const auto separator = line.find('\t');
        fields[count++] = line.substr(0, separator);
        if (separator == std::string_view::npos) break;
        line.remove_prefix(separator + 1);
    }
    if (count != 11 && count != 12) return false;
    Record candidate;
    int greed = 0;
    int* numbers[] = {&candidate.file, &greed, &candidate.type, &candidate.variant,
        &candidate.subtype, &candidate.shape, &candidate.width, &candidate.height, &candidate.difficulty};
    for (std::size_t i = 0; i < std::size(numbers); ++i)
        if (!Number(fields[i], *numbers[i])) return false;
    if (candidate.file > 36 || greed > 1 || candidate.type < 1 || candidate.type > 29 ||
        candidate.variant > 200000 || candidate.shape < 1 || candidate.shape > 12 ||
        candidate.width < 1 || candidate.width > 100 || candidate.height < 1 || candidate.height > 100)
        return false;
    candidate.greed = greed != 0;
    if (!Wide(fields[9], candidate.enemies) || !Wide(fields[10], candidate.source)) return false;
    auto points = fields[11];
    while (!points.empty()) {
        const auto end = points.find(';');
        const auto token = points.substr(0, end);
        const auto first = token.find(',');
        const auto second = first == std::string_view::npos ? first : token.find(',', first + 1);
        Point point;
        if (first == std::string_view::npos || second == std::string_view::npos ||
            !Number(token.substr(0, first), point.x) ||
            !Number(token.substr(first + 1, second - first - 1), point.y) ||
            !Number(token.substr(second + 1), point.type) ||
            point.x >= candidate.width || point.y >= candidate.height) return false;
        candidate.points.push_back(point);
        if (end == std::string_view::npos) break;
        points.remove_prefix(end + 1);
        if (points.empty()) return false; // Do not accept a truncated last point.
    }
    destination = std::move(candidate);
    return true;
}

ReadResult Read(std::istream& input) {
    ReadResult result;
    // Fixed storage avoids allocating an unbounded malformed line. getline's
    // char-buffer overload reads through streambuf in blocks, not byte-by-byte.
    std::array<char, kMaxLineBytes + 2> buffer{};
    std::size_t bytes = 0, lines = 0;
    for (;;) {
        input.getline(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto extracted = static_cast<std::size_t>(input.gcount());
        if (input.bad()) { result.error = Error::io; return result; }
        if (input.fail() && !input.eof()) {
            result.error = extracted >= kMaxLineBytes + 1 ? Error::line_limit : Error::io;
            return result;
        }
        if (input.fail() && extracted == 0) {
            result.complete = input.eof();
            if (!result.complete) result.error = Error::io;
            return result;
        }
        bytes += extracted;
        if (bytes > kMaxFileBytes || ++lines > kMaxLines) { result.error = Error::file_limit; return result; }
        const auto length = extracted - (input.eof() ? 0 : 1);
        if (length > kMaxLineBytes) { result.error = Error::line_limit; return result; }
        std::string_view line(buffer.data(), length);
        if (lines == 1 && line.starts_with("\xEF\xBB\xBF")) line.remove_prefix(3);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty() && line.front() != '#') {
            Record record;
            if (Parse(line, record)) result.records.push_back(std::move(record));
            else ++result.rejected;
        }
        if (input.eof()) { result.complete = true; return result; }
    }
}

ReadResult ReadFile(const std::filesystem::path& path) {
    ReadResult failure;
    std::error_code error;
    const auto stamp = std::filesystem::last_write_time(path, error);
    if (error) { failure.error = Error::unavailable; return failure; }
    const auto size = std::filesystem::file_size(path, error);
    if (error) { failure.error = Error::unavailable; return failure; }
    if (size > kMaxFileBytes) { failure.error = Error::file_limit; return failure; }
    std::ifstream input(path, std::ios::binary);
    if (!input) { failure.error = Error::unavailable; return failure; }
    auto result = Read(input);
    if (!result.complete) return result;
    const auto after_stamp = std::filesystem::last_write_time(path, error);
    if (error || after_stamp != stamp) { result.complete = false; result.error = Error::changed; return result; }
    const auto after_size = std::filesystem::file_size(path, error);
    if (error || after_size != size) { result.complete = false; result.error = Error::changed; return result; }
    result.stamp = stamp;
    result.file_bytes = size;
    return result;
}
}
