#pragma once

#include <string>
#include <vector>
#include "pickup_catalog.h"

namespace isaac_lens::controller::trinkets {

struct Entry {
    int id = 0;
    std::wstring name, english_name, subtitle, effect, notes, synergies;
    std::wstring source, unlock, aliases, wiki_url, image;
};

class Catalog final {
public:
    void Adopt(std::vector<Entry> entries, const pickups::Catalog& pickups);
    const Entry* Find(int id) const noexcept;
    const std::vector<Entry>& Entries() const noexcept { return entries_; }
    std::vector<int> Search(const std::wstring& query, bool equipped_only,
                           int slot_zero, int slot_one, bool sort_by_name) const;
    std::wstring Details(int id, int tab) const;
private:
    std::vector<Entry> entries_;
    std::vector<std::wstring> keys_;
};

// Small, bounded Wiki projection. Version badges remain labelled; authoritative
// current effects come from item_data rather than merging historical sections.
std::wstring WikiSection(const std::wstring& content, const std::wstring& heading,
                         const std::wstring& own_name);

} // namespace isaac_lens::controller::trinkets
