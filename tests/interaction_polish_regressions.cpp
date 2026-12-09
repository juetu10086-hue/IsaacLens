#include "interaction_polish_regressions.h"
#include <Windows.h>
#include <CommCtrl.h>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>
#include "ui_action_presentation.h"
#include "ui_visibility.h"
#include "ui_layout.h"
#include "ui_quick_layout.h"
#include "ui_helpers.h"
#include "trinket_operation_state.h"

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition,const char* message) {if(!condition)throw std::runtime_error(message);}
struct Fixture {
    AppState app;
    Fixture(int width,int height) {
        app.window=CreateWindowExW(0,L"STATIC",L"isolated interaction fixture",WS_POPUP,
            -30000,-30000,width,height,nullptr,nullptr,nullptr,nullptr);
        Require(app.window!=nullptr,"cannot create interaction fixture");
        app.quick_hint=Make(id_quick_hint);
        app.state_text=Make(id_state);
        app.page_title=Make(id_page_title);
        app.item_header=Make(id_item_header);
        app.item_details=Make(id_item_details);
        app.detail_more=Make(id_detail_more);
        app.detail_search=Make(id_detail_search);
        app.detail_filter_status=Make(id_detail_filter_status);
        Make(id_info_group);
        for(std::size_t i=0;i<4;++i)app.detail_tabs[i]=Make(id_detail_effects+static_cast<int>(i));
        for(int id:{id_refresh,id_inject,id_unload,id_emergency_stop,id_global_search})Make(id);
        app.inject_button=GetDlgItem(app.window,id_inject);
        app.unload_button=GetDlgItem(app.window,id_unload);
        app.emergency_stop=GetDlgItem(app.window,id_emergency_stop);
        app.global_search_button=GetDlgItem(app.window,id_global_search);
    }
    ~Fixture(){DestroyWindow(app.window);}
    HWND Make(int id) const {
        const auto control=CreateWindowExW(0,L"STATIC",L"fixture",WS_CHILD|WS_VISIBLE,
            0,0,10,10,app.window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),nullptr,nullptr);
        Require(control!=nullptr,"cannot create interaction control");return control;
    }
    RECT Bounds(HWND control) const {
        RECT rect{};Require(GetWindowRect(control,&rect)!=FALSE,"cannot read interaction bounds");
        MapWindowPoints(HWND_DESKTOP,app.window,reinterpret_cast<POINT*>(&rect),2);return rect;
    }
};
bool Shown(HWND control){return (GetWindowLongPtrW(control,GWL_STYLE)&WS_VISIBLE)!=0;}
LRESULT CALLBACK PaintCounter(HWND window,UINT message,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data){
    if(message==WM_SETTEXT||message==WM_SHOWWINDOW)++*reinterpret_cast<unsigned*>(data);
    if(message==WM_NCDESTROY)RemoveWindowSubclass(window,PaintCounter,id);
    return DefSubclassProc(window,message,wp,lp);
}
}
void RunInteractionPolishRegressions(){
    Require(ui::ActionMenuLabel(L"装备饰品",true,L"旧原因")==L"装备饰品","enabled action retained stale reason");
    Require(ui::ActionMenuLabel(L"装备饰品",false,L"饰品槽已满；仍可吞下。")==L"装备饰品（饰品槽已满）","disabled action lost useful reason");
    Require(ui::ActionMenuLabel(L"吞下",false,L"")==L"吞下（当前不可执行）","empty reason not handled");
    const std::wstring long_reason(31,L'长');
    const auto emoji_reason=long_reason+L"\U0001f600很长";
    Require(ui::ActionMenuLabel(L"操作",false,emoji_reason).find(L'\xd83d')==std::wstring::npos,"menu truncation split surrogate pair");
    unsigned gates=0;
    for(unsigned flags=0;flags<256;++flags){
        trinket_panel::ViewState state;
        state.connected=(flags&1)!=0;state.active=(flags&2)!=0;state.advanced=(flags&4)!=0;
        state.writable=(flags&8)!=0;state.slots_valid=(flags&16)!=0;state.busy=(flags&32)!=0;
        state.commands_stopped=(flags&64)!=0;state.capabilities=(flags&128)?mutation_capability_trinket_actions:0;
        state.capacity=1;state.slot_zero=1;
        for(auto action:{trinket_actions::Action::equip,trinket_actions::Action::smelt,trinket_actions::Action::spawn}){
            const auto available=trinket_panel::EvaluateOperation(state,action,true,false);
            const auto label=ui::ActionMenuLabel(L"饰品操作",available.allowed,available.reason);
            Require(available.allowed?label==L"饰品操作":label.size()>5,"disabled action has no readable reason");++gates;
        }
    }
    unsigned layouts=0,feedback_cases=0;
    for(UINT dpi:{96u,120u,144u,192u})for(bool portrait:{false,true}){
        const auto s=[dpi](int value){return MulDiv(value,static_cast<int>(dpi),96);};
        for(PageId page:{PageId::overview,PageId::library,PageId::recommendations}){
            Fixture fixture(s(portrait?480:1180),s(760));fixture.app.active_page=page;
            const std::wstring feedback=L"添加道具 · 已接收，等待游戏确认";
            ui::SetText(fixture.app.quick_hint,feedback);
            for(bool selected:{false,true,false}){
                fixture.app.detail_has_selection=selected;
                ui_visibility::Apply(fixture.app,fixture.app.window,portrait,0,{});
                ui::LayoutControls(fixture.app,fixture.app.window,dpi,portrait,0,{});
                Require(Shown(fixture.app.detail_search)==selected && Shown(fixture.app.item_header)==selected,
                    "empty detail still shows nonfunctional tools or cannot recover");
                for(HWND tab:fixture.app.detail_tabs)Require(Shown(tab)==selected,"detail tabs ignore selection state");
                Require(Shown(fixture.app.detail_more)&&Shown(fixture.app.item_details)&&Shown(fixture.app.quick_hint),
                    "empty state lost navigation, explanation or operation feedback");
                if(!selected){const auto panel=fixture.Bounds(GetDlgItem(fixture.app.window,id_info_group));
                    const auto body=fixture.Bounds(fixture.app.item_details);
                    Require(body.top-panel.top<=s(80)&&body.bottom<=panel.bottom,"empty state retains large hidden-toolbar gap");}
                unsigned changes=0;
                SetWindowSubclass(fixture.app.quick_hint,PaintCounter,1,reinterpret_cast<DWORD_PTR>(&changes));
                for(int i=0;i<100;++i)ui_visibility::Apply(fixture.app,fixture.app.window,portrait,0,{});
                Require(changes==0,"identical visibility refresh rewrites feedback");
                RemoveWindowSubclass(fixture.app.quick_hint,PaintCounter,1);
                ++layouts;
            }
            wchar_t text[128]{};GetWindowTextW(fixture.app.quick_hint,text,128);
            Require(text==feedback,"page visibility overwrote operation feedback");++feedback_cases;
        }
        Fixture fixture(s(480),s(600));fixture.app.portrait_quick_mode=true;
        ui::SetText(fixture.app.quick_hint,L"结果未确认，请核对游戏");
        for(int tab=0;tab<4;++tab){int previous=fixture.app.quick_tab;fixture.app.quick_tab=tab;
            ui_visibility::Apply(fixture.app,fixture.app.window,true,0,{});
            ui_visibility::ApplyQuickTab(fixture.app,fixture.app.window,previous);
            ui::LayoutControls(fixture.app,fixture.app.window,dpi,true,0,{});
            wchar_t text[128]{};GetWindowTextW(fixture.app.quick_hint,text,128);
            Require(std::wstring(text)==L"结果未确认，请核对游戏","quick tab hides or replaces outcome feedback");
            const auto feedback=fixture.Bounds(fixture.app.quick_hint);
            const auto title=fixture.Bounds(fixture.app.page_title);
            Require(Shown(fixture.app.quick_hint)&&feedback.top>title.bottom&&feedback.bottom<=s(600),"quick feedback is not anchored below content");
            ++feedback_cases;
        }
    }
    std::cout<<"  disabled_reason_gate_cases="<<gates<<" empty_detail_layout_cases="<<layouts
        <<" feedback_persistence_cases="<<feedback_cases<<" unchanged_feedback_messages=0\n";
}
}
