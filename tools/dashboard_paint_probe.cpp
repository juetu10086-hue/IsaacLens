#include <Windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "ui_dashboard_drawing.h"
using namespace isaac_lens::controller::ui;
namespace {
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Canvas {
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    Canvas(int width, int height) {
        BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* pixels = nullptr;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        Require(dc && bitmap, "cannot create render canvas");
        old = SelectObject(dc, bitmap);
        RECT full{0,0,width,height}; SetDCBrushColor(dc, RGB(255,0,255));
        FillRect(dc,&full,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    ~Canvas() { SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); }
    void Save(const std::filesystem::path& path) {
        Require(!std::filesystem::exists(path), "refusing to overwrite preview");
        UINT count=0,bytes=0; Gdiplus::GetImageEncodersSize(&count,&bytes);
        std::vector<unsigned char> data(bytes);
        auto* codecs=reinterpret_cast<Gdiplus::ImageCodecInfo*>(data.data());
        Require(Gdiplus::GetImageEncoders(count,bytes,codecs)==Gdiplus::Ok,"PNG encoder unavailable");
        for(UINT i=0;i<count;++i) if(std::wstring(codecs[i].MimeType)==L"image/png") {
            GdiFlush(); Gdiplus::Bitmap image(bitmap,nullptr);
            Require(image.Save(path.c_str(),&codecs[i].Clsid)==Gdiplus::Ok,"cannot save preview"); return;
        }
        throw std::runtime_error("PNG encoder missing");
    }
};
struct Fixture {
    std::array<isaac_lens::PlayerState,isaac_lens::kMaxPlayers> players{};
    DashboardDrawingState state;
    Gdiplus::Image portrait, door, heart, coin, item;
    HFONT heading_font_handle=nullptr,small_font_handle=nullptr,title_font_handle=nullptr;
    unsigned image_requests=0;
    std::filesystem::path font;
    Fixture(const std::filesystem::path& root):
        portrait((root/L"player_portraits/0.png").c_str()),door((root/L"ui_icons/door.png").c_str()),
        heart((root/L"ui_icons/heart.png").c_str()),coin((root/L"ui_icons/coin.png").c_str()),
        item((root/L"item_icons/001.png").c_str()),font(root/L"fonts/SmileySans-Oblique.otf") {
        Require(portrait.GetLastStatus()==Gdiplus::Ok && item.GetLastStatus()==Gdiplus::Ok,"actual artwork missing");
        AddFontResourceExW(font.c_str(),FR_PRIVATE,nullptr);
        auto& player=players[0];
        player.flags=isaac_lens::player_state_type|isaac_lens::player_state_health|
            isaac_lens::player_state_resources|isaac_lens::player_state_properties|isaac_lens::player_state_slots;
        player.hearts=6;player.max_hearts=8;player.soul_hearts=4;player.bone_hearts=1;
        player.coins=99;player.bombs=25;player.keys=12;player.damage=7.5f;player.max_fire_delay=5.f;
        player.move_speed=1.25f;player.luck=3.f;player.active_items[0]=1;
        state.players=&players;state.stage=4;state.room_index=87;
        state.context_flags=isaac_lens::game_context_floor_room|isaac_lens::game_context_difficulty_time;
        state.player_type_label=[](int){return L"以撒";};state.room_type_label=[](int){return L"宝箱房";};
        state.difficulty_label=[](int){return L"困难";};state.runtime_label=[](std::uint32_t){return L"12:34";};
        state.player_portrait=[&](int){++image_requests;return &portrait;};
        state.item_icon=[&](int){++image_requests;return &item;};
        state.ui_icon=[&](const std::wstring& key){++image_requests;return key==L"door"?&door:key==L"heart"?&heart:&coin;};
        state.adjust_color=[](COLORREF value,int){return value;};
    }
    ~Fixture() { ClearFonts(); RemoveFontResourceExW(font.c_str(),FR_PRIVATE,nullptr); }
    void ClearFonts() { for(HFONT font_handle:{heading_font_handle,small_font_handle,title_font_handle}) if(font_handle) DeleteObject(font_handle); }
    void Fonts(UINT dpi) {
        ClearFonts();state.dpi=dpi;
        const auto make=[dpi](int px,int weight,const wchar_t* face) {return CreateFontW(-MulDiv(px,static_cast<int>(dpi),96),0,0,0,weight,
            FALSE,FALSE,FALSE,GB2312_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,face);};
        heading_font_handle=make(16,FW_SEMIBOLD,L"Microsoft YaHei UI");small_font_handle=make(14,FW_NORMAL,L"Microsoft YaHei UI");title_font_handle=make(22,FW_NORMAL,L"Smiley Sans Oblique");
        state.heading_font=heading_font_handle;state.small_font=small_font_handle;state.title_font=title_font_handle;
    }
    void Mode(unsigned mode) {state.inventory_active=mode!=0;state.pipe_connected=mode!=0;state.selected_player_index=mode==3?isaac_lens::kMaxPlayers+1:0;
        players[0].flags=mode==2?isaac_lens::player_state_type:isaac_lens::player_state_type|isaac_lens::player_state_health|
            isaac_lens::player_state_resources|isaac_lens::player_state_properties|isaac_lens::player_state_slots;}
};
}
int wmain(int argc,wchar_t** argv) try {
    if(argc!=4) return 2;
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token=0;
    Require(Gdiplus::GdiplusStartup(&token,&input,nullptr)==Gdiplus::Ok,"GDI+ unavailable");
    struct Shutdown {ULONG_PTR token;~Shutdown(){Gdiplus::GdiplusShutdown(token);}} shutdown{token};
    Fixture fixture(std::filesystem::absolute(argv[1]));
    const int logical_height=std::stoi(argv[3]);
    unsigned cases=0;
    for(UINT dpi:{96u,120u,144u,192u}) for(int width:{956,1136,1540}) for(unsigned mode=0;mode<4;++mode) {
        fixture.Fonts(dpi);fixture.Mode(mode);
        const int w=MulDiv(width,static_cast<int>(dpi),96),h=MulDiv(logical_height,static_cast<int>(dpi),96);
        Canvas canvas(w+16,h+16);DRAWITEMSTRUCT draw{};draw.hDC=canvas.dc;draw.rcItem={8,8,w+8,h+8};
        DrawGameStateDashboard(draw,fixture.state);
        Require(GetPixel(canvas.dc,0,0)==RGB(255,0,255) && GetPixel(canvas.dc,w+12,h+12)==RGB(255,0,255),"dashboard escaped its bounds");
        ++cases;
    }
    fixture.Fonts(96);fixture.Mode(1);
    Canvas benchmark(1136,logical_height);DRAWITEMSTRUCT draw{};draw.hDC=benchmark.dc;draw.rcItem={0,0,1136,logical_height};
    for(bool partial:{false,true}) {
        SelectClipRgn(benchmark.dc,nullptr);
        if(partial) IntersectClipRect(benchmark.dc,900,0,1136,logical_height);
        fixture.image_requests=0;std::vector<double> times;
        for(int i=0;i<200;++i) {const auto before=std::chrono::steady_clock::now();DrawGameStateDashboard(draw,fixture.state);GdiFlush();
            times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-before).count());}
        std::sort(times.begin(),times.end());
        std::cout<<std::fixed<<std::setprecision(6)<<(partial?"partial":"full")<<"_paint count=200 p50_ms="<<times[100]<<" p95_ms="<<times[190]<<" image_requests="<<fixture.image_requests<<'\n';
    }
    Canvas preview(1136,logical_height*3+16);draw.hDC=preview.dc;
    for(unsigned mode=0;mode<3;++mode) {fixture.Mode(mode);const int y=static_cast<int>(mode)*(logical_height+8);
        draw.rcItem={0,y,1136,y+logical_height};DrawGameStateDashboard(draw,fixture.state);}
    preview.Save(std::filesystem::absolute(argv[2]));
    std::cout<<"dashboard_bounds_cases="<<cases<<" failures=0\n";
    return 0;
} catch(const std::exception& error) {std::cerr<<"[FAIL] "<<error.what()<<'\n';return 1;}
