#pragma once
#include <Windows.h>
#include <gdiplus.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
namespace isaac_lens::controller::room_editor {
struct Asset { std::wstring name,category,note; int type=5,variant=10,subtype=1; Gdiplus::Image* image=nullptr; };
void Show(HWND owner,const std::filesystem::path& root,std::vector<Asset> assets);
bool HandleMessage(MSG& message);
bool CanClose();
void Close() noexcept;
}
