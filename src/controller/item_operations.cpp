#include "item_operations.h"

#include <algorithm>
#include <cwchar>
#include <sstream>
#include <limits>

#include "mutation_input.h"

namespace isaac_lens::controller::items {

bool ParseCollectibleId(std::wstring_view text, int& item_id) {
    std::wstring error;
    const auto values = mutation_input::ParseTargetValues(text, 1, 1,
        isaac_lens::kMaxSupportedCollectibleId, error);
    if (values.empty()) return false;
    item_id = values.front();
    return true;
}

bool ParseCollectibleQuantity(std::wstring_view text, int& quantity) {
    std::wstring error;
    const auto values = mutation_input::ParseTargetValues(text, 1, 1, 64, error);
    if (values.empty()) return false;
    quantity = values.front();
    return true;
}

bool ParseBasicPickupParameters(std::wstring text, int& variant, int& subtype, int& count) {
    std::wstring error;
    const auto values = mutation_input::ParseTargetValues(text, 3, 0, 10000, error);
    if (values.empty() || !isaac_lens::IsSupportedBasicPickupVariant(values[0]) ||
        values[2] < 1 || values[2] > 16) return false;
    variant = values[0]; subtype = values[1]; count = values[2];
    return true;
}

bool ParseBasicPickupPreset(std::wstring_view text, int& variant, int& subtype, int& count) {
    const std::wstring value(text);
    if (value == L"大炸弹" || value == L"巨型炸弹" || value == L"Giga炸弹") {
        variant = 40; subtype = 7; count = 1; return true;
    }
    if (value == L"金炸弹" || value == L"黄金炸弹") {
        variant = 40; subtype = 4; count = 1; return true;
    }
    if (value == L"双倍炸弹" || value == L"双炸弹") {
        variant = 40; subtype = 2; count = 1; return true;
    }
    if (value == L"巨型电池" || value == L"大电池" || value == L"超级电池") {
        variant = 90; subtype = 3; count = 1; return true;
    }
    return false;
}

std::optional<QuantityPlan> BuildQuantityPlan(isaac_lens::CommandType type,
                                               int item_id,
                                               int quantity,
                                               std::uint32_t player_index,
                                               int current_count,
                                               std::wstring_view item_name) {
    if ((type != isaac_lens::CommandType::add_collectible &&
         type != isaac_lens::CommandType::remove_collectible) ||
        item_id <= 0 || item_id > isaac_lens::kMaxSupportedCollectibleId ||
        player_index >= isaac_lens::kMaxPlayers || quantity < 1 || quantity > 64 ||
        (current_count >= 0 && type == isaac_lens::CommandType::remove_collectible && quantity > current_count) ||
        (current_count >= 0 && type == isaac_lens::CommandType::add_collectible &&
            current_count > (std::numeric_limits<int>::max)() - quantity)) {
        return std::nullopt;
    }
    QuantityPlan plan;
    plan.item_ids.assign(static_cast<std::size_t>(quantity), item_id);
    const std::wstring action = type == isaac_lens::CommandType::add_collectible
        ? L"添加" : L"移除";
    const int expected = current_count >= 0
        ? current_count + (type == isaac_lens::CommandType::add_collectible ? quantity : -quantity)
        : -1;
    plan.preview_header = L"将为玩家 " + std::to_wstring(player_index + 1) +
        L" 批量" + action + L"：" + std::wstring(item_name) +
        L"\r\n数量：" + std::to_wstring(quantity);
    if (current_count >= 0) {
        plan.preview_header += L"（" + std::to_wstring(current_count) + L" → " +
            std::to_wstring(expected) + L"）";
    }
    plan.preview_header += L"\r\n\r\n每一步都必须回读成功；任一步失败会停止剩余步骤。\r\n";
    return plan;
}

int CurrentCollectibleCount(bool inventory_active,
                            const std::vector<isaac_lens::CollectibleStack>& collectibles,
                            std::int32_t item_id) {
    if (!inventory_active || item_id <= 0) return -1;
    for (const auto& stack : collectibles) {
        if (stack.item_id == item_id) return stack.count;
    }
    return 0;
}

int OwnedCollectibleCount(const std::vector<isaac_lens::CollectibleStack>& collectibles,
                         std::int32_t item_id) {
    int count = 0;
    for (const auto& stack : collectibles) {
        if (stack.item_id == item_id) count += std::max(0, stack.count);
    }
    return count;
}

bool HasCollectible(const std::vector<isaac_lens::CollectibleStack>& collectibles,
                   std::int32_t item_id) {
    return std::any_of(collectibles.begin(), collectibles.end(),
                       [item_id](const auto& stack) { return stack.item_id == item_id; });
}

std::wstring CollectibleProtectionReason(
    isaac_lens::CollectibleProtection protection, bool metadata_missing) {
    if (metadata_missing) return L"本地资料缺失，无法证明该道具可安全修改";
    switch (protection) {
    case isaac_lens::CollectibleProtection::quest_progression:
        return L"任务或流程道具，可能改变本局路线与房间状态";
    case isaac_lens::CollectibleProtection::character_intrinsic:
        return L"当前角色的固有道具，移除后角色机制可能无法恢复";
    case isaac_lens::CollectibleProtection::special_state:
        return L"特殊状态道具，添加或移除的效果不一定能在当前房间完整逆转";
    default:
        return L"普通收藏品";
    }
}

const wchar_t* BasicPickupVariantLabel(int variant) {
    switch (variant) {
    case 10: return L"心（10）";
    case 20: return L"硬币（20）";
    case 30: return L"钥匙（30）";
    case 40: return L"炸弹（40）";
    case 41: return L"可投掷炸弹（41）";
    case 42: return L"屎块（42）";
    case 50: return L"箱子（50）";
    case 51: return L"石头箱子（51）";
    case 52: return L"刺箱子（52）";
    case 53: return L"永恒箱子（53）";
    case 54: return L"拟态箱子（54）";
    case 55: return L"旧箱子（55）";
    case 56: return L"木箱子（56）";
    case 57: return L"大箱子（57）";
    case 58: return L"闹鬼箱子（58）";
    case 60: return L"金箱子（60）";
    case 69: return L"福袋（69）";
    case 70: return L"药丸（70）";
    case 90: return L"电池（90）";
    case 100: return L"收藏品（100）";
    case 300: return L"卡牌（300）";
    case 350: return L"饰品（350）";
    case 360: return L"红箱子（360）";
    case 390: return L"妈妈的箱子（390）";
    default: return L"未知掉落";
    }
}

} // namespace isaac_lens::controller::items
