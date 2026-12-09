#include "room_project.h"
#include <Windows.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace isaac_lens::controller::rooms {
std::pair<int,int> Dimensions(int s) {
    switch(s){case 1:return {13,7};case 4:return {13,14};case 6:return {26,7};case 8:return {26,14};default:return {0,0};}
}
std::vector<Door> Doors(int s) {
    auto [w,h]=Dimensions(s);
    if(!w)return {};
    std::vector<Door>d{{-1,3,true},{6,-1,true},{w,3,true},{6,h,true}};
    if(w==26){d.push_back({19,-1,true});d.push_back({19,h,true});}
    if(h==14){d.push_back({-1,10,true});d.push_back({w,10,true});}
    return d;
}
Room NewRoom(int shape,int variant){Room r;r.shape=shape;r.variant=variant;r.doors=Doors(shape);return r;}
const wchar_t* FloorFile(int f) {
    static const wchar_t* files[]={L"01.basement.stb",L"02.cellar.stb",L"03.burning basement.stb",
        L"04.caves.stb",L"05.catacombs.stb",L"06.flooded caves.stb",L"07.depths.stb",
        L"08.necropolis.stb",L"09.dank depths.stb"};
    return f>=1&&f<=9?files[f-1]:nullptr;
}
std::vector<Issue> Validate(const Project&p){
    std::vector<Issue> out;
    if(p.rooms.empty()||p.rooms.size()>200)out.push_back({true,-1,-1,L"工程需要 1～200 个房间。"});
    if(!FloorFile(p.floor))out.push_back({true,-1,-1,L"请选择支持的楼层。"});
    std::set<std::pair<int,int>> ids;
    for(int i=0;i<(int)p.rooms.size();++i){
        const auto&r=p.rooms[i];auto [w,h]=Dimensions(r.shape);
        auto add=[&](bool e,int n,const wchar_t*t){out.push_back({e,i,n,t});};
        if(!w)add(true,-1,L"本版仅支持小型、竖长、横长、大型四种矩形房间。");
        if(r.name.empty()||r.name.size()>120)add(true,-1,L"房间名须为 1～120 个字符。");
        if(r.type<1||r.type>29||r.variant<1||r.subtype<0||r.difficulty<0||r.difficulty>20)
            add(true,-1,L"房间类型、编号或难度超出范围。");
        if(!ids.emplace(r.type,r.variant).second)add(true,-1,L"房间类型与编号重复，请更换编号。");
        if(!std::isfinite(r.weight)||r.weight<=0||r.weight>100)add(true,-1,L"出现权重须大于 0 且不超过 100，不是百分比。");
        if(r.entities.size()>4096)add(true,-1,L"单个房间不能超过 4096 个对象。");
        auto expected=Doors(r.shape);
        if(r.doors.size()!=expected.size())add(true,-1,L"门数量与房间形状不匹配。");
        std::set<std::pair<int,int>> usedDoors;
        bool enabled=false;
        for(auto&d:r.doors){
            enabled|=d.enabled;
            if(!usedDoors.emplace(d.x,d.y).second||std::none_of(expected.begin(),expected.end(),
                [&](auto&v){return d.x==v.x&&d.y==v.y;}))add(true,-1,L"门位置不合法或重复。");
        }
        if(!enabled)add(true,-1,L"至少保留一扇门，避免生成无法进入的房间。");
        std::map<std::pair<int,int>,int>occupied;
        for(int n=0;n<(int)r.entities.size();++n){
            const auto&e=r.entities[n];
            if(e.x<0||e.y<0||e.x>=w||e.y>=h)add(true,n,L"对象超出房间，移动回网格内再导出。");
            if(e.type<1||e.type>65535||e.variant<0||e.variant>65535||e.subtype<0||e.subtype>65535)
                add(true,n,L"实体编号超出 STB 的有效范围。");
            if(!std::isfinite(e.weight)||e.weight<=0||e.weight>100)add(true,n,L"实体权重须为 0～100 之间的正数。");
            if(++occupied[{e.x,e.y}]>1)add(true,n,L"同一格有多个对象：为避免随机候选与叠放混淆，请分开放置。");
            for(auto&d:r.doors)if(d.enabled&&e.x==std::clamp(d.x,0,w-1)&&e.y==std::clamp(d.y,0,h-1))
                add(true,n,L"对象挡住了入口，请移开对象或关闭这扇门。");
            if(e.type>=1000&&e.type<9999&&e.type!=1000&&e.type!=3000&&e.type!=4000)
                add(false,n,L"特殊网格实体未验证，建议先在测试模组中确认。");
        }
        if(r.type!=1)add(false,-1,L"特殊房型可能需要剧情或专用布局，导出不等于完整重现事件。");
        if(r.entities.empty())add(false,-1,L"这是空房间。可以导出，但没有战斗或奖励。");
    }
    return out;
}
namespace {
std::string Utf8(const std::wstring&s){
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0,nullptr,nullptr);
    if(!n&&!s.empty())throw std::runtime_error("utf8");
    std::string o(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),(int)s.size(),o.data(),n,nullptr,nullptr);return o;
}
std::wstring Wide(const std::string&s){
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),nullptr,0);
    if(!n&&!s.empty())throw std::runtime_error("utf8");
    std::wstring o(n,0);MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),o.data(),n);return o;
}
struct Bytes {
    std::vector<unsigned char> b;size_t pos=0;
    void put(std::uint32_t v,int n){for(int i=0;i<n;++i)b.push_back((unsigned char)(v>>(8*i)));}
    std::uint32_t get(int n){if(pos+n>b.size())throw std::runtime_error("truncated");std::uint32_t v=0;for(int i=0;i<n;++i)v|=std::uint32_t(b[pos++])<<(8*i);return v;}
};
std::wstring Escape(std::wstring s){std::wstring o;for(auto c:s){switch(c){case L'&':o+=L"&amp;";break;case L'<':o+=L"&lt;";break;case L'>':o+=L"&gt;";break;case L'"':o+=L"&quot;";break;default:o+=c;}}return o;}
}
std::vector<unsigned char> EncodeInternal(const Project&p,bool draft){
    if(!draft)for(auto&i:Validate(p))if(i.error)throw std::runtime_error("invalid room");
    if(p.rooms.empty()||p.rooms.size()>200||!FloorFile(p.floor))throw std::runtime_error("project");
    for(auto&r:p.rooms){
        auto[w,h]=Dimensions(r.shape);
        if(!w||r.name.empty()||r.name.size()>120||r.type<1||r.type>29||r.variant<1||
           r.subtype<0||r.difficulty<0||r.difficulty>20||!std::isfinite(r.weight)||r.weight<=0||
           r.doors.size()>8||r.entities.size()>4096)throw std::runtime_error("room bounds");
        for(auto&e:r.entities)if(e.x<0||e.y<0||e.x>=w||e.y>=h||e.type<1||e.type>65535||
           e.variant<0||e.variant>65535||e.subtype<0||e.subtype>65535||
           !std::isfinite(e.weight)||e.weight<=0)throw std::runtime_error("entity bounds");
    }
    Bytes o;o.b={'S','T','B','1'};o.put((std::uint32_t)p.rooms.size(),4);
    for(auto&r:p.rooms){
        auto [w,h]=Dimensions(r.shape);auto name=Utf8(r.name);
        o.put(r.type,4);o.put(r.variant,4);o.put(r.subtype,4);o.put(r.difficulty,1);o.put((unsigned)name.size(),2);
        o.b.insert(o.b.end(),name.begin(),name.end());o.put(std::bit_cast<std::uint32_t>(r.weight),4);
        o.put(w,1);o.put(h,1);o.put(r.shape,1);o.put((unsigned)r.doors.size(),1);o.put((unsigned)r.entities.size(),2);
        for(auto&d:r.doors){o.put((std::uint16_t)d.x,2);o.put((std::uint16_t)d.y,2);o.put(d.enabled,1);}
        for(auto&e:r.entities){o.put(e.x,2);o.put(e.y,2);o.put(1,1);o.put(e.type,2);o.put(e.variant,2);o.put(e.subtype,2);o.put(std::bit_cast<std::uint32_t>(e.weight),4);}
    }return o.b;
}
bool DecodeInternal(const std::vector<unsigned char>&b,Project&target,std::wstring&error,bool draft){
    try{
        if(b.size()>8*1024*1024)throw std::runtime_error("size");
        Bytes in;in.b=b;
        if(in.get(4)!=0x31425453)throw std::runtime_error("magic");
        auto count=in.get(4);if(!count||count>200)throw std::runtime_error("count");Project p;
        for(unsigned n=0;n<count;++n){
            Room r;r.type=(int)in.get(4);r.variant=(int)in.get(4);r.subtype=(int)in.get(4);r.difficulty=(int)in.get(1);
            auto len=in.get(2);if(len>480)throw std::runtime_error("name");
            std::string name;for(unsigned j=0;j<len;++j)name+=(char)in.get(1);r.name=Wide(name);
            r.weight=std::bit_cast<float>(in.get(4));int w=(int)in.get(1),h=(int)in.get(1);r.shape=(int)in.get(1);
            if(Dimensions(r.shape)!=std::pair{w,h})throw std::runtime_error("shape");
            auto doors=in.get(1),spawns=in.get(2);if(doors>8||spawns>4096)throw std::runtime_error("limit");
            for(unsigned j=0;j<doors;++j){int x=(std::int16_t)in.get(2),y=(std::int16_t)in.get(2);auto on=in.get(1);if(on>1)throw std::runtime_error("door");r.doors.push_back({x,y,on!=0});}
            for(unsigned j=0;j<spawns;++j){
                int x=(std::int16_t)in.get(2),y=(std::int16_t)in.get(2);auto choices=in.get(1);
                if(choices!=1)throw std::runtime_error("random stack unsupported");
                Entity e;e.x=x;e.y=y;e.type=(int)in.get(2);e.variant=(int)in.get(2);e.subtype=(int)in.get(2);e.weight=std::bit_cast<float>(in.get(4));r.entities.push_back(e);
            }p.rooms.push_back(r);
        }
        if(in.pos!=b.size())throw std::runtime_error("trailing");
        if(!draft)for(auto&i:Validate(p))if(i.error)throw std::runtime_error("validation");
        if(draft)static_cast<void>(EncodeInternal(p,true));
        target=std::move(p);return true;
    }catch(...){error=L"无法打开：文件损坏、房间超限，或含本版尚不支持的形状/随机候选堆叠。原工程未改变。";return false;}
}
std::vector<unsigned char> Encode(const Project&p){return EncodeInternal(p,false);}
bool Decode(const std::vector<unsigned char>&b,Project&p,std::wstring&e){return DecodeInternal(b,p,e,false);}
std::vector<unsigned char> EncodeDraft(const Project&p){
    auto b=EncodeInternal(p,true);std::vector<unsigned char>o{'I','L','R','1',(unsigned char)p.floor};o.insert(o.end(),b.begin(),b.end());return o;
}
bool DecodeDraft(const std::vector<unsigned char>&b,Project&p,std::wstring&e){
    if(b.size()<13||std::string(b.begin(),b.begin()+4)!="ILR1"||!FloorFile(b[4])){e=L"不是支持的房间工程。";return false;}
    Project result;
    if(!DecodeInternal({b.begin()+5,b.end()},result,e,true))return false;
    result.floor=b[4];p=std::move(result);return true;
}
std::wstring Xml(const Project&p){
    std::wostringstream o;o<<L"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<rooms>\n";
    for(auto&r:p.rooms){auto[w,h]=Dimensions(r.shape);
        o<<L"<room name=\""<<Escape(r.name)<<L"\" type=\""<<r.type<<L"\" variant=\""<<r.variant<<L"\" subtype=\""<<r.subtype<<L"\" shape=\""<<r.shape<<L"\" width=\""<<w<<L"\" height=\""<<h<<L"\" difficulty=\""<<r.difficulty<<L"\" weight=\""<<r.weight<<L"\">\n";
        for(auto&d:r.doors)o<<L"<door x=\""<<d.x<<L"\" y=\""<<d.y<<L"\" exists=\""<<(d.enabled?L"True":L"False")<<L"\"/>\n";
        for(auto&e:r.entities)o<<L"<spawn x=\""<<e.x<<L"\" y=\""<<e.y<<L"\"><entity type=\""<<e.type<<L"\" variant=\""<<e.variant<<L"\" subtype=\""<<e.subtype<<L"\" weight=\""<<e.weight<<L"\"/></spawn>\n";
        o<<L"</room>\n";
    }return o.str()+L"</rooms>\n";
}
}
