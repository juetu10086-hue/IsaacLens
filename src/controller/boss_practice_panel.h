#pragma once

#include <Windows.h>
#include <filesystem>

namespace isaac_lens::controller::boss_practice_panel {

void Show(HWND owner, const std::filesystem::path& export_root);
bool HandleMessage(MSG& message);

} // namespace isaac_lens::controller::boss_practice_panel
