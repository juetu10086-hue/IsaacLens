#include "ui_draw_router.h"

#include <CommCtrl.h>

#include <initializer_list>

#include "ui_types.h"
#include "ui_control_routing.h"
#include "ui_paint_buffer.h"
#include "ui_image_pipeline.h"

namespace isaac_lens::controller::ui_draw {
namespace {

using DrawCallback = std::function<void(const DRAWITEMSTRUCT&)>;

constexpr UINT_PTR kOwnerDrawBufferSubclass = 0x494C4255;

LRESULT CALLBACK OwnerDrawBufferProc(HWND control, UINT message, WPARAM w_param,
                                     LPARAM l_param, UINT_PTR subclass_id, DWORD_PTR) {
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY)
        RemoveWindowSubclass(control, OwnerDrawBufferProc, subclass_id);
    return DefSubclassProc(control, message, w_param, l_param);
}

BOOL CALLBACK InstallDirectOwnerDrawBuffer(HWND control, LPARAM parent_param) {
    // EnumChildWindows includes descendants, but nested panels own their paint
    // contracts and must not inherit the main window's erase suppression.
    if (GetParent(control) != reinterpret_cast<HWND>(parent_param)) return TRUE;
    wchar_t class_name[32]{};
    if (!GetClassNameW(control, class_name, 32)) return TRUE;
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(control, GWL_STYLE));
    const bool owner_button = lstrcmpiW(class_name, L"BUTTON") == 0 &&
        (style & BS_TYPEMASK) == BS_OWNERDRAW;
    const bool owner_static = lstrcmpiW(class_name, L"STATIC") == 0 &&
        (style & SS_TYPEMASK) == SS_OWNERDRAW;
    if (owner_button || owner_static)
        SetWindowSubclass(control, OwnerDrawBufferProc, kOwnerDrawBufferSubclass, 0);
    return TRUE;
}

class SavedDc {
public:
    explicit SavedDc(HDC dc) : dc_(dc), saved_(dc ? SaveDC(dc) : 0) {}
    ~SavedDc() { if (saved_ != 0) RestoreDC(dc_, saved_); }

    SavedDc(const SavedDc&) = delete;
    SavedDc& operator=(const SavedDc&) = delete;

    [[nodiscard]] bool Valid() const noexcept { return saved_ != 0; }

private:
    HDC dc_;
    int saved_;
};

const DrawCallback* FindDrawCallback(const DRAWITEMSTRUCT& item, Context& context) {
    if (item.CtlType == ODT_BUTTON) {
        return &context.draw_button;
    }
    if (item.CtlType == ODT_STATIC && context.is_status_control &&
        context.is_status_control(item.CtlID)) {
        return &context.draw_status_card;
    }
    if (item.CtlType == ODT_STATIC &&
        item.CtlID >= id_modifier_row_label_base &&
        item.CtlID < id_modifier_row_label_base + static_cast<int>(kModifierRowCount)) {
        return &context.draw_modifier_row_label;
    }
    if (item.CtlType == ODT_STATIC && item.CtlID == id_item_header) {
        return &context.draw_item_detail_header;
    }
    if (item.CtlType == ODT_STATIC && item.CtlID == id_page_message) {
        return &context.draw_page_message;
    }
    if (item.CtlType == ODT_LISTBOX &&
        (item.CtlID == id_search_results || item.CtlID == id_owned_items ||
         item.CtlID == id_recommendations)) {
        return &context.draw_themed_list_item;
    }
    if (item.CtlType == ODT_STATIC && item.CtlID == id_page_title) {
        return &context.draw_page_title;
    }
    if (item.CtlType == ODT_STATIC && item.CtlID == id_enemy_detail) {
        return &context.draw_enemy_detail;
    }
    if (item.CtlType == ODT_LISTBOX && item.CtlID == id_enemy_list) {
        return &context.draw_enemy_list_item;
    }
    if (item.CtlType == ODT_LISTBOX && item.CtlID == id_pocket_list) {
        return &context.draw_pocket_list_item;
    }
    if (item.CtlType == ODT_STATIC && item.CtlID == id_pickup_preview) {
        return &context.draw_pickup_preview;
    }
    if (item.CtlType == ODT_LISTBOX &&
        (item.CtlID == id_log || item.CtlID == id_history_list ||
         item.CtlID == id_game_event_list)) {
        return &context.draw_log_item;
    }
    return nullptr;
}

void CopyDrawingState(HDC target, HDC buffer, const RECT& bounds) {
    // A new compatible DC does not inherit the target's font or text settings.
    for (UINT kind : {OBJ_FONT, OBJ_BRUSH, OBJ_PEN}) {
        if (HGDIOBJ object = GetCurrentObject(target, kind)) SelectObject(buffer, object);
    }
    SetTextColor(buffer, GetTextColor(target));
    SetDCBrushColor(buffer, GetDCBrushColor(target));
    SetDCPenColor(buffer, GetDCPenColor(target));
    SetBkColor(buffer, GetBkColor(target));
    SetBkMode(buffer, GetBkMode(target));
    SetTextAlign(buffer, GetTextAlign(target));
    SetROP2(buffer, GetROP2(target));
    SetPolyFillMode(buffer, GetPolyFillMode(target));
    SetStretchBltMode(buffer, GetStretchBltMode(target));
    POINT current_position{};
    if (GetCurrentPositionEx(target, &current_position))
        MoveToEx(buffer, current_position.x, current_position.y, nullptr);
    POINT brush_origin{};
    if (GetBrushOrgEx(target, &brush_origin))
        SetBrushOrgEx(buffer, brush_origin.x - bounds.left,
                      brush_origin.y - bounds.top, nullptr);
}

