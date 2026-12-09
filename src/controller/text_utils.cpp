#include "text_utils.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <cwctype>

namespace isaac_lens::controller::text {
namespace {

void ReplaceAllLocal(std::wstring& text, const std::wstring& from, const std::wstring& to) {
    std::size_t position = 0;
    while ((position = text.find(from, position)) != std::wstring::npos) {
        text.replace(position, from.size(), to);
        position += to.size();
    }
}

std::size_t MatchingBraceLocal(const std::wstring& text, std::size_t open) {
    if (open >= text.size() || text[open] != L'{') return std::wstring::npos;
    int depth = 0;
    for (std::size_t index = open; index < text.size(); ++index) {
        if (text[index] == L'{') ++depth;
        else if (text[index] == L'}' && --depth == 0) return index;
    }
    return std::wstring::npos;
}

} // namespace

std::wstring Lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return value;
}

std::wstring CompactSearchKey(const std::wstring& value) {
    std::wstring result;
    result.reserve(value.size());
    for (const wchar_t character : value) {
        if (std::iswalnum(character) != 0 ||
            (character >= L'\x3400' && character <= L'\x9fff')) {
            result.push_back(static_cast<wchar_t>(std::towlower(character)));
        }
    }
    return result;
}

std::wstring Utf8ToWide(std::string_view input) {
    if (input.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                                           static_cast<int>(input.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring output(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(),
                        static_cast<int>(input.size()), output.data(), length);
    return output;
}

std::string WideToUtf8(const std::wstring& input) {
    if (input.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                           input.data(), static_cast<int>(input.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string output(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input.data(),
                        static_cast<int>(input.size()), output.data(), length,
                        nullptr, nullptr);
    return output;
}

std::wstring UnescapeWikiField(std::string_view input) {
    if (input.find('\\') == std::string_view::npos) {
        return Utf8ToWide(input);
    }
    std::string output;
    output.reserve(input.size());
    for (std::size_t index = 0; index < input.size(); ++index) {
        if (input[index] == '\\' && index + 1 < input.size()) {
            const char next = input[++index];
            if (next == 'n') output.append("\r\n");
            else if (next == 't') output.push_back('\t');
            else output.push_back(next);
        } else {
            output.push_back(input[index]);
        }
    }
    return Utf8ToWide(output);
}

std::wstring CleanDescriptionMarkup(const std::wstring& source) {
    std::wstring output;
    output.reserve(source.size());
    for (std::size_t index = 0; index < source.size();) {
        if (index + 1 < source.size() && source[index] == L'{' && source[index + 1] == L'{') {
            const std::size_t end = source.find(L"}}", index + 2);
            if (end != std::wstring::npos) {
                index = end + 2;
                continue;
            }
        }
        if (source[index] == L'#') output.append(L"\r\n");
        else output.push_back(source[index]);
        ++index;
    }
    return output;
}

void ReplaceAll(std::wstring& text, const std::wstring& from, const std::wstring& to) {
    ReplaceAllLocal(text, from, to);
}

std::wstring TrimDetailText(std::wstring value) {
    while (!value.empty() && (value.front() == L'\r' || value.front() == L'\n' ||
                              iswspace(value.front()) != 0)) {
        value.erase(value.begin());
    }
    while (!value.empty() && (value.back() == L'\r' || value.back() == L'\n' ||
                              iswspace(value.back()) != 0)) {
        value.pop_back();
    }
    return value;
}

std::size_t MatchingBrace(const std::wstring& text, std::size_t open) {
    return MatchingBraceLocal(text, open);
}

std::wstring HumanizeWikiMarkup(std::wstring text) {
    ReplaceAllLocal(text, L"P_{幸运}", L"幸运值");
    ReplaceAllLocal(text, L"P_{楼层}", L"楼层数");
    ReplaceAllLocal(text, L"n_{max}", L"最大数量");
    ReplaceAllLocal(text, L"n_{空容器}", L"空容器数");
    ReplaceAllLocal(text, L"n_{输入}", L"输入值");
    ReplaceAllLocal(text, L"潜行状态（dark arts）", L"黑魔法潜行状态");
    ReplaceAllLocal(text, L"潜行状态(dark arts)", L"黑魔法潜行状态");
    ReplaceAllLocal(text, L"（Integer Underflow）", L"");
    ReplaceAllLocal(text, L"(Integer Underflow)", L"");
    ReplaceAllLocal(text, L"（dark arts）", L"黑魔法潜行");
    ReplaceAllLocal(text, L"(dark arts)", L"黑魔法潜行");
    for (int level = 1; level <= 4; ++level) {
        ReplaceAllLocal(text, L"文件:Bumbo level " + std::to_wstring(level) + L".png", L"");
    }

    constexpr std::array<const wchar_t*, 3> fractions{L"\\dfrac", L"\\cfrac", L"\\frac"};
    for (const wchar_t* command : fractions) {
        std::size_t position = 0;
        const std::size_t command_length = wcslen(command);
        while ((position = text.find(command, position)) != std::wstring::npos) {
            std::size_t numerator_open = position + command_length;
            while (numerator_open < text.size() && iswspace(text[numerator_open]) != 0) ++numerator_open;
            if (numerator_open >= text.size() || text[numerator_open] != L'{') {
                text.erase(position, command_length);
                continue;
            }
            const std::size_t numerator_close = MatchingBraceLocal(text, numerator_open);
            if (numerator_close == std::wstring::npos) break;
            std::size_t denominator_open = numerator_close + 1;
            while (denominator_open < text.size() && iswspace(text[denominator_open]) != 0) ++denominator_open;
            if (denominator_open >= text.size() || text[denominator_open] != L'{') {
                text.erase(position, command_length);
                continue;
            }
            const std::size_t denominator_close = MatchingBraceLocal(text, denominator_open);
            if (denominator_close == std::wstring::npos) break;
            const std::wstring numerator = HumanizeWikiMarkup(
                text.substr(numerator_open + 1, numerator_close - numerator_open - 1));
            const std::wstring denominator = HumanizeWikiMarkup(
                text.substr(denominator_open + 1, denominator_close - denominator_open - 1));
            const std::wstring replacement = numerator + L" ÷（" + denominator + L"）";
            text.replace(position, denominator_close - position + 1, replacement);
            position += replacement.size();
        }
    }

    ReplaceAllLocal(text, L"\\left", L"");
    ReplaceAllLocal(text, L"\\right", L"");
    ReplaceAllLocal(text, L"\\lfloor", L"向下取整（");
    ReplaceAllLocal(text, L"\\rfloor", L"）");
    ReplaceAllLocal(text, L"\\lceil", L"向上取整（");
    ReplaceAllLocal(text, L"\\rceil", L"）");
    ReplaceAllLocal(text, L"\\max", L"最大值");
    ReplaceAllLocal(text, L"\\min", L"最小值");
    ReplaceAllLocal(text, L"\\pm", L"±");
    ReplaceAllLocal(text, L"\\geq", L"≥");
    ReplaceAllLocal(text, L"\\leq", L"≤");
    ReplaceAllLocal(text, L"\\ge", L"≥");
    ReplaceAllLocal(text, L"\\le", L"≤");
    ReplaceAllLocal(text, L"\\ne", L"≠");
    ReplaceAllLocal(text, L"\\approx", L"≈");
    ReplaceAllLocal(text, L"\\sim", L"约");

    std::size_t subscript = 0;
    while ((subscript = text.find(L"_{", subscript)) != std::wstring::npos) {
        const std::size_t close = MatchingBraceLocal(text, subscript + 1);
        if (close == std::wstring::npos) break;
        const std::wstring replacement = L"（" + text.substr(subscript + 2, close - subscript - 2) + L"）";
        text.replace(subscript, close - subscript + 1, replacement);
        subscript += replacement.size();
    }
    ReplaceAllLocal(text, L"{", L"");
    ReplaceAllLocal(text, L"}", L"");
    return text;
}

std::wstring TrimListToken(std::wstring value) {
    const auto ignored = [](wchar_t ch) {
        return iswspace(ch) != 0 || ch == L'•' || ch == L'·';
    };
    while (!value.empty() && ignored(value.front())) value.erase(value.begin());
    while (!value.empty() && ignored(value.back())) value.pop_back();
    return value;
}

namespace {

wchar_t ChineseCharInitial(wchar_t ch) noexcept {
    // Explicit overrides for polyphonic & GBK Level-2 characters common in Isaac:
    switch (ch) {
    case L'蓄': case L'蕈': case L'虚': case L'血': case L'心': case L'星': return L'x';
    case L'骰': case L'头': case L'胎': case L'天': case L'贪': return L't';
    case L'匕': case L'彼': case L'伯': case L'玻': case L'悲': return L'b';
    case L'骷': case L'枯': case L'哭': return L'k';
    case L'髅': case L'硫': case L'拉': case L'莉': case L'伦': case L'蓝': return L'l';
    case L'魅': case L'魔': case L'妈': case L'盲': case L'迷': return L'm';
    case L'魑': case L'忏': case L'臭': case L'充': case L'宠': case L'长': return L'c';
    case L'魍': case L'瘟': return L'w';
    case L'魉': return L'l';
    case L'噩': case L'恶': return L'e';
    case L'邃': case L'死': case L'撒': case L'圣': case L'神': case L'尸': case L'丝': return L's';
    case L'烬': case L'寂': case L'精': case L'金': case L'巨': return L'j';
    case L'渎': case L'堕': case L'大': case L'毒': case L'豆': return L'd';
    case L'磺': case L'魂': case L'红': case L'黑': case L'祸': case L'腐': return ch == L'腐' ? L'f' : L'h';
    case L'该': case L'骨': case L'狗': return L'g';
    case L'亚': case L'隐': case L'以': case L'眼': case L'洋': return L'y';
    case L'藏': case L'诅': case L'炸': return L'z';
    case L'钥': return L'y';
    case L'匙': return L's';
    default: break;
    }
    if (ch < 0x4E00 || ch > 0x9FA5) return L'\0';
    unsigned char gbk[4]{};
    BOOL unmapped = FALSE;
    const int bytes = WideCharToMultiByte(936, 0, &ch, 1, reinterpret_cast<char*>(gbk),
                                          2, nullptr, &unmapped);
    if (bytes != 2 || unmapped) return L'\0';
    const unsigned int code = (static_cast<unsigned int>(gbk[0]) << 8) | gbk[1];
    if (code < 0xB0A1u || code > 0xD7F9u) return L'\0';
    struct Range { unsigned int end; wchar_t letter; };
    static constexpr std::array<Range, 23> kGb2312Initials{{
        {0xB0C4u, L'a'}, {0xB2C0u, L'b'}, {0xB4EDu, L'c'}, {0xB6E9u, L'd'},
        {0xB7A1u, L'e'}, {0xB8C0u, L'f'}, {0xB9FDu, L'g'}, {0xBBF6u, L'h'},
        {0xBFA5u, L'j'}, {0xC0ABu, L'k'}, {0xC2E7u, L'l'}, {0xC4C2u, L'm'},
        {0xC5B5u, L'n'}, {0xC5BDu, L'o'}, {0xC6D9u, L'p'}, {0xC8BAu, L'q'},
        {0xC8F5u, L'r'}, {0xCBF9u, L's'}, {0xCDD9u, L't'}, {0xCEF3u, L'w'},
        {0xD188u, L'x'}, {0xD4D0u, L'y'}, {0xD7F9u, L'z'},
    }};
    for (const auto& range : kGb2312Initials) {
        if (code <= range.end) return range.letter;
    }
    return L'\0';
}

} // namespace

std::wstring PinyinInitials(std::wstring_view text) {
    std::wstring result;
    std::wstring segment;
    const auto flush = [&] {
        if (segment.size() >= 2) {
            if (!result.empty()) result.push_back(L'\n');
            result += segment;
        }
        segment.clear();
    };
    for (std::size_t idx = 0; idx < text.size(); ++idx) {
        const wchar_t ch = text[idx];
        const wchar_t prev = idx > 0 ? text[idx - 1] : L'\0';
        const wchar_t next = idx + 1 < text.size() ? text[idx + 1] : L'\0';
        if (ch == L'\n' || ch == L'\r' || ch == L'/' || ch == L'、' ||
            ch == L'，' || ch == L',' || ch == L'·' || ch == L'（' || ch == L'）' ||
            ch == L'(' || ch == L')') {
            flush();
            continue;
        }
        if (ch == L'重') {
            const bool is_chong = prev == L'双' || prev == L'多' || prev == L'三' ||
                prev == L'四' || next == L'做' || next == L'置' || next == L'新' ||
                next == L'生' || next == L'复' || next == L'叠' || next == L'装';
            segment.push_back(is_chong ? L'c' : L'z');
            continue;
        }
        if (ch == L'藏') {
            const bool is_zang = prev == L'宝' || prev == L'西';
            segment.push_back(is_zang ? L'z' : L'c');
            continue;
        }
        if (const wchar_t initial = ChineseCharInitial(ch); initial != L'\0') {
            segment.push_back(initial);
        } else if (std::iswalnum(ch) != 0) {
            segment.push_back(static_cast<wchar_t>(std::towlower(ch)));
        }
    }
    flush();
    return result;
}

bool MatchesMultiTokenSearch(std::wstring_view haystack, std::wstring_view query) {
    if (query.empty()) return true;
    if (haystack.find(query) != std::wstring_view::npos) return true;
    std::size_t pos = 0;
    bool any_token = false;
    while (pos < query.size()) {
        while (pos < query.size() && std::iswspace(query[pos]) != 0) ++pos;
        if (pos >= query.size()) break;
        std::size_t end = pos;
        while (end < query.size() && std::iswspace(query[end]) == 0) ++end;
        any_token = true;
        if (haystack.find(query.substr(pos, end - pos)) == std::wstring_view::npos) {
            return false;
        }
        pos = end;
    }
    return !any_token || true;
}

} // namespace isaac_lens::controller::text
