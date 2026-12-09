#include "pickup_catalog.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <unordered_map>

#include "protocol.h"
#include "pickup_sprite_frames.h"
#include "text_utils.h"

namespace isaac_lens::controller::pickups {
namespace {

using Pair = std::pair<int, const wchar_t*>;

std::uint64_t Key(int variant, int subtype) noexcept {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(variant)) << 32) |
        static_cast<std::uint32_t>(subtype);
}

void Add(std::vector<Entry>& entries, Category category, int variant,
         int subtype, const wchar_t* name) {
    Entry entry;
    entry.category = category;
    entry.variant = variant;
    entry.subtype = subtype;
    entry.name = name;
    FinalizeEntry(entry);
    entries.push_back(std::move(entry));
}

template <std::size_t N>
void AddGroup(std::vector<Entry>& entries, Category category, int variant,
              const std::array<Pair, N>& rows) {
    for (const auto& [subtype, name] : rows) Add(entries, category, variant, subtype, name);
}

std::vector<Entry> BuildFallback() {
    std::vector<Entry> entries;
    entries.reserve(390);

    constexpr std::array<Pair, 13> hearts{{
        {0, L"随机心"}, {1, L"红心"}, {2, L"半红心"}, {3, L"魂心"},
        {4, L"永恒之心"}, {5, L"双红心"}, {6, L"黑心"}, {7, L"金心"},
        {8, L"半魂心"}, {9, L"胆小的红心"}, {10, L"混合心"},
        {11, L"骨心"}, {12, L"腐心"},
    }};
    constexpr std::array<Pair, 8> coins{{
        {0, L"随机硬币"}, {1, L"硬币"}, {2, L"镍币"}, {3, L"铸币"},
        {4, L"双硬币"}, {5, L"幸运硬币"}, {6, L"黏性镍币"}, {7, L"金硬币"},
    }};
    constexpr std::array<Pair, 5> keys{{
        {0, L"随机钥匙"}, {1, L"钥匙"}, {2, L"金钥匙"},
        {3, L"双钥匙"}, {4, L"充能钥匙"},
    }};
    constexpr std::array<Pair, 8> bombs{{
        {0, L"随机炸弹"}, {1, L"炸弹"}, {2, L"双炸弹"},
        {3, L"即爆炸弹"}, {4, L"金炸弹"}, {5, L"超级即爆炸弹"},
        {6, L"金即爆炸弹"}, {7, L"巨型炸弹"},
    }};
    constexpr std::array<Pair, 4> batteries{{
        {1, L"小电池"}, {2, L"微型电池"}, {3, L"超级电池"}, {4, L"金电池"},
    }};
    constexpr std::array<Pair, 14> pill_names{{
        {1, L"胶囊（蓝色-蓝色）"}, {2, L"胶囊（白色-蓝色）"},
        {3, L"胶囊（橙色-橙色）"}, {4, L"胶囊（白色-白色）"},
        {5, L"胶囊（斑点-红色）"}, {6, L"胶囊（粉色-红色）"},
        {7, L"胶囊（蓝色-靛青）"}, {8, L"胶囊（黄色-橙色）"},
        {9, L"胶囊（斑点-白色）"}, {10, L"胶囊（白色-碧蓝）"},
        {11, L"胶囊（黑色-黄色）"}, {12, L"胶囊（白色-黑色）"},
        {13, L"胶囊（白色-黄色）"}, {14, L"胶囊（金色-金色）"},
    }};

    AddGroup(entries, Category::hearts, 10, hearts);
    AddGroup(entries, Category::coins, 20, coins);
    AddGroup(entries, Category::keys, 30, keys);
    AddGroup(entries, Category::bombs, 40, bombs);
    Add(entries, Category::bombs, 41, 0, L"可投掷炸弹");
    AddGroup(entries, Category::batteries, 90, batteries);

    constexpr std::array<std::pair<int, const wchar_t*>, 13> chests{{
        {50, L"箱子"}, {51, L"石头箱子"}, {52, L"刺箱子"},
        {53, L"永恒箱子"}, {54, L"拟态箱子"}, {55, L"旧箱子"},
        {56, L"木箱子"}, {57, L"大箱子"}, {58, L"闹鬼箱子"},
        {60, L"金箱子"}, {360, L"红箱子"}, {390, L"妈妈的箱子"},
        {100, L"随机收藏品底座"},
    }};
    for (const auto& [variant, name] : chests) {
        Add(entries, variant == 100 ? Category::special : Category::chests,
            variant, 0, name);
    }
    Add(entries, Category::sacks, 69, 1, L"福袋");
    Add(entries, Category::sacks, 69, 2, L"黑福袋");

    AddGroup(entries, Category::pills, 70, pill_names);
    for (const auto& [subtype, name] : pill_names) {
        Add(entries, Category::pills, 70, 2048 + subtype,
            (std::wstring(L"大") + name).c_str());
    }

    Add(entries, Category::cards, 300, 0, L"随机卡牌 / 符文");
    for (int id = 1; id <= 31; ++id)
        Add(entries, Category::cards, 300, id,
            (L"卡牌 #" + std::to_wstring(id)).c_str());
    for (int id = 42; id <= 54; ++id)
        Add(entries, Category::cards, 300, id,
            (L"卡牌 #" + std::to_wstring(id)).c_str());
    for (int id = 56; id <= 80; ++id)
        Add(entries, Category::cards, 300, id,
            (L"卡牌 #" + std::to_wstring(id)).c_str());
    for (int id = 32; id <= 41; ++id)
        Add(entries, Category::runes, 300, id,
            (L"符文 #" + std::to_wstring(id)).c_str());
    Add(entries, Category::runes, 300, 55, L"符文碎片");
    for (int id = 81; id <= 97; ++id)
        Add(entries, Category::souls, 300, id,
            (L"魂石 #" + std::to_wstring(id)).c_str());

    Add(entries, Category::trinkets, 350, 0, L"随机饰品");
    for (int id = 1; id <= 189; ++id) {
        if (id == 47) continue; // 官方枚举保留空位，不是可生成饰品。
        Add(entries, Category::trinkets, 350, id,
            (L"饰品 #" + std::to_wstring(id)).c_str());
    }

    Add(entries, Category::special, 42, 0, L"屎块");
    Add(entries, Category::special, 42, 1, L"大屎块");
    Add(entries, Category::special, 110, 0, L"损坏的铲子");
    Add(entries, Category::special, 150, 0, L"商店交易物品");
    Add(entries, Category::special, 340, 0, L"通关宝箱");
    Add(entries, Category::special, 370, 0, L"挑战奖杯");
    Add(entries, Category::special, 380, 0, L"以撒的床");
    Add(entries, Category::special, 380, 10, L"妈妈的床");
    Add(entries, Category::special, 420, 0, L"武器掉落物（Crime Mode）");
    Add(entries, Category::special, 421, 1, L"手枪弹药（Pistol Ammo）");
    Add(entries, Category::special, 421, 2, L"霰弹枪弹药（Shotgun Ammo）");
    Add(entries, Category::special, 421, 3, L"冲锋枪弹药（SMG Ammo）");
    Add(entries, Category::special, 421, 4, L"榴弹发射器弹药（Grenade Launcher Ammo）");
    return entries;
}

