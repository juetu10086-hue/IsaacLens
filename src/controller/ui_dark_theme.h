#pragma once

#include <Windows.h>
#include <Uxtheme.h>
#include <dwmapi.h>

#include <initializer_list>

#include "ui_types.h"

#pragma comment(lib, "Dwmapi.lib")
#pragma comment(lib, "Uxtheme.lib")

namespace isaac_lens::controller::ui::dark {

namespace detail {

struct RtlOsVersionInfoExW {
    ULONG os_version_info_size;
    ULONG major_version;
    ULONG minor_version;
    ULONG build_number;
    ULONG platform_id;
    WCHAR csd_version[128];
    USHORT service_pack_major;
    USHORT service_pack_minor;
    USHORT suite_mask;
    UCHAR product_type;
    UCHAR reserved;
};

inline ULONG WindowsBuildNumber() noexcept {
    static const ULONG cached_build = []() noexcept -> ULONG {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return 0;
        using RtlGetVersionFn = LONG(WINAPI*)(RtlOsVersionInfoExW*);
        const auto get_version = reinterpret_cast<RtlGetVersionFn>(
            GetProcAddress(ntdll, "RtlGetVersion"));
        if (!get_version) return 0;
        RtlOsVersionInfoExW info{};
        info.os_version_info_size = sizeof(info);
        return get_version(&info) == 0 ? info.build_number : 0;
    }();
    return cached_build;
}

struct UxThemeDarkApi {
    using SetPreferredAppModeFn = int(WINAPI*)(int);
    using AllowDarkModeForWindowFn = BOOL(WINAPI*)(HWND, BOOL);
    using FlushMenuThemesFn = void(WINAPI*)();

    SetPreferredAppModeFn set_preferred_app_mode = nullptr;
    AllowDarkModeForWindowFn allow_dark_window = nullptr;
    FlushMenuThemesFn flush_menu_themes = nullptr;

    UxThemeDarkApi() noexcept {
        if (WindowsBuildNumber() < 17763) return;
        const HMODULE uxtheme = LoadLibraryExW(
            L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!uxtheme) return;
        allow_dark_window = reinterpret_cast<AllowDarkModeForWindowFn>(
            GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
        set_preferred_app_mode = reinterpret_cast<SetPreferredAppModeFn>(
            GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
        flush_menu_themes = reinterpret_cast<FlushMenuThemesFn>(
            GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
    }
};

inline const UxThemeDarkApi& DarkApi() noexcept {
    static const UxThemeDarkApi api{};
    return api;
}

} // namespace detail

// 强制进程启用原生暗色主题（即使 Windows 系统本身处于亮色模式，滚动条与系统菜单也保持暗色）
inline void EnableProcessDarkMode() noexcept {
    const auto& api = detail::DarkApi();
    if (api.set_preferred_app_mode) {
        // 1903+ (Build 18362+) 中 2 = ForceDark；1809 (Build 17763) 中 1 = TRUE
        api.set_preferred_app_mode(detail::WindowsBuildNumber() >= 18362 ? 2 : 1);
    }
    if (api.flush_menu_themes) {
        api.flush_menu_themes();
    }
}

// 为单个控件或窗口开启原生暗色滚动条/边框渲染
inline void AllowDarkWindow(HWND hwnd,
                            const wchar_t* theme_name = L"DarkMode_Explorer") noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    if (const auto& api = detail::DarkApi(); api.allow_dark_window) {
        api.allow_dark_window(hwnd, TRUE);
    }
    if (theme_name) {
        SetWindowTheme(hwnd, theme_name, nullptr);
    }
}

// 统一设置顶层窗口的暗色标题栏、暗色边框与暗色滚动条（彻底消除 Win10/11 亮灰白边）
inline void ApplyDarkTopLevelFrame(HWND hwnd,
                                   COLORREF caption = RGB(24, 19, 18),
                                   COLORREF border = RGB(75, 55, 46)) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    AllowDarkWindow(hwnd);
    const BOOL dark = TRUE;
    if (FAILED(DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/,
                                     &dark, sizeof(dark)))) {
        DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
    }
    // Windows 11 Build 22000+ 支持精确指定标题栏底色与 1px 窗口外边框色
    DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof(border));
}

// 零白闪显示窗口：预先设置 DWM 暗色标题栏与边框属性，显示后立即同步完成全子树与非客户区首帧绘制
inline void ShowWindowZeroFlash(HWND hwnd, int show_cmd) noexcept {
    if (!hwnd || !IsWindow(hwnd)) return;
    ApplyDarkTopLevelFrame(hwnd);
    if (show_cmd == SW_HIDE) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    ShowWindow(hwnd, show_cmd);
    RedrawWindow(hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME | RDW_UPDATENOW);
}

// 判断子控件是否位于主窗口当前可见的暗色分组面板内部，用于精确匹配面板底色
inline bool IsControlInsideVisibleGroup(HWND parent, HWND control) noexcept {
    if (!parent || !control || !IsWindow(parent) || !IsWindow(control)) return false;
    RECT child_rect{};
    if (!GetWindowRect(control, &child_rect)) return false;
    const POINT center{
        (child_rect.left + child_rect.right) / 2,
        (child_rect.top + child_rect.bottom) / 2,
    };
    for (int group_id : {id_nav_group, id_search_group, id_owned_group, id_info_group,
                         id_rec_group, id_log_group, id_modifier_items_group,
                         id_modifier_values_group, id_room_group, id_enemy_group,
                         id_pocket_group}) {
        const HWND group = GetDlgItem(parent, group_id);
        if (!group || group == control ||
            (GetWindowLongPtrW(group, GWL_STYLE) & WS_VISIBLE) == 0) continue;
        RECT group_rect{};
        if (GetWindowRect(group, &group_rect) && PtInRect(&group_rect, center)) {
            return true;
        }
    }
    return false;
}

} // namespace isaac_lens::controller::ui::dark
