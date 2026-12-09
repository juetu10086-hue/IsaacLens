#include "ui_page_controller.h"

#include <algorithm>

#include "ui_control_routing.h"
#include "ui_helpers.h"

namespace isaac_lens::controller::ui_page {
namespace {

RECT PageContentRect(const AppState& app, HWND window) {
    RECT content{};
    GetClientRect(window, &content);
    if (app.page_title == nullptr) return content;
    RECT title{};
    if (!GetWindowRect(app.page_title, &title)) return content;
    MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&title), 2);
    LONG left = title.left;
    for (int panel_id : {id_search_group, id_owned_group, id_rec_group, id_log_group,
                         id_modifier_items_group, id_modifier_values_group,
                         id_room_group, id_enemy_group, id_pocket_group}) {
        const HWND panel = GetDlgItem(window, panel_id);
        if (panel == nullptr || (GetWindowLongPtrW(panel, GWL_STYLE) & WS_VISIBLE) == 0) continue;
        RECT panel_rc{};
        if (GetWindowRect(panel, &panel_rc)) {
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&panel_rc), 2);
            if (panel_rc.left >= 0 && panel_rc.left < left) left = panel_rc.left;
        }
    }
    for (HWND panel : {app.trinket_panel, app.teleport_panel}) {
        if (panel == nullptr || (GetWindowLongPtrW(panel, GWL_STYLE) & WS_VISIBLE) == 0) continue;
        RECT panel_rc{};
        if (GetWindowRect(panel, &panel_rc)) {
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<POINT*>(&panel_rc), 2);
            if (panel_rc.left >= 0 && panel_rc.left < left) left = panel_rc.left;
        }
    }
    content.left = (std::max)(content.left, left);
    content.top = (std::max)(content.top, title.top);
    return content;
}

class PagePaintTransaction {
public:
    PagePaintTransaction(AppState& app, HWND window, bool& active, bool initialized) noexcept
        : app_(app), window_(window), active_(active), previous_active_(active),
          initialize_navigation_(!initialized), previous_page_(app.active_page),
          previous_content_(PageContentRect(app, window)) {
        if (!previous_active_) {
            // Mark ownership first: synchronous native messages may reenter
            // layout. A nested transaction must never resume its parent's paint.
            active_ = true;
            suspended_ = ui::SuspendRedrawIfVisible(window_);
        }
    }
    ~PagePaintTransaction() {
        if (!previous_active_) {
            ui::ResumeRedrawIfSuspended(window_, suspended_, false);
            active_ = false;
        }
        // These are BS_OWNERDRAW buttons: their selected appearance comes
        // from app.active_page, not BM_SETCHECK. Only two identities change.
        for (HWND navigation : app_.nav_buttons) {
            if (navigation == nullptr) continue; // NULL invalidates ALL windows.
            PageId page{};
            if (initialize_navigation_ || (ui::NavPageForControl(
                    static_cast<UINT>(GetDlgCtrlID(navigation)), page) &&
                    (page == previous_page_ || page == app_.active_page)))
                InvalidateRect(navigation, nullptr, FALSE);
        }
        if (!previous_active_ && IsWindow(window_)) {
            RECT content = PageContentRect(app_, window_);
            UnionRect(&content, &content, &previous_content_);
            // 移除 WS_EX_COMPOSITED 后，WM_SETREDRAW(FALSE) 期间的子控件失效请求会被系统忽略，
            // 恢复绘制后必须携带 RDW_ALLCHILDREN | RDW_FRAME 一次性标脏内容区内所有可见子控件与暗色边框。
            RedrawWindow(window_, &content, nullptr,
                         RDW_INVALIDATE | RDW_NOERASE | RDW_ALLCHILDREN | RDW_FRAME);
        }
    }
    PagePaintTransaction(const PagePaintTransaction&) = delete;
    PagePaintTransaction& operator=(const PagePaintTransaction&) = delete;

private:
    AppState& app_;
    HWND window_;
    bool& active_;
    bool previous_active_;
    bool initialize_navigation_;
    PageId previous_page_;
    RECT previous_content_;
    bool suspended_ = false;
};

} // namespace

void Activate(AppState& app, HWND window, PageId page, bool& page_initialized,
              bool& layout_batch_active, UINT_PTR focus_search_timer,
              const Hooks& hooks) {
    if (window == nullptr || !IsWindow(window) ||
        (page_initialized && app.active_page == page)) return;
    PagePaintTransaction paint(app, window, layout_batch_active, page_initialized);
    if (focus_search_timer != 0) KillTimer(window, focus_search_timer);
    // A throwing preparation/layout callback must not turn the next attempt
    // into a same-page no-op. The paint transaction still restores its owner.
    page_initialized = false;
    app.active_page = page;
    if (app.portrait_nav != nullptr) {
        const LRESULT count = SendMessageW(app.portrait_nav, CB_GETCOUNT, 0, 0);
        for (LRESULT index = 0; index < count; ++index) {
            if (SendMessageW(app.portrait_nav, CB_GETITEMDATA, index, 0) ==
                static_cast<LRESULT>(page)) {
                if (SendMessageW(app.portrait_nav, CB_GETCURSEL, 0, 0) != index)
                    SendMessageW(app.portrait_nav, CB_SETCURSEL, index, 0);
                break;
            }
        }
    }
    if (hooks.page_title) ui::SetText(app.page_title, hooks.page_title(page));

    if (page == PageId::loadouts) {
        if (hooks.loadouts_page) hooks.loadouts_page();
    } else if (page == PageId::data) {
        if (hooks.data_page) hooks.data_page();
    } else if (page == PageId::enemies) {
        if (hooks.enemies_page) hooks.enemies_page();
    } else if (page == PageId::pocket) {
        if (hooks.pocket_page) hooks.pocket_page();
    } else if (page == PageId::settings) {
        if (hooks.settings_page) hooks.settings_page();
    }
    if (hooks.apply_visibility) hooks.apply_visibility(window);
    if (hooks.layout) hooks.layout(window);
    page_initialized = true;
    if (page == PageId::library && app.search_edit != nullptr && focus_search_timer != 0) {
        SetTimer(window, focus_search_timer, 80, nullptr);
    }
}

} // namespace isaac_lens::controller::ui_page
