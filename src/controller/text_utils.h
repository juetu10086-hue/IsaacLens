#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace isaac_lens::controller::text {

std::wstring Lowercase(std::wstring value);
std::wstring CompactSearchKey(const std::wstring& value);
std::wstring Utf8ToWide(std::string_view input);
std::string WideToUtf8(const std::wstring& input);
std::wstring UnescapeWikiField(std::string_view input);
std::wstring CleanDescriptionMarkup(const std::wstring& source);
void ReplaceAll(std::wstring& text, const std::wstring& from, const std::wstring& to);
std::wstring TrimDetailText(std::wstring value);
std::size_t MatchingBrace(const std::wstring& text, std::size_t open);
std::wstring HumanizeWikiMarkup(std::wstring text);
std::wstring TrimListToken(std::wstring value);
// Extracts lowercase Pinyin initial acronyms for Chinese phrases (one acronym per line/segment).
std::wstring PinyinInitials(std::wstring_view text);
bool MatchesMultiTokenSearch(std::wstring_view haystack, std::wstring_view query);

} // namespace isaac_lens::controller::text
