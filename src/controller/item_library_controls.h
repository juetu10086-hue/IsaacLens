#pragma once

#include <Windows.h>

#include <vector>
#include <array>
#include <span>

#include "search.h"
#include "ui_context.h"

namespace isaac_lens::controller::item_library_controls {

void CreateSearchFilterControls(AppState& app, HWND window, UINT dpi,
                                HFONT body_font, HFONT small_font);

// Applies the same dark popup selector used by the item-library filters.
// The popup keeps the native combo's selection and notification behavior.
void InstallDarkPopupCombo(HWND combo, UINT_PTR subclass_id);

// 为道具详情头部卡片安装直达胶囊按钮交互（+ 给予 / + 清单 / ☆ 收藏）
void InstallItemHeaderActions(HWND header, AppState* app);

// Shared native dropdown for the offline ability AND/OR selector.
void FillAbilityMatchCombo(HWND combo, bool match_all, UINT dpi, HFONT font);

void DrawDarkPopupMenuItem(const DRAWITEMSTRUCT& item);
void MeasureDarkPopupMenuItem(MEASUREITEMSTRUCT& item);

struct PopupAction {
    UINT command;
    const wchar_t* label;
    bool enabled = true;
    bool checked = false;
};

// Labels must outlive the returned menu. The caller owns DestroyMenu.
// Text is also stored as a menu string for native accessibility/mnemonics.
[[nodiscard]] HMENU CreateDarkActionMenu(std::span<const PopupAction> actions);
[[nodiscard]] std::array<PopupAction, 4> DetailPopupActions(const AppState& app);
void ShowDetailActions(AppState& app);

search::FilterOptions ReadFilterOptions(const AppState& app);
int ReadSortMode(const AppState& app);

int SelectedItemId(const AppState& app,
                   const std::vector<int>& search_result_ids,
                   HWND list);

} // namespace isaac_lens::controller::item_library_controls
