#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "../src/shared/protocol.h"

enum class DirectPropertyKind : std::size_t { damage, fire_rate, range, shot_speed, luck, move_speed, count };
struct FakePlayer {
    int type = 0;
    FakePlayer* other = nullptr;
    std::array<float, 6> base{3.5f, 9.f, 260.f, 1.f, 0.f, 1.f};
    std::array<float, 6> current = base;
    int flags = 0;
    int item_count = 0;
};
int frame = 100, evaluations = 0;
void* fail_player = nullptr;
bool fail_once = false;
int Type(void* p) { return static_cast<FakePlayer*>(p)->type; }
void* Other(void* p) { return static_cast<FakePlayer*>(p)->other; }
int Frame(void*) { return frame; }
int Collectibles(void* p, int id, bool) { return id == 1 ? static_cast<FakePlayer*>(p)->item_count : 0; }
void Flags(void* p, int flags) { static_cast<FakePlayer*>(p)->flags |= flags; }
void Evaluate(void* p) {
    ++evaluations;
    auto& player = *static_cast<FakePlayer*>(p);
    const int flags[] = {1,2,8,4,1024,16};
    for (int i=0;i<6;++i) if (player.flags & flags[i]) player.current[i] = player.base[i];
    player.flags = 0;
}
struct ResolvedGameApi {
    std::uintptr_t* game_global = nullptr;
    int (*get_player_type)(void*) = Type;
    int (*get_collectible_num)(void*,int,bool) = Collectibles;
    void* (*get_sub_player)(void*) = Other;
    void* (*get_other_twin)(void*) = Other;
    void (*add_cache_flags)(void*,int) = Flags;
    void (*evaluate_items)(void*) = Evaluate;
    int (*get_game_frame_count)(void*) = Frame;
};
bool IsReadableRange(const void* p, std::size_t) { return p != nullptr; }
int PropertyOffset(const ResolvedGameApi&, DirectPropertyKind kind) { return static_cast<int>(kind); }
bool ReadPlayerFloat(void* p, int offset, float& out) { out = static_cast<FakePlayer*>(p)->current[offset]; return true; }
bool WritePlayerFloat(void* p, int offset, float v) {
    if (fail_once && p == fail_player) { fail_once = false; return false; }
    static_cast<FakePlayer*>(p)->current[offset] = v;
    return true;
}
#include "../src/agent/property_units.inl"
#include "../src/agent/persistent_player_properties.inl"

void Check(bool ok, const char* message) { if (!ok) { std::printf("FAIL: %s\n", message); std::exit(1); } }
bool Near(float a, float b) { return std::fabs(a-b) < .011f; }
int main() {
    std::array<unsigned char, 0x1bab8> game{};
    std::uintptr_t address = reinterpret_cast<std::uintptr_t>(game.data());
    FakePlayer a, b, stranger;
    std::array<void*, 3> players{&a, &b, &stranger};
    *reinterpret_cast<std::uintptr_t*>(game.data()+0x1baa8) = reinterpret_cast<std::uintptr_t>(players.data());
    *reinterpret_cast<std::uintptr_t*>(game.data()+0x1baac) = reinterpret_cast<std::uintptr_t>(players.data()+players.size());
    ResolvedGameApi api; api.game_global = &address;
    int before=0, after=0;
    auto edit = [&](DirectPropertyKind k, int value, bool pin=false, bool restore=false) {
        return EditRelatedProperties(api, &a, k, value, pin, restore, before, after);
    };
    auto tick = [&] { ++frame; UpdatePropertyOverrideContext(api, address, 0, 0); };
    Check(edit(DirectPropertyKind::damage,1000) == 0 && after == 1000, "ordinary edit");
    a.base[0] = 4.5f; a.current[0] = 4.5f; tick();
    Check(Near(a.current[0],11), "pickup preserves delta");
    const int calls = evaluations;
    for(int i=0;i<100;++i) tick();
    Check(Near(a.current[0],11) && evaluations==calls, "idle is inert, no repeated addition/evaluation");
    Check(edit(DirectPropertyKind::damage,2000)==0, "repeated edit");
    a.base[0]=5.5f; a.current[0]=5.5f; tick();
    Check(Near(a.current[0],21), "repeated edit rebases once");
    Check(edit(DirectPropertyKind::damage,2000,true)==0, "pin");
    a.base[0]=6.5f; a.current[0]=6.5f; tick();
    Check(Near(a.current[0],20), "pin holds");
    Check(edit(DirectPropertyKind::damage,2000)==0, "unpin");
    a.base[0]=7.5f; a.current[0]=7.5f; tick();
    Check(Near(a.current[0],21), "unpin retains current delta");
    Check(edit(DirectPropertyKind::damage,0,false,true)==0 && Near(a.current[0],7.5f), "restore uses current native baseline");
    Check(edit(DirectPropertyKind::damage,850)==0, "collision setup");
    a.base[0]=8.5f; a.current[0]=8.5f; ++a.item_count; tick();
    Check(Near(a.current[0],9.5f), "pickup equal to previous override still rebases");
    Check(edit(DirectPropertyKind::damage,0,false,true)==0, "collision restore");
    Check(edit(DirectPropertyKind::fire_rate,500)==0, "rate edit");
    a.base[1]=6.5f; a.current[1]=6.5f; tick();
    Check(Near(static_cast<float>(PropertyShown(DirectPropertyKind::fire_rate,a.current[1])),6), "rate adds display units not delay");
    RestoreAllPropertyOverrides(api);
    a.type=19; b.type=20; a.other=&b; b.other=&a;
    Check(edit(DirectPropertyKind::damage,1000)==0 && Near(b.current[0],10), "both twins written");
    Check(Near(stranger.current[0],3.5f), "unrelated coop untouched");
    b.base[0]=4.5f; b.current[0]=4.5f; tick();
    Check(Near(b.current[0],11) && Near(a.current[0],10), "twins retain independent deltas");
    const auto prior_a=a.current[0], prior_b=b.current[0];
    fail_player=&b; fail_once=true;
    Check(edit(DirectPropertyKind::damage,3000)!=0 && Near(a.current[0],prior_a) && Near(b.current[0],prior_b), "pair transaction rollback");
    RestoreAllPropertyOverrides(api);
    a.type=16; b.type=17;
    b.other=nullptr; // Observed live: Forgotten -> Soul, Soul -> null.
    // Only the active form is present in Game's top-level player vector.
    *reinterpret_cast<std::uintptr_t*>(game.data()+0x1baac) = reinterpret_cast<std::uintptr_t>(players.data()+1);
    Check(edit(DirectPropertyKind::move_speed,200)==0 && Near(b.current[5],2), "hidden soul included");
    tick();
    Check(Near(a.current[5],2) && Near(b.current[5],2), "form switch retains records");
    Check(EditRelatedProperties(api, &b, DirectPropertyKind::luck, 300, false, false, before, after)==0 &&
        Near(a.current[4],3) && Near(b.current[4],3), "soul resolves owner via live one-way relationship");
    a.base[5]=1.2f; a.current[5]=1.2f; tick();
    Check(Near(a.current[5],2.2f), "inactive body rebased");
    const int old_calls=evaluations;
    frame=0; tick();
    Check(std::none_of(g_persistent.begin(),g_persistent.end(),[](auto& r){return r.player != nullptr;}) && evaluations==old_calls, "new run discards stale pointers");
    std::puts("PASS: persistent-property scenarios (mock native API, not game integration)");
}
