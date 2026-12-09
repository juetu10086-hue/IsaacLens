#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "controller_types.h"
#include "protocol.h"

namespace isaac_lens::controller::items {

bool ParseCollectibleId(std::wstring_view text, int& item_id);
bool ParseCollectibleQuantity(std::wstring_view text, int& quantity);
bool ParseBasicPickupParameters(std::wstring text, int& variant, int& subtype, int& count);
// Chinese shortcuts for well-known Repentance+ special pickups. They expand
// to the same validated variant/subtype/count tuple as manual input.
bool ParseBasicPickupPreset(std::wstring_view text, int& variant, int& subtype, int& count);

struct QuantityPlan {
    std::vector<int> item_ids;
    std::wstring preview_header;
};

std::optional<QuantityPlan> BuildQuantityPlan(isaac_lens::CommandType type,
                                               int item_id,
                                               int quantity,
                                               std::uint32_t player_index,
                                               int current_count,
                                               std::wstring_view item_name);

int CurrentCollectibleCount(bool inventory_active,
                            const std::vector<isaac_lens::CollectibleStack>& collectibles,
                            std::int32_t item_id);
int OwnedCollectibleCount(const std::vector<isaac_lens::CollectibleStack>& collectibles,
                         std::int32_t item_id);
bool HasCollectible(const std::vector<isaac_lens::CollectibleStack>& collectibles,
                    std::int32_t item_id);

std::wstring CollectibleProtectionReason(
    isaac_lens::CollectibleProtection protection, bool metadata_missing);
const wchar_t* BasicPickupVariantLabel(int variant);

} // namespace isaac_lens::controller::items
