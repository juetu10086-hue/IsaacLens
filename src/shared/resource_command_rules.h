#pragma once
#include "protocol.h"

namespace isaac_lens::resource_commands {
// Stateless wire contract shared by apply/undo/rollback. No UI busy-state or
// grouped-editor capability mask: one coin write is not a three-resource write.
enum class Error { none, kind, value, slot, reserved };
inline constexpr bool Handles(CommandType command) {
    return command == CommandType::set_resource || command == CommandType::set_active_charge ||
        command == CommandType::run_add_life;
}
inline constexpr Error Validate(CommandType command, int kind, int value,
                                int slot, int aux, std::uint32_t flags) {
    if (!Handles(command)) return Error::none;
    if (aux != 0) return Error::reserved;
    const bool resource_delta = command == CommandType::set_resource &&
        flags == command_flag_resource_delta;
    if (flags != command_flag_none && !resource_delta) return Error::reserved;
    if (command == CommandType::run_add_life) {
        if (kind != mutation_extra_lives) return Error::kind;
        if (slot != 0) return Error::slot;
        return value >= 0 && value <= 1000 ? Error::none : Error::value;
    }
    if (command == CommandType::set_resource) {
        if (kind != mutation_coins && kind != mutation_bombs && kind != mutation_keys) return Error::kind;
        if (slot != 0) return Error::slot;
    } else {
        if (kind != mutation_active_charge) return Error::kind;
        if (slot < 0 || slot >= static_cast<int>(kActiveSlotCount)) return Error::slot;
    }
    // Preserve the Agent's range, including recovery values; editor-specific
    // caps (such as 99 bombs) do not belong in the wire contract.
    return value >= (resource_delta ? 1 : 0) && value <= 9999
        ? Error::none : Error::value;
}
inline constexpr bool ResolveResourceTarget(int current, int requested,
                                            std::uint32_t flags, int& target) {
    if (current < 0 || current > 9999 || requested < 0 || requested > 9999 ||
        (flags != command_flag_none && flags != command_flag_resource_delta) ||
        (flags == command_flag_resource_delta && requested == 0)) return false;
    const std::int64_t resolved = flags == command_flag_resource_delta
        ? static_cast<std::int64_t>(current) + requested : requested;
    if (resolved > 9999) return false;
    target = static_cast<int>(resolved);
    return true;
}
inline const wchar_t* Message(Error error) {
    switch (error) {
    case Error::none: return L"";
    case Error::kind: return L"数值命令与资源、充能或额外生命种类不匹配";
    case Error::value: return L"数值超出范围：资源和充能为 0–9999，资源增量为 1–9999，额外生命为 0–1000";
    case Error::slot: return L"数值命令槽位字段或主动充能槽位无效";
    default: return L"数值命令包含无效的附加参数";
    }
}
} // namespace isaac_lens::resource_commands
