#include <Windows.h>
#include "../src/shared/game_build_probe.h"
#include <iostream>
#include <string>
#include <fcntl.h>
#include <io.h>

static void Print(const std::wstring& text) {
    const auto handle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0, written = 0;
    if (GetConsoleMode(handle, &mode)) {
        WriteConsoleW(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    } else {
        const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(),
            static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(static_cast<std::size_t>(count), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
            utf8.data(), count, nullptr, nullptr);
        std::cout << utf8;
    }
}

int wmain(int argc, wchar_t** argv) {
    // stdout redirection must not expand CRLF into CRCRLF.
    _setmode(_fileno(stdout), _O_BINARY);
    const bool interactive = argc == 1;
    Print(L"Isaac Lens 游戏兼容诊断（只读）\r\n"
          L"不启动游戏、不加载代理、不读取存档、不上传数据。\r\n");
    std::wstring path;
    if (interactive) {
        Print(L"请输入 isaac-ng.exe 的完整路径（可粘贴带引号的路径）：\r\n");
        std::getline(std::wcin, path);
    } else if (argc == 2) {
        path = argv[1];
    } else {
        Print(L"用法：IsaacLens.Compatibility.exe 游戏程序路径\r\n");
        return 2;
    }
    if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"')
        path = path.substr(1, path.size() - 2);
    int status = 0;
    try {
        const auto facts = isaac_lens::game_build::ReadImageFacts(path);
        if (!facts.valid) {
            Print(L"文件不是有效 PE，无法读取，或超过 128 MiB 诊断上限。\r\n");
            status = 2;
        } else {
            Print(isaac_lens::game_build::DiagnosticWithEnvironment(path, facts) + L"\r\n");
            if (isaac_lens::game_build::Assess(facts).injection_allowed) {
                Print(L"允许尝试连接不代表修改功能已适配；请以连接后的功能状态为准。\r\n");
            }
        }
    } catch (const std::exception&) {
        Print(L"诊断失败，未对游戏进行任何写入。\r\n");
        status = 2;
    }
    if (interactive) {
        Print(L"按回车关闭。\r\n");
        std::wstring ignored;
        std::getline(std::wcin, ignored);
    }
    return status;
}