bool StartsWithInsensitive(const std::wstring& text, const std::wstring& prefix) {
    if (text.size() < prefix.size()) return false;
    for (std::size_t index = 0; index < prefix.size(); ++index) {
        if (std::towlower(text[index]) != std::towlower(prefix[index])) return false;
    }
    return true;
}

bool ParseTrinketImageId(const std::wstring& filename, int& id) {
    const std::wstring marker = L"trinket ";
    const std::size_t position = filename.find(marker);
    if (position == std::wstring::npos || position + marker.size() + 3 > filename.size())
        return false;
    const std::wstring digits = filename.substr(position + marker.size(), 3);
    if (!std::iswdigit(digits[0]) || !std::iswdigit(digits[1]) ||
        !std::iswdigit(digits[2])) return false;
    id = (digits[0] - L'0') * 100 + (digits[1] - L'0') * 10 +
        (digits[2] - L'0');
    return id > 0;
}

std::wstring Lowercase(std::wstring_view text) {
    std::wstring result(text);
    std::transform(result.begin(), result.end(), result.begin(),
        [](wchar_t value) { return static_cast<wchar_t>(std::towlower(value)); });
    return result;
}

bool IsSafeExistingRelativeFile(const std::filesystem::path& root,
                                const std::wstring& relative) {
    if (relative.empty()) return false;
    const std::filesystem::path path(relative);
    if (path.is_absolute() || path.has_root_directory() || path.has_root_name())
        return false;
    for (const auto& component : path) {
        if (component == L"..") return false;
    }
    return std::filesystem::is_regular_file(root / path);
}

} // namespace

