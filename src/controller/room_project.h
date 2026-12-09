#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace isaac_lens::controller::rooms {
struct Entity {
    int type=5, variant=10, subtype=1, x=6, y=3;
    float weight=1;
    bool operator==(const Entity&) const = default;
};
struct Door { int x=0,y=0; bool enabled=true; bool operator==(const Door&) const = default; };
struct Room {
    std::wstring name=L"我的第一个房间";
    int shape=1,type=1,variant=900001,subtype=0,difficulty=1;
    float weight=1;
    std::vector<Door> doors;
    std::vector<Entity> entities;
    bool operator==(const Room&) const = default;
};
struct Project {
    std::vector<Room> rooms;
    int floor=1;
    bool operator==(const Project&) const = default;
};
struct Issue { bool error; int room; int entity; std::wstring text; };
std::pair<int,int> Dimensions(int shape);
std::vector<Door> Doors(int shape);
Room NewRoom(int shape=1,int variant=900001);
std::vector<Issue> Validate(const Project&);
std::vector<unsigned char> Encode(const Project&);
bool Decode(const std::vector<unsigned char>&, Project&,std::wstring& error);
std::wstring Xml(const Project&);
std::vector<unsigned char> EncodeDraft(const Project&);
bool DecodeDraft(const std::vector<unsigned char>&,Project&,std::wstring& error);
const wchar_t* FloorFile(int floor);
}
