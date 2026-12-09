#pragma once

#include <Windows.h>
#include <Richedit.h>

#include <string>
#include <optional>
#include <vector>

#include "ui_types.h"

namespace isaac_lens::controller::detail {

// Drop the presentation cache after font/DPI changes or control destruction.
// The next render reapplies the foreground and keyword styles after WM_SETTEXT.
void InvalidateRender(HWND edit);

// Supplied only by the item library's structured partner records, not by
// parsing arbitrary source text or URLs.
// Renderers style RichEdit's canonical text, never raw CRLF source offsets.
struct ItemLink {
    int item_id = 0;
    std::wstring label;
    bool operator==(const ItemLink&) const = default;
};

void RenderItem(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                DetailTab tab, COLORREF field_color, COLORREF text_color,
                const std::vector<ItemLink>& links = {});

[[nodiscard]] std::optional<int> LinkItemId(HWND edit, const CHARRANGE& range);

void RenderEnemy(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                 COLORREF field_color, COLORREF text_color);

void RenderPocket(HWND edit, HMODULE rich_edit_module, const std::wstring& text,
                  COLORREF field_color, COLORREF text_color);

} // namespace isaac_lens::controller::detail
