#pragma once

#include <string>
#include <vector>

namespace isaac_lens::controller::detail {

struct FilterResult {
    std::wstring text;
    std::size_t matched = 0;
    std::size_t total = 0;
};

bool MatchesSearch(const std::wstring& value,
                   const std::vector<std::wstring>& terms);

bool IsHeading(const std::wstring& line);

FilterResult FilterText(const std::wstring& source,
                        const std::vector<std::wstring>& terms,
                        const std::wstring& query = {});

} // namespace isaac_lens::controller::detail
