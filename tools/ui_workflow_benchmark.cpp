#include <Windows.h>
#include <CommCtrl.h>
#include <Richedit.h>
#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "detail_renderer.h"
#include "item_library_controller.h"

using namespace isaac_lens::controller;
namespace {
using Clock = std::chrono::steady_clock;
void Require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::string Digest(const std::wstring& source) {
    UCHAR hash[32]{};
    Require(source.size() * sizeof(wchar_t) <= ULONG_MAX, "sample too large");
    Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(source.data())),
        static_cast<ULONG>(source.size() * sizeof(wchar_t)), hash, sizeof(hash)) >= 0, "hash failed");
    constexpr char hex[]="0123456789abcdef";
    std::string result; for (auto value : hash) { result += hex[value >> 4]; result += hex[value & 15]; }
    return result;
}
struct Fixture {
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    AppState app;
    ItemLibraryViewContext context;
    std::vector<isaac_lens::CollectibleStack> inventory;
    isaac_lens::PlayerState player{};
    int selected = 0;
    Fixture() {
        Require(rich != nullptr, "cannot load RichEdit");
        app.window=CreateWindowExW(0,L"STATIC",L"isolated workflow fixture",WS_POPUP|WS_VISIBLE|WS_CLIPCHILDREN,
            -30000,-30000,1180,760,nullptr,nullptr,nullptr,nullptr);
        Require(app.window != nullptr, "cannot create fixture host");
        app.item_details=Make(MSFTEDIT_CLASS,WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,420,450);
        app.item_header=Make(L"STATIC");
        for (HWND& tab : app.detail_tabs) tab=Make(L"BUTTON");
        app.item_id_edit=Make(L"EDIT");app.detail_search=Make(L"EDIT");app.detail_clear=Make(L"BUTTON");
        app.source_copy=Make(L"BUTTON");app.detail_filter_status=Make(L"STATIC");
        app.search_edit=Make(L"EDIT");app.search_filter_status=Make(L"STATIC");app.search_filter_reset=Make(L"BUTTON");
        app.search_results=Make(L"LISTBOX",LBS_OWNERDRAWFIXED|LBS_NODATA|LBS_NOINTEGRALHEIGHT,300,400);
        app.recommendations=Make(L"LISTBOX",LBS_HASSTRINGS|LBS_OWNERDRAWFIXED|LBS_NOINTEGRALHEIGHT,300,400);
        app.active_page=PageId::library;
        context.app=&app;context.collectibles=&inventory;context.selected_item_id=&selected;
        context.rich_edit_module=rich;context.player=&player;
        context.inventory_active=true;context.game_context_available=true;
        context.stage=3;context.stage_type=0;context.room_type=1;context.difficulty=0;
        player.flags=isaac_lens::player_state_type|isaac_lens::player_state_resources|
            isaac_lens::player_state_health|isaac_lens::player_state_properties|
            isaac_lens::player_state_combat|isaac_lens::player_state_slots;
        player.damage=3.5f;player.move_speed=1.f;player.tear_range=260.f;player.shot_speed=1.f;
        player.max_fire_delay=10.f;player.hearts=6;player.max_hearts=6;
    }
    ~Fixture() { detail::InvalidateRender(app.item_details);if(app.window)DestroyWindow(app.window);if(rich)FreeLibrary(rich); }
    HWND Make(const wchar_t* kind,DWORD flags=0,int width=1,int height=1) const {
        auto handle=CreateWindowExW(0,kind,L"",WS_CHILD|WS_VISIBLE|flags,0,0,width,height,app.window,nullptr,nullptr,nullptr);
        Require(handle != nullptr,"cannot create fixture control");return handle;
    }
};
template<class Action,class Fingerprint> void Sample(const char* phase,int size,int index,Action action,Fingerprint fingerprint) {
    const auto start=Clock::now();action();
    const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    const auto text=fingerprint();
    std::cout<<phase<<','<<size<<','<<index<<','<<ms<<','<<Digest(text)<<'\n';
}
std::wstring ListFingerprint(HWND list) {
    std::wstring result;
    const LRESULT count=SendMessageW(list,LB_GETCOUNT,0,0);
    Require(count>=0,"cannot read list count");
    for(LRESULT i=0;i<count;++i) {
        const auto length=SendMessageW(list,LB_GETTEXTLEN,static_cast<WPARAM>(i),0);
        Require(length>=0,"cannot read row length");
        std::wstring text(static_cast<std::size_t>(length)+1,L'\0');
        SendMessageW(list,LB_GETTEXT,static_cast<WPARAM>(i),reinterpret_cast<LPARAM>(text.data()));
        text.resize(static_cast<std::size_t>(length));
        result+=std::to_wstring(SendMessageW(list,LB_GETITEMDATA,static_cast<WPARAM>(i),0))+L":"+text+L"\n";
    }
    return result;
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=2)return 2;
    try {
        Fixture fixture;ItemLibraryController library;
        const auto root=std::filesystem::absolute(argv[1]);
        Require(library.LoadRichDatabase(root/L"isaac_lens.db")>=720,"incomplete database");
        library.LoadWikiCaches(root,fixture.context);library.MergeWikiFallbacksIntoLocalNames();
        library.LoadMetadata(root/L"item_metadata.tsv");library.LoadSearchAliases(root/L"item_search_aliases_zh.tsv");
        library.LoadItemPools(root/L"item_pools_repp.tsv");library.LoadItemEffects(root/L"item_effects.tsv");
        library.LoadRecommendationRules(root/L"recommendation_rules.tsv");library.RebuildWikiSynergyIndex();library.RebuildSearchIndex();
        std::cout<<std::fixed<<std::setprecision(6)<<"phase,inventory,sample,total_ms,output_sha256\n";
        const std::vector<int> owned{1,2,3,4,7,12,20,25,32,34,46,52,68,69,71,79,81,98,101,105,
            108,118,122,129,132,145,149,153,165,168,182,189,198,202,212,214,222,224,228,237,
            245,261,268,273,280,297,307,313,331,352,356,369,374,395,401,408,414,419,425,436,
            447,453,459,476,477,483,499,506,514,533,553,562,568,572,577,584,589,595,600,608,
            619,628,633,640,649,658,665,673,678,685,692,698,703,710,714,719,723,728,732};
        for(int inventory_size : {0,8,32,96}) {
            fixture.inventory.clear();
            for(int i=0;i<inventory_size;++i)fixture.inventory.push_back({owned[static_cast<std::size_t>(i)],1});
            for(int sample=0;sample<12;++sample) {
                fixture.player.coins=sample;
                Sample("recommend_resources",inventory_size,sample,[&]{library.RefreshRecommendations(fixture.context);},
                    [&]{return ListFingerprint(fixture.app.recommendations);});
                Sample("recommend_identical",inventory_size,sample,[&]{library.RefreshRecommendations(fixture.context);},
                    [&]{return ListFingerprint(fixture.app.recommendations);});
                fixture.player.active_charges[0]=sample;
                Sample("recommend_charge",inventory_size,sample,[&]{library.RefreshRecommendations(fixture.context);},
                    [&]{return ListFingerprint(fixture.app.recommendations);});
            }
            for(int mode=0;mode<6;++mode) {
                fixture.context.search_sort_mode=mode;int query_index=0;
                for(const auto* query : {L"",L"狗头",L"伤害",L"妈刀",L"619",L"Rock-Bottom",L"硫磺火"}) {
                    SetWindowTextW(fixture.app.search_edit,query);
                    Sample("search",inventory_size,mode*7+query_index,[&]{library.RefreshSearchResults(fixture.context);},[&]{
                        std::wstring ids;for(int id:library.SearchResultIds())ids+=std::to_wstring(id)+L",";return ids;});
                    ++query_index;
                }
            }
        }
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
