#include "../src/controller/room_project.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
using namespace isaac_lens::controller::rooms;
void Check(bool ok,const char*s){if(!ok){std::printf("FAIL %s\n",s);std::exit(1);}}
bool Errors(const Project&p){for(auto&i:Validate(p))if(i.error)return true;return false;}
int main(){
    // Hand-authored format fixture, independent of our writer. STB1, one
    // ordinary 13x7 room named A, four perimeter doors, no entity stacks.
    const unsigned char fixture[]={
        'S','T','B','1',1,0,0,0,1,0,0,0,1,0,0,0,0,0,0,0,1,1,0,'A',
        0,0,128,63,13,7,1,4,0,0,
        255,255,3,0,1,6,0,255,255,1,13,0,3,0,1,6,0,7,0,1};
    Project fromFixture;std::wstring fixtureError;
    Check(Decode({std::begin(fixture),std::end(fixture)},fromFixture,fixtureError),"independent binary fixture");
    Check(fromFixture.rooms[0].name==L"A"&&fromFixture.rooms[0].doors[0].x==-1,"fixture semantics");
    Check(Encode(fromFixture)==std::vector<unsigned char>(std::begin(fixture),std::end(fixture)),"writer matches independent fixture");
    Project p;for(int shape:{1,4,6,8}){auto r=NewRoom(shape,900000+shape);r.name=L"中文房间 & \"测试\"";r.entities={{5,100,1,6,3,1},{1000,0,0,2,2,1}};p.rooms.push_back(r);}
    Check(!Errors(p),"valid four shapes");
    auto b=Encode(p);Check(b[0]=='S'&&b[3]=='1'&&b[4]==4,"STB header");
    Project restored;std::wstring error;Check(Decode(b,restored,error),"decode");Check(restored==p,"UTF8 complete roundtrip");
    auto xml=Xml(p);Check(xml.find(L"&amp;")!=xml.npos&&xml.find(L"&quot;")!=xml.npos,"XML escaping");
    auto saved=restored;
    for(size_t n=0;n<b.size();++n){auto cut=b;cut.resize(n);Check(!Decode(cut,restored,error),"truncated");Check(restored==saved,"failed read preserves project");}
    auto tail=b;tail.push_back(1);Check(!Decode(tail,restored,error),"trailing bytes");
    auto invalid=p;invalid.rooms[0].entities[0].x=-1;Check(Errors(invalid),"outside");
    invalid=p;invalid.rooms[0].entities[0].x=0;invalid.rooms[0].entities[0].y=3;Check(Errors(invalid),"blocked door");
    invalid=p;invalid.rooms[0].entities.push_back(invalid.rooms[0].entities[0]);Check(Errors(invalid),"overlap");
    invalid=p;invalid.rooms[0].weight=std::numeric_limits<float>::quiet_NaN();Check(Errors(invalid),"NaN");
    invalid=p;for(auto&d:invalid.rooms[0].doors)d.enabled=false;Check(Errors(invalid),"no entrance");
    invalid.floor=4;invalid.rooms[0].type=14;
    auto draft=EncodeDraft(invalid);Project recovered;
    Check(DecodeDraft(draft,recovered,error)&&recovered==invalid,"invalid draft saved including floor and special type");
    bool threw=false;try{Encode(invalid);}catch(...){threw=true;}Check(threw,"draft still blocked at export");
    invalid=p;invalid.rooms[1].variant=invalid.rooms[0].variant;Check(Errors(invalid),"duplicate ids");
    invalid=p;invalid.rooms[0].shape=9;Check(Errors(invalid),"unsupported shape");
    invalid=p;invalid.rooms[0].entities[0].type=999999;Check(Errors(invalid),"entity overflow");
    Check(!FloorFile(99),"floor allowlist");
    std::puts("PASS room project: four shapes, UTF8/STB roundtrip, XML, truncation, invalid geometry and bounds");
}
