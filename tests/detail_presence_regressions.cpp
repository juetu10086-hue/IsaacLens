#include <Windows.h>
#include <Richedit.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include "item_library_controller.h"
#include "trinket_inventory.h"
using namespace isaac_lens::controller;
namespace {
void Require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::wstring Text(HWND control){std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(control))+1,L'\0');
    text.resize(static_cast<std::size_t>(GetWindowTextW(control,text.data(),static_cast<int>(text.size()))));return text;}
struct Fixture {
    AppState app;
    HMODULE rich=LoadLibraryW(L"Msftedit.dll");
    Fixture(){
        Require(rich!=nullptr,"RichEdit unavailable");
        app.window=CreateWindowExW(0,L"STATIC",L"isolated detail lifecycle",WS_POPUP,
            -30000,-30000,800,600,nullptr,nullptr,nullptr,nullptr);
        Require(app.window!=nullptr,"detail host unavailable");
        app.item_details=Make(L"RICHEDIT50W");
        app.item_header=Make(L"STATIC");app.item_id_edit=Make(L"EDIT");
        app.detail_search=Make(L"EDIT");app.detail_filter_status=Make(L"STATIC");
        app.detail_clear=Make(L"BUTTON");app.source_copy=Make(L"BUTTON");
        for(auto& tab:app.detail_tabs)tab=Make(L"BUTTON");
    }
    ~Fixture(){DestroyWindow(app.window);FreeLibrary(rich);}
    HWND Make(const wchar_t* type){const DWORD style=WS_CHILD | (lstrcmpiW(type,L"RICHEDIT50W")==0?ES_MULTILINE:0);
        auto result=CreateWindowExW(0,type,L"",style,
        0,0,300,200,app.window,nullptr,rich,nullptr);Require(result!=nullptr,"detail control unavailable");return result;}
};
}
int wmain(int argc,wchar_t** argv)try{
    if(argc!=2)return 2;
    const auto root=std::filesystem::absolute(argv[1]);
    HMODULE sqlite=LoadLibraryExW((root/L"sqlite3.dll").c_str(),nullptr,LOAD_WITH_ALTERED_SEARCH_PATH);
    Require(sqlite!=nullptr,"package SQLite runtime unavailable");
    struct Unload{HMODULE module;~Unload(){FreeLibrary(module);}} unload{sqlite};
    ItemLibraryController items;Require(items.LoadRichDatabase(root/L"isaac_lens.db")>=720,"actual item data unavailable");
    Fixture fixture;
    ItemLibraryViewContext context;context.app=&fixture.app;context.rich_edit_module=fixture.rich;
    int selected=0;unsigned transitions=0;context.selected_item_id=&selected;
    context.detail_presence_changed=[&]{++transitions;};
    items.ShowItemDetails(0,context);
    Require(!fixture.app.detail_has_selection&&transitions==0,"initial empty presence is wrong");
    Require(Text(fixture.app.item_details).find(L"离线浏览无需连接游戏")!=std::wstring::npos,"empty recovery missing");
    items.ShowItemDetails(1,context);
    Require(fixture.app.detail_has_selection&&selected==1&&transitions==1,"selection did not request chrome update");
    for(int i=0;i<100;++i)items.ShowItemDetails(1,context);
    Require(transitions==1,"unchanged selection requests repeated visibility/layout");
    SetWindowTextW(fixture.app.detail_search,L"不会匹配空白提示的旧关键词");
    items.ShowItemDetails(0,context);
    Require(!fixture.app.detail_has_selection&&transitions==2&&
        Text(fixture.app.item_details).find(L"离线浏览无需连接游戏")!=std::wstring::npos,
        "empty state was hidden by an old detail keyword");
    // Encoded trinket rows are negative, not an empty inventory selection.
    items.ShowItemDetails(isaac_lens::trinket_inventory::RowKey(1),context);
    Require(fixture.app.detail_has_selection&&transitions==3,"owned trinket incorrectly hides detail tools");
    items.ShowItemDetails(1,context);
    Require(fixture.app.detail_has_selection&&transitions==3,"trinket to item switch unnecessarily rebuilds chrome");
    std::cout<<"detail_presence_transitions=3 identical_selection_updates=100 repeated_layout_requests=0 old_keyword_recovery=passed\n";
    return 0;
}catch(const std::exception& error){std::cerr<<"[FAIL] "<<error.what()<<'\n';return 1;}
