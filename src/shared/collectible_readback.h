#pragma once

#include "protocol.h"

namespace isaac_lens::collectible_readback {

inline constexpr bool IsCommand(CommandType command) noexcept {
    return command == CommandType::add_collectible || command == CommandType::remove_collectible;
}

inline constexpr bool Verified(CommandType command, std::int32_t before, std::int32_t after) noexcept {
    if (!IsCommand(command) || before < 0 || after < 0) return false;
    const auto expected = static_cast<std::int64_t>(before) +
        (command == CommandType::add_collectible ? 1 : -1);
    return static_cast<std::int64_t>(after) == expected;
}

} // namespace isaac_lens::collectible_readback
