#include "command_transport.h"

#include "win32_utils.h"

namespace isaac_lens::controller::command_transport {

bool WriteCommandPacket(HANDLE pipe,
                        const isaac_lens::CommandPacket& command,
                        std::atomic<ULONGLONG>& last_send_milliseconds,
                        ULONGLONG minimum_interval_milliseconds,
                        std::wstring& error) {
    if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr) {
        error = L"代理尚未连接";
        return false;
    }
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG last = last_send_milliseconds.load();
    if (last != 0 && now > last && now - last < minimum_interval_milliseconds) {
        Sleep(static_cast<DWORD>(minimum_interval_milliseconds - (now - last)));
    }
    if (!win32::WriteExact(pipe, &command, static_cast<DWORD>(sizeof(command)))) {
        error = win32::FormatWindowsError(GetLastError());
        return false;
    }
    last_send_milliseconds = GetTickCount64();
    return true;
}

bool ValidateMutationCommand(isaac_lens::CommandType type,
                             std::uint32_t player_index,
                             std::uint32_t flags,
                             std::wstring& error) {
    switch (type) {
    case isaac_lens::CommandType::add_collectible:
    case isaac_lens::CommandType::remove_collectible:
    case isaac_lens::CommandType::set_resource:
    case isaac_lens::CommandType::set_health:
    case isaac_lens::CommandType::set_active_charge:
    case isaac_lens::CommandType::set_trinket:
    case isaac_lens::CommandType::set_card:
    case isaac_lens::CommandType::set_pill:
    case isaac_lens::CommandType::room_clear:
    case isaac_lens::CommandType::room_open_doors:
    case isaac_lens::CommandType::room_reset:
    case isaac_lens::CommandType::room_teleport:
    case isaac_lens::CommandType::room_reroll:
    case isaac_lens::CommandType::room_spawn_pickup:
    case isaac_lens::CommandType::room_spawn_enemy:
    case isaac_lens::CommandType::room_previous:
    case isaac_lens::CommandType::room_spawn_basic_pickup:
    case isaac_lens::CommandType::room_spawn_player_pickup:
    case isaac_lens::CommandType::run_set_speed:
    case isaac_lens::CommandType::run_set_god_mode:
    case isaac_lens::CommandType::run_add_life:
    case isaac_lens::CommandType::run_restore_speed:
    case isaac_lens::CommandType::run_set_property:
    case isaac_lens::CommandType::run_restore_property:
    case isaac_lens::CommandType::run_set_max_hearts:
    case isaac_lens::CommandType::run_set_active_item:
    case isaac_lens::CommandType::run_add_broken_hearts:
    case isaac_lens::CommandType::run_trinket_action:
    case isaac_lens::CommandType::run_use_active_item:
    case isaac_lens::CommandType::run_full_charge_active:
    case isaac_lens::CommandType::run_use_card:
    case isaac_lens::CommandType::run_use_pill:
    case isaac_lens::CommandType::run_drop_pocket_item:
    case isaac_lens::CommandType::run_drop_trinket:
        break;
    default:
        error = L"不是受支持的修改命令";
        return false;
    }

    const std::uint32_t allowed_flags =
        (type == isaac_lens::CommandType::add_collectible ||
         type == isaac_lens::CommandType::remove_collectible)
            ? isaac_lens::command_flag_allow_protected_collectible
            : type == isaac_lens::CommandType::set_resource
            ? isaac_lens::command_flag_resource_delta
            : type == isaac_lens::CommandType::set_pill
            ? isaac_lens::command_flag_pill_effect
            : type == isaac_lens::CommandType::run_set_property ||
              type == isaac_lens::CommandType::run_set_speed
            ? isaac_lens::command_flag_pin_property
            : isaac_lens::command_flag_none;
    if ((flags & ~isaac_lens::kKnownCommandFlags) != 0 ||
        (flags & ~allowed_flags) != 0) {
        error = L"修改命令包含无效的安全标志";
        return false;
    }
    if (player_index >= isaac_lens::kMaxPlayers) {
        error = L"目标玩家索引无效";
        return false;
    }
    return true;
}

} // namespace isaac_lens::controller::command_transport
