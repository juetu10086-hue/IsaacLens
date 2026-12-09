#include "json_utils.h"

#include <Windows.h>
#include <charconv>
#include <cmath>
#include <limits>
#include <utility>

#include "text_utils.h"

namespace isaac_lens::controller::json {

const Value* Value::Find(std::string_view key) const noexcept {
    if (type != Type::object) return nullptr;
    const auto found = object.find(key);
    return found == object.end() ? nullptr : &found->second;
}

namespace {
bool Digit(char c) noexcept { return c >= '0' && c <= '9'; }
bool Utf8Valid(const std::string& text) noexcept {
    return text.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        text.data(), static_cast<int>(text.size()), nullptr, 0) != 0;
}
void AppendUtf8(std::string& text, std::uint32_t code) {
    if (code <= 0x7f) text.push_back(static_cast<char>(code));
    else if (code <= 0x7ff) {
        text.push_back(static_cast<char>(0xc0 | code >> 6));
        text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else if (code <= 0xffff) {
        text.push_back(static_cast<char>(0xe0 | code >> 12));
        text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else {
        text.push_back(static_cast<char>(0xf0 | code >> 18));
        text.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view source) : source_(source) {}
    bool Document(Value& result) {
        if (source_.size() >= 3 && source_.substr(0, 3) == "\xef\xbb\xbf") cursor_ = 3;
        return ReadValue(result, 0) && (Space(), cursor_ == source_.size());
    }
private:
    void Space() noexcept {
        while (cursor_ < source_.size() && (source_[cursor_] == ' ' || source_[cursor_] == '\t' ||
            source_[cursor_] == '\r' || source_[cursor_] == '\n')) ++cursor_;
    }
    bool Take(char c) noexcept {
        if (cursor_ == source_.size() || source_[cursor_] != c) return false;
        ++cursor_; return true;
    }
    bool Hex(std::uint32_t& code) noexcept {
        if (source_.size() - cursor_ < 4) return false;
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = source_[cursor_++];
            const int digit = Digit(c) ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return false;
            code = (code << 4) | static_cast<std::uint32_t>(digit);
        }
        return true;
    }
    bool Quoted(std::string& output) {
        if (!Take('"')) return false;
        while (cursor_ < source_.size()) {
            const unsigned char c = static_cast<unsigned char>(source_[cursor_++]);
            if (c == '"') return Utf8Valid(output);
            if (c < 0x20) return false;
            if (c != '\\') { output.push_back(static_cast<char>(c)); continue; }
            if (cursor_ == source_.size()) return false;
            switch (source_[cursor_++]) {
            case '"': output.push_back('"'); break;
            case '\\': output.push_back('\\'); break;
            case '/': output.push_back('/'); break;
            case 'b': output.push_back('\b'); break;
            case 'f': output.push_back('\f'); break;
            case 'n': output.push_back('\n'); break;
            case 'r': output.push_back('\r'); break;
            case 't': output.push_back('\t'); break;
            case 'u': {
                std::uint32_t code = 0;
                if (!Hex(code)) return false;
                if (code >= 0xd800 && code <= 0xdbff) {
                    std::uint32_t low = 0;
                    if (!Take('\\') || !Take('u') || !Hex(low) || low < 0xdc00 || low > 0xdfff) return false;
                    code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                } else if (code >= 0xdc00 && code <= 0xdfff) return false;
                AppendUtf8(output, code);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool Numeric(Value& result) {
        const std::size_t begin = cursor_;
        Take('-');
        if (Take('0')) {
            if (cursor_ < source_.size() && Digit(source_[cursor_])) return false;
        } else {
            if (cursor_ == source_.size() || source_[cursor_] < '1' || source_[cursor_] > '9') return false;
            while (cursor_ < source_.size() && Digit(source_[cursor_])) ++cursor_;
        }
        if (Take('.')) {
            if (cursor_ == source_.size() || !Digit(source_[cursor_])) return false;
            while (cursor_ < source_.size() && Digit(source_[cursor_])) ++cursor_;
        }
        if (Take('e') || Take('E')) {
            if (!Take('+')) Take('-');
            if (cursor_ == source_.size() || !Digit(source_[cursor_])) return false;
            while (cursor_ < source_.size() && Digit(source_[cursor_])) ++cursor_;
        }
        const auto converted = std::from_chars(source_.data() + begin, source_.data() + cursor_, result.number);
        if (converted.ec != std::errc{} || converted.ptr != source_.data() + cursor_ || !std::isfinite(result.number)) return false;
        result.number_text.assign(source_.substr(begin, cursor_ - begin));
        result.type = Value::Type::number;
        return true;
    }
    bool ReadValue(Value& result, unsigned depth) {
        Space();
        if (depth > 64 || ++nodes_ > 100000 || cursor_ == source_.size()) return false;
        const char c = source_[cursor_];
        if (c == '"') { result.type = Value::Type::string; return Quoted(result.string); }
        if (c == '{') {
            result.type = Value::Type::object; ++cursor_; Space();
            if (Take('}')) return true;
            do {
                Space(); std::string key;
                if (!Quoted(key)) return false;
                Space(); if (!Take(':')) return false;
                Value value;
                if (!ReadValue(value, depth + 1) || !result.object.emplace(std::move(key), std::move(value)).second) return false;
                Space(); if (Take('}')) return true;
            } while (Take(','));
            return false;
        }
        if (c == '[') {
            result.type = Value::Type::array; ++cursor_; Space();
            if (Take(']')) return true;
            do {
                Value value;
                if (!ReadValue(value, depth + 1)) return false;
                result.array.push_back(std::move(value));
                Space(); if (Take(']')) return true;
            } while (Take(','));
            return false;
        }
        if (source_.substr(cursor_, 4) == "null") { cursor_ += 4; return true; }
        if (source_.substr(cursor_, 4) == "true") {
            result.type = Value::Type::boolean; result.boolean = true; cursor_ += 4; return true;
        }
        if (source_.substr(cursor_, 5) == "false") {
            result.type = Value::Type::boolean; cursor_ += 5; return true;
        }
        return Numeric(result);
    }
    std::string_view source_;
    std::size_t cursor_ = 0;
    std::size_t nodes_ = 0;
};

bool ExactInteger(std::string_view token, std::int64_t& result) {
    if (token.empty()) return false;
    const bool negative = token.front() == '-';
    std::size_t cursor = negative ? 1 : 0;
    std::string digits;
    std::int64_t fraction = 0;
    bool after_point = false;
    for (; cursor < token.size() && token[cursor] != 'e' && token[cursor] != 'E'; ++cursor) {
        if (token[cursor] == '.') { after_point = true; continue; }
        if (!Digit(token[cursor])) return false;
        digits.push_back(token[cursor]);
        if (after_point) ++fraction;
    }
    const auto first = digits.find_first_not_of('0');
    if (first == std::string::npos) { result = 0; return true; }
    digits.erase(0, first);
    std::int64_t exponent = 0;
    if (cursor < token.size()) {
        ++cursor;
        const bool minus = cursor < token.size() && token[cursor] == '-';
        if (cursor < token.size() && (token[cursor] == '-' || token[cursor] == '+')) ++cursor;
        if (cursor == token.size()) return false;
        for (; cursor < token.size(); ++cursor) {
            if (!Digit(token[cursor])) return false;
            // Any larger exponent cannot produce a bounded nonzero integer
            // from a document of at most kMaximumDocumentBytes bytes.
            if (exponent > static_cast<std::int64_t>(kMaximumDocumentBytes)) return false;
            exponent = exponent * 10 + token[cursor] - '0';
        }
        if (minus) exponent = -exponent;
    }
    std::int64_t shift = exponent - fraction;
    while (shift < 0 && !digits.empty() && digits.back() == '0') {
        digits.pop_back(); ++shift;
    }
    if (shift < 0 || shift > 19 || digits.size() + static_cast<std::size_t>(shift) > 19) return false;
    digits.append(static_cast<std::size_t>(shift), '0');
    if (negative) digits.insert(digits.begin(), '-');
    const auto converted = std::from_chars(digits.data(), digits.data() + digits.size(), result);
    return converted.ec == std::errc{} && converted.ptr == digits.data() + digits.size();
}
} // namespace

bool Parse(std::string_view document, Value& result, std::wstring& error) {
    error.clear();
    if (document.empty() || document.size() > kMaximumDocumentBytes) {
        error = L"JSON 内容为空或超过 8 MiB。"; return false;
    }
    Value parsed;
    if (!Parser(document).Document(parsed)) {
        error = L"JSON 不完整或格式无效（也可能包含重复字段、无效字符或超限嵌套）。";
        return false;
    }
    result = std::move(parsed);
    return true;
}

bool ReadNumber(const Value* node, double& value) noexcept {
    if (node == nullptr || node->type != Value::Type::number || !std::isfinite(node->number)) return false;
    value = node->number; return true;
}
bool ReadInteger(const Value* node, std::int64_t minimum, std::int64_t maximum,
    std::int64_t& value) noexcept {
    if (node == nullptr || node->type != Value::Type::number || minimum > maximum) return false;
    std::int64_t converted = 0;
    // The exact conversion owns temporary storage. Allocation failure must
    // fail a read, not terminate the noexcept API or replace its output.
    try {
        if (!ExactInteger(node->number_text, converted)) return false;
    } catch (...) { return false; }
    if (converted < minimum || converted > maximum) return false;
    value = converted; return true;
}
std::wstring ReadString(const Value* node) {
    return node != nullptr && node->type == Value::Type::string ? text::Utf8ToWide(node->string) : L"";
}

std::string String(const std::wstring& value) {
    const std::string utf8 = text::WideToUtf8(value);
    std::string output;
    output.reserve(utf8.size() + 2);
    output.push_back('"');
    for (const unsigned char byte : utf8) {
        switch (byte) {
        case '"': output += "\\\""; break;
        case '\\': output += "\\\\"; break;
        case '\b': output += "\\b"; break;
        case '\f': output += "\\f"; break;
        case '\n': output += "\\n"; break;
        case '\r': output += "\\r"; break;
        case '\t': output += "\\t"; break;
        default:
            if (byte < 0x20) {
                static constexpr char digits[] = "0123456789ABCDEF";
                output += "\\u00";
                output.push_back(digits[(byte >> 4) & 0x0F]);
                output.push_back(digits[byte & 0x0F]);
            } else output.push_back(static_cast<char>(byte));
            break;
        }
    }
    output.push_back('"');
    return output;
}

std::wstring FieldString(const std::string& json, const char* key) {
    Value document; std::wstring error;
    return key != nullptr && Parse(json, document, error) ? ReadString(document.Find(key)) : L"";
}

bool Number(const std::string& json, const char* key, double& value) {
    Value document; std::wstring error;
    return key != nullptr && Parse(json, document, error) && ReadNumber(document.Find(key), value);
}

bool NumberArray(const std::string& json, const char* key, std::size_t expected,
                 std::vector<int>& values) {
    Value document; std::wstring error;
    if (key == nullptr || !Parse(json, document, error)) return false;
    const auto* array = document.Find(key);
    if (array == nullptr || array->type != Value::Type::array || array->array.size() != expected) return false;
    std::vector<int> parsed;
    parsed.reserve(expected);
    for (const auto& node : array->array) {
        std::int64_t integer = 0;
        if (!ReadInteger(&node, (std::numeric_limits<int>::min)(), (std::numeric_limits<int>::max)(), integer)) return false;
        parsed.push_back(static_cast<int>(integer));
    }
    values = std::move(parsed);
    return true;
}

} // namespace isaac_lens::controller::json
