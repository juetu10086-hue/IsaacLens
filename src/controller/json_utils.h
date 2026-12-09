#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::json {

inline constexpr std::size_t kMaximumDocumentBytes = 8u * 1024u * 1024u;
struct Value {
    enum class Type { null_value, boolean, number, string, array, object };
    Type type = Type::null_value;
    bool boolean = false;
    double number = 0.0;
    // Keep the original numeric spelling: a double can round a fractional
    // token to an integer or change an integer above its exact precision.
    std::string number_text;
    std::string string;
    std::vector<Value> array;
    std::map<std::string, Value, std::less<>> object;
    [[nodiscard]] const Value* Find(std::string_view key) const noexcept;
};

// Validate the full document once. Failed parsing and conversion never
// replace the caller's existing output with a valid prefix or partial array.
bool Parse(std::string_view document, Value& result, std::wstring& error);
bool ReadNumber(const Value* node, double& value) noexcept;
bool ReadInteger(const Value* node, std::int64_t minimum, std::int64_t maximum,
    std::int64_t& value) noexcept;
std::wstring ReadString(const Value* node);

std::string String(const std::wstring& value);
std::wstring FieldString(const std::string& json, const char* key);
bool Number(const std::string& json, const char* key, double& value);
bool NumberArray(const std::string& json, const char* key, std::size_t expected,
                 std::vector<int>& values);

} // namespace isaac_lens::controller::json
