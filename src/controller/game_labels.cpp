#include "game_labels.h"

#include <iomanip>
#include <sstream>

namespace isaac_lens::controller::labels {

std::wstring PlayerType(std::int32_t player_type) {
    switch (player_type) {
    case 0: return L"以撒";
    case 1: return L"抹大拉";
    case 2: return L"该隐";
    case 3: return L"犹大";
    case 4: return L"???";
    case 5: return L"夏娃";
    case 6: return L"参孙";
    case 7: return L"阿撒泻勒";
    case 8: return L"拉撒路";
    case 9: return L"伊甸";
    case 10: return L"游魂";
    case 11: return L"复活的拉撒路";
    case 12: return L"犹大之影";
    case 13: return L"莉莉丝";
    case 14: return L"店主";
    case 15: return L"亚玻伦";
    case 16: return L"遗骸";
    case 17: return L"遗骸之魂";
    case 18: return L"伯大尼";
    case 19: return L"雅各";
    case 20: return L"以扫";
    case 21: return L"堕化以撒";
    case 22: return L"堕化抹大拉";
    case 23: return L"堕化该隐";
    case 24: return L"堕化犹大";
    case 25: return L"堕化???";
    case 26: return L"堕化夏娃";
    case 27: return L"堕化参孙";
    case 28: return L"堕化阿撒泻勒";
    case 29: return L"堕化拉撒路";
    case 30: return L"堕化伊甸";
    case 31: return L"堕化游魂";
    case 32: return L"堕化莉莉丝";
    case 33: return L"堕化店主";
    case 34: return L"堕化亚玻伦";
    case 35: return L"堕化遗骸";
    case 36: return L"堕化伯大尼";
    case 37: return L"堕化雅各";
    case 38: return L"死亡的堕化拉撒路";
    case 39: return L"堕化雅各之魂";
    case 40: return L"堕化遗骸之魂";
    default: return L"未知角色";
    }
}

std::wstring Difficulty(std::int32_t difficulty) {
    switch (difficulty) {
    case 0: return L"普通";
    case 1: return L"困难";
    case 2: return L"贪婪";
    case 3: return L"困难贪婪";
    default: return L"难度 #" + std::to_wstring(difficulty);
    }
}

const wchar_t* WeaponType(int weapon_type) {
    switch (weapon_type) {
    case 1: return L"泪弹";
    case 2: return L"硫磺火";
    case 3: return L"激光";
    case 4: return L"刀";
    case 5: return L"炸弹";
    case 6: return L"火箭";
    case 7: return L"蓄力喷射";
    case 8: return L"悬浮泪弹";
    case 9: return L"科技X";
    case 10: return L"骨头";
    case 11: return L"缺口斧";
    case 12: return L"冰冻泪弹";
    case 13: return L"灵魂之剑";
    case 14: return L"胎儿";
    case 15: return L"脐带鞭";
    case 16: return L"特殊武器";
    default: return L"未知攻击";
    }
}

std::wstring WeaponMask(std::uint32_t mask) {
    std::wstring result;
    for (int weapon_type = 1; weapon_type <= 16; ++weapon_type) {
        if ((mask & (1u << static_cast<unsigned int>(weapon_type - 1))) == 0) continue;
        if (!result.empty()) result += L"+";
        result += WeaponType(weapon_type);
    }
    return result.empty() ? L"未识别" : result;
}

std::wstring RunTime(std::uint32_t frame_count) {
    const std::uint32_t total_seconds = frame_count / 30u;
    const std::uint32_t hours = total_seconds / 3600u;
    const std::uint32_t minutes = (total_seconds / 60u) % 60u;
    const std::uint32_t seconds = total_seconds % 60u;
    std::wostringstream text;
    if (hours != 0) text << hours << L":" << std::setw(2) << std::setfill(L'0');
    text << minutes << L":" << std::setw(2) << std::setfill(L'0') << seconds;
    return text.str();
}

} // namespace isaac_lens::controller::labels