void DrawItem(const DRAWITEMSTRUCT& item, const DrawCallback& draw, Context& context) {
    ui::ImagePaintScope image_target(item.hwndItem, &item.rcItem);
    SavedDc destination_state(item.hDC);
    const HBRUSH background = context.prepare_background
        ? context.prepare_background(item) : nullptr;
    const auto draw_direct = [&] {
        if (item.hDC && background) FillRect(item.hDC, &item.rcItem, background);
        draw(item);
    };
    const int width = item.rcItem.right - item.rcItem.left;
    const int height = item.rcItem.bottom - item.rcItem.top;
    // Native owner-draw DCs use pixel coordinates. Do not change semantics for
    // an unusual caller supplying a transformed/mapped DC.
    if (!destination_state.Valid() || !item.hDC || width <= 0 || height <= 0 || GetMapMode(item.hDC) != MM_TEXT ||
        GetGraphicsMode(item.hDC) != GM_COMPATIBLE || GetLayout(item.hDC) != 0) {
        draw_direct();
        return;
    }
    IntersectClipRect(item.hDC, item.rcItem.left, item.rcItem.top,
                      item.rcItem.right, item.rcItem.bottom);
    ui::paint::Buffer buffer(item.hDC, width, height);
    HDC memory_dc = buffer.Get();
    if (!memory_dc || !SetViewportOrgEx(memory_dc, -item.rcItem.left,
                                      -item.rcItem.top, nullptr)) {
        draw_direct();
        return;
    }
    CopyDrawingState(item.hDC, memory_dc, item.rcItem);
    IntersectClipRect(memory_dc, item.rcItem.left, item.rcItem.top,
                      item.rcItem.right, item.rcItem.bottom);
    const bool prepared = background
        ? FillRect(memory_dc, &item.rcItem, background) != 0
        : BitBlt(memory_dc, item.rcItem.left, item.rcItem.top, width, height,
                 item.hDC, item.rcItem.left, item.rcItem.top, SRCCOPY) != FALSE;
    if (!prepared) {
        draw_direct();
        return;
    }
    DRAWITEMSTRUCT buffered_item = item;
    buffered_item.hDC = memory_dc;
    {
        // A painter may change its clip or origin. Restore the buffer's pixel
        // mapping before copying it, as well as restoring the destination DC.
        SavedDc buffer_state(memory_dc);
        if (!buffer_state.Valid()) {
            draw_direct();
            return;
        }
        draw(buffered_item);
    }
    if (item.CtlType == ODT_BUTTON && item.hwndItem != nullptr &&
        ui::IsGroupControl(item.CtlID)) {
        // 移除 WS_EX_COMPOSITED 后，分组底板在提交像素前显式抠除其内部所有可见子控件区域，避免覆盖内部控件产生闪烁
        if (const HWND parent = GetParent(item.hwndItem); parent != nullptr) {
            for (HWND sibling = GetWindow(parent, GW_CHILD);
                 sibling != nullptr;
                 sibling = GetWindow(sibling, GW_HWNDNEXT)) {
                if (sibling == item.hwndItem ||
                    (GetWindowLongPtrW(sibling, GWL_STYLE) & WS_VISIBLE) == 0) continue;
                if (ui::IsGroupControl(static_cast<UINT>(GetDlgCtrlID(sibling)))) continue;
                RECT sibling_rect{};
                if (GetWindowRect(sibling, &sibling_rect)) {
                    MapWindowPoints(HWND_DESKTOP, item.hwndItem,
                                    reinterpret_cast<POINT*>(&sibling_rect), 2);
                    ExcludeClipRect(item.hDC, sibling_rect.left, sibling_rect.top,
                                    sibling_rect.right, sibling_rect.bottom);
                }
            }
        }
    }
    if (!BitBlt(item.hDC, item.rcItem.left, item.rcItem.top, width, height,
                memory_dc, item.rcItem.left, item.rcItem.top, SRCCOPY))
        draw_direct();
}

} // namespace

bool Handle(LPARAM l_param, Context& context) {
    const auto* item = reinterpret_cast<const DRAWITEMSTRUCT*>(l_param);
    if (item == nullptr) return false;
    if (const DrawCallback* draw = FindDrawCallback(*item, context)) {
        if (*draw) DrawItem(*item, *draw, context);
        return true;
    }
    return false;
}

void InstallOwnerDrawBuffers(HWND parent) {
    if (parent)
        EnumChildWindows(parent, InstallDirectOwnerDrawBuffer,
                          reinterpret_cast<LPARAM>(parent));
}

} // namespace isaac_lens::controller::ui_draw
