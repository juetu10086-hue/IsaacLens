#include "trinket_catalog.h"

#include <algorithm>
#include <sstream>
#include "text_utils.h"
#include "trinket_actions.h"

namespace isaac_lens::controller::trinkets {
namespace {
std::wstring Plain(std::wstring value, const std::wstring& name) {
    text::ReplaceAll(value, L"{{N}}", name);
    text::ReplaceAll(value, L"{{DLCR+}}", L"【忏悔+】");
    text::ReplaceAll(value, L"{{DLCR}}", L"【忏悔】");
    text::ReplaceAll(value, L"{{DLC+}}", L"【胎衣+】");
    text::ReplaceAll(value, L"{{DLC}}", L"【胎衣】");
    for (std::size_t pos = 0; (pos = value.find(L"[[", pos)) != std::wstring::npos;) {
        const auto end = value.find(L"]]", pos + 2);
        if (end == std::wstring::npos) break;
        std::wstring label = value.substr(pos + 2, end - pos - 2);
        const auto pipe = label.find_last_of(L'|');
        if (pipe != std::wstring::npos) label = label.substr(pipe + 1);
        if (label.starts_with(L"文件:") || label.starts_with(L"File:")) label.clear();
        value.replace(pos, end + 2 - pos, label);
        pos += label.size();
    }
    // Replace balanced templates from inside out. Retain readable arguments,
    // not raw template syntax or unexplained version flags.
    for (int guard = 0; guard < 512; ++guard) {
        const auto start = value.rfind(L"{{");
        if (start == std::wstring::npos) break;
        const auto end = value.find(L"}}", start);
        if (end == std::wstring::npos) { value.erase(start, 2); continue; }
        const auto inner = value.substr(start + 2, end - start - 2);
        const auto pipe = inner.find(L'|');
        const auto tag = inner.substr(0, pipe);
        std::wstring replacement;
        if (tag == L"加") replacement = L"+";
        else if (tag == L"减") replacement = L"−";
        else if (tag == L"幸运") replacement.clear();
        else if (pipe != std::wstring::npos) {
            replacement = inner.substr(pipe + 1);
            if (tag == L"dif") {
                // Prefer the requested expansion, not a raw DLC= assignment.
                for (const auto* version : {L"DLCR+=", L"DLCR=", L"DLC+=", L"DLC="}) {
                    const auto version_start = replacement.find(version);
                    if (version_start == std::wstring::npos) continue;
                    const auto body = version_start + wcslen(version);
                    const auto version_end = replacement.find(L'|', body);
                    replacement = std::wstring(version == std::wstring(L"DLCR+=") ? L"【忏悔+】" :
                        version == std::wstring(L"DLCR=") ? L"【忏悔】" : L"【早期版本】") +
                        replacement.substr(body, version_end == std::wstring::npos ? version_end : version_end - body);
                    break;
                }
            }
            if (const auto last = replacement.find_last_of(L'|'); last != std::wstring::npos)
                replacement = replacement.substr(last + 1);
            if (replacement.starts_with(L"ID=")) {
                replacement.erase(0, 3);
                if (tag == L"entity") replacement = L"实体 " + replacement;
                else if (tag == L"item") replacement = L"道具 " + replacement;
            }
        }
        value.replace(start, end + 2 - start, replacement);
    }
    for (const auto& token : {L"'''", L"''", L"----", L"<br>", L"<br/>", L"<br />"})
        text::ReplaceAll(value, token, std::wstring(token).starts_with(L"<br") ? L"\n" : L"");
    std::wistringstream lines(text::HumanizeWikiMarkup(std::move(value)));
    std::wstring line, result;
    while (std::getline(lines, line)) {
        line = text::TrimDetailText(line);
        if (line.empty() || line.starts_with(L"<!--") || line.starts_with(L"<gallery") ||
            line.starts_with(L"</gallery") || line.starts_with(L"<ref") || line.starts_with(L"</ref")) continue;
        std::size_t stars = 0;
        while (stars < line.size() && (line[stars] == L'*' || line[stars] == L'#')) ++stars;
        if (stars != 0) line = std::wstring((stars - 1) * 2, L' ') + L"• " + line.substr(stars);
        if (!result.empty()) result += L"\r\n";
        result += line;
    }
    return result;
}
} // namespace

std::wstring WikiSection(const std::wstring& content, const std::wstring& heading,
                         const std::wstring& own_name) {
    const std::wstring marker = L"==" + heading + L"==";
    const auto start = content.find(marker);
    if (start == std::wstring::npos) return {};
    const auto body = start + marker.size();
    auto end = content.find(L"\n==", body);
    if (end == std::wstring::npos) end = content.size();
    return Plain(content.substr(body, end - body), own_name);
}

void Catalog::Adopt(std::vector<Entry> entries, const pickups::Catalog& pickup_catalog) {
    std::erase_if(entries, [](const Entry& entry) {
        return !trinket_actions::ValidId(entry.id) || entry.id > kMaxSupportedTrinketId || entry.name.empty();
    });
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.id < b.id; });
    entries.erase(std::unique(entries.begin(), entries.end(),
        [](const Entry& a, const Entry& b) { return a.id == b.id; }), entries.end());
    for (auto& entry : entries) {
        for (const auto& pickup : pickup_catalog.Entries()) {
            if (pickup.category == pickups::Category::trinkets && pickup.subtype == entry.id) {
                entry.image = pickup.image_relative_path; break;
            }
        }
    }
    entries_ = std::move(entries);
    keys_.clear(); keys_.reserve(entries_.size());
    for (const auto& entry : entries_) keys_.push_back(text::CompactSearchKey(
        entry.name + L" " + entry.english_name + L" " + entry.aliases + L" " +
        text::PinyinInitials(entry.name + L"\n" + entry.aliases) + L" " +
        entry.subtitle + L" " + entry.effect + L" t" + std::to_wstring(entry.id)));
}

