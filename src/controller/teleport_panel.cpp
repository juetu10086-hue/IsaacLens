#include "teleport_panel.h"
#include "boss_practice_live_panel.h"
#include "teleport_rules.h"
#include "room_operations.h"
#include "item_library_controls.h"
#include "ui_helpers.h"
#include "ui_control_style.h"
#include "catalog_interaction_rules.h"
#include "room_catalog.h"
#include "text_utils.h"
#include <Windowsx.h>
#include <CommCtrl.h>
#include <Uxtheme.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <span>
#include <sstream>
#include <unordered_set>
#include <vector>
#include <optional>
#include <memory>

namespace isaac_lens::controller::teleport_panel {
namespace {
constexpr COLORREF background=RGB(24,19,18),field=RGB(27,23,22),paper=RGB(246,235,214),
    muted=RGB(190,161,126),selected=RGB(69,50,41),accent=RGB(190,69,50);
bool HasRoomContext(const ViewState& state) {
 constexpr auto required=isaac_lens::game_context_floor_room;
 return (state.context_flags&required)==required;
}
bool HasModeContext(const ViewState& state) {
 return (state.context_flags&isaac_lens::game_context_difficulty_time)!=0&&
     state.difficulty>=0&&state.difficulty<=3;
}
bool IsGreedMode(const ViewState& state) {
 return HasModeContext(state)&&(state.difficulty==2||state.difficulty==3);
}
bool ModeAllowed(const ViewState& state,int mode) {
 return mode==teleport::index||mode==teleport::room_type||!IsGreedMode(state);
}
bool Ready(const ViewState& state) {
 return state.connected&&state.active&&state.advanced&&state.session!=0&&state.ready&&
     HasRoomContext(state);
}
enum Id { category=1,search,area,kind,list,title,detail,preview,go,cancel,status,manual,manual_go,practice };
struct Entry {
 int file=0,type=0,variant=0,subtype=0,shape=1,width=15,height=9,difficulty=0;
 bool greed=false; int mode=teleport::layout, route=0;
 std::wstring name,enemies,source,note;
 std::vector<room_catalog::Point> points;
};
std::wstring Widen(const std::string& s) {
 if(s.empty())return {};
 int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
 if(n<=0)return {};std::wstring w(n,0);
 MultiByteToWideChar(CP_UTF8,0,s.data(),static_cast<int>(s.size()),w.data(),n);return w;
}
std::wstring Text(HWND h) {int n=GetWindowTextLengthW(h);std::wstring s(n+1,0);GetWindowTextW(h,s.data(),n+1);s.resize(n);return s;}
LRESULT CALLBACK FieldPaint(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR combo) {
 if(m==WM_NCDESTROY)RemoveWindowSubclass(w,FieldPaint,id);
 if(!combo && m==WM_KEYDOWN && GetDlgCtrlID(w)==search) {
  if(HWND parent=GetParent(w); parent!=nullptr &&
     ui::HandleSearchEditNavigation(w,GetDlgItem(parent,list),wp,GetDlgItem(parent,go))) {
   return 0;
  }
 }
 if(combo && m==WM_ERASEBKGND)return 1;
 if(m==WM_PAINT) {
  if(combo) {
   PAINTSTRUCT ps{};HDC dc=BeginPaint(w,&ps);RECT r{};GetClientRect(w,&r);
   HBRUSH dc_brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
   SetDCBrushColor(dc,field);FillRect(dc,&r,dc_brush);
   SetDCBrushColor(dc,GetFocus()==w?muted:selected);FrameRect(dc,&r,dc_brush);
   auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)));
   SetBkMode(dc,TRANSPARENT);SetTextColor(dc,IsWindowEnabled(w)?paper:muted);
   int pad=MulDiv(8,GetDpiForWindow(w),96);RECT text=r;text.left+=pad;text.right-=pad*3;
   auto label=Text(w);DrawTextW(dc,label.c_str(),-1,&text,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
   int x=r.right-pad*2,y=r.bottom/2;auto oldpen=SelectObject(dc,GetStockObject(DC_PEN));SetDCPenColor(dc,muted);
   MoveToEx(dc,x-pad/2,y-2,nullptr);LineTo(dc,x,y+2);LineTo(dc,x+pad/2,y-2);
   SelectObject(dc,oldpen);SelectObject(dc,old);EndPaint(w,&ps);return 0;
  }
  auto result=DefSubclassProc(w,m,wp,lp);
  if(GetWindowTextLengthW(w)==0) {
   HDC dc=GetDC(w);RECT r{};GetClientRect(w,&r);r.left+=4;
   auto old=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(w,WM_GETFONT,0,0)));
   SetBkMode(dc,TRANSPARENT);SetTextColor(dc,muted);
   DrawTextW(dc,GetDlgCtrlID(w)==search?L"搜索中文名、拼音首字母或编码":L"本层索引 -20～168",-1,&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
   SelectObject(dc,old);ReleaseDC(w,dc);
  }
  return result;
 }
 auto result=DefSubclassProc(w,m,wp,lp);
 if(m==WM_SETFOCUS||m==WM_KILLFOCUS||m==WM_ENABLE||m==CB_SETCURSEL)InvalidateRect(w,nullptr,FALSE);
 return result;
}
const wchar_t* TypeName(int type) {
 static const wchar_t* names[]={L"全部房型",L"普通房",L"商店",L"错误房",L"宝箱房",L"头目房",L"小头目房",
 L"隐藏房",L"超级隐藏房",L"赌博房",L"诅咒房",L"挑战房",L"图书馆",L"献祭房",L"恶魔房",L"天使房",
 L"夹层",L"头目车轮战",L"干净卧室",L"肮脏卧室",L"宝库",L"骰子房",L"黑市",L"贪婪出口房",
 L"星象房",L"废弃传送入口",L"废弃传送出口",L"隐秘出口",L"蓝色房间",L"究极隐藏房"};
 return type>=0 && type<30?names[type]:L"其他房型";
}
std::wstring AreaName(const Entry& e) {
 std::wstring name=e.file>=0 && e.file<=36?teleport::stages[e.file].name:L"未知章节";
 // STB is shared by both floors; the stage selector specifies the actual floor.
 auto p=name.find(L" 一层");if(p!=std::wstring::npos)name.erase(p);
 if(e.file==33)name=L"尸宫";
 return e.greed?L"贪婪模式 · "+name:name;
}
std::wstring Code(const Entry& e) {
 if(e.mode==teleport::room_type)return L"本层房型 "+std::to_wstring(e.type)+L"（执行时查找实际房间）";
 if(e.mode==teleport::stage){auto s=teleport::GetStage(e.variant);return s?L"stage "+Widen(s->command):L"不可传送";}
 return Widen(teleport::LayoutCommand(e.variant,e.type,e.file));
}
std::wstring EntryKey(const Entry& e) {
 if(e.mode==teleport::index)return {};
 return std::to_wstring(e.mode)+L"|"+std::to_wstring(e.file)+L"|"+
     std::to_wstring(e.type)+L"|"+std::to_wstring(e.variant)+L"|"+
     std::to_wstring(e.route)+(e.greed?L"|1":L"|0");
}
const wchar_t* Purpose(int t) {
 switch(t) {
 case 2:return L"用硬币购买道具和补给；商店等级、角色和本局状态会影响内容。";
 case 4:return L"通常可获取道具。部分布局为空、二选一或带补货机，以实际生成结果为准。";
 case 5:return L"进入头目战斗场景。敌人出现后可能立刻攻击，击败后可能结束本局。";
 case 7:case 8:case 29:return L"探索隐藏奖励。布局中的奖励由游戏种子和道具池决定。";
 case 14:return L"可能需要用生命交换道具；进入不代表本局正常路线条件已满足。";
 case 15:return L"查看天使房奖励；攻击雕像可能触发战斗。";
 case 13:return L"献祭地刺会消耗生命，并可能触发奖励、战斗或路线变化。";
 case 21:return L"中央骰子可能重置道具或楼层，请先看点数再触碰。";
 case 17:return L"连续多波头目战斗，进入前准备好生命与配装。";
 default:return L"查看该房型的布局与内容。传送到布局会新建测试房，不等于移动到本层已有房间。";
 }
}
struct Panel {
 HWND window=nullptr,owner=nullptr; std::array<HWND,16> controls{}; HFONT font=nullptr,heading=nullptr;
 HBRUSH bg=CreateSolidBrush(background),fg=CreateSolidBrush(field);
 std::vector<Entry> entries;std::vector<std::size_t> filtered;ReadState read;Send send;
 std::filesystem::path export_root;
 std::filesystem::path loaded_catalog;
 std::filesystem::path favorites_path;
 std::unordered_set<std::wstring> favorites;
 std::vector<std::wstring> recent_run_keys;
 bool filling=false,waiting=false,await_arrival=false,teleport_accepted=false;
 bool search_dirty=false,list_valid=true,detail_rendered=false;
 ULONGLONG search_due=0;
 std::optional<std::size_t> rendered_entry;
 Entry pending;ULONGLONG started=0;std::uint64_t session=0,request_id=0,sent_sequence=0,run_boundary=0;
 int departure_stage=0,departure_stage_type=0;
 std::wstring message=L"选择中文目的地（右键列表可收藏常用项），右侧查看说明，再点击传送。";
 int scale(int n)const{return MulDiv(n,static_cast<int>(GetDpiForWindow(window)),96);}
 HWND h(int id)const{return controls[id];}
 ~Panel(){if(font)DeleteObject(font);if(heading)DeleteObject(heading);DeleteObject(bg);DeleteObject(fg);}
 HWND control(int id,const wchar_t* cls,const wchar_t* text,DWORD style,DWORD ex=0) {
  return controls[id]=CreateWindowExW(ex,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,1,1,window,
      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),nullptr,nullptr);
 }
 void Fonts() {
  if(font)DeleteObject(font);if(heading)DeleteObject(heading);
  font=CreateFontW(-scale(15),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
  heading=CreateFontW(-scale(21),0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
  for(auto c:controls)if(c)SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
  SendMessageW(h(title),WM_SETFONT,reinterpret_cast<WPARAM>(heading),FALSE);
  SendMessageW(h(list),LB_SETITEMHEIGHT,0,scale(54));
 }
 void CreateControls() {
  control(category,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL);
  for(auto s:{L"常用 Boss 目的地",L"本层按房型传送",L"离线房间布局",L"楼层与章节",L"★ 收藏与本局最近"})SendMessageW(h(category),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s));
  SendMessageW(h(category),CB_SETCURSEL,0,0);
  control(search,L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,WS_EX_CLIENTEDGE);
  SendMessageW(h(search),EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"搜索：腐妈 / jscl / xxf / 宝箱房 / 编码"));
  control(area,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL);
  SendMessageW(h(area),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"全部章节"));
  SendMessageW(h(area),CB_SETITEMDATA,0,-1);
  for(int i=0;i<=36;++i)if(i==0||teleport::GetStage(i)||i==36){Entry e;e.file=i;auto s=AreaName(e);auto n=SendMessageW(h(area),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));SendMessageW(h(area),CB_SETITEMDATA,n,i);}
  SendMessageW(h(area),CB_SETCURSEL,0,0);
  control(kind,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_TABSTOP|WS_VSCROLL);
  for(int i=0;i<30;++i)SendMessageW(h(kind),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(TypeName(i)));
  SendMessageW(h(kind),CB_SETCURSEL,0,0);
  for(int id:{category,area,kind})item_library_controls::InstallDarkPopupCombo(h(id),60+id);
  control(list,L"LISTBOX",L"",LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_NODATA|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP,WS_EX_CLIENTEDGE);
  control(title,L"STATIC",L"选择一个目的地",SS_LEFT|SS_NOPREFIX);
  control(detail,L"EDIT",L"",ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL|WS_TABSTOP,WS_EX_CLIENTEDGE);
  control(preview,L"STATIC",L"",SS_OWNERDRAW);
  control(go,L"BUTTON",L"传送到此处",BS_OWNERDRAW|WS_TABSTOP);
  control(cancel,L"BUTTON",L"取消后续步骤",BS_OWNERDRAW|WS_TABSTOP);
  control(status,L"STATIC",L"",SS_LEFT|SS_NOPREFIX);
  control(manual,L"EDIT",L"",ES_AUTOHSCROLL|WS_TABSTOP,WS_EX_CLIENTEDGE);
  SendMessageW(h(manual),EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"高级：本层索引 -20～168"));
  SendMessageW(h(manual),EM_SETLIMITTEXT,4,0);
  control(manual_go,L"BUTTON",L"按编号传送",BS_OWNERDRAW|WS_TABSTOP);
  control(practice,L"BUTTON",L"Boss 练习场",BS_OWNERDRAW|WS_TABSTOP);
  for(auto c:controls)if(c)SetWindowTheme(c,L"DarkMode_Explorer",nullptr);
  for(int id:{search,manual})SetWindowSubclass(h(id),FieldPaint,90+id,0);
  ui::controls::InstallControlFeedbackTree(window);
  Fonts();SetTimer(window,1,300,nullptr);
 }
 void Layout() {
  RECT r{};GetClientRect(window,&r);int w=r.right,ht=r.bottom,p=scale(12),gap=scale(12),row=scale(32);
  // The host gives portrait pages a tall scrolling document. A narrow
  // landscape panel has no such document, so it must keep the compact columns.
  if(w<scale(900)&&ht>=scale(888)){
   int full=w-2*p,half=(full-gap)/2;
   auto move=[&](int id,int xx,int y,int ww,int hh){ui::MoveWindowIfChanged(h(id),xx,y,std::max(1,ww),std::max(1,hh),TRUE);};
   move(category,p,p,full-scale(170),scale(230));
   move(practice,p+full-scale(160),p,scale(160),row);
   move(search,p,p+scale(44),full,row);
   move(area,p,p+scale(84),half,scale(300));
   move(kind,p+half+gap,p+scale(84),half,scale(300));
   move(list,p,p+scale(124),full,scale(270));
   move(manual,p,p+scale(404),full-scale(142)-gap,row);
   move(manual_go,p+full-scale(142),p+scale(404),scale(142),row);
   move(title,p,p+scale(450),full,scale(36));
   move(detail,p,p+scale(492),full,scale(198));
   ui::ShowControl(h(preview),true);
   move(preview,p,p+scale(698),full,scale(68));
   move(go,p,p+scale(774),half,row);
   move(cancel,p+half+gap,p+scale(774),half,row);
   move(status,p,p+scale(814),full,scale(50));
   return;
  }
  int left=(w-3*p)*43/100,right=w-left-3*p,x=left+2*p;
  auto move=[&](int id,int xx,int y,int ww,int hh){ui::MoveWindowIfChanged(h(id),xx,y,std::max(1,ww),std::max(1,hh),TRUE);};
  move(category,p,p,left,scale(230));move(search,p,p+row+gap,left,row);
  move(area,p,p+(row+gap)*2,(left-gap)/2,scale(300));move(kind,p+(left+gap)/2,p+(row+gap)*2,(left-gap)/2,scale(300));
  // Reserve the action/status footer first. At the host's minimum logical
  // panel height (324), the list still has 58 px and every action remains in
  // bounds; growing the window gives that remaining space to the list/detail.
  const int status_height=scale(54);
  const int status_y=ht-p-status_height;
  const int action_y=status_y-gap-row;
  const int list_y=p+(row+gap)*3;
  move(list,p,list_y,left,action_y-gap-list_y);
  move(manual,p,action_y,left-scale(124)-gap,row);move(manual_go,p+left-scale(124),action_y,scale(124),row);
  move(title,x,p,right-scale(180),scale(36));
  move(practice,x+right-scale(170),p,scale(170),row);
  const int detail_y=p+scale(46);
  const int detail_space=action_y-gap-detail_y;
  int preview_height=std::min(scale(130),detail_space-scale(112)-gap);
  if(preview_height<scale(68))preview_height=0;
  move(detail,x,detail_y,right,detail_space-preview_height-(preview_height>0?gap:0));
  ui::ShowControl(h(preview),preview_height>0);
  move(preview,x,action_y-preview_height-gap,right,preview_height);
  move(go,x,action_y,(right-gap)*60/100,row);move(cancel,x+(right-gap)*60/100+gap,action_y,(right-gap)*40/100,row);
  move(status,p,status_y,w-2*p,status_height);
 }
 std::optional<std::size_t> SourceAt(LRESULT row)const {
  if(!list_valid||row<0||static_cast<std::size_t>(row)>=filtered.size())return {};
  const auto source=filtered[static_cast<std::size_t>(row)];
  return source<entries.size()?std::optional<std::size_t>(source):std::nullopt;
 }
 const Entry* Selected()const {auto source=SourceAt(SendMessageW(h(list),LB_GETCURSEL,0,0));return source?&entries[*source]:nullptr;}
 void LoadFavorites() {
  favorites.clear();
  if(favorites_path.empty())return;
  std::ifstream input(favorites_path);
  if(!input.is_open())return;
  std::string header;
  if(!std::getline(input,header)||header!="ISAAC_LENS_TELEPORT_FAV 1")return;
  std::string line;
  while(std::getline(input,line)&&favorites.size()<256){
   if(!line.empty()&&line.back()=='\r')line.pop_back();
   if(!line.empty())favorites.insert(Widen(line));
  }
 }
 void SaveFavorites() const {
  if(favorites_path.empty())return;
  std::error_code ec;
  std::filesystem::create_directories(favorites_path.parent_path(),ec);
  std::ofstream out(favorites_path,std::ios::trunc);
  if(!out.is_open())return;
  out<<"ISAAC_LENS_TELEPORT_FAV 1\n";
  std::vector<std::wstring> sorted(favorites.begin(),favorites.end());
  std::sort(sorted.begin(),sorted.end());
  for(const auto& k:sorted){
   const int n=WideCharToMultiByte(CP_UTF8,0,k.data(),static_cast<int>(k.size()),nullptr,0,nullptr,nullptr);
   if(n<=0)continue;
   std::string utf8(static_cast<std::size_t>(n),'\0');
   WideCharToMultiByte(CP_UTF8,0,k.data(),static_cast<int>(k.size()),utf8.data(),n,nullptr,nullptr);
   out<<utf8<<"\n";
  }
 }
 void RecordRecentArrival(const Entry& e) {
  const auto key=EntryKey(e);
  if(key.empty())return;
  recent_run_keys.erase(std::remove(recent_run_keys.begin(),recent_run_keys.end(),key),recent_run_keys.end());
  recent_run_keys.insert(recent_run_keys.begin(),key);
  if(recent_run_keys.size()>12)recent_run_keys.resize(12);
 }
 void Load(const std::filesystem::path& path) {
  bool committed=false;
  try {
  std::vector<Entry> next;
  auto boss=[&](const wchar_t* name,int f,int t,int v,int route,const wchar_t* note){Entry e;e.name=name;e.file=f;e.type=t;e.variant=v;e.route=route;e.note=note;e.source=L"离线房间布局与控制台变量表";next.push_back(e);};
  boss(L"精神错乱",0,5,3414,26,L"前往虚空，再进入精神错乱战斗布局。不是只在普通房生成一个怪物。");
  boss(L"母亲（腐妈）",33,5,1,33,L"前往尸宫二层，再进入母亲竞技场。会跳过支线路线收集，不替你补齐剧情条件。");
  boss(L"死寂（Hush / 蓝婴）",13,5,0,13,L"前往蓝子宫，再进入死寂专属头目房。");
  boss(L"超级撒但（大撒旦）",0,5,5000,16,L"前往暗室，再进入超级撒但竞技场。战斗和结局可能立即影响本局。");
  boss(L"祸兽与四骑士",35,16,666,35,L"前往家，再进入祸兽试炼入口。包含横版战斗场景，不是普通房刷怪。");
  boss(L"祸兽（最终试炼）",35,16,671,35,L"前往家，再进入祸兽试炼。跳过前置战斗可能影响剧情与角色状态，建议使用测试存档。");
  boss(L"教条（教义）",35,1,1000,56,L"前往入睡后的家，再进入教条战斗布局。跳过正常剧情可能影响后续过场。");
  boss(L"妈妈",0,5,1060,43,L"前往深牢二层，再进入妈妈战斗布局。");
  boss(L"妈妈的心脏",0,5,1080,46,L"前往子宫二层，再进入妈妈的心脏战斗布局。");
  boss(L"它还活着",0,5,1090,46,L"前往子宫二层，再进入它还活着的战斗布局。");
  boss(L"以撒",0,5,3380,15,L"前往教堂，再进入以撒战斗布局。");
  boss(L"撒但",0,5,3600,14,L"前往阴间，再进入撒但战斗布局。");
  boss(L"羔羊",0,5,5130,16,L"前往暗室，再进入羔羊战斗布局。");
  const auto boss_count=next.size();
  for(int t=1;t<30;++t)if(t!=25&&t!=26){Entry e;e.mode=teleport::room_type;e.type=t;e.name=TypeName(t);e.note=L"不切换楼层、不创建布局。执行时查找当前维度已有的该类房间；本层没有则不传送。有多个时选择索引最小的一间。";next.push_back(e);}
  for(int i=1;i<static_cast<int>(std::size(teleport::stages));++i)if(auto s=teleport::GetStage(i)){Entry e;e.mode=teleport::stage;e.variant=i;e.name=s->name;e.note=L"切换至指定章节，进入该层起始房。会重新生成楼层，无法用上一房按钮恢复原楼层。";next.push_back(e);}
  auto catalog=room_catalog::ReadFile(path);
  if(!catalog.CanCommit()) {
   if(!entries.empty()&&loaded_catalog==path){message=L"房间资料重载未完成，已保留上次目录；请检查完整发布包后重新打开。";Tick();return;}
   message=L"房间资料未能完整读取，请使用完整发布包。常用目的地仍可查看。";
   entries.swap(next);loaded_catalog.clear();committed=true;Filter(false);InvalidateRect(h(list),nullptr,FALSE);return;
  }
  next.reserve(next.size()+catalog.records.size());
  for(auto& row:catalog.records) {
   Entry e;e.file=row.file;e.greed=row.greed;e.type=row.type;e.variant=row.variant;e.subtype=row.subtype;e.shape=row.shape;e.width=row.width;e.height=row.height;e.difficulty=row.difficulty;e.enemies=std::move(row.enemies);e.source=std::move(row.source);e.points=std::move(row.points);
    e.name=std::wstring(TypeName(e.type))+L" · 布局 "+std::to_wstring(e.variant);
    if(e.type==5&&!e.enemies.empty())e.name=e.enemies+L" · "+std::to_wstring(e.variant);
    // Transfer the exact offline preview into curated destinations as well.
    for(std::size_t i=0;i<boss_count;++i){auto& b=next[i];if(b.file==e.file&&b.type==e.type&&b.variant==e.variant&&!e.greed){b.width=e.width;b.height=e.height;b.shape=e.shape;b.points=e.points;b.enemies=e.enemies;b.source=e.source;}}
    next.push_back(std::move(e));
  }
  message=L"已载入 "+std::to_wstring(catalog.records.size())+L" 个离线布局；资料来自下载缓存，实际行为以游戏版本为准。";
  if(catalog.rejected)message+=L" 已跳过 "+std::to_wstring(catalog.rejected)+L" 条格式异常资料。";
  // Allocate the path before committing the record identities.
  auto next_path=path;entries.swap(next);loaded_catalog.swap(next_path);committed=true;
  Filter(false);InvalidateRect(h(list),nullptr,FALSE);
  }catch(const std::exception&){
   filling=false;
   if(committed){list_valid=false;message=L"房间资料已读取，但目的地列表刷新失败；请重新搜索后再传送。";}
   else message=L"房间资料读取失败，已保留原目录；请检查完整发布包后重新打开。";
   Tick();
  }
 }
 void ScheduleFilter() {
  search_dirty=true;search_due=GetTickCount64()+150;
  if(!SetTimer(window,2,150,nullptr)&&!ui::IsImeComposing(h(search)))Filter();
  Tick();
 }
 void Filter(bool preserve=true) {
  if(filling)return;
  if(ui::IsImeComposing(h(search))){ScheduleFilter();return;}
  const auto selected_source=preserve?SourceAt(SendMessageW(h(list),LB_GETCURSEL,0,0)):std::nullopt;
  const auto top_source=preserve?SourceAt(SendMessageW(h(list),LB_GETTOPINDEX,0,0)):std::nullopt;
  filling=true;int c=static_cast<int>(SendMessageW(h(category),CB_GETCURSEL,0,0));
  auto a=SendMessageW(h(area),CB_GETCURSEL,0,0);int file=static_cast<int>(SendMessageW(h(area),CB_GETITEMDATA,a,0));
  int type=static_cast<int>(SendMessageW(h(kind),CB_GETCURSEL,0,0));auto q=Text(h(search));
  std::vector<std::size_t> next;
  next.reserve(entries.size());
  for(std::size_t i=0;i<entries.size();++i){const auto&e=entries[i];
   bool match=false;
   if(c==0)match=e.route>0;
   else if(c==1)match=e.mode==teleport::room_type;
   else if(c==2)match=e.mode==teleport::layout&&e.route==0;
   else if(c==3)match=e.mode==teleport::stage;
   else {
    const auto key=EntryKey(e);
    match=!key.empty()&&(favorites.contains(key)||
        std::find(recent_run_keys.begin(),recent_run_keys.end(),key)!=recent_run_keys.end());
   }
   if(!match)continue;if(c==2&&((file>=0&&e.file!=file)||(type>0&&e.type!=type)))continue;
   if(!q.empty()){
    const std::wstring hay=text::Lowercase(e.name+L" "+AreaName(e)+L" "+Code(e)+L" "+e.enemies);
    const std::wstring hay_py=hay+L" "+text::PinyinInitials(hay);
    if(!text::MatchesMultiTokenSearch(hay_py,q))continue;
   }
   next.push_back(i);
  }
  const auto position=ui::RestoreProjectionPosition(next,selected_source,top_source);
  const bool recovered=!list_valid;
  const bool changed=next!=filtered||!list_valid;
  const bool suspended=changed&&ui::SuspendRedrawIfVisible(h(list));
  if(changed){
   filtered.swap(next);
   const auto result=SendMessageW(h(list),LB_SETCOUNT,filtered.size(),0);
   if(result==LB_ERR||result==LB_ERRSPACE){
    filtered.swap(next);list_valid=false;filling=false;
    ui::ResumeRedrawIfSuspended(h(list),suspended);
    message=L"目的地列表刷新失败，未改动原资料；请重新搜索后再传送。";Tick();return;
   }
   list_valid=true;
  }
  if(SendMessageW(h(list),LB_GETCURSEL,0,0)!=position.selected)
   SendMessageW(h(list),LB_SETCURSEL,position.selected,0);
  if(!filtered.empty()&&SendMessageW(h(list),LB_GETTOPINDEX,0,0)!=position.top)
   SendMessageW(h(list),LB_SETTOPINDEX,position.top,0);
  ui::ResumeRedrawIfSuspended(h(list),suspended);
  KillTimer(window,2);search_dirty=false;
  if(recovered)message=L"目的地列表已恢复，可以重新选择并传送。";
  ui::SetControlEnabled(h(area),c==2);ui::SetControlEnabled(h(kind),c==2);filling=false;Selection(!preserve);
 }
 bool Supported(const Entry&e)const{return !e.greed && (e.mode!=teleport::layout || !Code(e).empty());}
 void Selection(bool force=false) {
  const auto source=SourceAt(SendMessageW(h(list),LB_GETCURSEL,0,0));
  if(detail_rendered&&!force&&rendered_entry==source){Tick();return;}
  rendered_entry=source;detail_rendered=true;
  auto e=Selected();if(!e){ui::SetText(h(title),L"没有匹配的目的地");ui::SetText(h(detail),L"换个关键词，或清空搜索后再选。");InvalidateRect(h(preview),nullptr,FALSE);Tick();return;}
  ui::SetText(h(title),e->name);
  std::wstring text=e->note.empty()?Purpose(e->type):e->note;
  text+=L"\r\n\r\n到哪里\r\n";
  if(e->route>0)text+=teleport::GetStage(e->route)->name;
  else text+=e->mode==teleport::room_type?L"当前楼层、当前维度":e->mode==teleport::stage?e->name:AreaName(*e);
  text+=L"\r\n\r\n传送编码\r\n"+(Code(*e).empty()?L"无可用编码（仅查看资料）":Code(*e));
  if(e->route>0)text+=L"\r\n先切层：stage "+Widen(teleport::GetStage(e->route)->command);
  if(e->mode==teleport::layout){text+=L"\r\n\r\n布局资料\r\n房型："+std::wstring(TypeName(e->type))+L"  子型："+std::to_wstring(e->subtype)+L"\r\n尺寸："+std::to_wstring(e->width)+L" × "+std::to_wstring(e->height)+L"  形状编号："+std::to_wstring(e->shape);
   if(!e->enemies.empty())text+=L"\r\n可能出现："+e->enemies;
   if(e->file>0&&e->route==0)text+=L"\r\n专属布局需要对应章节；不在该章时会先切换楼层。";
  }
  text+=L"\r\n\r\n注意\r\n";
  text+=!Supported(*e)?L"该条为贪婪或未使用章节资料，目前只供查看，不提供不明目标传送。":L"仅用于单机普通局。先备份存档；跨层不可撤销，Boss 战可能触发结局。测试布局不保证补齐剧情、解锁与过场。";
  if(!e->source.empty())text+=L"\r\n\r\n来源记录\r\n"+e->source;
  ui::SetText(h(detail),text);SendMessageW(h(detail),EM_SETSEL,0,0);SendMessageW(h(detail),EM_SCROLLCARET,0,0);
  ui::SetText(h(go),e->route?L"前往 Boss 战斗":e->mode==teleport::stage?L"前往此楼层":L"传送到此处");InvalidateRect(h(preview),nullptr,FALSE);Tick();
 }
 void Begin(bool manual_mode) {
  if(!ui::CatalogueActionReady(manual_mode,search_dirty,ui::IsImeComposing(h(search)))){
   if(!ui::IsImeComposing(h(search)))Filter();
   message=L"搜索结果尚未确认；请先完成输入并选择目的地，再点击传送。";Tick();return;
  }
  if(!read||!send||waiting||await_arrival)return;auto state=read();if(!Ready(state)||state.busy)return;
  const auto confirmed_boundary=run_boundary;
  Entry target;if(manual_mode){int code=0;if(!room::ParseRoomTarget(Text(h(manual)),code)){message=L"请输入 -20～168 的本层地图索引，不要填写房间布局编码。";Tick();return;}target.mode=teleport::index;target.variant=code;target.name=L"本层索引 "+std::to_wstring(code);}
  else {auto e=Selected();if(!e||!Supported(*e))return;target=*e;}
  if(!ModeAllowed(state,target.mode)){message=L"当前是贪婪模式；此目录的普通布局和章节不适用，可使用本层房型或索引传送。";Tick();return;}
  int route=target.route;
  if(target.mode==teleport::layout&&route==0&&target.file>0&&!teleport::MatchesFile(target.file,state.stage,state.stage_type))route=target.file;
  const auto stage_target=teleport::GetStage(route);
  bool cross=stage_target&&(stage_target->number!=state.stage||stage_target->type!=state.stage_type);
  std::wstring warning=L"目的地："+target.name+L"\r\n\r\n";
  if(cross)warning+=L"将先前往「"+std::wstring(stage_target->name)+L"」，确认楼层回读后再进入目的地。切换楼层会重建地图，无法撤销。\r\n\r\n";
  warning+=target.mode==teleport::index?L"该编号必须在当前楼层存在，否则不会传送。":target.mode==teleport::room_type?L"只查找本层已有房间，不存在则不传送。":L"将进入测试布局或切换章节，可能触发战斗、结局或跳过剧情。请使用已备份的单机普通局。";
  if(MessageBoxW(owner,warning.c_str(),L"确认房间传送",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return;
  // Read and validate again after the modal confirmation.
  const auto confirmed=read();
  if(confirmed_boundary!=run_boundary||!Ready(confirmed)||!ModeAllowed(confirmed,cross?teleport::stage:target.mode)||confirmed.busy||confirmed.session!=state.session||
     confirmed.stage!=state.stage||confirmed.stage_type!=state.stage_type||confirmed.room!=state.room){
   message=L"确认期间游戏状态已变化，请重新选择目的地。";Tick();return;
  }
  state=confirmed;
  std::wstring error;request_id=0;teleport_accepted=false;
  bool ok=cross?send(route,teleport::stage,0,0,error,&request_id):
      send(target.mode==teleport::room_type?target.type:target.variant,target.mode,
          target.mode==teleport::layout?target.type:0,target.mode==teleport::layout?target.file:0,
          error,&request_id);
  if(ok&&request_id!=0){
   pending=target;pending.route=route;waiting=cross;await_arrival=!cross;
   started=GetTickCount64();session=state.session;sent_sequence=state.sequence;
   departure_stage=state.stage;departure_stage_type=state.stage_type;
   message=cross?L"正在切换楼层；收到本次结果并回读到目标楼层后才会继续，可取消后续步骤。":
       L"指令已发送；等待本次执行结果和目的地状态回读，请恢复游戏运行。";
  }else message=L"传送未建立："+(error.empty()?L"请求编号不可用，请重新连接代理。":error);
  Tick();
 }
 bool ArrivalMatches(const ViewState& state) const {
  if(!Ready(state)||!ModeAllowed(state,pending.mode)||state.busy||!teleport_accepted||state.session!=session||
      state.sequence<=sent_sequence)return false;
  if(pending.mode==teleport::stage){auto dest=teleport::GetStage(pending.variant);
   return dest&&state.stage==dest->number&&state.stage_type==dest->type;}
  const auto dest=teleport::GetStage(pending.route);
  const bool same_floor=dest?state.stage==dest->number&&state.stage_type==dest->type:
      state.stage==departure_stage&&state.stage_type==departure_stage_type;
  if(!same_floor)return false;
  if(pending.mode==teleport::index)return state.room==pending.variant;
  if(pending.mode==teleport::room_type)return state.room_type==pending.type;
  // The protocol exposes room type, not the layout variant. Report only what
  // was actually read back; a successful dispatch is not exact-layout proof.
  return pending.mode==teleport::layout&&state.room_type==pending.type&&
      (pending.file<=0||teleport::MatchesFile(pending.file,state.stage,state.stage_type));
 }
 void OnCommandResult(const isaac_lens::CommandResultPacket& packet, bool payload_matches) {
  if(request_id==0||packet.request_id!=request_id)return;
  if(!payload_matches||packet.command!=isaac_lens::CommandType::room_teleport){
   waiting=false;await_arrival=false;request_id=0;teleport_accepted=false;
   message=L"传送结果与请求参数不一致，后续步骤已停止。请同步当前房间后重新选择。";
   Tick();return;
  }
  if(packet.status==ERROR_IO_PENDING)return;
  teleport_accepted=packet.status==ERROR_SUCCESS;
  if(!teleport_accepted){waiting=false;await_arrival=false;request_id=0;
   const std::wstring reason=packet.status==ERROR_NOT_FOUND?L"本层未找到目标房间":
       packet.status==ERROR_INVALID_STATE?L"当前模式或楼层不适用此普通布局，本步未执行":
       packet.status==ERROR_NOT_READY?L"当前模式或房间尚未确认，本步未执行":L"传送失败";
   message=reason+L" · 状态码 "+std::to_wstring(packet.status)+
       L"；后续步骤已停止。已完成的楼层切换不会自动撤销。";}
  Tick();
 }
 void NotifyRunBoundary() {
  ++run_boundary;
  recent_run_keys.clear();
  const bool had_request=waiting||await_arrival||request_id!=0;
  waiting=false;await_arrival=false;teleport_accepted=false;
  request_id=0;session=0;sent_sequence=0;started=0;
  departure_stage=0;departure_stage_type=0;pending=Entry{};
  message=had_request?
      L"本局或连接会话已变化，旧传送的等待与后续步骤已停止。已发送指令的结果未确认，不会自动补发；请核对当前房间后重新选择。":
      L"本局或连接会话已变化，本局最近传送记录与旧状态已清除；常用收藏仍保留。";
  if(SendMessageW(h(category),CB_GETCURSEL,0,0)==4)Filter(true);
  else InvalidateRect(h(list),nullptr,FALSE);
  Tick();
 }
 void Tick() {
  if(!read)return;auto s=read();
  if((waiting||await_arrival)&&(!s.connected||!s.active||!s.advanced||s.session!=session||
      !ModeAllowed(s,waiting?teleport::stage:pending.mode))){waiting=false;await_arrival=false;request_id=0;
   message=L"连接、角色局内状态或游戏模式已变化，已取消等待与后续传送。";}
  if(waiting){auto dest=teleport::GetStage(pending.route);
   if(GetTickCount64()-started>30000){waiting=false;request_id=0;
    message=L"30 秒内没有取得本次结果与目标楼层回读，后续传送已停止。恢复游戏后可重新选择。";}
   else if(dest&&s.stage==dest->number&&s.stage_type==dest->type&&Ready(s)&&!s.busy&&
       teleport_accepted&&s.sequence>sent_sequence&&GetTickCount64()-started>500){
    waiting=false;std::wstring error;request_id=0;teleport_accepted=false;
    if(send(pending.mode==teleport::room_type?pending.type:pending.variant,pending.mode,
        pending.mode==teleport::layout?pending.type:0,pending.mode==teleport::layout?pending.file:0,
        error,&request_id)&&request_id!=0){
     await_arrival=true;started=GetTickCount64();sent_sequence=s.sequence;
     departure_stage=s.stage;departure_stage_type=s.stage_type;
     message=L"目标楼层已回读；正在进入目的地，等待本次结果与房间状态。";
    }else message=L"已切楼层，但进入房间请求未建立："+
        (error.empty()?L"请求编号不可用":error);
   }
  }
  if(await_arrival){
   if(ArrivalMatches(s)){await_arrival=false;request_id=0;
    RecordRecentArrival(pending);
    if(SendMessageW(h(category),CB_GETCURSEL,0,0)==4)Filter(true);
    else InvalidateRect(h(list),nullptr,FALSE);
    message=pending.mode==teleport::layout?
        L"已回读目标章节与房型；具体布局编号仍需在游戏画面核对。":
        L"目的地状态已回读 · "+pending.name+L"。";
   }else if(GetTickCount64()-started>30000){await_arrival=false;request_id=0;
    message=L"30 秒未取得本次结果与目的地回读，未确认抵达；请恢复游戏并核对画面后再尝试。";}
  }
  auto e=Selected();const bool idle=Ready(s)&&!s.busy&&!waiting&&!await_arrival;
  ui::SetControlEnabled(h(go),idle&&e&&Supported(*e)&&ModeAllowed(s,e->mode)&&
      ui::CatalogueActionReady(false,search_dirty,ui::IsImeComposing(h(search))));ui::SetControlEnabled(h(manual_go),idle);
  ui::SetControlEnabled(h(cancel),waiting||await_arrival);
  std::wstring prefix=!s.connected?L"未连接代理 · ":!s.active?L"请先进入游戏 · ":
      !s.advanced?L"写入命令已停止 · ":!HasRoomContext(s)?
      L"楼层信息尚未回读 · ":IsGreedMode(s)?L"贪婪模式 · 可使用本层房型或索引传送 · ":
      !HasModeContext(s)?L"模式尚未回读 · 普通布局和切层将在执行前确认模式 · ":
      L"当前："+room::RoomTypeLabel(s.room_type)+L" #"+std::to_wstring(s.room)+L" · ";
  ui::SetText(h(status),prefix+message);
 }
 void Draw(const DRAWITEMSTRUCT& d) {
  if(d.CtlID==list){SetDCBrushColor(d.hDC,d.itemState&ODS_SELECTED?selected:field);FillRect(d.hDC,&d.rcItem,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));if(d.itemID>=filtered.size())return;
   const auto&e=entries[filtered[d.itemID]];
   const auto key=EntryKey(e);
   const bool fav=!key.empty()&&favorites.contains(key);
   const bool recent=!key.empty()&&std::find(recent_run_keys.begin(),recent_run_keys.end(),key)!=recent_run_keys.end();
   SetBkMode(d.hDC,TRANSPARENT);SelectObject(d.hDC,font);SetTextColor(d.hDC,fav?RGB(246,214,132):paper);
   RECT r=d.rcItem;r.left+=scale(10);r.top+=scale(5);r.bottom=r.top+scale(22);
   const std::wstring title_line=fav?L"★ "+e.name:e.name;
   DrawTextW(d.hDC,title_line.c_str(),-1,&r,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
   r.top+=scale(24);r.bottom+=scale(24);SetTextColor(d.hDC,muted);
   auto sub=e.mode==teleport::stage?Code(e):e.mode==teleport::room_type?L"寻找本层已有的房间":AreaName(e)+L" · "+Code(e);
   if(recent)sub=L"本局最近 · "+sub;
   DrawTextW(d.hDC,sub.c_str(),-1,&r,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);if(d.itemState&ODS_FOCUS)DrawFocusRect(d.hDC,&d.rcItem);return;}
  if(d.CtlID==preview){FillRect(d.hDC,&d.rcItem,fg);auto e=Selected();if(!e)return;SetBkMode(d.hDC,TRANSPARENT);SetTextColor(d.hDC,muted);SelectObject(d.hDC,font);RECT cap=d.rcItem;cap.left+=scale(8);cap.top+=scale(4);DrawTextW(d.hDC,L"离线布局示意 · 红：怪物  金：掉落  灰：其他",-1,&cap,DT_TOP|DT_SINGLELINE|DT_END_ELLIPSIS);
   if(e->points.empty())return;double cell=std::min(double(d.rcItem.right-scale(20))/e->width,double(d.rcItem.bottom-scale(32))/e->height);int ox=static_cast<int>((d.rcItem.right-e->width*cell)/2),oy=scale(28);
   RECT roomrect{ox,oy,ox+static_cast<int>(e->width*cell),oy+static_cast<int>(e->height*cell)};HBRUSH dc_brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));SetDCBrushColor(d.hDC,muted);FrameRect(d.hDC,&roomrect,dc_brush);
   COLORREF last_color=CLR_INVALID;
   for(const auto& point:e->points){const int x=point.x,y=point.y,t=point.type;RECT dot{ox+static_cast<int>(x*cell),oy+static_cast<int>(y*cell),ox+static_cast<int>((x+0.7)*cell)+1,oy+static_cast<int>((y+0.7)*cell)+1};const COLORREF color=t>=10&&t<1000?accent:t==5?RGB(225,180,90):RGB(119,103,89);if(color!=last_color){SetDCBrushColor(d.hDC,color);last_color=color;}FillRect(d.hDC,&dot,dc_brush);}return;}
  ui::controls::DrawControlButton(d,font,d.CtlID==go?ui::controls::ButtonRole::primary:
   d.CtlID==cancel?ui::controls::ButtonRole::danger:ui::controls::ButtonRole::neutral);
 }
 void ShowListMenu(LPARAM lp) {
  POINT screen{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
  LRESULT row=LB_ERR;
  if(screen.x==-1&&screen.y==-1){
   row=SendMessageW(h(list),LB_GETCURSEL,0,0);
   if(row==LB_ERR)return;
   RECT rc{};SendMessageW(h(list),LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&rc));
   screen={rc.left+scale(12),rc.bottom};ClientToScreen(h(list),&screen);
  }else{
   POINT client=screen;ScreenToClient(h(list),&client);
   const LRESULT hit=SendMessageW(h(list),LB_ITEMFROMPOINT,0,MAKELPARAM(client.x,client.y));
   if(HIWORD(hit)!=0)return;
   row=LOWORD(hit);
   RECT rc{};if(SendMessageW(h(list),LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&rc))==LB_ERR||!PtInRect(&rc,client))return;
   SendMessageW(h(list),LB_SETCURSEL,row,0);Selection();
  }
  const auto source=SourceAt(row);
  if(!source)return;
  const auto key=EntryKey(entries[*source]);
  if(key.empty())return;
  const bool fav=favorites.contains(key);
  std::vector<item_library_controls::PopupAction> actions{
      {1,fav?L"取消收藏此目的地":L"★ 收藏此目的地",true,fav},
  };
  if(!recent_run_keys.empty())actions.push_back({2,L"清空本局最近记录",true,false});
  HMENU menu=item_library_controls::CreateDarkActionMenu(actions);
  if(!menu)return;
  const int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,screen.x,screen.y,0,window,nullptr);
  DestroyMenu(menu);
  if(cmd==1){
   if(fav)favorites.erase(key);else favorites.insert(key);
   SaveFavorites();
   message=fav?L"已从常用收藏移除："+entries[*source].name:L"已加入「★ 收藏与本局最近」："+entries[*source].name;
   if(SendMessageW(h(category),CB_GETCURSEL,0,0)==4)Filter(true);
   else InvalidateRect(h(list),nullptr,FALSE);
   Tick();
  }else if(cmd==2){
   recent_run_keys.clear();
   message=L"已清空本局最近传送记录。";
   if(SendMessageW(h(category),CB_GETCURSEL,0,0)==4)Filter(true);
   else InvalidateRect(h(list),nullptr,FALSE);
   Tick();
  }
 }
};
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM wp,LPARAM lp) {
 auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(w,GWLP_USERDATA));
 if(m==WM_NCCREATE){p=static_cast<Panel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);p->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));}
 if(!p)return DefWindowProcW(w,m,wp,lp);
 switch(m){case WM_CREATE:p->CreateControls();return 0;case WM_SIZE:p->Layout();return 0;
 case WM_DPICHANGED_AFTERPARENT:p->Fonts();p->Layout();return 0;
 case WM_ERASEBKGND:return 1;
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(w,&ps);FillRect(dc,&ps.rcPaint,p->bg);EndPaint(w,&ps);return 0;}
 case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{HDC dc=reinterpret_cast<HDC>(wp);bool plain=reinterpret_cast<HWND>(lp)==p->h(title)||reinterpret_cast<HWND>(lp)==p->h(status);SetTextColor(dc,reinterpret_cast<HWND>(lp)==p->h(status)?muted:paper);SetBkColor(dc,plain?background:field);return reinterpret_cast<LRESULT>(plain?p->bg:p->fg);}
 case WM_DRAWITEM:{auto d=reinterpret_cast<DRAWITEMSTRUCT*>(lp);if(d->CtlType==ODT_MENU)item_library_controls::DrawDarkPopupMenuItem(*d);else p->Draw(*d);return TRUE;}
 case WM_MEASUREITEM:{auto d=reinterpret_cast<MEASUREITEMSTRUCT*>(lp);if(d->CtlType==ODT_MENU)item_library_controls::MeasureDarkPopupMenuItem(*d);else d->itemHeight=p->scale(54);return TRUE;}
 case WM_TIMER:
  if(wp==2){KillTimer(w,2);p->Filter();}
  else if(IsWindowVisible(w)||p->waiting||p->await_arrival){
   // Also recover when the debounce timer could not be created. Never rebuild
   // an unfinished IME composition or turn a periodic tick into a new query.
   if(IsWindowVisible(w)&&p->search_dirty&&GetTickCount64()>=p->search_due&&
       !ui::IsImeComposing(p->h(search)))p->Filter();
   p->Tick();
  }
  return 0;
 case WM_SHOWWINDOW:if(wp){SendMessageW(p->h(title),WM_SETFONT,reinterpret_cast<WPARAM>(p->heading),FALSE);p->Tick();}return 0;
 case WM_CONTEXTMENU:if(reinterpret_cast<HWND>(wp)==p->h(list)){p->ShowListMenu(lp);return 0;}break;
 case WM_COMMAND:{int id=LOWORD(wp),n=HIWORD(wp);if((id==category||id==area||id==kind)&&n==CBN_SELCHANGE)p->Filter();else if(id==search&&n==EN_CHANGE&&!p->filling)p->ScheduleFilter();else if(id==list&&n==LBN_SELCHANGE&&!p->filling){
  if(p->search_dirty){p->Filter();p->message=L"搜索结果已更新，请在新列表中选择目的地。";p->Tick();}
  else p->Selection();
 }else if(id==go&&n==BN_CLICKED)p->Begin(false);else if(id==manual_go&&n==BN_CLICKED)p->Begin(true);else if(id==practice&&n==BN_CLICKED)boss_practice_live_panel::Show(p->owner);else if(id==cancel&&n==BN_CLICKED){p->waiting=false;p->await_arrival=false;p->request_id=0;p->teleport_accepted=false;p->message=L"等待与后续步骤已取消；已经发送的指令和已完成的楼层切换不会撤销。";p->Tick();}return 0;}
 case WM_DESTROY:KillTimer(w,1);KillTimer(w,2);return 0;
 case WM_NCDESTROY:SetWindowLongPtrW(w,GWLP_USERDATA,0);delete p;return DefWindowProcW(w,m,wp,lp);
 }
 return DefWindowProcW(w,m,wp,lp);
}
}
HWND Create(HWND owner) {
 static HBRUSH class_bg = CreateSolidBrush(background);
 WNDCLASSW wc{};wc.lpfnWndProc=Proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"IsaacLens.TeleportPanel";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=class_bg;RegisterClassW(&wc);
 auto p=new Panel;p->owner=owner;
 return CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"房间传送",WS_CHILD|WS_CLIPCHILDREN,0,0,1,1,owner,nullptr,wc.hInstance,p);
}
void Configure(HWND panel,const std::filesystem::path& catalog,ReadState read,Send send) {
 auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(panel,GWLP_USERDATA));if(!p)return;p->read=std::move(read);p->send=std::move(send);p->export_root=catalog.parent_path()/L"practice_exports";p->favorites_path=catalog.parent_path()/L"user_data"/L"teleport_favorites.cfg";p->LoadFavorites();p->Load(catalog);
}
bool FocusSearch(HWND panel) {
 if(!panel||!IsWindowVisible(panel))return false;
 auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(panel,GWLP_USERDATA));
 if(!p||!p->h(search)||!IsWindowEnabled(p->h(search)))return false;
 SetFocus(p->h(search));SendMessageW(p->h(search),EM_SETSEL,0,-1);return true;
}
void HandleCommandResult(HWND panel,const isaac_lens::CommandResultPacket& packet,
                         bool payload_matches) {
 if(!panel||!IsWindow(panel))return;
 auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(panel,GWLP_USERDATA));
 if(p)p->OnCommandResult(packet,payload_matches);
}
void NotifyRunBoundary(HWND panel) {
 if(!panel||!IsWindow(panel))return;
 auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(panel,GWLP_USERDATA));
 if(p)p->NotifyRunBoundary();
}
}
