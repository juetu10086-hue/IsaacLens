#include "trinket_library_panel.h"

#include "ui_alpha_blit.h"
#include <CommCtrl.h>
#include <Richedit.h>
#include <Shellapi.h>
#include <Uxtheme.h>
#include <Windowsx.h>
#include <algorithm>
#include <array>
#include <memory>
#include <unordered_map>
#include <utility>
#include "item_library_controls.h"
#include "ui_helpers.h"
#include "ui_control_style.h"
#include "ui_paint_buffer.h"
#include "command_messages.h"
#include "detail_renderer.h"
#include "ui_image_pipeline.h"
#include "ui_action_presentation.h"

namespace isaac_lens::controller::trinket_panel {
namespace {
namespace detail_view = isaac_lens::controller::detail;
constexpr wchar_t kClass[] = L"IsaacLens.TrinketWarehouse";
constexpr UINT kData = WM_APP + 161, kDpi = WM_APP + 162;
enum Id { search = 1, filter, sort, list, count, header, detail,
    variant, hint, status, tab0 = 30 };
constexpr COLORREF kBackground = RGB(24,19,18), kField = RGB(27,23,22);
constexpr COLORREF kText = RGB(246,235,214), kMuted = RGB(190,161,126);
constexpr COLORREF kSelected = RGB(69,50,41);
struct Panel {
    HWND window = nullptr;
    std::array<HWND, 35> controls{};
    const trinkets::Catalog* catalog = nullptr;
    Callbacks callbacks;
    HFONT body = nullptr, small_font = nullptr, heading = nullptr;
    HMODULE rich_edit_module = nullptr;
    HBRUSH field = CreateSolidBrush(kField), background = CreateSolidBrush(kBackground);
    UINT dpi = 96;
    int selected = 0, tab = 0;
    std::wstring load_error;
    bool rebuilding = false, search_dirty = false, status_error = false;
    bool list_ready = false;
    bool hint_initialized = false;
    int hover_pill = -1;
    ULONGLONG search_due = 0;
    struct Pending {
        std::uint64_t session = 0, run = 0;
        std::uint32_t player = 0;
        int id = 0, action = 0;
        ULONGLONG since = 0;
        std::wstring name;
    };
    std::unordered_map<std::uint64_t, Pending> pending_requests;
    ViewState last;
    std::unordered_map<int, Gdiplus::Image*> images;
    ~Panel() {
        DeleteObject(body); DeleteObject(small_font); DeleteObject(heading);
        DeleteObject(field); DeleteObject(background);
    }
    int S(int value) const { return MulDiv(value, dpi, 96); }
    HWND C(int id) const { return controls[id]; }
    ViewState State() const { return callbacks.read ? callbacks.read() : ViewState{}; }
};
Panel* Get(HWND window) { return reinterpret_cast<Panel*>(GetWindowLongPtrW(window, GWLP_USERDATA)); }
std::wstring Read(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1); text.resize(length); return text;
}
int Selection(HWND control) { return static_cast<int>(SendMessageW(control, CB_GETCURSEL, 0, 0)); }
void Status(Panel& p, const std::wstring& message, bool error = false) {
    p.status_error = error; ui::SetText(p.C(status), message);
}
void WarmImage(Panel& p, int id) {
    if (!p.catalog || !p.callbacks.image || p.images.contains(id)) return;
    if (const auto* entry = p.catalog->Find(id)) {
        // nullptr can mean queued, not missing. Never pin it in this borrowed
        // cache: the ready notification will repaint and retry by stable ID.
        if (auto* image = p.callbacks.image(*entry)) p.images.emplace(id, image);
    }
}
void UpdateDetail(Panel& p) {
    if (!p.catalog) return;
    ui::ImagePaintScope image_target(p.C(header));
    WarmImage(p, p.selected); // Selection-time work, never in WM_PAINT / WM_DRAWITEM.
    // RichEdit resets character formatting when text/fonts are replaced.
    // Use the item warehouse renderer so body text stays light on dark and
    // important words use the same semantic highlight colors.
    detail_view::RenderItem(p.C(detail), p.rich_edit_module,
        p.catalog->Entries().empty() && !p.load_error.empty()
            ? L"饰品资料读取失败\r\n\r\n" + p.load_error +
                L"\r\n\r\n请使用完整发布包，并点击“刷新游戏”重试。离线浏览不需要连接代理。"
            : p.catalog->Details(p.selected, p.tab),
        static_cast<DetailTab>(p.tab), kField, kText);
    InvalidateRect(p.C(header), nullptr, FALSE);
}
void VisitSelection(Panel& p) {
    if (p.catalog && p.catalog->Find(p.selected) && p.callbacks.visit)
        p.callbacks.visit(p.selected);
}
void Rebuild(Panel& p, bool record_visit = false) {
    if (!p.catalog) return;
    // Do not filter on an unfinished Chinese IME composition. Keep the old
    // list/details until the committed query is ready.
    if (ui::IsImeComposing(p.C(search))) {
        p.search_dirty = true;
        p.search_due = GetTickCount64() + 150;
        return;
    }
    p.search_dirty = false;
    const auto state = p.State();
    const auto ids = p.catalog->Search(Read(p.C(search)), Selection(p.C(filter)) == 1,
        state.slots_valid ? state.slot_zero : 0, state.slots_valid ? state.slot_one : 0,
        Selection(p.C(sort)) == 1);
    std::vector<ui::StableListRow> rows;
    rows.reserve(ids.size());
    for (int id : ids) rows.push_back({p.catalog->Find(id)->name, id});
    p.rebuilding = true;
    const auto result = ui::ApplyStableListRowsChecked(p.C(list), rows);
    p.list_ready = result != ui::StableListUpdate::failed;
    if (!p.list_ready) {
        p.rebuilding = false;
        // No timer retry loop under memory pressure. A new query, filter or
        // explicit right-click can retry; failed rows must never send commands.
        ui::SetText(p.C(count), L"列表未更新");
        Status(p, L"饰品列表未更新，请重新搜索或切换筛选。", true);
        return;
    }
    LRESULT row = ui::FindStableListRow(p.C(list), p.selected);
    if (row == LB_ERR && !ids.empty()) row = 0;
    if (row != SendMessageW(p.C(list), LB_GETCURSEL, 0, 0))
        SendMessageW(p.C(list), LB_SETCURSEL, row, 0);
    const int selected = row == LB_ERR ? 0 : static_cast<int>(SendMessageW(p.C(list), LB_GETITEMDATA, row, 0));
    const bool changed = selected != p.selected;
    p.selected = selected;
    p.rebuilding = false;
    ui::SetText(p.C(count), p.catalog->Entries().empty() && !p.load_error.empty()
        ? L"饰品资料读取失败"
        : std::to_wstring(ids.size()) + L" / " + std::to_wstring(p.catalog->Entries().size()) + L" 种饰品");
    if (changed || !p.selected) UpdateDetail(p);
    if (record_visit) VisitSelection(p);
}
OperationAvailability Availability(const Panel& p, const ViewState& s,
                                   trinket_actions::Action action) {
    return EvaluateOperation(s, action, p.list_ready && p.catalog && p.catalog->Find(p.selected), !p.pending_requests.empty());
}
void Refresh(Panel& p) {
    const auto s = p.State();
    if (s.visuals_deferred) return;
    if (p.pending_requests.empty() && p.hint_initialized && s == p.last &&
        !(p.catalog && p.catalog->Entries().empty() && !p.load_error.empty())) {
        return;
    }
    bool changed = false, expired = false;
    for (auto it = p.pending_requests.begin(); it != p.pending_requests.end();) {
        const auto& pending = it->second;
        if (!s.connected || s.session != pending.session || s.run_generation != pending.run) {
            changed = true; it = p.pending_requests.erase(it);
        } else if (GetTickCount64() - pending.since > 30000) {
            expired = true; it = p.pending_requests.erase(it);
        } else ++it;
    }
    if (changed) Status(p, L"连接或局次已变化；请核对游戏中的饰品效果。", true);
    else if (expired) Status(p, L"结果未确认；请查看游戏，不要重复吞下。", true);
    if (Selection(p.C(filter)) == 1 && (s.slot_zero != p.last.slot_zero ||
        s.slot_one != p.last.slot_one || s.slots_valid != p.last.slots_valid || s.player != p.last.player)) Rebuild(p);
    const bool header_pills_dirty = !p.hint_initialized ||
        s.connected != p.last.connected || s.active != p.last.active ||
        s.advanced != p.last.advanced || s.writable != p.last.writable ||
        s.commands_stopped != p.last.commands_stopped || s.slots_valid != p.last.slots_valid ||
        s.slot_zero != p.last.slot_zero || s.slot_one != p.last.slot_one ||
        s.capacity != p.last.capacity || s.capabilities != p.last.capabilities;
    p.last = s;
    p.hint_initialized = true;
    if (header_pills_dirty && p.C(header) != nullptr) {
        InvalidateRect(p.C(header), nullptr, FALSE);
    }
    if (p.catalog && p.catalog->Entries().empty() && !p.load_error.empty()) {
        ui::SetText(p.C(hint), L"饰品离线资料尚未载入；其他图鉴仍可浏览。");
        return;
    }
    const int occupied = (s.slot_zero != 0 ? 1 : 0) + (s.slot_one != 0 ? 1 : 0);
    std::wstring message;
    const auto availability = Availability(p, s, trinket_actions::Action::spawn);
    if (!availability.allowed) message = availability.reason;
    else if (s.slots_valid) message = L"玩家 " + std::to_wstring(s.player + 1) + L" · 饰品槽 " +
        std::to_wstring(occupied) + L" / " + std::to_wstring(s.capacity) +
        (occupied >= s.capacity ? L" · 槽满时仍可吞下或生成" : L" · 可装备到空槽");
    else message = L"玩家 " + std::to_wstring(s.player + 1) + L" · 槽位尚未同步，可生成或吞下";
    if (!p.pending_requests.empty()) message += L" · 待确认 " + std::to_wstring(p.pending_requests.size()) + L" 项";
    ui::SetText(p.C(hint), message);
}
void Execute(Panel& p, trinket_actions::Action action) {
    const auto s = p.State();
    const auto availability = Availability(p, s, action);
    if (!availability.allowed || !p.callbacks.send) {
        Status(p, availability.allowed ? L"饰品操作尚未初始化，请重新打开程序。"
            : availability.reason, true);
        Refresh(p); return;
    }
    const auto* entry = p.catalog->Find(p.selected);
    if (!entry) return;
    const int id = entry->id | (Selection(p.C(variant)) == 1 ? kTrinketGoldenFlag : 0);
    const auto name = entry->name;
    const wchar_t* title = action == trinket_actions::Action::smelt ? L"吞下饰品" :
        action == trinket_actions::Action::equip ? L"装备饰品" : L"脚边生成";
    // A menu click is the user's action; no second modal confirmation.
    // Revalidate just before sending, including a player change while the
    // native popup's nested message loop was running.
    const auto current = p.State();
    if (current.session != s.session || current.player != s.player || current.run_generation != s.run_generation ||
        !Availability(p, current, action).allowed) {
        Status(p, L"目标、连接或槽位已变化，请重新右键操作。", true); Refresh(p); return;
    }
    std::wstring error;
    std::uint64_t request = 0;
    if (!p.callbacks.send(action, id, s.player, s.session, error, &request)) {
        Status(p, L"未发送：" + error, true); Refresh(p); return;
    }
    p.pending_requests.emplace(request, Panel::Pending{s.session, s.run_generation, s.player,
        id, static_cast<int>(action), GetTickCount64(), name});
    if (p.callbacks.log) p.callbacks.log(std::wstring(title) + L"：" + name + L"，玩家 " +
        std::to_wstring(s.player + 1) + L"，等待游戏确认。" );
    Status(p, name + L" · 已接收，按顺序执行。"); Refresh(p);
}
void Layout(Panel& p) {
    RECT r{}; GetClientRect(p.window, &r);
    const int w = r.right, h = r.bottom, gap = p.S(10);
    const bool compact = h < p.S(430);
    const int button = p.S(compact ? 28 : 32);
    const bool stack = w < p.S(720) && h >= p.S(750);
    const int left = stack ? w : std::clamp(w * 36 / 100, p.S(180), p.S(390));
    const auto move = [&](int id, int x, int y, int width, int height) {
        ui::MoveWindowIfChanged(p.C(id), x, y, std::max(1,width), std::max(1,height), TRUE);
    };
    move(search, 0, 0, left, button);
    move(filter, 0, button + p.S(6), (left-gap)/2, p.S(250));
    move(sort, (left+gap)/2, button + p.S(6), (left-gap)/2, p.S(250));
    move(variant, 0, 2*button+p.S(12), left, p.S(200));
    const int list_top = 3*button + p.S(18), list_height = stack ? p.S(210) : h-list_top-p.S(28);
    move(list, 0, list_top, left, list_height);
    move(count, 0, list_top+list_height+p.S(3), left, p.S(23));
    const int x = stack ? 0 : left+gap, y = stack ? list_top+list_height+p.S(36) : 0;
    const int right = w-x, preview = p.S(compact ? 48 : stack ? 76 : 84);
    move(header, x, y, right, preview);
    const int tabs_top = y+preview+p.S(5), tab_width = (right-3*p.S(4))/4;
    for (int i=0;i<4;++i) move(tab0+i, x+i*(tab_width+p.S(4)), tabs_top, tab_width, button);
    // No action rail: all reclaimed space belongs to the description. Only
    // short connection/result text remains below, not another button group.
    const int footer = h-p.S(compact ? 70 : 80), detail_top = tabs_top+button+p.S(8);
    move(detail, x, detail_top, right, footer-detail_top-p.S(8));
    move(hint, x, footer, right, p.S(compact ? 28 : 32));
    move(status, x, footer+p.S(compact ? 30 : 36), right, p.S(compact ? 34 : 38));
}
void Fonts(Panel& p) {
    p.dpi = GetDpiForWindow(p.window); if (!p.dpi) p.dpi = 96;
    const auto old_body = p.body, old_small = p.small_font, old_heading = p.heading;
    const auto font = [&](int size, int weight) { return CreateFontW(-p.S(size),0,0,0,weight,
        FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI"); };
    p.body = font(14, FW_NORMAL); p.small_font = font(12, FW_NORMAL); p.heading = font(19,FW_SEMIBOLD);
    for (HWND c : p.controls) if (c) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(p.body), TRUE);
    for (int id : {hint,status,count}) SendMessageW(p.C(id), WM_SETFONT, reinterpret_cast<WPARAM>(p.small_font), TRUE);
    SendMessageW(p.C(list), LB_SETITEMHEIGHT,0,p.S(59));
    for (int id : {filter,sort,variant}) { SendMessageW(p.C(id),CB_SETITEMHEIGHT,static_cast<WPARAM>(-1),p.S(27));
        item_library_controls::InstallDarkPopupCombo(p.C(id), 500+id); }
    DeleteObject(old_body); DeleteObject(old_small); DeleteObject(old_heading);
    detail_view::InvalidateRender(p.C(detail));
    if (p.catalog) UpdateDetail(p);
    else detail_view::RenderItem(p.C(detail), p.rich_edit_module, L"离线资料正在载入…",
        DetailTab::effects, kField, kText);
    Layout(p);
}
void Image(Panel& p, HDC dc, int id, const RECT& area) {
    WarmImage(p, id); // Enqueue/cache lookup only; no filesystem work.
    const auto it = p.images.find(id);
    if (it == p.images.end() || !it->second) return;
    auto* image = it->second;
    if (!image->GetWidth() || !image->GetHeight()) return;
    ui::DrawImageAlphaFit(dc, image, area, true);
}
void Text(HDC dc, HFONT font, COLORREF color, const std::wstring& text, RECT r, UINT flags) {
    const auto old = SelectObject(dc,font); SetTextColor(dc,color); SetBkMode(dc,TRANSPARENT);
    DrawTextW(dc,text.c_str(),static_cast<int>(text.size()),&r,flags|DT_NOPREFIX); SelectObject(dc,old);
}
void Draw(Panel& p, const DRAWITEMSTRUCT& item) {
    ui::ImagePaintScope image_target(item.hwndItem, &item.rcItem);
    if (item.itemID == static_cast<UINT>(-1) && item.CtlID == list) return;
    const int w=item.rcItem.right-item.rcItem.left,h=item.rcItem.bottom-item.rcItem.top;
    if(w<=0||h<=0)return;
    ui::paint::Buffer buffer(item.hDC,w,h);
    const HDC dc = buffer.Get();
    if(!dc)return;
    RECT r{0,0,w,h};
    const bool selected = (item.itemState&ODS_SELECTED)!=0;
    const auto stock_bg = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, item.CtlID==list ? selected?kSelected:kField :
        item.CtlID>=tab0 && item.CtlID<tab0+4 && p.tab==static_cast<int>(item.CtlID)-tab0 ? kSelected:kField);
    FillRect(dc,&r,stock_bg);
    if (item.CtlID==list || item.CtlID==header) {
        const int id = item.CtlID==list ? static_cast<int>(item.itemData) : p.selected;
        const auto* entry = p.catalog ? p.catalog->Find(id):nullptr;
        if(entry) {
            const bool compact_header = item.CtlID==header && h<=p.S(48);
            const int icon = p.S(item.CtlID==list?40:compact_header?34:58);
            RECT icon_rect{p.S(8),(h-icon)/2,p.S(8)+icon,(h+icon)/2};Image(p,dc,id,icon_rect);
            int right_limit = w - p.S(8);
            if (item.CtlID == header && w >= p.S(320)) {
                const auto& s = p.last;
                const int pill_w = p.S(52), pill_h = p.S(compact_header ? 22 : 24), gap = p.S(5);
                const int pill_y = p.S(compact_header ? 8 : 12);
                const std::array<const wchar_t*, 3> pill_labels{L"吞下", L"装备", L"生成"};
                const std::array<trinket_actions::Action, 3> pill_actions{
                    trinket_actions::Action::smelt, trinket_actions::Action::equip, trinket_actions::Action::spawn};
                const auto stock_b = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                const auto stock_p = static_cast<HPEN>(GetStockObject(DC_PEN));
                for (int pi = 2; pi >= 0; --pi) {
                    const int px = right_limit - pill_w;
                    RECT prc{px, pill_y, right_limit, pill_y + pill_h};
                    const bool ok = Availability(p, s, pill_actions[pi]).allowed;
                    const bool hovered = p.hover_pill == pi;
                    COLORREF fill = ok
                        ? (pi == 0 ? RGB(112, 54, 38) : pi == 1 ? RGB(42, 74, 56) : RGB(56, 44, 38))
                        : RGB(38, 30, 28);
                    COLORREF border = ok
                        ? (pi == 0 ? RGB(186, 102, 68) : pi == 1 ? RGB(88, 152, 108) : RGB(111, 82, 62))
                        : RGB(68, 52, 46);
                    if (hovered) {
                        fill = RGB(std::min(255, static_cast<int>(GetRValue(fill)) + 18),
                                   std::min(255, static_cast<int>(GetGValue(fill)) + 18),
                                   std::min(255, static_cast<int>(GetBValue(fill)) + 18));
                        border = RGB(std::min(255, static_cast<int>(GetRValue(border)) + 28),
                                     std::min(255, static_cast<int>(GetGValue(border)) + 28),
                                     std::min(255, static_cast<int>(GetBValue(border)) + 28));
                    }
                    SetDCBrushColor(dc, fill);
                    SetDCPenColor(dc, border);
                    const HGDIOBJ ob = SelectObject(dc, stock_b);
                    const HGDIOBJ op = SelectObject(dc, stock_p);
                    RoundRect(dc, prc.left, prc.top, prc.right, prc.bottom, p.S(6), p.S(6));
                    SelectObject(dc, ob);
                    SelectObject(dc, op);
                    Text(dc, p.small_font, ok ? kText : kMuted, pill_labels[pi], prc,
                         DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                    right_limit = px - gap;
                }
            }
            RECT title{icon_rect.right+p.S(10),p.S(7),std::max<int>(icon_rect.right+p.S(40), right_limit),h};
            Text(dc,item.CtlID==list||compact_header?p.body:p.heading,kText,
                item.CtlID==header&&Selection(p.C(variant))==1?L"金色 · "+entry->name:entry->name,title,DT_SINGLELINE|DT_END_ELLIPSIS);
            title.top=p.S(item.CtlID==list?31:compact_header?27:39);
            title.right = w - p.S(8);
            Text(dc,p.small_font,kMuted,L"T"+std::to_wstring(id)+L" · "+entry->subtitle,title,DT_SINGLELINE|DT_END_ELLIPSIS);
        } else Text(dc,p.body,kMuted,p.catalog && p.catalog->Entries().empty() && !p.load_error.empty()
            ? L"饰品资料读取失败" : L"选择一个饰品查看资料",r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    } else {
        auto button = item; button.hDC = dc; button.rcItem = r;
        ui::controls::DrawControlButton(button, p.body, ui::controls::ButtonRole::utility,
            item.CtlID>=tab0 && item.CtlID<tab0+4 && p.tab==static_cast<int>(item.CtlID)-tab0, p.dpi,
            item.CtlID>=tab0 && item.CtlID<tab0+4 ? ui::controls::ButtonSurface::tab : ui::controls::ButtonSurface::action);
    }
    if (item.CtlID==list && (item.itemState&ODS_FOCUS)!=0 && (item.itemState&ODS_NOFOCUSRECT)==0) {
        InflateRect(&r,-p.S(3),-p.S(3));DrawFocusRect(dc,&r);
    }
    BitBlt(item.hDC,item.rcItem.left,item.rcItem.top,w,h,dc,0,0,SRCCOPY);
}
LRESULT CALLBACK ChildProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto* p = reinterpret_cast<Panel*>(data);
    if (m==WM_KEYDOWN && wp==VK_RETURN && !ui::IsImeComposing(w)) {
        if(w==p->C(search)) { if(p->search_dirty)Rebuild(*p, true);else VisitSelection(*p);SetFocus(p->C(list)); }
        else if(w==p->C(list))SetFocus(p->C(detail));
        else return DefSubclassProc(w,m,wp,lp);
        return 0;
    }
    if (m==WM_KEYDOWN && wp==VK_ESCAPE && w==p->C(search) && !ui::IsImeComposing(w)) {
        ui::SetText(w,L"");return 0;
    }
    if (w == p->C(search) && m == WM_KEYDOWN) {
        if (ui::HandleSearchEditNavigation(w, p->C(list), wp, nullptr)) return 0;
    }
    if (w == p->C(header)) {
        if (m == WM_MOUSEMOVE) {
            RECT rc{}; GetClientRect(w, &rc);
            const int hdr_w = rc.right - rc.left, hdr_h = rc.bottom - rc.top;
            int next_hover = -1;
            if (hdr_w >= p->S(320) && p->catalog && p->catalog->Find(p->selected)) {
                POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                const bool compact_header = hdr_h <= p->S(48);
                const int pill_w = p->S(52), pill_h = p->S(compact_header ? 22 : 24), gap = p->S(5);
                const int pill_y = p->S(compact_header ? 8 : 12);
                int right_limit = hdr_w - p->S(8);
                for (int pi = 2; pi >= 0; --pi) {
                    const int px = right_limit - pill_w;
                    RECT prc{px, pill_y, right_limit, pill_y + pill_h};
                    if (PtInRect(&prc, pt)) { next_hover = pi; break; }
                    right_limit = px - gap;
                }
            }
            if (next_hover != p->hover_pill) {
                p->hover_pill = next_hover;
                InvalidateRect(w, nullptr, FALSE);
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, w, 0};
            TrackMouseEvent(&tme);
        } else if (m == WM_MOUSELEAVE) {
            if (p->hover_pill != -1) {
                p->hover_pill = -1;
                InvalidateRect(w, nullptr, FALSE);
            }
        } else if (m == WM_SETCURSOR && p->hover_pill >= 0) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    if(m==WM_NCDESTROY)RemoveWindowSubclass(w,ChildProc,801);
    return DefSubclassProc(w,m,wp,lp);
}
void ContextMenu(Panel& p, LPARAM position) {
    if (!p.catalog) return;
    if (p.search_dirty || !p.list_ready) {
        if (ui::IsImeComposing(p.C(search))) return;
        Rebuild(p, true);
        if (!p.list_ready) return;
        Status(p, L"搜索结果已更新，请重新右键选择饰品。");
        return; // Never redirect an old row click to a newly filtered item.
    }
    POINT pt{GET_X_LPARAM(position),GET_Y_LPARAM(position)};
    if(pt.x==-1&&pt.y==-1) {
        RECT row{};
        const auto selected=SendMessageW(p.C(list),LB_GETCURSEL,0,0);
        if(selected==LB_ERR||SendMessageW(p.C(list),LB_GETITEMRECT,selected,reinterpret_cast<LPARAM>(&row))==LB_ERR)return;
        pt={row.left+p.S(30),row.top+p.S(30)};ClientToScreen(p.C(list),&pt);
    }
    else {
        POINT local=pt;ScreenToClient(p.C(list),&local);
        const LRESULT hit=SendMessageW(p.C(list),LB_ITEMFROMPOINT,0,MAKELPARAM(local.x,local.y));
        RECT row{};
        if(HIWORD(hit)!=0||SendMessageW(p.C(list),LB_GETITEMRECT,LOWORD(hit),reinterpret_cast<LPARAM>(&row))==LB_ERR||
            !PtInRect(&row,local))return;
        SendMessageW(p.C(list),LB_SETCURSEL,LOWORD(hit),0);
        p.selected=static_cast<int>(SendMessageW(p.C(list),LB_GETITEMDATA,LOWORD(hit),0));UpdateDetail(p);
    }
    if(!p.catalog->Find(p.selected))return;
    VisitSelection(p);
    const int clicked_target = p.selected;
    SetFocus(p.C(list));
    Refresh(p); // Reconcile a completed/timed-out request before gating the popup.
    // The equipped-only filter can rebuild here after a game update. Never
    // offer an operation for the replacement row under the original click.
    if (p.selected != clicked_target || !p.catalog->Find(clicked_target)) {
        Status(p, L"当前装备列表已更新，请重新右键选择饰品。");
        return;
    }
    const auto s=p.State();
    const int target=p.selected, target_variant=Selection(p.C(variant));
    const std::array<const wchar_t*,3> labels{L"吞下饰品 · 永久效果",L"装备到空余饰品槽",L"在玩家脚边生成"};
    const std::array<trinket_actions::Action,3> actions{trinket_actions::Action::smelt,
        trinket_actions::Action::equip, trinket_actions::Action::spawn};
    std::array<std::wstring,3> menu_labels;
    std::array<item_library_controls::PopupAction,4> menu_actions{};
    for(int i=0;i<3;++i) {
        const auto availability=Availability(p,s,actions[i]);
        menu_labels[i]=ui::ActionMenuLabel(labels[i],availability.allowed,availability.reason);
        menu_actions[i]={static_cast<UINT>(201+i),menu_labels[i].c_str(),availability.allowed};
    }
    menu_actions[3]={204,L"打开维基来源"};
    HMENU menu=item_library_controls::CreateDarkActionMenu(menu_actions);
    if(!menu)return;
    MENUINFO info{sizeof(info)};info.fMask=MIM_BACKGROUND;info.hbrBack=p.field;SetMenuInfo(menu,&info);
    const int action=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,pt.x,pt.y,0,p.window,nullptr);DestroyMenu(menu);
    if(action==0)return;
    if(action==204) {
        if(const auto* entry=p.catalog->Find(target);entry&&entry->wiki_url.starts_with(L"https://isaac.huijiwiki.com/wiki/"))
            ShellExecuteW(p.window,L"open",entry->wiki_url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        return;
    }
    const auto current=p.State();
    if(current.session!=s.session||current.run_generation!=s.run_generation||current.player!=s.player||p.selected!=target||Selection(p.C(variant))!=target_variant) {
        Status(p,L"菜单打开期间目标已变化，请重新右键操作。",true);Refresh(p);return;
    }
    if(action==201)Execute(p,trinket_actions::Action::smelt);
    if(action==202)Execute(p,trinket_actions::Action::equip);
    if(action==203)Execute(p,trinket_actions::Action::spawn);
}
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM wp,LPARAM lp) {
    if(m==WM_NCCREATE) {auto* p=new(std::nothrow)Panel;if(!p)return FALSE;p->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));}
    auto* p=Get(w);if(!p)return DefWindowProcW(w,m,wp,lp);
    switch(m) {
    case WM_CREATE: {
        const auto create=[&](int id,const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex=0) {
            p->controls[id]=CreateWindowExW(ex,cls,title,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|style,
                0,0,1,1,w,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
            return p->controls[id];
        };
        create(search,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,WS_EX_CLIENTEDGE);
        SendMessageW(p->C(search),EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"搜索名称、编号或效果"));
        create(filter,L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
        create(sort,L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
        create(variant,L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL);
        const auto choices=[&](int id,std::initializer_list<const wchar_t*> values) {
            for(auto value:values)SendMessageW(p->C(id),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(value));SendMessageW(p->C(id),CB_SETCURSEL,0,0);
        };
        choices(filter,{L"全部饰品",L"当前装备"});choices(sort,{L"按编号排列",L"按名称排列"});choices(variant,{L"普通饰品",L"金色饰品"});
        item_library_controls::InstallDarkPopupCombo(p->C(filter), 811);
        item_library_controls::InstallDarkPopupCombo(p->C(sort), 812);
        item_library_controls::InstallDarkPopupCombo(p->C(variant), 813);
        create(list,L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT,WS_EX_CLIENTEDGE);
        create(header,L"STATIC",L"",SS_OWNERDRAW|SS_NOTIFY);
        p->rich_edit_module=GetModuleHandleW(L"Msftedit.dll");
        const wchar_t* rich = p->rich_edit_module?MSFTEDIT_CLASS:L"EDIT";
        create(detail,rich,L"离线资料正在载入…",WS_TABSTOP|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,WS_EX_CLIENTEDGE);
        SendMessageW(p->C(detail),EM_SETBKGNDCOLOR,0,kField);
        SendMessageW(p->C(detail),EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,MAKELPARAM(p->S(10),p->S(10)));
        for (int id : {search,list,detail}) SetWindowTheme(p->C(id),L"DarkMode_Explorer",nullptr);
        constexpr const wchar_t* tabs[]{L"效果",L"注意",L"协同",L"资料"};
        for(int i=0;i<4;++i)create(tab0+i,L"BUTTON",tabs[i],WS_TABSTOP|BS_OWNERDRAW);
        create(count,L"STATIC",L"资料载入中",SS_LEFT|SS_NOPREFIX);
        create(hint,L"STATIC",L"离线浏览可用",SS_LEFT|SS_NOPREFIX);
        create(status,L"STATIC",L"右键饰品可装备、吞下或脚边生成；点击菜单直接执行。",SS_LEFT|SS_NOPREFIX);
        for(int id:{search,list,header})SetWindowSubclass(p->C(id),ChildProc,801,reinterpret_cast<DWORD_PTR>(p));
        ui::controls::InstallControlFeedbackTree(w);
        Fonts(*p);Refresh(*p);SetTimer(w,1,150,nullptr);return 0;
    }
    case WM_SIZE:Layout(*p);return 0;
    case WM_SHOWWINDOW:if(wp){p->hint_initialized=false;Rebuild(*p);Refresh(*p);VisitSelection(*p);}break;
    case kData: {
        const bool recovered = !p->load_error.empty();
        p->hint_initialized = false;
        p->load_error.clear();p->images.clear();Rebuild(*p);UpdateDetail(*p);Refresh(*p);
        if (recovered) Status(*p,L"饰品离线资料已重新载入。");
        // Stable IDs/names can retain their rows while subtitles or images
        // change. Repaint this list once even when no row text was rebuilt.
        InvalidateRect(p->C(list),nullptr,FALSE);return 0;
    }
    case kDpi:Fonts(*p);return 0;
    case WM_TIMER:
        if(!IsWindowVisible(w)||p->State().visuals_deferred)return 0;
        if(p->search_dirty&&GetTickCount64()>=p->search_due&&
            !ui::IsImeComposing(p->C(search)))Rebuild(*p, true);
        Refresh(*p);
        if(p->catalog&&p->callbacks.image) {
            // Bounded preloading of visible rows, paused during interaction.
            if((GetAsyncKeyState(VK_LBUTTON)&0x8000)==0&&(GetAsyncKeyState(VK_RBUTTON)&0x8000)==0) {
                const int top=static_cast<int>(SendMessageW(p->C(list),LB_GETTOPINDEX,0,0));
                RECT r{};GetClientRect(p->C(list),&r);const int rows=r.bottom/std::max(1,p->S(59))+2;
                for(int i=top, budget=4;i<top+rows&&budget>0;++i) {
                    const int id=static_cast<int>(SendMessageW(p->C(list),LB_GETITEMDATA,i,0));
                    if(id==LB_ERR)break;if(p->images.contains(id))continue;
                    RECT row{};
                    if(SendMessageW(p->C(list),LB_GETITEMRECT,i,reinterpret_cast<LPARAM>(&row))==LB_ERR)continue;
                    ui::ImagePaintScope image_target(p->C(list), &row);
                    WarmImage(*p,id);--budget;
                    if(p->images.contains(id))InvalidateRect(p->C(list),&row,FALSE);
                }
            }
        }
        return 0;
    case WM_COMMAND: {
        const int id=LOWORD(wp),notification=HIWORD(wp);
        if(id==search&&notification==EN_CHANGE&&!p->rebuilding){p->search_dirty=true;p->search_due=GetTickCount64()+150;return 0;}
        if((id==filter||id==sort)&&notification==CBN_SELCHANGE){Rebuild(*p, true);Refresh(*p);return 0;}
        if(id==variant&&notification==CBN_SELCHANGE){InvalidateRect(p->C(header),nullptr,FALSE);return 0;}
        if(id==list&&notification==LBN_SELCHANGE&&!p->rebuilding){
            const LRESULT row=SendMessageW(p->C(list),LB_GETCURSEL,0,0);
            p->selected=row==LB_ERR?0:static_cast<int>(SendMessageW(p->C(list),LB_GETITEMDATA,row,0));UpdateDetail(*p);VisitSelection(*p);Refresh(*p);return 0;
        }
        if(notification==BN_CLICKED) {
            if(id>=tab0&&id<tab0+4){const int old=p->tab;p->tab=id-tab0;UpdateDetail(*p);InvalidateRect(p->C(tab0+old),nullptr,FALSE);InvalidateRect(p->C(id),nullptr,FALSE);}
            else if(id==header && p->catalog && p->catalog->Find(p->selected)) {
                RECT rc{}; GetClientRect(p->C(header), &rc);
                const int hdr_w = rc.right - rc.left, hdr_h = rc.bottom - rc.top;
                if (hdr_w >= p->S(320)) {
                    POINT pt{}; GetCursorPos(&pt); ScreenToClient(p->C(header), &pt);
                    const bool compact_header = hdr_h <= p->S(48);
                    const int pill_w = p->S(52), pill_h = p->S(compact_header ? 22 : 24), gap = p->S(5);
                    const int pill_y = p->S(compact_header ? 8 : 12);
                    int right_limit = hdr_w - p->S(8);
                    const std::array<trinket_actions::Action, 3> pill_actions{
                        trinket_actions::Action::smelt, trinket_actions::Action::equip, trinket_actions::Action::spawn};
                    for (int pi = 2; pi >= 0; --pi) {
                        const int px = right_limit - pill_w;
                        RECT prc{px, pill_y, right_limit, pill_y + pill_h};
                        if (PtInRect(&prc, pt)) {
                            Execute(*p, pill_actions[pi]);
                            break;
                        }
                        right_limit = px - gap;
                    }
                }
            }
            return 0;
        }
        break;
    }
    case WM_CONTEXTMENU:if(reinterpret_cast<HWND>(wp)==p->C(list)){ContextMenu(*p,lp);return 0;}break;
    case WM_MEASUREITEM: {
        auto* item=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if(item->CtlType==ODT_MENU){
            if(item->itemID>=201&&item->itemID<=204){item->itemWidth=p->S(250);item->itemHeight=p->S(34);}
            else item_library_controls::MeasureDarkPopupMenuItem(*item);
        }else item->itemHeight=p->S(59);return TRUE;
    }
    case WM_DRAWITEM: {
        const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if(item.CtlType==ODT_MENU&&item.itemID>=201&&item.itemID<=204){FillRect(item.hDC,&item.rcItem,(item.itemState&ODS_SELECTED)?p->background:p->field);
            RECT r=item.rcItem;r.left+=p->S(10);Text(item.hDC,p->body,(item.itemState&ODS_DISABLED)?kMuted:kText,
                reinterpret_cast<const wchar_t*>(item.itemData),r,DT_VCENTER|DT_SINGLELINE);}
        else if(item.CtlType==ODT_MENU)item_library_controls::DrawDarkPopupMenuItem(item);
        else Draw(*p,item);return TRUE;
    }
    case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX: {
        HDC dc=reinterpret_cast<HDC>(wp);
        const HWND ctrl=reinterpret_cast<HWND>(lp);
        const bool on_bg = ctrl==p->C(count)||ctrl==p->C(hint)||ctrl==p->C(status);
        SetBkMode(dc,OPAQUE);
        SetTextColor(dc,ctrl==p->C(status)&&p->status_error?RGB(241,169,124):kText);
        SetBkColor(dc,on_bg?kBackground:kField);
        return reinterpret_cast<LRESULT>(on_bg?p->background:p->field);
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:{PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);FillRect(dc,&ps.rcPaint,p->background);EndPaint(w,&ps);return 0;}
    case WM_DESTROY:KillTimer(w,1);detail_view::InvalidateRender(p->C(detail));return 0;
    case WM_NCDESTROY:SetWindowLongPtrW(w,GWLP_USERDATA,0);delete p;break;
    }
    return DefWindowProcW(w,m,wp,lp);
}
} // namespace
HWND Create(HWND owner) {
    static HBRUSH class_bg = CreateSolidBrush(kBackground);
    WNDCLASSW c{};c.lpfnWndProc=Proc;c.hInstance=GetModuleHandleW(nullptr);c.lpszClassName=kClass;c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hbrBackground=class_bg;
    if(!RegisterClassW(&c)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
    return CreateWindowExW(WS_EX_CONTROLPARENT,kClass,L"饰品仓库",WS_CHILD|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
        0,0,1,1,owner,nullptr,c.hInstance,nullptr);
}
void Configure(HWND panel,const trinkets::Catalog* catalog,Callbacks callbacks) {
    if(auto* p=Get(panel)){p->catalog=catalog;p->callbacks=std::move(callbacks);DataChanged(panel);}
}
void DataChanged(HWND panel){if(panel)SendMessageW(panel,kData,0,0);}
void DataLoadFailed(HWND panel, const std::wstring& diagnostic) {
    if (auto* p = Get(panel)) {
        p->hint_initialized = false;
        p->load_error = diagnostic.empty() ? L"没有读取到完整的饰品资料。" : diagnostic;
        const bool retained = p->catalog && !p->catalog->Entries().empty();
        if (!retained) { Rebuild(*p); UpdateDetail(*p); }
        Status(*p, retained ? L"饰品资料刷新失败，继续显示上次成功载入的资料。"
            : L"饰品资料读取失败；请使用完整发布包，刷新后重试。", true);
        Refresh(*p);
    }
}
void RefreshDpi(HWND panel){if(panel)SendMessageW(panel,kDpi,0,0);}
void FocusSearch(HWND panel){if(auto* p=Get(panel)){SetFocus(p->C(search));SendMessageW(p->C(search),EM_SETSEL,0,-1);}}
bool SelectTrinket(HWND panel, int value) {
    auto* p = Get(panel);
    if (!p || !p->catalog || !trinket_actions::ValidId(value)) return false;
    const int id = value & kTrinketIdMask;
    if (!p->catalog->Find(id)) return false;
    // Leave composition before clearing a query. Suppress EN_CHANGE until
    // query/filter/target form one coherent selection; keep the user's sort.
    SetFocus(p->C(list));
    p->rebuilding = true;
    ui::SetText(p->C(search), L"");
    SendMessageW(p->C(filter), CB_SETCURSEL, 0, 0);
    SendMessageW(p->C(variant), CB_SETCURSEL, (value & kTrinketGoldenFlag) ? 1 : 0, 0);
    p->selected = id;
    p->rebuilding = false;
    Rebuild(*p);
    const LRESULT row = ui::FindStableListRow(p->C(list), id);
    if (row == LB_ERR || p->selected != id) return false;
    RECT area{}, item{};
    GetClientRect(p->C(list), &area);
    if (SendMessageW(p->C(list), LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&item)) != LB_ERR &&
        (item.top < area.top || item.bottom > area.bottom))
        SendMessageW(p->C(list), LB_SETTOPINDEX, row, 0);
    UpdateDetail(*p);
    Refresh(*p);
    VisitSelection(*p);
    return true;
}
void OperationCancelled(HWND panel, std::uint64_t request, const std::wstring& reason) {
    auto* p = Get(panel);
    if (!p) return;
    const auto found = p->pending_requests.find(request);
    if (found == p->pending_requests.end()) return;
    const auto name = found->second.name;
    p->pending_requests.erase(found);
    p->hint_initialized = false;
    Status(*p, name + L" · 未执行：" + reason, true);
    Refresh(*p);
}
void HandleCommandResult(HWND panel,const CommandResultPacket& packet,bool payload_matches) {
    auto* p=Get(panel);if(!p)return;
    const auto found = p->pending_requests.find(packet.request_id);
    if (found == p->pending_requests.end()) return;
    const auto pending = found->second;
    if (!payload_matches) {
        p->pending_requests.erase(found);
        p->hint_initialized = false;
        Status(*p,L"饰品操作返回结果与请求不一致，未确认成功；请重新连接并检查游戏状态。",true);
        Refresh(*p);
        return;
    }
    if(packet.status==ERROR_IO_PENDING)return;
    if(packet.command!=CommandType::run_trinket_action||packet.item_id!=pending.id||
        packet.value!=pending.action||packet.player_index!=static_cast<std::int32_t>(pending.player)||
        p->State().session!=pending.session||p->State().run_generation!=pending.run)return;
    const auto text=command_messages::FormatResult(packet,false);
    p->pending_requests.erase(found);
    p->hint_initialized = false;
    Status(*p,pending.name + L" · " + text.action+text.detail,packet.status!=ERROR_SUCCESS);
    Refresh(*p); // The controller logs this confirmed result once in its shared result router.
}
} // namespace isaac_lens::controller::trinket_panel
