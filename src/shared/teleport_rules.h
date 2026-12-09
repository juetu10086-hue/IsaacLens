#pragma once
#include <string>

namespace isaac_lens::teleport {
// Wire modes for CommandType::room_teleport. No user-provided Lua is accepted.
enum Mode : int { index = 0, room_type = 1, layout = 2, stage = 3 };
struct Stage { int number; int type; const char* command; const wchar_t* name; };
inline constexpr Stage stages[] = {
 {0,0,"",L"通用特殊房间"},
 {1,0,"1",L"地下室 一层"},{1,1,"1a",L"地窖 一层"},{1,2,"1b",L"燃烧地下室 一层"},
 {3,0,"3",L"洞穴 一层"},{3,1,"3a",L"墓穴 一层"},{3,2,"3b",L"淹水洞穴 一层"},
 {5,0,"5",L"深牢 一层"},{5,1,"5a",L"坟场 一层"},{5,2,"5b",L"阴湿深牢 一层"},
 {7,0,"7",L"子宫 一层"},{7,1,"7a",L"血宫 一层"},{7,2,"7b",L"结痂子宫 一层"},
 {9,0,"9",L"蓝子宫（死寂）"},{10,0,"10",L"阴间"},{10,1,"10a",L"教堂"},
 {11,0,"11",L"暗室"},{11,1,"11a",L"玩具箱"},
 {0,0,"",L"未使用"},{0,0,"",L"未使用"},{0,0,"",L"未使用"},{0,0,"",L"未使用"},
 {0,0,"",L"未使用"},{0,0,"",L"未使用"},{0,0,"",L"未使用"},{0,0,"",L"未使用"},
 {12,0,"12",L"虚空（精神错乱）"},
 {1,4,"1c",L"下水道 一层"},{1,5,"1d",L"污水井 一层"},
 {3,4,"3c",L"矿洞 一层"},{3,5,"3d",L"灰坑 一层"},
 {5,4,"5c",L"陵墓 一层"},{5,5,"5d",L"炼狱 一层"},
 {8,4,"8c",L"尸宫 二层（腐妈）"},{0,0,"",L"未使用章节"},{13,0,"13",L"家"},
 {0,0,"",L"回溯（仅查看资料）"},
 {2,0,"2",L"地下室 二层"},{2,1,"2a",L"地窖 二层"},{2,2,"2b",L"燃烧地下室 二层"},
 {4,0,"4",L"洞穴 二层"},{4,1,"4a",L"墓穴 二层"},{4,2,"4b",L"淹水洞穴 二层"},
 {6,0,"6",L"深牢 二层（妈妈）"},{6,1,"6a",L"坟场 二层"},{6,2,"6b",L"阴湿深牢 二层"},
 {8,0,"8",L"子宫 二层"},{8,1,"8a",L"血宫 二层"},{8,2,"8b",L"结痂子宫 二层"},
 {2,4,"2c",L"下水道 二层"},{2,5,"2d",L"污水井 二层"},
 {4,4,"4c",L"矿洞 二层"},{4,5,"4d",L"灰坑 二层"},
 {6,4,"6c",L"陵墓 二层"},{6,5,"6d",L"炼狱 二层"},
 {7,4,"7c",L"尸宫 一层"},{13,1,"13a",L"家（入睡后）"}
};
inline const Stage* GetStage(int id) {
 return id>0 && id<static_cast<int>(sizeof(stages)/sizeof(stages[0])) && stages[id].number>0 ? &stages[id] : nullptr;
}
inline const char* TypeToken(int type) {
 switch(type) {
 case 2:return "shop";case 3:return "error";case 4:return "treasure";case 5:return "boss";
 case 6:return "miniboss";case 7:return "secret";case 8:return "supersecret";case 9:return "arcade";
 case 10:return "curse";case 11:return "challenge";case 12:return "library";case 13:return "sacrifice";
 case 14:return "devil";case 15:return "angel";case 16:return "itemdungeon";case 17:return "bossrush";
 case 18:return "isaacs";case 19:return "barren";case 20:return "chest";case 21:return "dice";
 case 22:return "blackmarket";case 23:return "greedexit";case 24:return "planetarium";
 case 27:return "secretexit";case 28:return "blue";case 29:return "ultrasecret";default:return nullptr;
 }
}
inline bool MatchesFile(int file, int number, int type) {
 if(file==0) return true;
 auto s=GetStage(file); if(!s) return false;
 if(file==35) return number==13;
 if(file==33) return (number==7 || number==8) && type==4;
 return type==s->type && (number==s->number ||
     ((file>=1 && file<=12 || file>=27 && file<=32) && number==s->number+1));
}
inline std::string LayoutCommand(int variant,int type,int file) {
 if(variant<0 || variant>200000 || file<0 || file>35 ||
    (file!=0 && !GetStage(file))) return {};
 if(type==1) return file==0 ? std::string{} : "goto d."+std::to_string(variant);
 auto token=TypeToken(type); if(!token) return {};
 return std::string("goto ")+(file==0?"s.":"x.")+token+"."+std::to_string(variant);
}
}