const wchar_t* CategoryLabel(Category category) noexcept {
    switch (category) {
    case Category::hearts: return L"心";
    case Category::coins: return L"硬币";
    case Category::keys: return L"钥匙";
    case Category::bombs: return L"炸弹";
    case Category::batteries: return L"电池";
    case Category::chests: return L"箱子";
    case Category::sacks: return L"福袋";
    case Category::pills: return L"胶囊外观";
    case Category::cards: return L"卡牌";
    case Category::runes: return L"符文";
    case Category::souls: return L"魂石";
    case Category::trinkets: return L"饰品";
    case Category::special: return L"特殊实体";
    default: return L"未知分类";
    }
}

const wchar_t* SafetyLabel(Safety safety) noexcept {
    switch (safety) {
    case Safety::safe: return L"安全生成";
    case Safety::caution: return L"需要留意";
    case Safety::blocked: return L"仅查看";
    default: return L"状态未知";
    }
}

const wchar_t* SpawnMethodLabel(SpawnMethod method) noexcept {
    switch (method) {
    case SpawnMethod::room: return L"玩家右侧生成";
    case SpawnMethod::player: return L"玩家脚边生成";
    case SpawnMethod::resource: return L"直接增加资源";
    case SpawnMethod::none: return L"禁止生成";
    default: return L"生成方式未知";
    }
}

bool SupportsMethod(const Entry& entry, SpawnMethod method) noexcept {
    switch (method) {
    case SpawnMethod::room: return (entry.methods & kSpawnRoom) != 0;
    case SpawnMethod::player: return (entry.methods & kSpawnPlayer) != 0;
    case SpawnMethod::resource: return (entry.methods & kDirectResource) != 0;
    default: return false;
    }
}

std::wstring EntityNumber(const Entry& entry) {
    return L"5." + std::to_wstring(entry.variant) + L"." +
        std::to_wstring(entry.subtype);
}

std::wstring ManualParameters(const Entry& entry, int count) {
    return std::to_wstring(entry.variant) + L"," +
        std::to_wstring(entry.subtype) + L"," + std::to_wstring(count);
}

bool EntryMatchesQuery(const Entry& entry, std::wstring_view query) {
    const std::wstring normalized = Lowercase(query);
    if (std::all_of(normalized.begin(), normalized.end(),
                    [](wchar_t value) { return std::iswspace(value) != 0; }))
        return true;

    const std::wstring number = EntityNumber(entry);
    const std::wstring manual_number = std::to_wstring(entry.variant) + L"," +
        std::to_wstring(entry.subtype);
    const std::wstring dotted_number = std::to_wstring(entry.variant) + L"." +
        std::to_wstring(entry.subtype);
    const std::wstring searchable = Lowercase(entry.name + L"\n" +
        entry.english_name + L"\n" + text::PinyinInitials(entry.name) + L"\n" +
        number + L"\n" + manual_number + L"\n" + dotted_number);

    std::size_t position = 0;
    while (position < normalized.size()) {
        while (position < normalized.size() && std::iswspace(normalized[position]))
            ++position;
        if (position >= normalized.size()) break;
        std::size_t end = position;
        while (end < normalized.size() && !std::iswspace(normalized[end])) ++end;
        if (searchable.find(normalized.substr(position, end - position)) ==
            std::wstring::npos) return false;
        position = end;
    }
    return true;
}

