#include "detail_formatter.h"

#include <algorithm>
#include <sstream>

#include "text_utils.h"

namespace isaac_lens::controller::detail {
namespace {

using isaac_lens::controller::text::Lowercase;
using isaac_lens::controller::text::TrimDetailText;

} // namespace

bool MatchesSearch(const std::wstring& value,
                   const std::vector<std::wstring>& terms) {
    const std::wstring searchable = Lowercase(value);
    return std::any_of(terms.begin(), terms.end(), [&](const std::wstring& term) {
        return searchable.find(term) != std::wstring::npos;
    });
}

bool IsHeading(const std::wstring& line) {
    const std::wstring trimmed = TrimDetailText(line);
    if (trimmed.empty()) return false;
    return trimmed.rfind(L"✦", 0) == 0 || trimmed.rfind(L"⚠", 0) == 0 ||
           trimmed.rfind(L"◈", 0) == 0 || trimmed.rfind(L"↗", 0) == 0 ||
           trimmed.rfind(L"◆", 0) == 0 || trimmed.rfind(L"◇", 0) == 0;
}

FilterResult FilterText(const std::wstring& source,
                        const std::vector<std::wstring>& terms,
                        const std::wstring& query) {
    struct Section {
        std::wstring heading;
        std::vector<std::wstring> lines;
    };
    std::vector<Section> sections(1);
    std::wstringstream stream(source);
    std::wstring line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (IsHeading(line)) {
            if (sections.back().heading.empty() && sections.back().lines.empty()) {
                sections.back().heading = TrimDetailText(line);
            } else {
                sections.push_back({TrimDetailText(line), {}});
            }
        } else {
            sections.back().lines.push_back(line);
        }
    }

    FilterResult result;
    for (const auto& section : sections) {
        for (const auto& body_line : section.lines) {
            if (!TrimDetailText(body_line).empty()) ++result.total;
        }
    }
    if (terms.empty()) {
        result.text = source;
        result.matched = result.total;
        return result;
    }

    for (const auto& section : sections) {
        const bool heading_match = !section.heading.empty() &&
            MatchesSearch(section.heading, terms);
        std::vector<std::wstring> matching_lines;
        for (const auto& body_line : section.lines) {
            if (TrimDetailText(body_line).empty()) continue;
            if (heading_match || MatchesSearch(body_line, terms)) {
                matching_lines.push_back(body_line);
            }
        }
        if (matching_lines.empty()) continue;
        if (!result.text.empty()) result.text += L"\r\n\r\n";
        if (!section.heading.empty()) result.text += section.heading + L"\r\n\r\n";
        for (const auto& matching_line : matching_lines) {
            if (!result.text.empty() && result.text.back() != L'\n') {
                result.text += L"\r\n";
            }
            result.text += matching_line;
            ++result.matched;
        }
    }
    if (result.matched == 0) {
        const auto heading = std::find_if(sections.begin(), sections.end(),
            [](const Section& section) { return !section.heading.empty(); });
        if (heading != sections.end()) result.text = heading->heading + L"\r\n\r\n";
        result.text += L"⌕ 没有找到“" + query + L"”\r\n\r\n"
            L"可尝试中文名、英文名、道具 ID，或缩短关键词。";
    }
    return result;
}

} // namespace isaac_lens::controller::detail
