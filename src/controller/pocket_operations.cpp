#include "pocket_operations.h"

#include "text_utils.h"

namespace isaac_lens::controller::pockets {

const wchar_t* KindLabel(PocketKind kind) {
    switch (kind) {
    case PocketKind::card: return L"卡牌";
    case PocketKind::rune: return L"符文";
    case PocketKind::soul: return L"魂石";
    case PocketKind::pill: return L"胶囊";
    }
    return L"口袋物";
}

const wchar_t* KindSource(PocketKind kind) {
    return kind == PocketKind::pill ? L"胶囊百科缓存" : L"卡牌 / 符文 / 魂石百科缓存";
}

std::vector<std::size_t> FilterResults(const std::vector<PocketEntry>& database,
                                       PocketKind kind, std::wstring_view query) {
    const std::wstring normalized_query = text::Lowercase(std::wstring(query));
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < database.size(); ++index) {
        const PocketEntry& entry = database[index];
        if (entry.kind != kind) continue;
        const std::wstring haystack = (entry.search_index.empty()
            ? text::Lowercase(entry.name + L"\n" + entry.english_name + L"\n" +
                std::to_wstring(entry.id) + L"\n" + entry.effect)
            : entry.search_index) + L"\n" + text::PinyinInitials(entry.name);
        if (text::MatchesMultiTokenSearch(haystack, normalized_query)) {
            result.push_back(index);
        }
    }
    return result;
}

} // namespace isaac_lens::controller::pockets
