#include "ui_item_drawing.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <cmath>
#include "trinket_inventory.h"
#include "ui_control_style.h"

namespace isaac_lens::controller::ui {

constexpr COLORREF kColorBorder = RGB(111, 82, 62);
constexpr COLORREF kColorField = RGB(27, 23, 22);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);

COLORREF QualityColor(int quality) {
    switch (quality) {
    case 0: return RGB(128, 128, 136);
    case 1: return RGB(91, 139, 183);
    case 2: return RGB(89, 173, 151);
    case 3: return RGB(177, 114, 193);
    case 4: return RGB(224, 178, 72);
    default: return kColorBorder;
    }
}

std::wstring DlcLabel(const std::wstring& value) {
    if (value == L"Afterbirth") return L"胎衣";
    if (value == L"Afterbirth+") return L"胎衣+";
    if (value == L"Repentance") return L"忏悔";
    return value;
}

const wchar_t* ActiveFamilyPrefix(game_build::Family family) noexcept {
    switch (family) {
    case game_build::Family::repentance: return L"忏悔 1.7 · ";
    case game_build::Family::afterbirth_plus: return L"胎衣+（上限#552）· ";
    case game_build::Family::afterbirth: return L"胎衣 · ";
    case game_build::Family::rebirth: return L"重生 · ";
    default: return L"忏悔+ · ";
    }
}

