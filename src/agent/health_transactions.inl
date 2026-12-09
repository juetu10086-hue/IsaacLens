bool ReadFullHealthLayout(void* player, const ResolvedGameApi& api,
                          isaac_lens::health_layout::Snapshot& state) {
    const bool ab_plus_no_rotten = (api.max_collectible_id == 552 && api.get_rotten_hearts == nullptr);
    if (!player || !api.get_hearts || (!api.get_rotten_hearts && !ab_plus_no_rotten) ||
        !api.get_soul_hearts || !api.get_black_hearts || !api.get_bone_hearts ||
        !api.is_bone_heart) return false;
    state.red = api.get_hearts(player);
    state.rotten = api.get_rotten_hearts ? api.get_rotten_hearts(player) : 0;
    state.soul = api.get_soul_hearts(player);
    state.black = static_cast<std::uint32_t>(api.get_black_hearts(player));
    return isaac_lens::health_layout::RedValid(state.red, state.rotten) &&
        ReadBoneHeartMask(player, api, state.soul, api.get_bone_hearts(player), state.bone) &&
        isaac_lens::health_layout::NonRedValid(state.soul, state.black, state.bone);
}

bool RebuildRedRottenLayout(void* player, const ResolvedGameApi& api, int red, int rotten) {
    const bool has_lua = HasLuaConsole(api);
    const bool ab_plus_no_rotten = (api.max_collectible_id == 552 &&
        api.get_rotten_hearts == nullptr && api.add_rotten_hearts == nullptr && rotten == 0);
    if (!api.get_hearts || (!api.add_hearts && !has_lua) ||
        ((!api.get_rotten_hearts || (!api.add_rotten_hearts && !has_lua)) && !ab_plus_no_rotten) ||
        !isaac_lens::health_layout::RedValid(red, rotten)) return false;
    int current_red = api.get_hearts(player);
    const int current_rotten = api.get_rotten_hearts ? api.get_rotten_hearts(player) : 0;
    if (!isaac_lens::health_layout::RedValid(current_red, current_rotten)) return false;
    if (current_red == red && current_rotten == rotten) return true;
    // AddRottenHearts uses half-heart units, while the catalogue/player field
    // records whole rotten hearts. Re-read after removal; do not assume the
    // native call left the red total unchanged.
    if (current_rotten) {
        if ((!api.add_rotten_hearts && !has_lua) || !api.get_rotten_hearts) return false;
        if (!InvokePlayerAddRottenHearts(api, player, -2 * current_rotten)) return false;
        if (api.get_rotten_hearts(player) != 0) return false;
    }
    current_red = api.get_hearts(player);
    if (current_red < 0 || current_red > 4096) return false;
    if (!InvokePlayerAddHearts(api, player, red - 2 * rotten - current_red)) return false;
    if (rotten) {
        if (!api.add_rotten_hearts && !has_lua) return false;
        if (!InvokePlayerAddRottenHearts(api, player, 2 * rotten)) return false;
    }
    const int after_rotten = api.get_rotten_hearts ? api.get_rotten_hearts(player) : 0;
    return api.get_hearts(player) == red && after_rotten == rotten;
}

bool WriteFullHealthLayout(void* player, const ResolvedGameApi& api,
                           const isaac_lens::health_layout::Snapshot& target) {
    const int soul = api.get_soul_hearts(player);
    const auto black = static_cast<std::uint32_t>(api.get_black_hearts(player));
    std::uint32_t bone = 0;
    const bool read = ReadBoneHeartMask(player, api, soul, api.get_bone_hearts(player), bone);
    if (!read || soul != target.soul || black != target.black || bone != target.bone) {
        if (!RebuildNonRedHeartLayout(player, api, target.soul, target.black, target.bone)) return false;
    }
    // Removing bone containers can remove their red contents. Restore that
    // captured part too, even when the requested operation was non-red only.
    return RebuildRedRottenLayout(player, api, target.red, target.rotten);
}

DWORD ExecuteHealthLayout(void* player, const ResolvedGameApi& api,
                          int kind, int value, int slot, int aux,
                          int& before, int& after, int& before_aux, int& after_aux,
                          int& before_aux2, int& after_aux2) {
    using namespace isaac_lens::health_layout;
    const bool has_lua = HasLuaConsole(api);
    const bool red = kind == isaac_lens::mutation_red_rotten_layout;
    const bool ab_plus_no_rotten = (api.max_collectible_id == 552 &&
        api.get_rotten_hearts == nullptr && api.add_rotten_hearts == nullptr &&
        (!red || slot == 0));
    if ((!api.add_hearts && !has_lua) ||
        ((!api.add_rotten_hearts && !has_lua) && !ab_plus_no_rotten) ||
        (!api.add_soul_hearts && !has_lua) ||
        (!api.add_black_hearts && !has_lua) ||
        (!api.add_bone_hearts && !has_lua))
        return ERROR_NOT_SUPPORTED;
    Snapshot original;
    if (!ReadFullHealthLayout(player, api, original)) return ERROR_INVALID_DATA;
    auto target = original;
    if (red) { target.red = value; target.rotten = slot; }
    else { target.soul = value; target.black = static_cast<std::uint32_t>(slot); target.bone = static_cast<std::uint32_t>(aux); }
    before = red ? original.red : original.soul;
    before_aux = red ? original.rotten : static_cast<int>(original.black);
    before_aux2 = red ? 0 : static_cast<int>(original.bone);
    Snapshot final_state;
    const auto result = Apply(original, target, final_state,
        [&](Snapshot& s) { return ReadFullHealthLayout(player, api, s); },
        [&](const Snapshot& s) { return WriteFullHealthLayout(player, api, s); });
    if (result == Outcome::recovery_failed) return ERROR_PARTIAL_COPY;
    after = red ? final_state.red : final_state.soul;
    after_aux = red ? final_state.rotten : static_cast<int>(final_state.black);
    after_aux2 = red ? 0 : static_cast<int>(final_state.bone);
    return result == Outcome::success ? ERROR_SUCCESS : ERROR_INVALID_DATA;
}

DWORD ExecuteLifeTarget(void* player, const ResolvedGameApi& api,
                        int target, int& before, int& after) {
    if (!api.get_extra_lives || (!api.add_extra_lives && !HasLuaConsole(api))) return ERROR_NOT_SUPPORTED;
    return isaac_lens::scalar_readback::Apply(target, 1000, before, after,
        [&] { return api.get_extra_lives(player); },
        [&](int delta) { InvokePlayerAddExtraLives(api, player, delta); });
}
