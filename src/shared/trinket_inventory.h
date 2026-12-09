#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <string_view>
#include "protocol.h"

namespace isaac_lens::trinket_inventory {
inline constexpr int RowKey(int id) { return -1000 - id; }
inline constexpr int RowId(int key) {
    return key <= -1001 && key >= -1000 - kMaxSupportedTrinketId ? -key - 1000 : 0;
}

inline std::wstring Description(const PlayerState& player, int id) {
    if (id < 1 || id > kMaxSupportedTrinketId || id == 47) return {};
    std::wstring result;
    const auto add = [&](const std::wstring& text) {
        if (!result.empty()) result += L" · ";
        result += text;
    };
    // Trinket slots may be read independently when another equipment or
    // pocket getter is unavailable. Capacity marks that independent sample.
    if ((player.flags & (player_state_slots | player_state_trinket_capacity)) != 0) {
        for (int slot = 0; slot < static_cast<int>(kTrinketSlotCount); ++slot) {
            const int value = player.trinkets[slot];
            if (value != 0 && (value & kTrinketIdMask) == id)
                add(L"装备 " + std::to_wstring(slot + 1) +
                    ((value & kTrinketGoldenFlag) ? L"（金色）" : L"（普通）"));
        }
    }
    if ((player.flags & player_state_smelted_trinkets) != 0 && player.smelted_trinkets[id] != 0) {
        const int amount = player.smelted_trinkets[id];
        std::wstring smelted;
        if ((player.flags & player_state_smelted_exact) != 0) {
            if ((amount & 255) != 0) smelted = L"已吞下 普通 ×" + std::to_wstring(amount & 255);
            if ((amount >> 8) != 0) {
                if (!smelted.empty()) smelted += L" · ";
                smelted += L"已吞下 金色 ×" + std::to_wstring(amount >> 8);
            }
        } else smelted = L"已吞下 · 效果份数 " + std::to_wstring(amount);
        if ((player.flags & player_state_smelted_stale) != 0)
            smelted += L"（上次记录，等待更新）";
        add(smelted);
    }
    return result;
}

// Read-only, game-thread Lua. No temporary removal, item use, save mutation,
// local operation history, or guessed native offsets.
inline std::string ReadScript(unsigned player) {
    if (player >= kMaxPlayers) return {};
    return "l local p=Isaac.GetPlayer(" + std::to_string(player) +
        ");local ok,r=pcall(function() local t={};local e=p.GetSmeltedTrinketDesc~=nil;"
        "local a,b=p:GetTrinket(0),p:GetTrinket(1);local box=p:HasCollectible(439) and 1 or 0;"
        "for i=1,189 do if i~=47 then local n,g=0,0;if e then local d=p:GetSmeltedTrinketDesc(i);"
        "n=d.trinketAmount or 0;g=d.goldenTrinketAmount or 0;assert(n>=0 and n<=255 and g>=0 and g<=255);"
        "elseif p:HasTrinket(i,true) then n=p:GetTrinketMultiplier(i)-box;"
        "if a%32768==i then n=n-(a>=32768 and 2 or 1) end;"
        "if b%32768==i then n=n-(b>=32768 and 2 or 1) end;"
        "n=math.max(0,n);assert(n<=65535);end;if n+g>0 then t[#t+1]=i..','..n..','..g end end end;"
        "return (e and 'E|' or 'W|')..table.concat(t,';') end);"
        "if ok then print('ILTRINKETS:'..r..':ENDTRINKETS') end";
}

inline bool Parse(std::string_view output, PlayerState& state) {
    constexpr std::string_view marker = "ILTRINKETS:";
    auto begin = output.find(marker);
    if (begin == output.npos) return false;
    begin += marker.size();
    const auto end = output.find(":ENDTRINKETS", begin);
    if (end == output.npos) return false;
    auto body = output.substr(begin, end - begin);
    if (body.size() < 2 || (body[0] != 'E' && body[0] != 'W') || body[1] != '|') return false;
    const bool exact = body[0] == 'E';
    body.remove_prefix(2);
    std::array<std::uint16_t, kMaxSupportedTrinketId + 1> values{};
    int previous = 0;
    while (!body.empty()) {
        const auto delimiter = body.find(';');
        const auto row = body.substr(0, delimiter);
        const auto first = row.find(','), second = row.find(',', first == row.npos ? 0 : first + 1);
        if (first == row.npos || second == row.npos) return false;
        int id = 0, normal = 0, gold = 0;
        const auto number = [](std::string_view v, int& result) {
            const auto parsed = std::from_chars(v.data(), v.data() + v.size(), result);
            return !v.empty() && parsed.ec == std::errc{} && parsed.ptr == v.data() + v.size();
        };
        if (!number(row.substr(0, first), id) || !number(row.substr(first + 1, second - first - 1), normal) ||
            !number(row.substr(second + 1), gold) || id <= previous || id > kMaxSupportedTrinketId || id == 47 ||
            normal < 0 || gold < 0 || (exact ? normal > 255 || gold > 255 : normal > 65535 || gold != 0) ||
            normal + gold == 0) return false;
        values[id] = static_cast<std::uint16_t>(exact ? normal | (gold << 8) : normal);
        previous = id;
        if (delimiter == body.npos) break;
        body.remove_prefix(delimiter + 1);
        if (body.empty()) return false;
    }
    std::copy(values.begin(), values.end(), std::begin(state.smelted_trinkets));
    state.flags |= player_state_smelted_trinkets;
    state.flags &= ~player_state_smelted_stale;
    if (exact) state.flags |= player_state_smelted_exact;
    else state.flags &= ~player_state_smelted_exact;
    return true;
}
} // namespace isaac_lens::trinket_inventory
