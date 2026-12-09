#pragma once
#include "../shared/game_build_catalog.h"

namespace isaac_lens::agent_build {

// x86 callee cleanup differs across DLC generations:
//   - Afterbirth+ (v1.06): 3 stack arguments (`ret 0Ch`: id, charge, first_time)
//   - Repentance  (1.7.x): 5 stack arguments (`ret 14h`: id, charge, first_time, slot, var_data)
//   - Repentance+ (1.9.7): 6 stack arguments (`ret 18h`: id, charge, first_time, slot, var_data, unk)
// Never cast between these function pointer types without verified stack cleanup bytes.
using AfterbirthPlusAddCollectible = void(__thiscall*)(void*, int, int, bool);
using RepentanceAddCollectible = void(__thiscall*)(void*, int, int, bool, int, int);
using RepentancePlusAddCollectible = void(__thiscall*)(void*, int, int, bool, int, int, int);

class CollectibleCallAdapter {
public:
    void Clear() noexcept {
        plus_ = nullptr;
        repentance_ = nullptr;
        afterbirth_plus_ = nullptr;
    }

    bool BindRepentancePlus(const game_build::Profile& profile,
                           RepentancePlusAddCollectible function) noexcept {
        Clear();
        if (profile.status != game_build::Status::verified ||
            profile.family != game_build::Family::repentance_plus ||
            profile.collectible_abi != game_build::CollectibleAbi::repentance_plus_six)
            return false;
        plus_ = function;
        return plus_ != nullptr;
    }

    bool BindRepentance(const game_build::Profile& profile,
                        RepentanceAddCollectible function) noexcept {
        Clear();
        if (profile.family != game_build::Family::repentance ||
            profile.status != game_build::Status::static_basic ||
            profile.collectible_abi != game_build::CollectibleAbi::repentance_five)
            return false;
        repentance_ = function;
        return repentance_ != nullptr;
    }

    bool BindAfterbirthPlus(const game_build::Profile& profile,
                            AfterbirthPlusAddCollectible function) noexcept {
        Clear();
        if (profile.family != game_build::Family::afterbirth_plus ||
            profile.collectible_abi != game_build::CollectibleAbi::afterbirth_plus_three)
            return false;
        afterbirth_plus_ = function;
        return afterbirth_plus_ != nullptr;
    }

    // Binds a runtime-verified native callee whose exact `ret imm16` stack
    // cleanup width has been proven in executable memory.
    bool BindByVerifiedStackCleanup(void* function, std::uint16_t cleanup_bytes) noexcept {
        Clear();
        if (function == nullptr) return false;
        switch (cleanup_bytes) {
        case 24:
            plus_ = reinterpret_cast<RepentancePlusAddCollectible>(function);
            return true;
        case 20:
            repentance_ = reinterpret_cast<RepentanceAddCollectible>(function);
            return true;
        case 12:
            afterbirth_plus_ = reinterpret_cast<AfterbirthPlusAddCollectible>(function);
            return true;
        default:
            return false;
        }
    }

    bool Available() const noexcept {
        return plus_ != nullptr || repentance_ != nullptr || afterbirth_plus_ != nullptr;
    }

    bool Add(void* player, int id, int charge, bool first_time, int slot, int variable_data) const {
        if (!player) return false;
        if (afterbirth_plus_) {
            afterbirth_plus_(player, id, charge, first_time);
            return true;
        }
        if (repentance_) {
            repentance_(player, id, charge, first_time, slot, variable_data);
            return true;
        }
        if (!plus_) return false;
        plus_(player, id, charge, first_time, slot, variable_data, 0);
        return true;
    }

private:
    RepentancePlusAddCollectible plus_ = nullptr;
    RepentanceAddCollectible repentance_ = nullptr;
    AfterbirthPlusAddCollectible afterbirth_plus_ = nullptr;
};
} // namespace isaac_lens::agent_build