const Entry* Catalog::Find(int id) const noexcept {
    const auto it = std::lower_bound(entries_.begin(), entries_.end(), id,
        [](const Entry& entry, int key) { return entry.id < key; });
    return it != entries_.end() && it->id == id ? &*it : nullptr;
}

std::vector<int> Catalog::Search(const std::wstring& query, bool equipped_only,
                               int slot_zero, int slot_one, bool sort_by_name) const {
    std::vector<int> result;
    const auto key = text::CompactSearchKey(query);
    const auto number = key.starts_with(L"t") ? key.substr(1) : key;
    const bool id_query = !number.empty() && std::all_of(number.begin(), number.end(),
        [](wchar_t c) { return c >= L'0' && c <= L'9'; });
    const int zero = slot_zero & kTrinketIdMask, one = slot_one & kTrinketIdMask;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_[i];
        if (equipped_only && entry.id != zero && entry.id != one) continue;
        const bool exact_id = key == std::to_wstring(entry.id) || key == L"t" + std::to_wstring(entry.id);
        if (key.empty() || exact_id || (!id_query && keys_[i].find(key) != std::wstring::npos)) result.push_back(entry.id);
    }
    if (sort_by_name) std::stable_sort(result.begin(), result.end(), [&](int a, int b) {
        return Find(a)->name < Find(b)->name;
    });
    return result;
}

std::wstring Catalog::Details(int id, int tab) const {
    const auto* entry = Find(id);
    if (entry == nullptr) return L"没有匹配的饰品。试试中文名称、编号或效果关键词；离线浏览不需要连接游戏。";
    if (tab == 0) return entry->effect.empty() ? L"本地资料暂未收录效果。" : entry->effect;
    if (tab == 1) return entry->notes.empty() ? L"本地维基没有单独的注意事项章节。\r\n\r\n吞下后不占饰品槽，但并非所有饰品效果都能无限叠加；触发次数和角色条件仍由游戏决定。" : entry->notes;
    if (tab == 2) return entry->synergies.empty() ? L"本地维基没有单独的协同章节。可先查看效果和注意事项。" : entry->synergies;
    return L"编号：T" + std::to_wstring(entry->id) + L"\r\n实体：5.350." + std::to_wstring(entry->id) +
        L"\r\n加入版本：" + entry->source + L"\r\n解锁条件：" +
        (entry->unlock.empty() ? L"无需单独解锁，或本地资料未标注" : entry->unlock) +
        L"\r\n\r\n普通 / 金色：金色使用游戏原生金饰品标志，不承诺每种效果翻倍。" 
        L"\r\n装备：只添加到空余饰品槽，不替换已有饰品。"
        L"\r\n吞下：新增所选饰品的永久效果；保留原来装备的饰品，不占饰品槽。"
        L"\r\n脚边生成：生成可拾取饰品，不会自动装备或吞下。"
        L"\r\n\r\n中文来源：灰机维基离线数据\r\n" + entry->wiki_url;
}
} // namespace isaac_lens::controller::trinkets
