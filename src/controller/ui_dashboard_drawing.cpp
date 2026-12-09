#include "ui_dashboard_drawing.h"

#include "ui_alpha_blit.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iomanip>
#include <sstream>

namespace isaac_lens::controller::ui {

constexpr COLORREF kColorPanel = RGB(39, 30, 27);
constexpr COLORREF kColorField = RGB(27, 23, 22);
constexpr COLORREF kColorBorder = RGB(111, 82, 62);
constexpr COLORREF kColorHairline = RGB(75, 55, 46);
constexpr COLORREF kColorText = RGB(246, 235, 214);
constexpr COLORREF kColorMuted = RGB(190, 161, 126);
constexpr COLORREF kColorAccentStrong = RGB(190, 69, 50);
constexpr COLORREF kColorSuccess = RGB(88, 145, 102);
constexpr COLORREF kColorWarning = RGB(190, 132, 62);
constexpr COLORREF kColorPaper = RGB(229, 210, 169);
constexpr COLORREF kColorPaperEdge = RGB(164, 117, 74);

void DrawGameStateDashboard(const DRAWITEMSTRUCT& item, const DashboardDrawingState& state) {
    const auto scale = [&state](int value) { return MulDiv(value, static_cast<int>(state.dpi), 96); };
    const RECT area = item.rcItem;
    const int area_width = area.right - area.left;
    const int area_height = area.bottom - area.top;
    if (area_width <= 0 || area_height <= 0 || !RectVisible(item.hDC, &area)) return;
    const int pad = scale(4);
    const auto stock_brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    SetDCBrushColor(item.hDC, kColorPanel);
    FillRect(item.hDC, &area, stock_brush);
    // 外层细边框 + 顶部 1px 暖高光，消除生硬平板感
    SetDCBrushColor(item.hDC, RGB(64, 48, 40));
    FrameRect(item.hDC, &area, stock_brush);
    if (area_width > 4) {
        const RECT top_sheen{area.left + 1, area.top + 1, area.right - 1, area.top + 2};
        SetDCBrushColor(item.hDC, RGB(94, 70, 54));
        FillRect(item.hDC, &top_sheen, stock_brush);
    }

    const std::uint32_t player_index = state.selected_player_index;
    const bool active = state.inventory_active && state.players && player_index < isaac_lens::kMaxPlayers;
    const isaac_lens::PlayerState empty_player{};
    const auto& player = state.players ? (*state.players)[player_index < isaac_lens::kMaxPlayers ? player_index : 0] : empty_player;
    const int player_type = active && (player.flags & isaac_lens::player_state_type) != 0
        ? player.player_type : -1;
    const std::wstring role = player_type >= 0 && state.player_type_label ? state.player_type_label(player_type) :
        active ? L"局内已连接 · 角色待识别" : L"等待进入游戏";

    const auto draw_text = [&](const std::wstring& value, RECT rect, HFONT font,
                               COLORREF color, UINT format) {
        HGDIOBJ previous = SelectObject(item.hDC,
            font != nullptr ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, color);
        DrawTextW(item.hDC, value.c_str(), -1, &rect, format);
        SelectObject(item.hDC, previous);
    };
    const auto draw_image = [&](Gdiplus::Image* image, const RECT& target, bool nearest = true) {
        DrawImageAlphaFit(item.hDC, image, target, nearest);
    };

    const bool portrait_cards = area_width < scale(900) && area_height >= scale(220);
    // 离线紧凑横条模式：省去重复的「等待...回读」五宫格，将垂直空间让给下方主内容区
    if (!active && !portrait_cards && area_height <= scale(44)) {
        const int icon_sz = std::min<int>(scale(26), area_height - scale(8));
        const RECT icon_rc{
            area.left + scale(12),
            area.top + (area_height - icon_sz) / 2,
            area.left + scale(12) + icon_sz,
            area.top + (area_height + icon_sz) / 2,
        };
        if (state.player_portrait) draw_image(state.player_portrait(0), icon_rc);
        const std::wstring headline = state.pipe_connected
            ? L"已连接游戏进程 · 等待进入局内"
            : L"离线图鉴与预设就绪";
        const std::wstring subline = state.pipe_connected
            ? L"进入一局后将自动展开实时房间、生命与战斗属性看板"
            : L"全量图鉴 / 筛选 / 配装 / 清单可直接使用  ·  进局后点「连接代理」同步实时状态";
        SIZE head_sz{};
        {
            const HGDIOBJ prev_f = SelectObject(item.hDC,
                state.heading_font ? state.heading_font : GetStockObject(DEFAULT_GUI_FONT));
            GetTextExtentPoint32W(item.hDC, headline.c_str(),
                                  static_cast<int>(headline.size()), &head_sz);
            SelectObject(item.hDC, prev_f);
        }
        const int head_left = icon_rc.right + scale(10);
        const int head_right = std::min<int>(area.right - scale(12), head_left + head_sz.cx + scale(4));
        draw_text(headline, RECT{head_left, area.top, head_right, area.bottom},
                  state.heading_font, kColorText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (area.right - head_right > scale(120)) {
            const RECT sep{head_right + scale(8), area.top + scale(9),
                           head_right + scale(9), area.bottom - scale(9)};
            SetDCBrushColor(item.hDC, kColorHairline);
            FillRect(item.hDC, &sep, stock_brush);
            draw_text(subline, RECT{head_right + scale(18), area.top,
                                    area.right - scale(12), area.bottom},
                      state.small_font, kColorMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        return;
    }
    const int character_width = portrait_cards ? area_width - pad * 2 :
        std::clamp(area_width * 24 / 100, scale(230), scale(286));
    RECT character{area.left + pad, area.top + pad,
                   area.left + pad + character_width,
                   portrait_cards ? area.top + pad + scale(76) : area.bottom - pad};
    const int portrait_size = std::min<int>(scale(44), character.bottom - character.top - scale(8));
    RECT portrait{character.left + scale(10),
                  character.top + (character.bottom - character.top - portrait_size) / 2,
                  character.left + scale(10) + portrait_size,
                  character.top + (character.bottom - character.top - portrait_size) / 2 + portrait_size};
    if (RectVisible(item.hDC, &character)) {
    if (state.player_portrait)
        draw_image(state.player_portrait(player_type >= 0 ? player_type : 0), portrait);
    const int character_text_left = portrait.right + scale(12);
    const int character_text_right = character.right - scale(10);
    const int text_top = character.top + (character.bottom - character.top - scale(40)) / 2;
    draw_text(role, RECT{character_text_left, text_top,
                         character_text_right, text_top + scale(22)},
              state.heading_font, kColorText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    const std::wstring player_label = active
        ? L"玩家 " + std::to_wstring(player_index + 1) + L" · 状态已同步"
        : L"离线资料可用";
    draw_text(player_label, RECT{character_text_left, text_top + scale(23),
                                 character_text_right, text_top + scale(41)},
              state.small_font, kColorMuted,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    const int stats_left = portrait_cards ? area.left + pad : character.right + scale(8);
    const int stats_right = area.right - pad;
    const int stats_gap = scale(7);
    const int stats_width = stats_right - stats_left;
    const int card_width = portrait_cards ? (stats_width - stats_gap) / 2 :
        (stats_width - stats_gap * 3) / 4;
    const int card_height = portrait_cards ?
        (area.bottom - pad - character.bottom - stats_gap * 3) / 2 :
        area_height - pad * 2;
    const auto stat_card = [&](int index, const std::wstring& label, const std::wstring& primary,
                               const std::wstring& secondary, COLORREF,
                               const std::function<Gdiplus::Image*()>& load_icon) {
        const int column = portrait_cards ? index % 2 : index;
        const int row = portrait_cards ? index / 2 : 0;
        const int left = stats_left + column * (card_width + stats_gap);
        const int right = column == (portrait_cards ? 1 : 3) ? stats_right : left + card_width;
        const int top = portrait_cards ? character.bottom + stats_gap +
            row * (card_height + stats_gap) : area.top + pad;
        RECT card{left, top, right, top + card_height};
        if (!RectVisible(item.hDC, &card)) return;
        const RECT divider{card.left, card.top + scale(6), card.left + 1, card.bottom - scale(6)};
        SetDCBrushColor(item.hDC, kColorHairline);
        FillRect(item.hDC, &divider, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        const int text_left = card.left + scale(12);
        Gdiplus::Image* icon = load_icon ? load_icon() : nullptr;
        if (icon != nullptr) {
            RECT icon_rect{text_left, card.top, text_left + scale(16), card.top + scale(16)};
            draw_image(icon, icon_rect);
        }
        draw_text(label, RECT{text_left + (icon ? scale(22) : 0), card.top,
                              card.right - scale(7), card.top + scale(17)},
                  state.small_font, kColorMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        draw_text(primary, RECT{text_left, card.top + scale(18),
                                card.right - scale(7), card.top + scale(38)},
                  state.heading_font, kColorText, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        draw_text(secondary, RECT{text_left, card.top + scale(39),
                                  card.right - scale(7), card.top + scale(56)},
                  state.small_font, kColorMuted,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    };

    std::wstring room_primary = L"等待房间状态";
    std::wstring room_secondary = L"进入一局后自动更新";
    if (active && (state.context_flags & isaac_lens::game_context_floor_room) != 0) {
        room_primary = L"第 " + std::to_wstring(state.stage) + L" 层 · " +
            state.room_type_label(state.room_type);
        room_secondary = L"房间 #" + std::to_wstring(state.room_index);
        if ((state.context_flags & isaac_lens::game_context_difficulty_time) != 0) {
            room_secondary += L" · " + state.difficulty_label(state.difficulty) + L" · " +
                state.runtime_label(state.frame_count);
        }
    }
    stat_card(0, L"当前房间", room_primary, room_secondary, kColorWarning,
              [&] { return state.ui_icon ? state.ui_icon(L"door") : nullptr; });

    std::wstring health_primary = L"等待生命回读";
    std::wstring health_secondary = L"红心 · 魂心 · 骨心";
    if (active && (player.flags & isaac_lens::player_state_health) != 0) {
        health_primary = std::to_wstring(player.hearts) + L" / " + std::to_wstring(player.max_hearts) + L" 红心";
        health_secondary = L"魂 " + std::to_wstring(player.soul_hearts) + L" · 骨 " +
            std::to_wstring(player.bone_hearts) + L" · 腐 " + std::to_wstring(player.rotten_hearts);
    }
    stat_card(1, L"生命状态", health_primary, health_secondary,
              RGB(190, 82, 85), [&] { return state.ui_icon ? state.ui_icon(L"heart") : nullptr; });

    std::wstring resource_primary = L"等待资源回读";
    std::wstring resource_secondary = L"硬币 · 炸弹 · 钥匙";
    if (active && (player.flags & isaac_lens::player_state_resources) != 0) {
        resource_primary = L"币 " + std::to_wstring(player.coins) + L" · 炸 " +
            std::to_wstring(player.bombs) + L" · 钥 " + std::to_wstring(player.keys);
        resource_secondary = L"当前玩家的实时口袋";
    }
    stat_card(2, L"资源口袋", resource_primary, resource_secondary,
              RGB(189, 153, 67), [&] { return state.ui_icon ? state.ui_icon(L"coin") : nullptr; });

    std::wstring combat_primary = L"等待属性回读";
    std::wstring combat_secondary = L"伤害 · 射速 · 移速";
    if (active && (player.flags & isaac_lens::player_state_properties) != 0) {
        const float tear_rate = player.max_fire_delay > -0.99f ? 30.0f / (player.max_fire_delay + 1.0f) : 0.0f;
        wchar_t primary_buf[64]{};
        wchar_t secondary_buf[64]{};
        std::swprintf(primary_buf, std::size(primary_buf), L"伤 %.2f · 射 %.2f",
                      static_cast<double>(player.damage), static_cast<double>(tear_rate));
        std::swprintf(secondary_buf, std::size(secondary_buf), L"移速 %.2f · 幸运 %.2f",
                      static_cast<double>(player.move_speed), static_cast<double>(player.luck));
        combat_primary = primary_buf;
        combat_secondary = secondary_buf;
    }
    const int active_item = active && (player.flags & isaac_lens::player_state_slots) != 0
        ? player.active_items[0] : 0;
    stat_card(3, L"战斗属性", combat_primary, combat_secondary,
              RGB(119, 112, 170), [&] { return state.item_icon ? state.item_icon(active_item) : nullptr; });
}
}
