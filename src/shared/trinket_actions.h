#pragma once

#include <string>
#include "protocol.h"

namespace isaac_lens::trinket_actions {

enum class Action : int { equip = 0, smelt = 1, spawn = 2 };
inline constexpr const char* kResultMarker = "ILTR:";

inline constexpr bool ValidId(int value) {
    return value != 0 && IsValidTrinketValue(value) &&
        (value & kTrinketIdMask) != 47;
}
inline constexpr bool ValidAction(int action) {
    return action >= static_cast<int>(Action::equip) &&
        action <= static_cast<int>(Action::spawn);
}
inline constexpr bool Validate(int id, int action, int slot, int aux,
                               std::uint32_t flags) {
    return ValidId(id) && ValidAction(action) && slot == 0 && aux == 0 &&
        flags == command_flag_none;
}

// Uses public Player methods on the game's own thread. Only validated integers
// enter the script. Smelting is the game's permanent trinket operation, not a
// collectible-ID substitution or a temporary CollectibleEffects entry.
// The unmodified Lua API needs Smelter; REPENTOGON's direct API is optional.
inline std::string BuildLua(std::uint32_t player, int id, int action) {
    if (player >= kMaxPlayers || !Validate(id, action, 0, 0, 0)) return {};
    const std::string prefix = "l local p=Isaac.GetPlayer(" + std::to_string(player) +
        ");local t=" + std::to_string(id) + ";local b=" +
        std::to_string(id & kTrinketIdMask) + ";local function out(s,x,y) "
        "print('ILTR:'..s..':'..x..':'..y) end;"
        "if not p or not Isaac.GetItemConfig():GetTrinket(b) then out(5,-1,-1);return end;";
    if (action == static_cast<int>(Action::spawn)) {
        return prefix + "local g=Game();local pos=g:GetRoom():FindFreePickupSpawnPosition(p.Position,40,true);"
            "local q=g:Spawn(5,350,pos,Vector(0,0),nil,t,math.max(1,Random()));"
            "out(q and 0 or 3,0,q and 1 or 0)";
    }
    if (action == static_cast<int>(Action::equip)) {
        return prefix + "local a=p:GetTrinket(0);local c=p:GetTrinket(1);local n=p:GetMaxTrinkets();"
            "local k=(a~=0 and 1 or 0)+(c~=0 and 1 or 0);"
            "if n<1 or n>2 or k>=n then out(1,k,k);return end;"
            "p:AddTrinket(t,true);local d=p:GetTrinket(0);local e=p:GetTrinket(1);"
            "local ok=d==t and (n==1 or e==a);out(ok and 0 or 3,k,(d~=0 and 1 or 0)+(e~=0 and 1 or 0))";
    }
    return prefix +
        "local a=p:GetTrinket(0);local c=p:GetTrinket(1);local n=p:GetMaxTrinkets();"
        "if n<1 or n>2 then out(2,-1,-1);return end;local x=-1;local y=-1;local swallowed=false;"
        "local ok=pcall(function() "
        "if a~=0 then assert(p:TryRemoveTrinket(a)) end;if c~=0 then assert(p:TryRemoveTrinket(c)) end;"
        "assert(p:GetTrinket(0)==0 and p:GetTrinket(1)==0);x=p:GetTrinketMultiplier(b);"
        "if p.AddSmeltedTrinket then assert(p:AddSmeltedTrinket(t,true)) else "
        "p:AddTrinket(t,true);assert(p:GetTrinket(0)==t);p:UseActiveItem(479,2307,-1);"
        "assert(p:GetTrinket(0)==0 and p:GetTrinket(1)==0) end;"
        "y=p:GetTrinketMultiplier(b);swallowed=y>x and p:HasTrinket(b);end);"
        // Finally restore ONLY held trinkets. Never remove a newly swallowed
        // trinket when no matching held slot exists. Restore in reverse order.
        "local restored=pcall(function() local d=p:GetTrinket(0);local e=p:GetTrinket(1);"
        "if d~=0 then assert(p:TryRemoveTrinket(d)) end;if e~=0 then assert(p:TryRemoveTrinket(e)) end;"
        "assert(p:GetTrinket(0)==0 and p:GetTrinket(1)==0);"
        "if c~=0 then p:AddTrinket(c,false) end;if a~=0 then p:AddTrinket(a,false) end;"
        "assert(p:GetTrinket(0)==a and p:GetTrinket(1)==c);end);"
        "out(not restored and 4 or (ok and swallowed and 0 or 3),x,y)";
}

} // namespace isaac_lens::trinket_actions
