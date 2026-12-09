#include "ui_page_metadata.h"

namespace isaac_lens::controller::ui {

const wchar_t* PageTitle(PageId page) {
    switch (page) {
    case PageId::overview: return L"局内概览";
    case PageId::library: return L"道具仓库";
    case PageId::recommendations: return L"搭配分析";
    case PageId::modifier: return L"修改控制";
    case PageId::loadouts: return L"配装管理";
    case PageId::history: return L"历史记录";
    case PageId::data: return L"数据中心";
    case PageId::settings: return L"设置";
    case PageId::enemies: return L"怪物图鉴";
    case PageId::pocket: return L"口袋图鉴";
    case PageId::teleport: return L"房间传送";
    case PageId::trinkets: return L"饰品仓库";
    }
    return L"Isaac Lens";
}

const wchar_t* PageSubtitle(PageId page) {
    switch (page) {
    case PageId::overview: return L"当前局、道具、装备与已吞下饰品集中查看";
    case PageId::library: return L"完整中文离线资料 · 右键快捷操作";
    case PageId::recommendations: return L"推荐效果优先，点开道具查看具体组合说明";
    case PageId::modifier: return L"基础掉落 · 玩家状态 · 房间与敌人";
    case PageId::loadouts: return L"保存、比较、按组应用，并随时恢复测试前状态";
    case PageId::history: return L"自动记录局内变化、修改结果与运行诊断";
    case PageId::data: return L"中文维基缓存、图标与数据库完整性";
    case PageId::settings: return L"窗口布局、全局快捷键与连接诊断设置";
    case PageId::enemies: return L"普通怪物、小头目与头目的中文离线档案";
    case PageId::pocket: return L"卡牌、符文、魂石与胶囊的图标、效果和槽位操作";
    case PageId::teleport: return L"按中文目的地传送 · Boss 战斗 / 本层房型 / 离线布局 / 楼层";
    case PageId::trinkets: return L"中文离线资料 · 装备 / 生成 / 吞下 · 普通与金色饰品";
    default: return L"";
    }
}

} // namespace isaac_lens::controller::ui
