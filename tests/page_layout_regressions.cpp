#include "page_layout_regressions.h"

#include <Windows.h>

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "modifier_ui.h"
#include "mutation_rules.h"
#include "ui_layout.h"
#include "ui_enemy_detail.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
struct Fixture {
    AppState app;
    HFONT font = nullptr;
    std::vector<HWND> checked;
    std::vector<std::vector<HWND>> disjoint;
    explicit Fixture(int width, int height, UINT dpi, PageId page, int category) {
        app.window = CreateWindowExW(0, L"STATIC", L"isolated page geometry", WS_POPUP,
            -30000, -30000, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create native geometry host");
        font = CreateFontW(-MulDiv(16, static_cast<int>(dpi), 96), 0, 0, 0,
            FW_NORMAL, FALSE, FALSE, FALSE, GB2312_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        Require(font != nullptr, "cannot create native geometry font");
        app.active_page = page;
        app.page_title = Make(id_page_title);
        if (page == PageId::pocket) {
            app.pocket_group = Make(id_pocket_group);
            app.pocket_search = Make(id_pocket_search);
            app.pocket_type = Make(id_pocket_type, L"COMBOBOX");
            app.pocket_slot = Make(id_pocket_slot, L"COMBOBOX");
            app.pocket_assign = Make(id_pocket_assign, L"BUTTON", L"放入口袋槽");
            app.pocket_spawn = Make(id_pocket_spawn, L"BUTTON", L"房间中心生成");
            app.pocket_status = Make(id_pocket_status);
            app.pocket_list = Make(id_pocket_list);
            app.pocket_detail = Make(id_pocket_detail);
            for (std::size_t i = 0; i < app.pocket_tabs.size(); ++i)
                app.pocket_tabs[i] = Make(id_pocket_tab_card + static_cast<int>(i));
            disjoint.push_back({app.pocket_search, app.pocket_type, app.pocket_slot,
                app.pocket_assign, app.pocket_spawn, app.pocket_status, app.pocket_list, app.pocket_detail});
        } else if (page == PageId::enemies) {
            app.enemy_group = Make(id_enemy_group);
            app.enemy_search = Make(id_enemy_search);
            app.enemy_variant = Make(id_enemy_variant, L"COMBOBOX");
            app.enemy_combat = Make(id_enemy_combat, L"COMBOBOX");
            app.enemy_family = Make(id_enemy_family, L"COMBOBOX");
            app.enemy_area = Make(id_enemy_area, L"COMBOBOX");
            app.enemy_quantity = Make(id_enemy_quantity);
            app.enemy_generate = Make(id_enemy_generate);
            app.enemy_status = Make(id_enemy_status);
            app.enemy_open_wiki = Make(id_enemy_open_wiki);
            app.enemy_list = Make(id_enemy_list);
            app.enemy_detail = Make(id_enemy_detail);
            app.enemy_detail_body = Make(id_enemy_detail_body);
            for (std::size_t i = 0; i < app.enemy_detail_tabs.size(); ++i)
                app.enemy_detail_tabs[i] = Make(id_enemy_tab_summary + static_cast<int>(i));
            disjoint.push_back({app.enemy_search, app.enemy_variant, app.enemy_combat, app.enemy_family,
                app.enemy_area, app.enemy_quantity, app.enemy_generate, app.enemy_status, app.enemy_open_wiki,
                app.enemy_list, app.enemy_detail, app.enemy_detail_body});
        } else if (page == PageId::loadouts) {
            app.page_message = Make(id_page_message);
            app.loadout_name = Make(id_loadout_name);
            app.loadout_note = Make(id_loadout_note);
            app.loadout_role = Make(id_loadout_role);
            app.loadout_tags = Make(id_loadout_tags);
            app.loadout_save = Make(id_loadout_save);
            app.loadout_refresh = Make(id_loadout_refresh);
            const HWND remove = Make(id_loadout_delete);
            app.loadout_diff = Make(id_loadout_diff);
            app.loadout_apply = Make(id_loadout_apply);
            app.loadout_apply_values = Make(id_loadout_apply_values);
            app.checkpoint_create = Make(id_checkpoint_create);
            app.checkpoint_restore = Make(id_checkpoint_restore);
            app.checkpoint_auto = Make(id_checkpoint_auto);
            app.checkpoint_status = Make(id_checkpoint_status);
            app.loadout_apply_resources = Make(id_loadout_apply_resources);
            app.loadout_apply_health = Make(id_loadout_apply_health);
            app.loadout_apply_charge = Make(id_loadout_apply_charge);
            app.loadout_apply_trinkets = Make(id_loadout_apply_trinkets);
            app.loadout_apply_cards = Make(id_loadout_apply_cards);
            app.loadout_apply_pills = Make(id_loadout_apply_pills);
            app.loadout_list = Make(id_loadout_list);
            app.loadout_status = Make(id_loadout_status);
            for (std::size_t i = 0; i < app.loadout_field_labels.size(); ++i)
                app.loadout_field_labels[i] = Make(2000 + static_cast<int>(i));
            disjoint.push_back({app.page_message, app.loadout_name, app.loadout_note, app.loadout_role,
                app.loadout_tags, app.loadout_save, app.loadout_refresh, remove, app.loadout_diff,
                app.loadout_apply, app.loadout_apply_values, app.checkpoint_create, app.checkpoint_restore,
                app.checkpoint_auto, app.checkpoint_status, app.loadout_apply_resources, app.loadout_apply_health,
                app.loadout_apply_charge, app.loadout_apply_trinkets, app.loadout_apply_cards,
                app.loadout_apply_pills, app.loadout_list, app.loadout_status,
                app.loadout_field_labels[0], app.loadout_field_labels[1],
                app.loadout_field_labels[2], app.loadout_field_labels[3]});
        } else if (page == PageId::history) {
            Make(id_log_group);
            app.game_event_filter = Make(id_game_event_filter, L"COMBOBOX");
            app.game_event_clear = Make(id_game_event_clear);
            app.game_event_status = Make(id_game_event_status);
            app.history_undo = Make(id_history_undo);
            app.log_export = Make(id_log_export);
            app.game_event_label = Make(2000);
            app.mutation_history_label = Make(2001);
            app.runtime_log_label = Make(2002);
            app.game_event_list = Make(id_game_event_list);
            app.history_list = Make(id_history_list);
            app.log_list = Make(id_log);
            disjoint.push_back({app.game_event_filter, app.game_event_clear, app.game_event_status,
                app.history_undo, app.log_export, app.game_event_label, app.mutation_history_label,
                app.runtime_log_label, app.game_event_list, app.history_list, app.log_list});
        } else if (page == PageId::settings) {
            app.page_message = Make(id_page_message);
            app.portrait_toggle = Make(id_portrait_toggle);
            app.pin_toggle = Make(id_pin_toggle);
            app.hotkey_toggle = Make(id_hotkey_toggle);
            app.settings_status = Make(id_settings_status);
            app.hotkey_settings = Make(id_hotkey_settings);
            app.diag_export = Make(id_diag_export);
            app.connection_diagnostics = Make(id_connection_diagnostics);
            disjoint.push_back({app.page_message, app.pin_toggle, app.hotkey_toggle, app.settings_status,
                app.hotkey_settings, app.diag_export, app.connection_diagnostics});
        } else if (page == PageId::modifier) {
            app.room_group = Make(id_room_group);
            app.modifier_values_group = Make(id_modifier_values_group);
            app.pickup_category = Make(id_pickup_category, L"COMBOBOX");
            app.pickup_search = Make(id_pickup_search);
            app.pickup_item = Make(id_pickup_item, L"COMBOBOX");
            app.pickup_method = Make(id_pickup_method, L"COMBOBOX");
            app.pickup_count = Make(id_pickup_count);
            app.pickup_preview = Make(id_pickup_preview);
            app.pickup_status = Make(id_pickup_status);
            app.room_pickup_edit = Make(id_room_pickup_edit);
            Make(id_room_spawn_pickup);
            for (std::size_t i = 0; i < app.modifier_tabs.size(); ++i)
                app.modifier_tabs[i] = Make(id_modifier_tab_life + static_cast<int>(i));
            disjoint.push_back({app.pickup_category, app.pickup_search, app.pickup_item, app.pickup_method,
                app.pickup_count, app.pickup_preview, app.pickup_status, app.room_pickup_edit});
            if (category == 4) {
                app.room_status = Make(id_room_status);
                app.room_capability = Make(id_room_capability);
                app.room_preset_combo = Make(id_room_preset_combo, L"COMBOBOX");
                app.room_reference = Make(id_room_reference);
                app.room_target_edit = Make(id_room_target_edit);
                app.room_enemy_edit = Make(id_room_enemy_edit);
                for (int id : {id_room_clear, id_room_previous, id_room_open_doors, id_room_reroll,
                    id_room_reset, id_room_entities, id_room_teleport, id_room_spawn_enemy}) Make(id);
            } else {
                for (std::size_t i = 0; i < app.modifier_rows.size(); ++i) {
                    const auto value = static_cast<ModifierRow>(i);
                    if (modifier_ui::RowCategory(value) != category) continue;
                    auto& row = app.modifier_rows[i];
                    row.label = Make(id_modifier_row_label_base + static_cast<int>(i));
                    row.edit = Make(id_modifier_row_edit_base + static_cast<int>(i));
                    row.minus = Make(id_modifier_row_minus_base + static_cast<int>(i));
                    row.plus = Make(id_modifier_row_plus_base + static_cast<int>(i));
                    row.status = Make(id_modifier_row_status_base + static_cast<int>(i));
                    std::vector<HWND> line{row.label, row.edit, row.minus, row.plus, row.status};
                    if (mutation_rules::ModifierRowSupportsPin(value) || mutation_rules::ModifierRowSupportsActions(value)) {
                        row.pin = Make(id_modifier_row_pin_base + static_cast<int>(i));
                        line.push_back(row.pin);
                    }
                    disjoint.push_back(std::move(line));
                }
            }
        } else if (page == PageId::teleport) app.teleport_panel = Make(2000);
        else if (page == PageId::trinkets) app.trinket_panel = Make(2000);
        else app.page_message = Make(id_page_message);
    }
    ~Fixture() { if (app.window) DestroyWindow(app.window); if (font) DeleteObject(font); }
    HWND Make(int id, const wchar_t* kind = L"STATIC", const wchar_t* text = L"字段") {
        const DWORD extra = _wcsicmp(kind, L"COMBOBOX") == 0 ? CBS_DROPDOWNLIST : 0;
        const HWND control = CreateWindowExW(0, kind, text, WS_CHILD | WS_VISIBLE | extra,
            0, 0, 1, 1, app.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
        Require(control != nullptr, "cannot create layout child");
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        checked.push_back(control);
        return control;
    }
    RECT Bounds(HWND control) const {
        RECT bounds{};
        Require(GetWindowRect(control, &bounds), "cannot read native child bounds");
        MapWindowPoints(HWND_DESKTOP, app.window, reinterpret_cast<POINT*>(&bounds), 2);
        return bounds;
    }
};
}

void RunPageLayoutRegressions() {
    const auto previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    struct Restore { DPI_AWARENESS_CONTEXT previous; ~Restore() { if (previous) SetThreadDpiAwarenessContext(previous); } } restore{previous};
    const ui::LayoutHooks hooks{modifier_ui::RowCategory,
        mutation_rules::ModifierRowSupportsPin, mutation_rules::ModifierRowSupportsActions};
    unsigned cases = 0, failures = 0;
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        for (bool portrait : {false, true}) {
            const std::vector<SIZE> sizes = portrait
                ? std::vector{SIZE{430,600}, SIZE{480,760}, SIZE{620,1000}}
                : std::vector{SIZE{1000,650}, SIZE{1000,680}, SIZE{1000,760},
                    SIZE{1180,650}, SIZE{1180,700}, SIZE{1180,760}, SIZE{1180,770}, SIZE{1180,780},
                    SIZE{1600,650}, SIZE{1600,760}, SIZE{1600,1000}};
            for (const SIZE size : sizes) {
                RECT adjusted{0, 0, s(size.cx), s(size.cy)};
                Require(AdjustWindowRectExForDpi(&adjusted, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                    FALSE, WS_EX_COMPOSITED, dpi), "cannot model supported window frame");
                const int width = s(size.cx) * 2 - (adjusted.right - adjusted.left);
                const int height = s(size.cy) * 2 - (adjusted.bottom - adjusted.top);
                for (PageId page : {PageId::pocket, PageId::enemies, PageId::loadouts, PageId::history,
                    PageId::settings, PageId::modifier, PageId::data, PageId::teleport, PageId::trinkets}) {
                    for (int category = 0; category != (page == PageId::modifier ? 5 : 1); ++category) {
                        ++cases;
                        Fixture fixture(width, height, dpi, page, category);
                        ui::LayoutControls(fixture.app, fixture.app.window, dpi, portrait, category, hooks);
                        RECT client{}; GetClientRect(fixture.app.window, &client);
                        RECT document = client;
                        if (portrait) document.bottom += fixture.app.portrait_scroll_max;
                        unsigned local_failures = 0;
                        for (HWND control : fixture.checked) {
                            if (portrait && control == fixture.app.page_title) continue;
                            const RECT bounds = fixture.Bounds(control);
                            // A narrow room reference is intentionally parked
                            // offscreen by the existing layout contract.
                            if (control == fixture.app.room_reference && bounds.right <= 0) continue;
                            if (bounds.left < document.left || bounds.top < 0 || bounds.right > document.right ||
                                bounds.bottom > document.bottom || bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
                                if (local_failures++ < 2) std::cout << "  outside id=" << GetDlgCtrlID(control)
                                    << " bounds=" << bounds.left << ',' << bounds.top << ',' << bounds.right << ',' << bounds.bottom
                                    << " limit=" << document.right << ',' << document.bottom << '\n';
                            }
                        }
                        for (const auto& line : fixture.disjoint)
                            for (std::size_t i = 0; i < line.size(); ++i)
                                for (std::size_t j = i + 1; j < line.size(); ++j) {
                                    const auto first = fixture.Bounds(line[i]), second = fixture.Bounds(line[j]);
                                    RECT overlap{};
                                    if (IntersectRect(&overlap, &first, &second)) {
                                        if (local_failures++ < 2) std::cout << "  overlap ids=" << GetDlgCtrlID(line[i])
                                            << ',' << GetDlgCtrlID(line[j]) << '\n';
                                    }
                                }
                        if (local_failures) {
                            ++failures;
                            std::cout << "  page_geometry_failure page=" << static_cast<int>(page)
                                << " category=" << category << " portrait=" << portrait << " dpi=" << dpi
                                << " outer=" << size.cx << 'x' << size.cy << " issues=" << local_failures << '\n';
                        }
                    }
                }
            }
        }
    }
    std::cout << "  page_geometry_cases=" << cases << " failures=" << failures << '\n';
    Require(failures == 0, "supported page geometry contains clipping or overlapping controls");
}

void RunEnemyHeaderDrawingBounds() {
    unsigned cases = 0;
    for (UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto s = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
        for (int height : {82, 96, 112}) {
            ++cases;
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = s(460);
            info.bmiHeader.biHeight = -s(160);
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* pixels = nullptr;
            const HDC dc = CreateCompatibleDC(nullptr);
            const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
            Require(dc && bitmap && pixels, "cannot create native header canary canvas");
            const auto old = SelectObject(dc, bitmap);
            const RECT canvas{0,0,s(460),s(160)};
            constexpr COLORREF canary = RGB(11, 91, 173);
            const HBRUSH brush = CreateSolidBrush(canary);
            FillRect(dc, &canvas, brush);
            DeleteObject(brush);
            const HWND caption = CreateWindowExW(0, L"STATIC",
                L"怪物档案\r\n普通怪物 · 小头目 · 头目\r\n请选择左侧实体",
                WS_POPUP, -30000,-30000,1,1,nullptr,nullptr,nullptr,nullptr);
            const HFONT title = CreateFontW(-s(22),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
            const HFONT body = CreateFontW(-s(16),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,
                DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
            Require(caption && title && body, "cannot create native header sample");
            const std::vector<EnemyEntry> enemies;
            ui::EnemyDetailDrawingState state;
            state.dpi=dpi;state.title_font=title;state.body_font=body;state.enemy_database=&enemies;
            DRAWITEMSTRUCT item{};
            item.hDC=dc;item.hwndItem=caption;
            item.rcItem={s(20),s(20),s(440),s(20+height)};
            ui::DrawEnemyDetail(item,state);
            GdiFlush();
            bool contained = true;
            const auto* values = static_cast<const DWORD*>(pixels);
            constexpr DWORD expected = 11u << 16 | 91u << 8 | 173u;
            for (int y=0;y<canvas.bottom;++y) for(int x=0;x<canvas.right;++x) {
                if ((x<item.rcItem.left || x>=item.rcItem.right || y<item.rcItem.top || y>=item.rcItem.bottom) &&
                    (values[y*canvas.right+x] & 0xffffffu) != expected) contained=false;
            }
            DeleteObject(title);DeleteObject(body);DestroyWindow(caption);
            SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
            Require(contained,"native enemy header draws outside its supported summary rectangle");
        }
    }
    std::cout << "  enemy_header_drawing_bounds_cases=" << cases << " failures=0\n";
}
}

#if defined(ISAAC_LENS_PAGE_GEOMETRY_PROBE)
int main() {
    try { isaac_lens::controller::tests::RunPageLayoutRegressions();
        isaac_lens::controller::tests::RunEnemyHeaderDrawingBounds(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