void FinalizeEntry(Entry& entry) {
    entry.icon_key = L"card";
    switch (entry.category) {
    case Category::hearts: entry.icon_key = L"heart"; break;
    case Category::coins: entry.icon_key = L"coin"; break;
    case Category::keys: entry.icon_key = L"key"; break;
    case Category::bombs: entry.icon_key = L"bomb"; break;
    case Category::batteries: entry.icon_key = L"battery"; break;
    case Category::pills: entry.icon_key = L"pill"; break;
    case Category::cards:
    case Category::runes:
    case Category::souls: entry.icon_key = L"card"; break;
    case Category::trinkets:
    case Category::chests:
    case Category::sacks:
    case Category::special: entry.icon_key.clear(); break;
    default: break;
    }

    const bool progression = entry.variant == 110 || entry.variant == 150 ||
        entry.variant == 340 || entry.variant == 370 || entry.variant == 380;

    entry.safety = Safety::safe;
    entry.warning = L"使用游戏原生实体生成；生成后不可由修改器自动撤销。";
    if (progression || entry.subtype == 0 || entry.variant == 100 || entry.variant == 41 ||
        entry.variant == 42 || (entry.variant == 40 && entry.subtype >= 3) ||
        entry.variant == 52 || entry.variant == 54 || entry.variant == 58 ||
        (entry.variant == 90 && entry.subtype == 4) ||
        entry.variant == 420 || entry.variant == 421) {
        entry.safety = Safety::caution;
        entry.warning = progression
            ? L"特殊流程实体（已解除生成限制），生成后可能直接触发过关或流程交互。"
            : entry.subtype == 0
                ? L"该条目由游戏随机决定实际内容，生成结果不可预先确定。"
                : L"该掉落可能爆炸、伤害角色或触发特殊交互，生成后不可自动撤销。";
    }

    entry.methods = isaac_lens::IsSupportedBasicPickupVariant(entry.variant)
        ? kSpawnRoom : 0;
    if (entry.subtype > 0 && entry.variant != 70 &&
        isaac_lens::IsSupportedPlayerPickupVariant(entry.variant)) {
        entry.methods |= kSpawnPlayer;
    }

    if (entry.variant == 20) {
        if (entry.subtype == 1) { entry.resource_kind = isaac_lens::mutation_coins; entry.resource_amount = 1; }
        if (entry.subtype == 2) { entry.resource_kind = isaac_lens::mutation_coins; entry.resource_amount = 5; }
        if (entry.subtype == 3) { entry.resource_kind = isaac_lens::mutation_coins; entry.resource_amount = 10; }
        if (entry.subtype == 4) { entry.resource_kind = isaac_lens::mutation_coins; entry.resource_amount = 2; }
    } else if (entry.variant == 30) {
        if (entry.subtype == 1) { entry.resource_kind = isaac_lens::mutation_keys; entry.resource_amount = 1; }
        if (entry.subtype == 3) { entry.resource_kind = isaac_lens::mutation_keys; entry.resource_amount = 2; }
    } else if (entry.variant == 40) {
        if (entry.subtype == 1) { entry.resource_kind = isaac_lens::mutation_bombs; entry.resource_amount = 1; }
        if (entry.subtype == 2) { entry.resource_kind = isaac_lens::mutation_bombs; entry.resource_amount = 2; }
    }
    if (entry.resource_kind != 0 && entry.resource_amount > 0)
        entry.methods |= kDirectResource;
}

Catalog::Catalog() {
    ResetToFallback();
}

void Catalog::ResetToFallback() {
    entries_ = BuildFallback();
    loaded_from_database_ = false;
    diagnostic_ = L"拾取物目录使用完整内置中文回退表。";
}