void DrawItemDetailHeader(const DRAWITEMSTRUCT& item, const ItemDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, controls::surface);
    FillRect(item.hDC, &item.rcItem, stock_brush);
    // 详情头卡片微细边框与 1px 顶部高光，与下方 Tab 自然分层
    SetDCBrushColor(item.hDC, RGB(66, 49, 41));
    FrameRect(item.hDC, &item.rcItem, stock_brush);
    if (item.rcItem.right - item.rcItem.left > 4) {
        const RECT sheen{item.rcItem.left + 1, item.rcItem.top + 1,
                         item.rcItem.right - 1, item.rcItem.top + 2};
        SetDCBrushColor(item.hDC, RGB(94, 70, 54));
        FillRect(item.hDC, &sheen, stock_brush);
    }

    if (const int id = trinket_inventory::RowId(state.selected_item_id); id != 0) {
        const int size = scale(50), x = item.rcItem.left + scale(12);
        const int y = item.rcItem.top + (item.rcItem.bottom - item.rcItem.top - size) / 2;
        if (auto* icon = state.trinket_icon ? state.trinket_icon(id) : nullptr) {
            const RECT dst{x, y, x + size, y + size};
            DrawImageAlpha(item.hDC, icon, dst, nullptr, true);
        }
        SetBkMode(item.hDC, TRANSPARENT);
        const auto old_font = SelectObject(item.hDC, state.heading_font);
        SetTextColor(item.hDC, kColorText);
        RECT title{x + size + scale(12), item.rcItem.top + scale(10), item.rcItem.right - scale(12),
                    item.rcItem.top + scale(38)};
        const auto name = state.trinket_name ? state.trinket_name(id) : L"饰品";
        DrawTextW(item.hDC, name.c_str(), -1, &title, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        SelectObject(item.hDC, state.small_font);
        SetTextColor(item.hDC, kColorMuted);
        RECT label{title.left, title.bottom, title.right, item.rcItem.bottom - scale(8)};
        const auto identity = L"饰品 · T" + std::to_wstring(id);
        DrawTextW(item.hDC, identity.c_str(), -1, &label, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
        return;
    }
    if (state.selected_item_id <= 0) {
        RECT placeholder = item.rcItem;
        placeholder.left += scale(18);
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, kColorMuted);
        DrawTextW(item.hDC, L"选择条目后查看资料", -1, &placeholder,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    const bool compact = item.rcItem.bottom - item.rcItem.top <= scale(90);
    const int icon_size = scale(compact ? 50 : 62);
    const int icon_x = item.rcItem.left + scale(12);
    const int icon_y = item.rcItem.top + (item.rcItem.bottom - item.rcItem.top - icon_size) / 2;
    if (Gdiplus::Image* icon = state.item_icon(state.selected_item_id); icon != nullptr) {
        const RECT dst{icon_x, icon_y, icon_x + icon_size, icon_y + icon_size};
        DrawImageAlpha(item.hDC, icon, dst, nullptr, true);
    }

    const int quality = state.item_quality(state.selected_item_id);
    const std::wstring title = state.item_display_name(state.selected_item_id);
    const auto action_rects = ComputeDetailHeaderActionRects(item.rcItem, state.dpi);
    const int title_right_limit = action_rects.visible
        ? action_rects.favorite.left - scale(8)
        : item.rcItem.right - scale(54);
    RECT title_rect{icon_x + icon_size + scale(12), item.rcItem.top + scale(compact ? 6 : 10),
                    std::max<LONG>(icon_x + icon_size + scale(48), title_right_limit),
                    item.rcItem.top + scale(compact ? 32 : 40)};
    HGDIOBJ old_font = SelectObject(item.hDC, state.heading_font);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, kColorText);
    DrawTextW(item.hDC, title.c_str(), -1, &title_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT id_rect{title_rect.left, item.rcItem.top + scale(compact ? 30 : 39),
                 item.rcItem.right - scale(14),
                 item.rcItem.top + scale(compact ? 51 : 62)};
    SelectObject(item.hDC, state.small_font);
    SetTextColor(item.hDC, kColorMuted);
    std::wstring id_text = L"收藏品  #" + std::to_wstring(state.selected_item_id);
    if (const ItemMetadata* metadata = state.find_metadata(state.selected_item_id); metadata != nullptr) {
        id_text += L"  ·  " + state.item_type_label(metadata) + L"  ·  " + DlcLabel(metadata->dlc);
    }
    if (state.item_charge_badge) {
        const std::wstring charge = state.item_charge_badge(state.selected_item_id);
        if (!charge.empty()) id_text += L"  ·  " + charge;
    }
    DrawTextW(item.hDC, id_text.c_str(), -1, &id_rect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    if (action_rects.visible) {
        const int hover = state.app ? state.app->detail_header_hover_action : 0;
        const int press = state.app ? state.app->detail_header_press_action : 0;
        const bool in_basket = state.in_batch_basket && state.in_batch_basket(state.selected_item_id);
        const bool favored = state.is_favorite && state.is_favorite(state.selected_item_id);
        const auto draw_pill = [&](int action_id, const RECT& rc, const wchar_t* text,
                                   COLORREF fill, COLORREF outline, COLORREF fg) {
            if (press == action_id) {
                fill = RGB(std::max(0, static_cast<int>(GetRValue(fill)) - 12),
                           std::max(0, static_cast<int>(GetGValue(fill)) - 12),
                           std::max(0, static_cast<int>(GetBValue(fill)) - 12));
            } else if (hover == action_id) {
                fill = RGB(std::min(255, static_cast<int>(GetRValue(fill)) + 16),
                           std::min(255, static_cast<int>(GetGValue(fill)) + 16),
                           std::min(255, static_cast<int>(GetBValue(fill)) + 16));
                outline = RGB(std::min(255, static_cast<int>(GetRValue(outline)) + 26),
                              std::min(255, static_cast<int>(GetGValue(outline)) + 26),
                              std::min(255, static_cast<int>(GetBValue(outline)) + 26));
            }
            SetDCBrushColor(item.hDC, fill);
            SetDCPenColor(item.hDC, outline);
            const HGDIOBJ pb = SelectObject(item.hDC, stock_brush);
            const HGDIOBJ pp = SelectObject(item.hDC, GetStockObject(DC_PEN));
            RoundRect(item.hDC, rc.left, rc.top, rc.right, rc.bottom, scale(6), scale(6));
            SelectObject(item.hDC, pb);
            SelectObject(item.hDC, pp);
            SetTextColor(item.hDC, fg);
            RECT tr = rc;
            DrawTextW(item.hDC, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        };
        draw_pill(3, action_rects.favorite, favored ? L"★ 已藏" : L"☆ 收藏",
                  favored ? RGB(88, 62, 26) : RGB(48, 37, 33),
                  favored ? RGB(196, 146, 68) : RGB(94, 70, 54),
                  favored ? RGB(255, 224, 142) : kColorText);
        draw_pill(2, action_rects.basket, in_basket ? L"✓ 清单" : L"+ 清单",
                  in_basket ? RGB(38, 72, 52) : RGB(48, 37, 33),
                  in_basket ? RGB(88, 152, 108) : RGB(94, 70, 54),
                  in_basket ? RGB(182, 240, 202) : kColorText);
        draw_pill(1, action_rects.give, L"+ 给予",
                  state.can_give_item ? RGB(145, 48, 39) : RGB(42, 33, 30),
                  state.can_give_item ? RGB(198, 76, 56) : RGB(78, 58, 48),
                  state.can_give_item ? RGB(255, 245, 229) : kColorMuted);
    }

    RECT quality_rect{item.rcItem.right - scale(48), item.rcItem.top + scale(compact ? 7 : 12),
                      item.rcItem.right - scale(12), item.rcItem.top + scale(compact ? 32 : 38)};
    SetDCBrushColor(item.hDC, QualityColor(quality));
    const auto old_brush = SelectObject(item.hDC, stock_brush);
    const auto old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    RoundRect(item.hDC, quality_rect.left, quality_rect.top, quality_rect.right, quality_rect.bottom,
              scale(8), scale(8));
    SelectObject(item.hDC, old_brush);
    SelectObject(item.hDC, old_pen);
    SetTextColor(item.hDC, RGB(255, 250, 240));
    const std::wstring quality_text = quality >= 0 ? L"品" + std::to_wstring(quality) : L"—";
    DrawTextW(item.hDC, quality_text.c_str(), -1, &quality_rect,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    if (state.item_pool_label) {
        SelectObject(item.hDC, state.small_font);
        SetTextColor(item.hDC, kColorMuted);
        const std::wstring pool_text =
            std::wstring(ActiveFamilyPrefix(state.active_family)) +
            state.item_pool_label(state.selected_item_id);
        RECT pool_rect{title_rect.left, item.rcItem.bottom - scale(compact ? 24 : 25),
                       item.rcItem.right - scale(12), item.rcItem.bottom - scale(7)};
        DrawTextW(item.hDC, pool_text.c_str(), -1, &pool_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
    SelectObject(item.hDC, old_font);
}

void DrawThemedListItem(const DRAWITEMSTRUCT& item, const ItemDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    if (item.itemID == static_cast<UINT>(-1)) return;
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool recommendation = item.hwndItem == state.app->recommendations;
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const COLORREF prev_dc_brush = SetDCBrushColor(
        item.hDC, selected ? RGB(54, 39, 41) : kColorField);
    FillRect(item.hDC, &item.rcItem, stock_brush);
    if (selected) {
        SetDCBrushColor(item.hDC, RGB(126, 78, 66));
        FrameRect(item.hDC, &item.rcItem, stock_brush);
    } else {
        const RECT sep{item.rcItem.left + scale(8), item.rcItem.bottom - 1,
                       item.rcItem.right - scale(4), item.rcItem.bottom};
        SetDCBrushColor(item.hDC, RGB(35, 29, 27));
        FillRect(item.hDC, &sep, stock_brush);
    }

    std::wstring text_value;
    LRESULT data = LB_ERR;
    if (item.hwndItem == state.app->search_results) {
        const std::size_t row = static_cast<std::size_t>(item.itemID);
        if (row < (*state.search_result_ids).size()) {
            const int item_id = (*state.search_result_ids)[row];
            data = item_id;
            const auto display = (*state.search_display_by_id).find(item_id);
            if (display != (*state.search_display_by_id).end()) text_value = display->second;
        }
    } else {
        const LRESULT text_length = SendMessageW(item.hwndItem, LB_GETTEXTLEN, item.itemID, 0);
        text_value.assign(text_length > 0 ? static_cast<std::size_t>(text_length) + 1 : 1, L'\0');
        SendMessageW(item.hwndItem, LB_GETTEXT, item.itemID, reinterpret_cast<LPARAM>(text_value.data()));
        text_value.resize(wcslen(text_value.c_str()));
        data = SendMessageW(item.hwndItem, LB_GETITEMDATA, item.itemID, 0);
    }
    const int trinket_id = trinket_inventory::RowId(static_cast<int>(data));
    int quality = -1;
    if (data != LB_ERR && data > 0 && trinket_id == 0) {
        if (state.item_quality) quality = state.item_quality(static_cast<int>(data));
        if (quality < 0 && state.wiki_items != nullptr) {
            const auto wiki = (*state.wiki_items).find(static_cast<int>(data));
            if (wiki != (*state.wiki_items).end()) quality = wiki->second.quality;
        }
    }
    const bool empty_state = data == LB_ERR;
    if (!empty_state && trinket_id == 0) {
        RECT stripe = item.rcItem;
        stripe.right = stripe.left + scale(4);
        SetDCBrushColor(item.hDC, QualityColor(quality));
        FillRect(item.hDC, &stripe, stock_brush);
    }

    if (data != LB_ERR) {
        Gdiplus::Image* icon = trinket_id && state.trinket_icon ? state.trinket_icon(trinket_id) :
            state.item_icon(static_cast<int>(data));
        if (icon != nullptr) {
            const int icon_size = scale(recommendation ? 38 : 30);
            const int icon_x = item.rcItem.left + scale(9);
            const int icon_y = item.rcItem.top + (item.rcItem.bottom - item.rcItem.top - icon_size) / 2;
            const RECT dst{icon_x, icon_y, icon_x + icon_size, icon_y + icon_size};
            DrawImageAlpha(item.hDC, icon, dst, nullptr, true);
        }
    }

    RECT text_rect = item.rcItem;
    text_rect.left += scale(empty_state ? 14 : recommendation ? 54 : 46);
    text_rect.right -= scale(8);
    SetBkMode(item.hDC, TRANSPARENT);
    if (state.app != nullptr && item.hwndItem == state.app->search_results &&
        !empty_state && data > 0 && trinket_id == 0) {
        const int item_id = static_cast<int>(data);
        const int max_id = game_build::MaxCollectibleIdForFamily(state.active_family);
        const HGDIOBJ prev_font = SelectObject(item.hDC, state.small_font);
        const auto draw_right_badge = [&](const std::wstring& label, COLORREF bg, COLORREF fg) {
            if (label.empty() || text_rect.right - text_rect.left <= scale(104)) return;
            SIZE measured{};
            GetTextExtentPoint32W(item.hDC, label.c_str(),
                                  static_cast<int>(label.size()), &measured);
            const int bw = measured.cx + scale(10);
            const int bh = scale(19);
            const int by = item.rcItem.top + (item.rcItem.bottom - item.rcItem.top - bh) / 2;
            RECT brc{text_rect.right - bw, by, text_rect.right, by + bh};
            SetDCBrushColor(item.hDC, bg);
            const HGDIOBJ pb = SelectObject(item.hDC, stock_brush);
            const HGDIOBJ pp = SelectObject(item.hDC, GetStockObject(NULL_PEN));
            RoundRect(item.hDC, brc.left, brc.top, brc.right, brc.bottom, scale(5), scale(5));
            SelectObject(item.hDC, pb);
            SelectObject(item.hDC, pp);
            SetTextColor(item.hDC, fg);
            DrawTextW(item.hDC, label.c_str(), -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            text_rect.right = brc.left - scale(4);
        };

        // 1. 最右侧常驻品质胶囊（Q0~Q4），一眼扫视稀有度
        if (quality >= 0 && quality <= 4) {
            COLORREF q_bg = RGB(46, 44, 48), q_fg = RGB(196, 196, 204);
            switch (quality) {
            case 4: q_bg = RGB(86, 62, 22); q_fg = RGB(255, 222, 126); break;
            case 3: q_bg = RGB(68, 40, 78); q_fg = RGB(234, 186, 250); break;
            case 2: q_bg = RGB(28, 66, 58); q_fg = RGB(154, 228, 208); break;
            case 1: q_bg = RGB(32, 54, 76); q_fg = RGB(166, 208, 246); break;
            default: break;
            }
            draw_right_badge(L"Q" + std::to_wstring(quality), q_bg, q_fg);
        }
        // 2. 主动充能角标（仅主动道具显示，如 ⚡6）
        if (state.item_charge_badge) {
            const std::wstring charge = state.item_charge_badge(item_id);
            if (!charge.empty()) {
                draw_right_badge(charge, RGB(46, 40, 34), RGB(224, 194, 142));
            }
        }
        // 3. 状态角标（清单 / 已持有 / 收藏 / 高版本）
        if (state.in_batch_basket && state.in_batch_basket(item_id)) {
            draw_right_badge(L"清单", RGB(96, 70, 34), RGB(250, 224, 152));
        } else if (state.owned_count) {
            const int owned = state.owned_count(item_id);
            if (owned > 0) {
                draw_right_badge(owned > 1 ? L"×" + std::to_wstring(owned) : L"持有",
                                 RGB(36, 74, 54), RGB(168, 232, 194));
            }
        } else if (max_id > 0 && item_id > max_id) {
            draw_right_badge(L"高版本", RGB(78, 46, 38), RGB(234, 178, 150));
        }
        if (state.is_favorite && state.is_favorite(item_id)) {
            draw_right_badge(L"★", RGB(74, 52, 24), RGB(252, 214, 118));
        }
        SelectObject(item.hDC, prev_font);
    }
    if (recommendation || trinket_id != 0) {
        const std::size_t separator = text_value.find(L'\t');
        const std::wstring primary = separator == std::wstring::npos ? text_value : text_value.substr(0, separator);
        const std::wstring secondary = separator == std::wstring::npos ? L"" : text_value.substr(separator + 1);
        RECT primary_rect{text_rect.left, item.rcItem.top + scale(recommendation ? 7 : 3), text_rect.right,
                          secondary.empty() ? item.rcItem.bottom - scale(5) : item.rcItem.top + scale(recommendation ? 31 : 20)};
        HGDIOBJ old_font = SelectObject(item.hDC, recommendation ? state.heading_font : state.body_font);
        const bool risk = primary.rfind(L"风险", 0) == 0;
        SetTextColor(item.hDC, selected ? RGB(255, 247, 235) :
                     risk ? RGB(238, 174, 91) : recommendation ? RGB(126, 207, 169) : kColorText);
        DrawTextW(item.hDC, primary.c_str(), -1, &primary_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (!secondary.empty()) {
            RECT secondary_rect{text_rect.left, item.rcItem.top + scale(recommendation ? 33 : 20), text_rect.right,
                                item.rcItem.bottom - scale(recommendation ? 4 : 2)};
            SelectObject(item.hDC, state.small_font);
            SetTextColor(item.hDC, selected ? RGB(225, 216, 207) :
                         trinket_id && secondary.find(L"金色") != std::wstring::npos ? RGB(224, 178, 72) : kColorMuted);
            DrawTextW(item.hDC, secondary.c_str(), -1, &secondary_rect,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        SelectObject(item.hDC, old_font);
    } else {
        const HGDIOBJ old_font = SelectObject(item.hDC,
            empty_state ? state.small_font : state.body_font);
        SetTextColor(item.hDC, selected ? RGB(255, 247, 235) :
                     empty_state ? kColorMuted : kColorText);
        DrawTextW(item.hDC, text_value.c_str(), -1, &text_rect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
    }
    SetDCBrushColor(item.hDC, prev_dc_brush);
    if ((item.itemState & ODS_FOCUS) != 0) DrawFocusRect(item.hDC, &item.rcItem);
}
}
