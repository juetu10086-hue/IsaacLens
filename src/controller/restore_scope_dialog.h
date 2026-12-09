#pragma once

#include <Windows.h>
#include <string>

#include "loadout_manager.h"

namespace isaac_lens::controller::loadout {

// 只选择范围，不发送命令。取消/创建失败时保留传入的 scope。
// allowed 可限制页面自身支持的范围（如数值页面不处理道具）。
// 模态消息泵仍可能接收新会话状态，调用者必须在确认后重验 session/player。
bool SelectRestoreScope(HWND owner, const LoadoutSnapshotData& snapshot,
                        RestoreScope& scope,
                        const std::wstring& title = L"选择恢复范围",
                        const RestoreScope& allowed = {});

} // namespace isaac_lens::controller::loadout