void Catalog::MergeDatabaseEntries(std::vector<Entry> entries,
                                   std::wstring diagnostic) {
    std::vector<Entry> merged = BuildFallback();
    std::unordered_map<std::uint64_t, std::size_t> positions;
    positions.reserve(merged.size() + entries.size());
    for (std::size_t index = 0; index < merged.size(); ++index)
        positions.emplace(Key(merged[index].variant, merged[index].subtype), index);

    std::size_t accepted = 0;
    for (Entry& incoming : entries) {
        if (incoming.variant <= 0 || incoming.subtype < 0 || incoming.name.empty()) continue;
        FinalizeEntry(incoming);
        const auto found = positions.find(Key(incoming.variant, incoming.subtype));
        if (found == positions.end()) {
            positions.emplace(Key(incoming.variant, incoming.subtype), merged.size());
            merged.push_back(std::move(incoming));
        } else {
            Entry& existing = merged[found->second];
            existing.category = incoming.category;
            existing.name = std::move(incoming.name);
            if (!incoming.english_name.empty())
                existing.english_name = std::move(incoming.english_name);
            if (!incoming.image_relative_path.empty())
                existing.image_relative_path = std::move(incoming.image_relative_path);
            if (!incoming.source.empty()) existing.source = std::move(incoming.source);
            FinalizeEntry(existing);
        }
        ++accepted;
    }

    std::stable_sort(merged.begin(), merged.end(), [](const Entry& left, const Entry& right) {
        if (left.category != right.category) return left.category < right.category;
        if (left.variant != right.variant) return left.variant < right.variant;
        return left.subtype < right.subtype;
    });
    entries_ = std::move(merged);
    loaded_from_database_ = accepted != 0;
    diagnostic_ = diagnostic.empty()
        ? L"拾取物目录已合并结构化数据库与内置安全规则。" : std::move(diagnostic);
}

void Catalog::ResolveLocalImages(const std::filesystem::path& offline_root) noexcept {
    try {
        std::size_t invalid_paths = 0;
        for (Entry& entry : entries_) {
            if (entry.image_relative_path.empty()) continue;
            if (!IsSafeExistingRelativeFile(offline_root, entry.image_relative_path)) {
                entry.image_relative_path.clear();
                ++invalid_paths;
            }
        }

        // Exact idle/body frames projected from the downloaded animation JSON.
        // Unknown/missing art keeps its honest fallback; never display another
        // subtype's icon or a whole animation sheet as the selected pickup.
        for (auto& entry : entries_) {
            const auto found = std::find_if(kPickupSpriteFrames.begin(), kPickupSpriteFrames.end(),
                [&](const SpriteFrameRow& row) { return row.variant == entry.variant && row.subtype == entry.subtype; });
            if (found != kPickupSpriteFrames.end() && IsSafeExistingRelativeFile(offline_root, found->path)) {
                entry.image_relative_path = found->path;
                entry.image_frame = found->frame;
            }
        }

        const std::filesystem::path directory = offline_root / L"media" / L"items";
        std::unordered_map<int, std::filesystem::path> trinket_images;
        if (std::filesystem::is_directory(directory)) {
            for (const auto& file : std::filesystem::directory_iterator(directory)) {
                if (!file.is_regular_file()) continue;
                const std::wstring filename = file.path().filename().wstring();
                if (!StartsWithInsensitive(filename, L"Anm2 ") ||
                    file.path().extension() != L".png") continue;
                int id = 0;
                if (ParseTrinketImageId(filename, id))
                    trinket_images.try_emplace(id, file.path());
            }
        }
        std::size_t discovered = 0;
        for (Entry& entry : entries_) {
            if (!entry.image_relative_path.empty() ||
                entry.category != Category::trinkets || entry.subtype <= 0) continue;
            const auto found = trinket_images.find(entry.subtype);
            if (found == trinket_images.end()) continue;
            entry.image_relative_path =
                std::filesystem::relative(found->second, offline_root).generic_wstring();
            ++discovered;
        }
        if (invalid_paths != 0 || discovered != 0) {
            diagnostic_ += L" 已校验本地贴图";
            if (discovered != 0)
                diagnostic_ += L"，补全 " + std::to_wstring(discovered) + L" 张饰品图";
            if (invalid_paths != 0)
                diagnostic_ += L"，" + std::to_wstring(invalid_paths) +
                    L" 条失效路径已安全回退";
            diagnostic_ += L"。";
        }
    } catch (...) {
        // Image discovery is optional; category/sprite fallbacks remain usable.
    }
}

std::vector<std::size_t> Catalog::EntriesFor(
    Category category, std::wstring_view query) const {
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < entries_.size(); ++index) {
        if (entries_[index].category == category &&
            EntryMatchesQuery(entries_[index], query)) result.push_back(index);
    }
    return result;
}

const Entry* Catalog::Find(int variant, int subtype) const noexcept {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
        [variant, subtype](const Entry& entry) {
            return entry.variant == variant && entry.subtype == subtype;
        });
    return found == entries_.end() ? nullptr : &*found;
}

} // namespace isaac_lens::controller::pickups
