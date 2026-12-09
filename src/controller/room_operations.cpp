#include "room_operations.h"

#include <cwchar>
#include <sstream>
#include <utility>

#include "protocol.h"

namespace isaac_lens::controller::room {

std::wstring RoomTypeLabel(std::int32_t room_type) {
    switch (room_type) {
    case 1: return L"普通房";
    case 2: return L"商店";
    case 3: return L"错误房";
    case 4: return L"宝箱房";
    case 5: return L"头目房";
    case 6: return L"小头目房";
    case 7: return L"隐藏房";
    case 8: return L"超级隐藏房";
    case 9: return L"游戏房";
    case 10: return L"诅咒房";
    case 11: return L"挑战房";
    case 12: return L"图书馆";
    case 13: return L"献祭房";
    case 14: return L"恶魔房";
    case 15: return L"天使房";
    case 17: return L"头目挑战房";
    default: return L"房型 #" + std::to_wstring(room_type);
    }
}

std::wstring PreviousRoomLabel(std::uint32_t context_flags,
                               std::int32_t previous_room_index) {
    if ((context_flags & isaac_lens::game_context_previous_room) == 0) {
        return L"";
    }
    return previous_room_index >= 0
        ? L" · 上一房间 #" + std::to_wstring(previous_room_index)
        : L" · 上一房间 无";
}

bool ParseRoomTarget(std::wstring_view text, int& target) {
    const std::wstring value(text);
    wchar_t* end = nullptr;
    const long parsed = std::wcstol(value.c_str(), &end, 10);
    if (end == value.c_str() || *end != L'\0' || parsed < -20 || parsed > 168) {
        return false;
    }
    target = static_cast<int>(parsed);
    return true;
}

const std::vector<TeleportRoomPreset>& TeleportRoomPresets() {
    static const std::vector<TeleportRoomPreset> presets = [] {
        std::vector<TeleportRoomPreset> result;
        result.reserve(190);
        for (int code = -20; code <= 168; ++code) {
            TeleportRoomPreset preset;
            preset.code = code;
            if (code < 0) {
                preset.label = L"特殊索引 " + std::to_wstring(code) +
                    L"（需当前楼层支持）";
            } else {
                preset.label = L"地图索引 " + std::to_wstring(code) +
                    L"（房间编号）";
            }
            result.push_back(std::move(preset));
        }
        return result;
    }();
    return presets;
}

bool ParseEnemySpawnParameters(std::wstring text, int& type, int& variant,
                               int& subtype, int& count) {
    for (wchar_t& ch : text) {
        if (ch == L',' || ch == L'，' || ch == L';' || ch == L'；') ch = L' ';
    }
    std::wistringstream stream(text);
    if (!(stream >> type >> variant >> subtype >> count) || type <= 0 || type > 1000 ||
        variant < 0 || variant > 1000 || subtype < 0 || subtype > 10000 ||
        count < 1 || count > 16) {
        return false;
    }
    return true;
}

} // namespace isaac_lens::controller::room
