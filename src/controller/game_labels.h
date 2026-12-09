#pragma once

#include <cstdint>
#include <string>

namespace isaac_lens::controller::labels {

std::wstring PlayerType(std::int32_t player_type);
std::wstring Difficulty(std::int32_t difficulty);
const wchar_t* WeaponType(int weapon_type);
std::wstring WeaponMask(std::uint32_t mask);
std::wstring RunTime(std::uint32_t frame_count);

} // namespace isaac_lens::controller::labels
