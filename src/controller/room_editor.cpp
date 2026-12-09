#include "room_editor.h"
#include "room_project.h"
#include "item_library_controls.h"
#include "ui_alpha_blit.h"
#include "ui_dark_theme.h"
#include "ui_paint_buffer.h"
#include <Windowsx.h>
#include <CommCtrl.h>
#include <commdlg.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>

#pragma comment(lib,"comdlg32.lib")

// THESIS: beginner room construction is a visible canvas, not an entity-code form.
// OWN-WORLD: incumbent dark wood ground, warm text, dark-red actions.
// STORY: pick material, place/select, validate, save a new revision, export additively.
// FIRST VIEWPORT: searchable material shelf left, large room centre, room list and properties right.
// FORM: direct native Operate; click placement and door toggles, no decorative animation.
// FINISH: unreviewed and undocumented is unfinished; this build ends with the finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance
namespace isaac_lens::controller::room_editor {
namespace {
namespace model=isaac_lens::controller::rooms;
constexpr COLORREF bg=RGB(24,19,18),field=RGB(27,23,22),ink=RGB(246,235,214),muted=RGB(190,161,126),accent=RGB(190,69,50);
enum Id {canvas=2100,search,palette,roomlist,name,shape,floor,kind,details,status,mode,
    newroom,copyroom,removeroom,apply,remove,undo,redo,save,open,exportmod,check,copy,paste,help,recover,zoom};
struct State {
    HWND w=nullptr,board=nullptr;HFONT font=nullptr;HBRUSH background=nullptr,fields=nullptr;
    std::filesystem::path root,lastSave,lastExport;
    model::Project project{{model::NewRoom()},1};
    std::vector<model::Project> undo,redo;
    std::vector<Asset> assets;std::vector<int> results;
    std::vector<std::unique_ptr<Gdiplus::Image>> images;
    std::set<int> selected;std::vector<model::Entity> clipboard;
    int room=0,tool=0,scale=100,zoom=100;bool dirty=false,changed=false,refreshing=false,dragging=false,boxing=false,pendingSettings=false;
    POINT origin{},hover{-1,-1};std::vector<model::Entity> originalEntities;
    std::vector<model::Issue> issues;
    model::Room& Current(){return project.rooms[room];}
    HWND H(int id){return GetDlgItem(w,id);}
};
std::unique_ptr<State> state;
std::wstring Text(HWND w){int n=GetWindowTextLengthW(w);std::wstring s(n+1,0);GetWindowTextW(w,s.data(),n+1);s.resize(n);return s;}
int S(int n){return MulDiv(n,state->scale,100);}
void Say(const std::wstring&s){SetWindowTextW(state->H(status),s.c_str());}
void Invalidate(){InvalidateRect(state->board,nullptr,FALSE);}
std::string Utf8(const std::wstring&s){int n=WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);std::string b(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),b.data(),n,nullptr,nullptr);return b;}
void WriteNew(const std::filesystem::path&p,const std::vector<unsigned char>&b){
    HANDLE h=CreateFileW(p.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("create");
    DWORD n=0;bool ok=WriteFile(h,b.data(),(DWORD)b.size(),&n,nullptr)&&n==b.size();
    if(ok)ok=FlushFileBuffers(h)!=FALSE;CloseHandle(h);if(!ok)throw std::runtime_error("write");
}
void WriteText(const std::filesystem::path&p,const std::wstring&t){auto b=Utf8(t);WriteNew(p,{b.begin(),b.end()});}
std::filesystem::path Unique(const std::filesystem::path&dir,const wchar_t*prefix,const wchar_t*ext){
    const auto id=std::chrono::system_clock::now().time_since_epoch().count();
    return dir/(std::wstring(prefix)+std::to_wstring(id)+ext);
}
void Remember(){state->undo.push_back(state->project);if(state->undo.size()>100)state->undo.erase(state->undo.begin());state->redo.clear();state->dirty=true;state->changed=true;}
const Asset* Find(const model::Entity&e){for(auto&a:state->assets)if(a.type==e.type&&a.variant==e.variant&&a.subtype==e.subtype)return &a;return nullptr;}
std::wstring EntityName(const model::Entity&e){auto a=Find(e);return a?a->name:L"未知对象 "+std::to_wstring(e.type)+L"."+std::to_wstring(e.variant)+L"."+std::to_wstring(e.subtype);}
void SelectionInfo(){
    std::wstring s=L"操作：选素材后点击空格放置。\r\n切到“选择”后拖动对象；拖空白框选。\r\n右键对象可选中，Delete 删除。\r\n双击边框上的门可开关。";
    if(state->selected.size()==1){
        int i=*state->selected.begin();if(i<(int)state->Current().entities.size()){
            auto&e=state->Current().entities[i];s=EntityName(e)+L"\r\n位置："+std::to_wstring(e.x)+L", "+std::to_wstring(e.y)+L"\r\n编码："+std::to_wstring(e.type)+L"."+std::to_wstring(e.variant)+L"."+std::to_wstring(e.subtype);
            if(auto a=Find(e))s+=L"\r\n"+a->note;
        }
    }else if(!state->selected.empty())s=L"已选择 "+std::to_wstring(state->selected.size())+L" 个对象。\r\n可拖动、复制、粘贴或删除。";
    SetWindowTextW(state->H(details),s.c_str());
}
void Refresh(bool roomFields=true){
    state->refreshing=true;
    if(roomFields){
        state->pendingSettings=false;
        auto&r=state->Current();SetWindowTextW(state->H(name),r.name.c_str());
        const int shapes[]={1,4,6,8};int index=0;for(int i=0;i<4;++i)if(r.shape==shapes[i])index=i;
        SendMessageW(state->H(shape),CB_SETCURSEL,index,0);SendMessageW(state->H(floor),CB_SETCURSEL,state->project.floor-1,0);
        SendMessageW(state->H(kind),CB_SETCURSEL,r.type-1,0);
        SendMessageW(state->H(roomlist),WM_SETREDRAW,FALSE,0);SendMessageW(state->H(roomlist),LB_RESETCONTENT,0,0);
        for(auto&room:state->project.rooms){auto label=room.name+L"  #"+std::to_wstring(room.variant);SendMessageW(state->H(roomlist),LB_ADDSTRING,0,(LPARAM)label.c_str());}
        SendMessageW(state->H(roomlist),LB_SETCURSEL,state->room,0);SendMessageW(state->H(roomlist),WM_SETREDRAW,TRUE,0);InvalidateRect(state->H(roomlist),nullptr,FALSE);
    }
    EnableWindow(state->H(undo),!state->undo.empty());EnableWindow(state->H(redo),!state->redo.empty());
    SetWindowTextW(state->w,state->dirty?L"房间工坊 · 尚未保存":L"房间工坊");
    state->refreshing=false;SelectionInfo();Invalidate();
}
void Filter(){
    auto query=Text(state->H(search));std::transform(query.begin(),query.end(),query.begin(),towlower);
    state->results.clear();SendMessageW(state->H(palette),WM_SETREDRAW,FALSE,0);SendMessageW(state->H(palette),LB_RESETCONTENT,0,0);
    for(int i=0;i<(int)state->assets.size();++i){auto&a=state->assets[i];auto s=a.category+L" "+a.name+L" "+std::to_wstring(a.type)+L"."+std::to_wstring(a.variant)+L"."+std::to_wstring(a.subtype);auto low=s;std::transform(low.begin(),low.end(),low.begin(),towlower);
        if(query.empty()||low.find(query)!=std::wstring::npos){state->results.push_back(i);SendMessageW(state->H(palette),LB_ADDSTRING,0,(LPARAM)s.c_str());}}
    if(!state->results.empty())SendMessageW(state->H(palette),LB_SETCURSEL,0,0);
    SendMessageW(state->H(palette),WM_SETREDRAW,TRUE,0);InvalidateRect(state->H(palette),nullptr,FALSE);
}
struct Grid {int cell,x,y,w,h;};
Grid Geometry(){
    RECT r{};GetClientRect(state->board,&r);auto[w,h]=model::Dimensions(state->Current().shape);
    int cell=std::max(8,(int)std::min((r.right-S(28))/(w+2),(r.bottom-S(28))/(h+2)));
    cell=std::max(6,cell*state->zoom/100);return {cell,(r.right-w*cell)/2,(r.bottom-h*cell)/2,w,h};
}
POINT Cell(POINT p){auto g=Geometry();return {(LONG)std::floor(double(p.x-g.x)/g.cell),(LONG)std::floor(double(p.y-g.y)/g.cell)};}
bool Inside(POINT p){auto[w,h]=model::Dimensions(state->Current().shape);return p.x>=0&&p.y>=0&&p.x<w&&p.y<h;}
int Hit(POINT p){auto&es=state->Current().entities;for(int i=(int)es.size()-1;i>=0;--i)if(es[i].x==p.x&&es[i].y==p.y)return i;return -1;}
void Fill(HDC dc,RECT r,COLORREF color){SetDCBrushColor(dc,color);FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));}
void PaintBoard(HDC dc){
    RECT r{};GetClientRect(state->board,&r);Fill(dc,r,bg);auto g=Geometry();auto oldFont=SelectObject(dc,state->font);
    HBRUSH dc_brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    for(int y=0;y<g.h;++y)for(int x=0;x<g.w;++x){
        RECT q{g.x+x*g.cell,g.y+y*g.cell,g.x+(x+1)*g.cell-1,g.y+(y+1)*g.cell-1};
        SetDCBrushColor(dc,((x+y)%2)?RGB(52,41,34):RGB(46,35,29));
        FillRect(dc,&q,dc_brush);
    }
    SetTextColor(dc,ink);SetBkMode(dc,TRANSPARENT);
    for(auto&d:state->Current().doors){RECT q{g.x+d.x*g.cell+2,g.y+d.y*g.cell+2,g.x+(d.x+1)*g.cell-2,g.y+(d.y+1)*g.cell-2};Fill(dc,q,d.enabled?RGB(141,108,62):field);DrawTextW(dc,d.enabled?L"门":L"关",-1,&q,DT_CENTER|DT_VCENTER|DT_SINGLELINE);}
    HPEN selected_pen=state->selected.empty()?nullptr:CreatePen(PS_SOLID,2,ink);
    int n=0;
    for(auto&e:state->Current().entities){
        RECT q{g.x+e.x*g.cell+2,g.y+e.y*g.cell+2,g.x+(e.x+1)*g.cell-2,g.y+(e.y+1)*g.cell-2};
        auto a=Find(e);if(a&&a->image&&a->image->GetLastStatus()==Gdiplus::Ok){
            isaac_lens::controller::ui::DrawImageAlphaFit(dc,a->image,q,true);
        }else{
            Fill(dc,q,e.type>=1000?RGB(98,83,66):RGB(112,59,46));auto label=EntityName(e);DrawTextW(dc,label.c_str(),-1,&q,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        }
        if(selected_pen!=nullptr&&state->selected.contains(n)){auto op=SelectObject(dc,selected_pen);auto ob=SelectObject(dc,GetStockObject(NULL_BRUSH));Rectangle(dc,q.left-1,q.top-1,q.right+1,q.bottom+1);SelectObject(dc,ob);SelectObject(dc,op);}++n;
    }
    if(selected_pen!=nullptr)DeleteObject(selected_pen);
    if(state->boxing){RECT box{g.x+std::min(state->origin.x,state->hover.x)*g.cell,g.y+std::min(state->origin.y,state->hover.y)*g.cell,g.x+(std::max(state->origin.x,state->hover.x)+1)*g.cell,g.y+(std::max(state->origin.y,state->hover.y)+1)*g.cell};auto ob=SelectObject(dc,GetStockObject(NULL_BRUSH));auto pen=CreatePen(PS_DOT,1,muted);auto op=SelectObject(dc,pen);Rectangle(dc,box.left,box.top,box.right,box.bottom);SelectObject(dc,op);SelectObject(dc,ob);DeleteObject(pen);}
    SelectObject(dc,oldFont);
}
void DeleteSelection(){
    if(state->selected.empty())return;Remember();auto&es=state->Current().entities;
    for(auto it=state->selected.rbegin();it!=state->selected.rend();++it)if(*it<(int)es.size())es.erase(es.begin()+*it);
    state->selected.clear();Refresh(false);
}
LRESULT CALLBACK BoardProc(HWND w,UINT m,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR){
    if(!state)return DefSubclassProc(w,m,wp,lp);
    if(m==WM_ERASEBKGND)return 1;
    if(m==WM_PAINT){
        PAINTSTRUCT ps{};auto dc=BeginPaint(w,&ps);RECT r{};GetClientRect(w,&r);
        const int width=std::max(1,static_cast<int>(r.right-r.left));
        const int height=std::max(1,static_cast<int>(r.bottom-r.top));
        isaac_lens::controller::ui::paint::Buffer buffer(dc,width,height);
        if(HDC target=buffer.Get(); target!=nullptr){PaintBoard(target);BitBlt(dc,0,0,r.right,r.bottom,target,0,0,SRCCOPY);}
        else PaintBoard(dc);
        EndPaint(w,&ps);return 0;
    }
    if(m==WM_GETDLGCODE)return DLGC_WANTARROWS;
    POINT p=Cell({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
    if(m==WM_LBUTTONDBLCLK){
        for(auto&d:state->Current().doors)if(d.x==p.x&&d.y==p.y){Remember();d.enabled=!d.enabled;Refresh(false);return 0;}
    }
    if(m==WM_RBUTTONDOWN){SetFocus(w);state->selected.clear();int i=Hit(p);if(i>=0)state->selected.insert(i);Refresh(false);return 0;}
    if(m==WM_LBUTTONDOWN){
        SetFocus(w);if(!Inside(p))return 0;state->origin=p;state->hover=p;
        if(state->tool==0){
            int n=(int)SendMessageW(state->H(palette),LB_GETCURSEL,0,0);if(n<0||n>=(int)state->results.size())return 0;
            if(Hit(p)>=0){Say(L"这一格已有对象。切换到“选择”可拖动或删除。");return 0;}
            if(state->Current().entities.size()>=4096){Say(L"已达到对象数量上限。");return 0;}
            auto&a=state->assets[state->results[n]];Remember();model::Entity e{a.type,a.variant,a.subtype,(int)p.x,(int)p.y,1};state->Current().entities.push_back(e);state->selected={(int)state->Current().entities.size()-1};Refresh(false);
        }else{
            int i=Hit(p);if(i>=0){if(!(GetKeyState(VK_CONTROL)&0x8000)&&!state->selected.contains(i))state->selected.clear();state->selected.insert(i);state->originalEntities=state->Current().entities;state->dragging=true;}
            else{if(!(GetKeyState(VK_CONTROL)&0x8000))state->selected.clear();state->boxing=true;}
            SetCapture(w);Refresh(false);
        }return 0;
    }
    if(m==WM_MOUSEMOVE){state->hover=p;if(state->boxing)Invalidate();return 0;}
    if(m==WM_LBUTTONUP){
        bool dragging=state->dragging,boxing=state->boxing;state->dragging=false;state->boxing=false;ReleaseCapture();
        if(dragging){
            int dx=p.x-state->origin.x,dy=p.y-state->origin.y;auto copy=state->originalEntities;
            bool valid=true;std::set<std::pair<int,int>>used;
            for(int i=0;i<(int)copy.size();++i){if(state->selected.contains(i)){copy[i].x+=dx;copy[i].y+=dy;}if(!Inside({copy[i].x,copy[i].y})||!used.emplace(copy[i].x,copy[i].y).second)valid=false;}
            if(valid&&(dx||dy)){Remember();state->Current().entities=std::move(copy);}else if(!valid)Say(L"移动会越界或重叠，已保留原位置。");
        }else if(boxing){auto&es=state->Current().entities;for(int i=0;i<(int)es.size();++i)if(es[i].x>=std::min(p.x,state->origin.x)&&es[i].x<=std::max(p.x,state->origin.x)&&es[i].y>=std::min(p.y,state->origin.y)&&es[i].y<=std::max(p.y,state->origin.y))state->selected.insert(i);}
        Refresh(false);return 0;
    }
    if(m==WM_CAPTURECHANGED){state->dragging=state->boxing=false;Invalidate();}
    return DefSubclassProc(w,m,wp,lp);
}
std::wstring Checks(){
    state->issues=model::Validate(state->project);std::wstring s;
    for(auto&i:state->issues){s+=(i.error?L"错误：":L"提醒：");if(i.room>=0)s+=L"房间 "+std::to_wstring(i.room+1)+L" · ";s+=i.text+L"\r\n";}
    return s.empty()?L"基础检查通过。游戏内兼容性尚未实测。":s;
}
bool CanExport(){
    auto report=Checks();for(auto&i:state->issues)if(i.error){if(i.room>=0){state->room=i.room;state->selected.clear();if(i.entity>=0)state->selected.insert(i.entity);Refresh();}MessageBoxW(state->w,report.c_str(),L"先修复错误再保存/导出",MB_OK|MB_ICONWARNING);return false;}
    if(!state->issues.empty())return MessageBoxW(state->w,(report+L"\r\n保留这些提醒并继续？").c_str(),L"房间检查",MB_OKCANCEL|MB_ICONWARNING)==IDOK;
    return true;
}
bool ApplySettings(){
    if(!state->pendingSettings)return true;
    auto label=Text(state->H(name));if(label.empty()||label.size()>120){Say(L"房间名称须为 1～120 个字符。");return false;}
    int choices[]={1,4,6,8};
    int sh=(int)SendMessageW(state->H(shape),CB_GETCURSEL,0,0),ty=(int)SendMessageW(state->H(kind),CB_GETCURSEL,0,0),fl=(int)SendMessageW(state->H(floor),CB_GETCURSEL,0,0);
    if(sh<0||sh>=4||ty<0||ty>=29||fl<0||fl>=9)return false;
    auto[w,h]=model::Dimensions(choices[sh]);for(auto&e:state->Current().entities)if(e.x>=w||e.y>=h){Say(L"缩小房间会使对象越界。请先移开边缘对象。");return false;}
    Remember();auto&r=state->Current();r.name=label;
    if(r.shape!=choices[sh]){r.shape=choices[sh];r.doors=model::Doors(r.shape);}
    r.type=ty+1;state->project.floor=fl+1;state->pendingSettings=false;Refresh();return true;
}
void Save(){
    if(!ApplySettings())return;
    auto dir=state->root/L"projects";std::filesystem::create_directories(dir);
    auto p=Unique(dir,L"room_",L".ilroom");WriteNew(p,model::EncodeDraft(state->project));
    state->lastSave=p;state->dirty=false;Refresh(false);Say(L"已保存新修订："+p.wstring());
}
void Load(const std::filesystem::path&p){
    std::error_code ec;auto size=std::filesystem::file_size(p,ec);if(ec||size>8*1024*1024)throw std::runtime_error("file");
    std::ifstream f(p,std::ios::binary);std::vector<unsigned char>b((size_t)size);if(!f.read((char*)b.data(),(std::streamsize)b.size()))throw std::runtime_error("read");
    model::Project loaded;std::wstring error;bool draft=b.size()>=4&&b[0]=='I'&&b[1]=='L';
    if(!(draft?model::DecodeDraft(b,loaded,error):model::Decode(b,loaded,error))){MessageBoxW(state->w,error.c_str(),L"未打开",MB_OK|MB_ICONWARNING);return;}
    std::ifstream ff(p.wstring()+L".floor");int floor=1;if(ff>>floor&&model::FloorFile(floor))loaded.floor=floor;
    Remember();state->project=std::move(loaded);state->room=0;state->selected.clear();state->dirty=false;state->lastSave=p;Refresh();Say(L"已打开："+p.wstring());
}
bool Discard(){
    if(!state->dirty)return true;int n=MessageBoxW(state->w,L"当前房间尚未保存。保存一个新修订后继续？",L"保留你的编辑",MB_YESNOCANCEL|MB_ICONQUESTION);
    if(n==IDCANCEL)return false;if(n==IDYES){Save();return !state->dirty;}return true;
}
void Export(){
    if(!ApplySettings())return;
    if(!CanExport())return;
    auto dir=Unique(state->root/L"exports",L"isaac_lens_rooms_",L"");std::filesystem::create_directories(dir/L"content"/L"rooms");
    WriteNew(dir/L"content"/L"rooms"/model::FloorFile(state->project.floor),model::Encode(state->project));
    WriteText(dir/L"rooms.xml",model::Xml(state->project));
    WriteText(dir/L"metadata.xml",L"<metadata><name>Isaac Lens Room Workshop</name><directory>"+dir.filename().wstring()+L"</directory><description>Custom room additions. Runtime testing required.</description><version>1.0</version></metadata>");
    WriteText(dir/L"使用说明.txt",L"房间工坊导出（待游戏实测）\r\n本目录是独立模组，只在 content/rooms 添加房间，不覆盖原版资源。\r\n先备份存档。将整个目录复制到目标游戏的 mods 目录，再在游戏模组菜单启用。\r\n必须重新开始一局或进入重新生成的楼层，已生成的房间不会被改写。\r\n出现权重不是百分比，随机生成不保证必定遇到。与其它模组的房间编号可能冲突。\r\n本工具没有自动安装或启动游戏。不要在每日挑战或联机使用。\r\nSTB 为实际房间文件，rooms.xml 可供兼容工具检查；请先在独立测试环境验证。\r\n");
    state->lastExport=dir;Say(L"模组已导出："+dir.wstring());MessageBoxW(state->w,(L"已生成真实 STB、XML 和模组结构。\r\n未安装到游戏，未进行游戏实测。\r\n\r\n"+dir.wstring()).c_str(),L"导出完成",MB_OK|MB_ICONINFORMATION);
}
int NextId(){int id=900000;for(auto&r:state->project.rooms)id=std::max(id,r.variant);return id+1;}
void Action(int id){
    try{
        if(state->pendingSettings&&id!=open&&id!=recover&&id!=help&&!ApplySettings())return;
        switch(id){
        case newroom:case copyroom:if(state->project.rooms.size()>=200){Say(L"最多 200 个房间。");break;}Remember();{auto r=id==copyroom?state->Current():model::NewRoom();r.variant=NextId();if(id==copyroom)r.name+=L" 副本";state->project.rooms.push_back(r);state->room=(int)state->project.rooms.size()-1;state->selected.clear();Refresh();}break;
        case removeroom:if(state->project.rooms.size()==1){Say(L"工程至少保留一个房间。");break;}if(MessageBoxW(state->w,L"移除当前房间？可以撤销，已有文件不受影响。",L"移除房间",MB_OKCANCEL|MB_ICONQUESTION)==IDOK){Remember();state->project.rooms.erase(state->project.rooms.begin()+state->room);state->room=0;state->selected.clear();Refresh();}break;
        case apply:{Say(L"设置已应用。");break;}
        case undo:if(!state->undo.empty()){state->redo.push_back(state->project);state->project=state->undo.back();state->undo.pop_back();state->room=std::min(state->room,(int)state->project.rooms.size()-1);state->selected.clear();state->dirty=state->changed=true;Refresh();}break;
        case redo:if(!state->redo.empty()){state->undo.push_back(state->project);state->project=state->redo.back();state->redo.pop_back();state->room=std::min(state->room,(int)state->project.rooms.size()-1);state->selected.clear();state->dirty=state->changed=true;Refresh();}break;
        case remove:DeleteSelection();break;
        case copy:state->clipboard.clear();for(auto n:state->selected)state->clipboard.push_back(state->Current().entities[n]);Say(L"已复制 "+std::to_wstring(state->clipboard.size())+L" 个对象。");break;
        case paste:{
            if(state->clipboard.empty())break;auto es=state->clipboard;int minx=100,miny=100;for(auto&e:es){minx=std::min(minx,e.x);miny=std::min(miny,e.y);}
            auto dest=state->hover;if(!Inside(dest))dest={0,0};bool valid=state->Current().entities.size()+es.size()<=4096;
            for(auto&e:es){e.x+=dest.x-minx;e.y+=dest.y-miny;if(!Inside({e.x,e.y})||Hit({e.x,e.y})>=0)valid=false;}
            if(!valid){Say(L"粘贴位置越界或被占用。鼠标移到其它空格再按 Ctrl+V。");break;}Remember();state->selected.clear();for(auto&e:es){state->selected.insert((int)state->Current().entities.size());state->Current().entities.push_back(e);}Refresh(false);break;}
        case save:Save();break;
        case open:{
            if(!Discard())break;wchar_t path[32768]{};OPENFILENAMEW d{sizeof(d)};d.hwndOwner=state->w;d.lpstrFile=path;d.nMaxFile=32768;d.lpstrFilter=L"房间工程与 STB\0*.ilroom;*.stb\0\0";d.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
            if(GetOpenFileNameW(&d))Load(path);break;}
        case exportmod:Export();break;
        case check:{
            auto text=Checks();for(auto&i:state->issues)if(i.error&&i.room>=0){state->room=i.room;state->selected.clear();if(i.entity>=0)state->selected.insert(i.entity);Refresh();break;}
            MessageBoxW(state->w,text.c_str(),L"房间检查 · 已定位首个错误",MB_OK|MB_ICONINFORMATION);break;}
        case recover:{
            if(!Discard())break;auto dir=state->root/L"recovery";std::filesystem::path latest;auto stamp=std::filesystem::file_time_type::min();
            if(std::filesystem::exists(dir))for(auto&e:std::filesystem::directory_iterator(dir))if(e.path().extension()==L".ilroom"&&e.last_write_time()>stamp){stamp=e.last_write_time();latest=e.path();}
            if(latest.empty())Say(L"暂无可恢复记录。有效编辑每 30 秒保存一个恢复副本。");else Load(latest);break;}
        case help:MessageBoxW(state->w,L"选择素材 → 点击格子放置 → 检查房间 → 保存/导出。\r\n\r\n选择模式：点击对象后拖动；拖空白可框选；Ctrl 多选。\r\nCtrl+C/V 复制粘贴，Delete 删除，Ctrl+Z/Y 撤销重做。\r\n双击门切换开关。房间设置修改后点击“应用设置”。\r\n\r\n保存总是新修订，不覆盖旧文件。恢复副本只保存基础检查通过的工程。\r\n支持四种矩形形状；暂不支持 L 形和同格随机候选。\r\n素材标“特殊”时请谨慎：普通摆放不等于 Boss 完整剧情。\r\n\r\n导出生成新增房间模组，不安装、不启动游戏。游戏兼容性尚未实测。",L"第一次做房间",MB_OK|MB_ICONINFORMATION);break;
        }
    }catch(...){MessageBoxW(state->w,L"操作未完成：可能是目录不可写、文件已存在或工程含无效数据。当前编辑仍在内存中；不要关闭窗口。",L"未保存或导出",MB_OK|MB_ICONERROR);}
}
void Layout(){
    RECT r{};GetClientRect(state->w,&r);int w=r.right,h=r.bottom,left=S(240),right=S(245),pad=S(12),top=S(60),bottom=h-S(56);
    auto move=[&](int id,int x,int y,int ww,int hh){MoveWindow(state->H(id),x,y,ww,hh,FALSE);};
    move(search,pad,top,left-pad*2,S(30));move(palette,pad,top+S(38),left-pad*2,bottom-top-S(38));
    move(canvas,left,top,std::max(S(250),w-left-right),bottom-top);
    int x=w-right+pad,cw=right-pad*2,y=top;
    move(roomlist,x,y,cw,S(110));y+=S(118);
    for(int id:{name,shape,kind,floor}){move(id,x,y,cw,id==name?S(30):S(240));y+=S(38);}
    move(apply,x,y,cw,S(30));y+=S(40);move(details,x,y,cw,std::max(S(75),bottom-y));
    int bx=pad;for(int id:{open,save,exportmod,check,undo,redo,remove,help}){int bw=S(id==exportmod?105:75);move(id,bx,S(14),bw,S(32));bx+=bw+S(6);}
    move(newroom,pad,h-S(46),S(86),S(30));move(copyroom,S(104),h-S(46),S(86),S(30));move(removeroom,S(196),h-S(46),S(86),S(30));
    move(mode,S(294),h-S(46),S(105),S(180));move(zoom,S(410),h-S(46),S(85),S(180));move(recover,S(506),h-S(46),S(90),S(30));
    move(status,S(610),h-S(46),std::max(S(150),w-S(625)),S(35));
    InvalidateRect(state->w,nullptr,FALSE);Invalidate();
}
void CreateControls(){
    auto add=[&](int id,const wchar_t*klass,const wchar_t*title,DWORD style){
        HWND h=CreateWindowExW(0,klass,title,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,0,0,state->w,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(h,WM_SETFONT,(WPARAM)state->font,FALSE);return h;};
    state->board=add(canvas,L"STATIC",L"",SS_NOTIFY);SetWindowSubclass(state->board,BoardProc,1,0);
    add(search,L"EDIT",L"",ES_AUTOHSCROLL|WS_BORDER);SendMessageW(state->H(search),EM_SETCUEBANNER,TRUE,(LPARAM)L"搜索中文、分类或编号");
    add(palette,L"LISTBOX",L"",LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|WS_VSCROLL|LBS_NOINTEGRALHEIGHT);
    SendMessageW(state->H(palette),LB_SETITEMHEIGHT,0,S(48));
    add(roomlist,L"LISTBOX",L"",LBS_NOTIFY|WS_VSCROLL|LBS_NOINTEGRALHEIGHT);
    add(name,L"EDIT",L"",ES_AUTOHSCROLL|WS_BORDER);SendMessageW(state->H(name),EM_SETLIMITTEXT,120,0);
    add(details,L"EDIT",L"",ES_MULTILINE|ES_READONLY|WS_VSCROLL);
    add(status,L"STATIC",L"",SS_LEFT);
    for(auto id:{shape,kind,floor,mode,zoom}){auto h=add(id,L"COMBOBOX",L"",CBS_DROPDOWNLIST|WS_VSCROLL);item_library_controls::InstallDarkPopupCombo(h,120+id);}
    auto strings=[&](int id,std::initializer_list<const wchar_t*>items){for(auto s:items)SendMessageW(state->H(id),CB_ADDSTRING,0,(LPARAM)s);SendMessageW(state->H(id),CB_SETCURSEL,0,0);};
    strings(shape,{L"形状：小房间 1×1",L"形状：竖长 1×2",L"形状：横长 2×1",L"形状：大房间 2×2"});
    strings(kind,{L"类型：普通房",L"类型：商店",L"类型：错误房",L"类型：宝箱房",L"类型：Boss 房",L"类型：小头目房",L"类型：隐藏房",L"类型：超级隐藏房",L"类型：赌博房",L"类型：诅咒房",L"类型：挑战房",L"类型：图书馆",L"类型：献祭房",L"类型：恶魔房",L"类型：天使房",L"类型：夹层",L"类型：Boss 车轮战",L"类型：干净卧室",L"类型：肮脏卧室",L"类型：宝库",L"类型：骰子房",L"类型：黑市",L"类型：贪婪出口",L"类型：星象房",L"类型：废弃传送入口",L"类型：废弃传送出口",L"类型：隐秘出口",L"类型：蓝色房间",L"类型：究极隐藏房"});
    strings(floor,{L"添加到：地下室",L"添加到：地窖",L"添加到：燃烧地下室",L"添加到：洞穴",L"添加到：墓穴",L"添加到：淹水洞穴",L"添加到：深牢",L"添加到：坟场",L"添加到：湿地"});
    strings(mode,{L"放置素材",L"选择/移动"});strings(zoom,{L"缩放 100%",L"缩放 80%",L"缩放 60%"});
    const std::pair<int,const wchar_t*> buttons[]={{open,L"打开 STB"},{save,L"保存修订"},{exportmod,L"导出模组"},{check,L"检查"},{undo,L"撤销"},{redo,L"重做"},{remove,L"删对象"},{help,L"新手帮助"},{newroom,L"新建房间"},{copyroom,L"复制房间"},{removeroom,L"移除房间"},{recover,L"恢复副本"},{apply,L"应用设置"}};
    for(auto[id,t]:buttons)add(id,L"BUTTON",t,BS_OWNERDRAW);
    Filter();Refresh();Layout();Say(L"先选左侧素材，再点击空格放置。");
}
LRESULT CALLBACK Proc(HWND w,UINT m,WPARAM wp,LPARAM lp){
    if(!state)return DefWindowProcW(w,m,wp,lp);
    if(m==WM_GETMINMAXINFO){auto p=(MINMAXINFO*)lp;p->ptMinTrackSize={S(1050),S(740)};return 0;}
    if(m==WM_SIZE&&state->board){Layout();return 0;}
    if(m==WM_DPICHANGED){
        state->scale=MulDiv(HIWORD(wp),100,96);auto old=state->font;
        state->font=CreateFontW(-S(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
        for(HWND child=GetWindow(w,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))SendMessageW(child,WM_SETFONT,(WPARAM)state->font,TRUE);
        if(old)DeleteObject(old);SendMessageW(state->H(palette),LB_SETITEMHEIGHT,0,S(48));
        auto r=(RECT*)lp;SetWindowPos(w,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER);return 0;
    }
    if(m==WM_ERASEBKGND)return 1;
    if(m==WM_PAINT){PAINTSTRUCT p{};auto dc=BeginPaint(w,&p);RECT r{};GetClientRect(w,&r);Fill(dc,r,bg);EndPaint(w,&p);return 0;}
    if(m==WM_CTLCOLORSTATIC||m==WM_CTLCOLOREDIT||m==WM_CTLCOLORLISTBOX){SetTextColor((HDC)wp,ink);SetBkColor((HDC)wp,field);return (LRESULT)state->fields;}
    if(m==WM_DRAWITEM){
        auto d=(DRAWITEMSTRUCT*)lp;Fill(d->hDC,d->rcItem,(d->itemState&ODS_SELECTED)?RGB(85,52,39):field);SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,(d->itemState&ODS_DISABLED)?muted:ink);SelectObject(d->hDC,state->font);
        RECT q=d->rcItem;q.left+=S(6);q.right-=S(6);
        if(d->CtlID==palette){
            if(d->itemID>=state->results.size())return TRUE;auto&a=state->assets[state->results[d->itemID]];
            if(a.image){
                const int icon_size=S(36);
                const RECT icon_rect{q.left,q.top+S(4),q.left+icon_size,q.top+S(4)+icon_size};
                isaac_lens::controller::ui::DrawImageAlphaFit(d->hDC,a.image,icon_rect,true);
            }
            q.left+=S(42);auto s=a.name+L"\n"+a.category;DrawTextW(d->hDC,s.c_str(),-1,&q,DT_LEFT|DT_WORDBREAK|DT_END_ELLIPSIS|DT_NOPREFIX);
        }else{auto s=Text(d->hwndItem);DrawTextW(d->hDC,s.c_str(),-1,&q,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);}
        if(d->itemState&ODS_FOCUS)DrawFocusRect(d->hDC,&d->rcItem);return TRUE;
    }
    if(m==WM_COMMAND){
        int id=LOWORD(wp),code=HIWORD(wp);if(state->refreshing)return 0;
        if((id==name&&code==EN_CHANGE)||((id==shape||id==kind||id==floor)&&code==CBN_SELCHANGE)){
            state->pendingSettings=true;state->dirty=true;SetWindowTextW(state->w,L"房间工坊 · 设置待应用");return 0;
        }
        if(id==search&&code==EN_CHANGE){Filter();return 0;}
        if(id==roomlist&&code==LBN_SELCHANGE){int i=(int)SendMessageW(state->H(roomlist),LB_GETCURSEL,0,0);if(!ApplySettings()){SendMessageW(state->H(roomlist),LB_SETCURSEL,state->room,0);return 0;}if(i>=0){state->room=i;state->selected.clear();Refresh();}return 0;}
        if(id==mode&&code==CBN_SELCHANGE){state->tool=(int)SendMessageW(state->H(mode),CB_GETCURSEL,0,0);Say(state->tool?L"拖空白框选，拖对象移动；Ctrl+C/V 复制粘贴。":L"点击空格放置。双击门开关入口。");return 0;}
        if(id==zoom&&code==CBN_SELCHANGE){int values[]={100,80,60};int i=(int)SendMessageW(state->H(zoom),CB_GETCURSEL,0,0);if(i>=0)state->zoom=values[i];Invalidate();return 0;}
        if(code==BN_CLICKED)Action(id);return 0;
    }
    if(m==WM_TIMER&&state->changed&&!state->pendingSettings){
        try{auto dir=state->root/L"recovery";std::filesystem::create_directories(dir);auto path=Unique(dir,L"recovery_",L".ilroom");WriteNew(path,model::EncodeDraft(state->project));state->changed=false;}
        catch(...){Say(L"自动恢复副本未写入，请手动保存。");}return 0;
    }
    if(m==WM_CLOSE){if(!CanClose())return 0;KillTimer(w,1);DestroyWindow(w);state->w=nullptr;return 0;}
    return DefWindowProcW(w,m,wp,lp);
}
}
void Show(HWND owner,const std::filesystem::path&root,std::vector<Asset>assets){
    if(state&&state->w){SetForegroundWindow(state->w);return;}
    if(state){if(state->font)DeleteObject(state->font);if(state->background)DeleteObject(state->background);if(state->fields)DeleteObject(state->fields);}
    state=std::make_unique<State>();state->root=root/L"room_workshop";state->assets=std::move(assets);state->scale=MulDiv(GetDpiForWindow(owner),100,96);
    // Own snapshots: reloading the controller's database/icon caches cannot
    // leave the modeless editor with dangling image pointers.
    for(auto&a:state->assets)if(a.image){state->images.emplace_back(a.image->Clone());a.image=state->images.back().get();}
    state->font=CreateFontW(-S(14),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Microsoft YaHei UI");
    state->fields=CreateSolidBrush(field);state->background=CreateSolidBrush(bg);
    WNDCLASSW wc{};wc.hInstance=GetModuleHandleW(nullptr);wc.lpfnWndProc=Proc;wc.lpszClassName=L"IsaacLens.RoomWorkshop";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.style=CS_DBLCLKS;RegisterClassW(&wc);
    state->w=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"房间工坊",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,S(1200),S(800),owner,nullptr,wc.hInstance,nullptr);
    if(!state->w)return;
    CreateControls();
    for(HWND child=GetWindow(state->w,GW_CHILD);child!=nullptr;child=GetWindow(child,GW_HWNDNEXT))
        isaac_lens::controller::ui::dark::AllowDarkWindow(child);
    SetTimer(state->w,1,30000,nullptr);
    isaac_lens::controller::ui::dark::ShowWindowZeroFlash(state->w,SW_SHOW);
}
bool HandleMessage(MSG&m){
    if(!state||!state->w||(m.hwnd!=state->w&&!IsChild(state->w,m.hwnd)))return false;
    if(m.message==WM_KEYDOWN){
        bool ctrl=(GetKeyState(VK_CONTROL)&0x8000)!=0;wchar_t cls[32]{};GetClassNameW(GetFocus(),cls,32);bool edit=_wcsicmp(cls,L"EDIT")==0;
        if(ctrl&&m.wParam=='S'){Action(save);return true;}
        if(!edit){int id=0;if(ctrl){if(m.wParam=='Z')id=undo;if(m.wParam=='Y')id=redo;if(m.wParam=='C')id=copy;if(m.wParam=='V')id=paste;}
            if(m.wParam==VK_DELETE)id=remove;if(id){Action(id);return true;}}
    }
    return IsDialogMessageW(state->w,&m)!=FALSE;
}
void Close()noexcept{if(state&&state->w){KillTimer(state->w,1);DestroyWindow(state->w);state->w=nullptr;}}
bool CanClose(){
    if(!state||!state->w)return true;
    try{return Discard();}catch(...){MessageBoxW(state->w,L"保存失败，已取消关闭。编辑仍保留，请检查目录权限后重试。",L"没有关闭",MB_OK|MB_ICONERROR);return false;}
}
}
