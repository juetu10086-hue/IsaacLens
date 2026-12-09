#pragma once

#include <cstdint>
#include <string_view>

namespace isaac_lens::game_build {

enum class Family {
    unknown,
    rebirth,
    afterbirth,
    afterbirth_plus,
    repentance,
    repentance_plus,
};
enum class Status { unknown, research_candidate, static_basic, verified };
enum class CollectibleAbi {
    unavailable,
    afterbirth_plus_three,
    repentance_five,
    repentance_plus_six,
};

struct Profile {
    Family family;
    Status status;
    const wchar_t* label;
    const char* version;
    std::uint32_t image_timestamp;
    std::uint32_t image_size;
    CollectibleAbi collectible_abi;
};

inline constexpr const wchar_t* FamilyLabel(Family family) noexcept {
    switch (family) {
    case Family::rebirth: return L"重生 Rebirth";
    case Family::afterbirth: return L"胎衣 Afterbirth";
    case Family::afterbirth_plus: return L"胎衣+ Afterbirth+";
    case Family::repentance: return L"忏悔 Repentance";
    case Family::repentance_plus: return L"忏悔+ Repentance+";
    case Family::unknown:
    default: return L"未知版本";
    }
}

inline constexpr std::int32_t MaxCollectibleIdForFamily(Family family) noexcept {
    switch (family) {
    case Family::rebirth: return 346;
    case Family::afterbirth: return 441;
    case Family::afterbirth_plus: return 552;
    case Family::repentance:
    case Family::repentance_plus:
    case Family::unknown:
    default: return 732;
    }
}

inline constexpr std::int32_t MaxTrinketIdForFamily(Family family) noexcept {
    switch (family) {
    case Family::rebirth: return 60;
    case Family::afterbirth: return 90;
    case Family::afterbirth_plus: return 128;
    case Family::repentance:
    case Family::repentance_plus:
    case Family::unknown:
    default: return 189;
    }
}

inline constexpr Profile kAfterbirthPlus106{
    Family::afterbirth_plus, Status::static_basic, L"胎衣+ Afterbirth+（动态兼容模式）",
    "Afterbirth+ v1.06",
    0u, 0u, CollectibleAbi::afterbirth_plus_three};
// static_basic means a disk-inspected limited backend, NOT runtime validation.
// A research candidate is deliberately not a native-call permission.
inline constexpr Profile kRepentance179b{
    Family::repentance, Status::static_basic, L"忏悔 1.7.9b.J835（全能力动态适配）",
    "1.7.9b.J835",
    0x63914F0Au, 0x889000u, CollectibleAbi::repentance_five};
inline constexpr Profile kRepentancePlus19717{
    Family::repentance_plus, Status::verified, L"忏悔+ 1.9.7.17",
    "1.9.7.17.J460",
    0x69E6E3A7u, 0x92C000u, CollectibleAbi::repentance_plus_six};
inline constexpr Profile kRepentancePlus19719{
    Family::repentance_plus, Status::verified, L"忏悔+ 1.9.7.19",
    "1.9.7.19.J511",
    0x6B02D221u, 0x953000u, CollectibleAbi::repentance_plus_six};
inline constexpr Profile kRepentancePlus19720{
    Family::repentance_plus, Status::verified, L"忏悔+ 1.9.7.20",
    "1.9.7.20.J514",
    0x6B0775BFu, 0x954000u, CollectibleAbi::repentance_plus_six};

} // namespace isaac_lens::game_build
