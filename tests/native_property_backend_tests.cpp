#define ISAAC_LENS_NATIVE_BACKEND_TEST
#include <Windows.h>
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../src/shared/protocol.h"
#include "../src/agent/native_stat_gain_model.h"
#include "../src/agent/native_stat_bridge.h"
enum class DirectPropertyKind : std::size_t { damage, fire_rate, range, shot_speed, luck, move_speed, count };
constexpr int offsets[] = {0x1470,0x1460,0x1480,0x1464,0x156c,0x1568};
struct alignas(16) FakePlayer {
    std::array<unsigned char,0x2200> memory{};
    FakePlayer* other = nullptr;
    std::array<float,6> base{3.5f,0.f,260.f,1.f,0.f,1.f};
    int flags = 0;
    void Type(int t) { std::memcpy(memory.data()+0x13c0,&t,4); }
    float& Value(unsigned kind) { return *reinterpret_cast<float*>(memory.data()+offsets[kind]); }
};
int current_frame = 10, evaluations = 0;
void* skip_stage_once = nullptr;
void* fail_evaluation_once = nullptr;
int Type(void* p) { return *reinterpret_cast<int*>(static_cast<FakePlayer*>(p)->memory.data()+0x13c0); }
void* Other(void* p) { return static_cast<FakePlayer*>(p)->other; }
int Frame(void*) { return current_frame; }
void Flags(void* p,int f) { static_cast<FakePlayer*>(p)->flags |= f; }
void ForwardEvaluate(void*);
struct ResolvedGameApi {
    std::uint32_t players_offset = 0x1BAA8;
    std::uintptr_t* game_global = nullptr;
    int (*get_player_type)(void*) = Type;
    void* (*get_sub_player)(void*) = Other;
    void* (*get_other_twin)(void*) = Other;
    void (*add_cache_flags)(void*,int) = Flags;
    void (*evaluate_items)(void*) = ForwardEvaluate;
    int (*get_game_frame_count)(void*) = Frame;
};
bool IsReadableRange(const void* p,std::size_t) { return p != nullptr; }
int PropertyOffset(const ResolvedGameApi&,DirectPropertyKind k) { return offsets[static_cast<unsigned>(k)]; }
bool ReadPlayerFloat(void* p,int offset,float& value) { std::memcpy(&value,static_cast<unsigned char*>(p)+offset,4); return std::isfinite(value); }
bool WritePlayerFloat(void* p,int offset,float value) { std::memcpy(static_cast<unsigned char*>(p)+offset,&value,4); return true; }
volatile LONG g_dispatch_thread_id = 0, g_native_hooks_active = 0;
thread_local unsigned g_native_eval_depth = 0;
struct NativeSavedRegisters { std::uint32_t edi,esi,ebp,esp,ebx,edx,ecx,eax; };
struct StubPatch { unsigned char* bridge = nullptr; };
std::array<StubPatch,7> g_native_patches{};
bool InstallNativeStatHooks(const ResolvedGameApi&) { InterlockedExchange(&g_native_hooks_active,1); return true; }
#include "../src/agent/property_units.inl"
#include "../src/agent/native_property_backend.inl"
void ForwardEvaluate(void* p) { NativeEvaluateHook(p,nullptr); }
void __stdcall FakeNative(void* raw) {
    ++evaluations;
    if (raw == fail_evaluation_once) {
        fail_evaluation_once = nullptr;
        RaiseException(EXCEPTION_ACCESS_VIOLATION,0,0,nullptr);
    }
    auto& player = *static_cast<FakePlayer*>(raw);
    const int flags = player.flags; player.flags=0;
    const int cache[] = {1,2,8,4,1024,16};
    alignas(16) unsigned char fx[512]{};
    std::array<unsigned char,0x500> stack{};
    std::memcpy(stack.data(),&raw,4);
    NativeSavedRegisters regs{};
    regs.edi=regs.eax=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(raw));
    regs.esi=regs.edi+offsets[0];
    regs.ebp=static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(stack.data()+0x458));
    for (unsigned i=0;i<6;++i) if (flags&cache[i]) {
        player.Value(i)=player.base[i];
        if(i==1) std::memcpy(fx+176,&player.base[i],4);
        if(i==3) std::memcpy(fx+160,&player.base[i],4);
        if (raw == skip_stage_once) skip_stage_once = nullptr;
        else NativeStatStage(i,&regs,fx);
        if(i==0) player.Value(i)*=Type(raw)==16 ? 1.5f : 1.f;
        if(i==1) {
            const float input=*reinterpret_cast<float*>(fx+176);
            const float rate=std::min(5.f,1.f+std::sqrt(std::max(0.f,input)));
            player.Value(i)=30.f/rate-1.f;
        }
        if(i==3) std::memcpy(&player.Value(i),fx+160,4);
    }
}
__declspec(naked) void FakeOriginalThunk() {
    __asm push ecx
    __asm call FakeNative
    __asm ret
}
void Check(bool value,const char* message) { if(!value) { std::printf("FAIL: %s\n",message); std::exit(1); } }
bool Near(float a,float b) { return std::abs(a-b)<.011f; }

// Execute the actual production-generated x86 bridge in this test process.
// This checks stack restoration, SSE editing, EDI/GP state and carry flag.
int bridge_calls=0;
void __stdcall BridgeCallback(unsigned kind,NativeSavedRegisters* gp,unsigned char* fx) {
    Check(kind==3 && gp->edi!=0,"bridge callback arguments");
    *reinterpret_cast<float*>(fx+160)+=2;
    ++bridge_calls;
}
__declspec(naked) void BridgeReturn() { __asm ret }
__declspec(naked) int CallBridge(void*,float*) {
    __asm push edi
    __asm mov edi,[esp+12]
    __asm movss xmm0,[edi]
    __asm stc
    __asm call dword ptr [esp+8]
    __asm setc al
    __asm movzx eax,al
    __asm pop edi
    __asm ret
}
void CheckBridge() {
    auto code=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    Check(code!=nullptr,"bridge allocation");
    const unsigned char original[]={0xf3,0x0f,0x11,0x07}; // movss [edi],xmm0
    const auto size=ng::EmitStageBridge(code,4096,3,original,sizeof(original),
        reinterpret_cast<void*>(&BridgeCallback),reinterpret_cast<void*>(&BridgeReturn));
    Check(size>0 && size<80,"bridge size");
    DWORD previous=0;
    Check(VirtualProtect(code,4096,PAGE_EXECUTE_READ,&previous)!=0,"bridge protection");
    Check(FlushInstructionCache(GetCurrentProcess(),code,4096)!=0,"bridge icache");
    float value=0;
    for(int i=0;i<1000;++i) Check(CallBridge(code,&value)==1,"bridge preserves flags and stack");
    Check(value==2000 && bridge_calls==1000,"bridge preserves edited SSE value");
    VirtualFree(code,0,MEM_RELEASE);
}
int main() {
    CheckBridge();
    ResolvedGameApi unresolved;
    unresolved.get_player_type = nullptr;
    unresolved.players_offset = 0;
    Check(TryRestoreNativePropertyOverrides(unresolved),
        "read-only session unload does not require optional property interfaces");
    g_dispatch_thread_id=static_cast<LONG>(GetCurrentThreadId());
    g_native_patches[6].bridge=reinterpret_cast<unsigned char*>(&FakeOriginalThunk);
    std::array<unsigned char,0x1bab8> game{};
    std::uintptr_t address=reinterpret_cast<std::uintptr_t>(game.data());
    FakePlayer a,b,stranger;
    a.Type(16); b.Type(17); a.other=&b;
    std::array<void*,2> players{&a,&stranger};
    ResolvedGameApi api;
    api.players_offset = 0x1BA50; // Deliberately not the old hardcoded + field.
    *reinterpret_cast<std::uintptr_t*>(game.data()+api.players_offset)=reinterpret_cast<std::uintptr_t>(players.data());
    *reinterpret_cast<std::uintptr_t*>(game.data()+api.players_offset+4)=reinterpret_cast<std::uintptr_t>(players.data()+2);
    api.game_global=&address; g_native_api=api;
    for(auto p:{&a,&b,&stranger}) { Flags(p,1|2|4|8|16|1024); ForwardEvaluate(p); }
    int before=0,after=0;
    auto edit=[&](DirectPropertyKind k,int v,bool pin=false,bool restore=false) {
        return EditRelatedProperties(api,&a,k,v,pin,restore,before,after);
    };
    Check(edit(DirectPropertyKind::damage,1000)==0 && after==1000,"production command calibration");
    Check(Near(a.Value(0),10) && Near(b.Value(0),10.f/1.5f),"body and soul share source, not final value");
    Check(Near(stranger.Value(0),3.5f),"unrelated player untouched");
    skip_stage_once=&b;
    Check(edit(DirectPropertyKind::damage,1100)!=0 && Near(a.Value(0),10) && Near(b.Value(0),10.f/1.5f),
          "missing partner stage rejects command and restores both sources");
    fail_evaluation_once=&b;
    Check(!TryRestoreNativePropertyOverrides(api) && Near(a.Value(0),10) && Near(b.Value(0),10.f/1.5f),
          "failed disconnect retains source and reapplies it");
    Check(g_native_active_calls==0 && g_native_eval_depth==0,"SEH unwinds evaluation counters");
    a.other=nullptr;
    Check(!TryRestoreNativePropertyOverrides(api),"incomplete relationship does not discard restore records");
    a.other=&b;
    Check(TryRestoreNativePropertyOverrides(api) && Near(a.Value(0),5.25f) && Near(b.Value(0),3.5f),
          "disconnect retry restores both forms");
    Check(edit(DirectPropertyKind::damage,1000)==0,"resume after clean restore");
    b.Type(16); Flags(&a,1); ForwardEvaluate(&a);
    Check(Near(a.Value(0),10),"verified relation survives transient equal form types");
    b.Type(17);
    a.Type(17); b.Type(16);
    Flags(&a,1); ForwardEvaluate(&a); Flags(&b,1); ForwardEvaluate(&b);
    Check(Near(a.Value(0),10.f/1.5f) && Near(b.Value(0),10),"actual type exchange keeps native source");
    Check(EditRelatedProperties(api,&b,DirectPropertyKind::luck,300,false,false,before,after)==0,
          "inactive body resolves one-way owner after type exchange");
    a.Type(16); b.Type(17); Flags(&a,1); ForwardEvaluate(&a); Flags(&b,1); ForwardEvaluate(&b);
    Check(Near(a.Value(0),10) && Near(b.Value(0),10.f/1.5f),"round trip");
    a.base[0]+=1; b.base[0]+=1;
    Flags(&a,1); ForwardEvaluate(&a); Flags(&b,1); ForwardEvaluate(&b);
    Check(Near(a.Value(0),11.5f) && Near(b.Value(0),10.f/1.5f+1),"pickup enters formula with gain");
    Check(edit(DirectPropertyKind::damage,1200)==0 && Near(a.Value(0),12),"repeat edit replaces source");
    Check(edit(DirectPropertyKind::damage,1500,true)==0 && Near(b.Value(0),15),"explicit final lock");
    a.Type(17); b.Type(16); Flags(&a,1); ForwardEvaluate(&a);
    Check(Near(a.Value(0),15) && NativePropertyPinMask(&a)==1,"pin survives form swap");
    Check(edit(DirectPropertyKind::damage,0,false,true)==0 && Near(a.Value(0),4.5f),"restore removes source and pin");
    Check(edit(DirectPropertyKind::fire_rate,350)==0 && after==350,"nonlinear tears calibration");
    const float prior_rate=a.Value(1);
    Check(edit(DirectPropertyKind::fire_rate,600)!=0 && Near(a.Value(1),prior_rate),"native cap failure restores previous source");
    Check(edit(DirectPropertyKind::range,1000)==0 && Near(a.Value(2),400),"range uses native units");
    Check(edit(DirectPropertyKind::shot_speed,180)==0 && Near(a.Value(3),1.8f),"shot speed edits saved SSE before store");
    Check(edit(DirectPropertyKind::luck,700)==0 && Near(a.Value(4),7),"luck native stage");
    Check(edit(DirectPropertyKind::move_speed,170)==0 && Near(a.Value(5),1.7f),"speed native stage");
    const int idle=evaluations;
    for(int i=0;i<100;++i) UpdatePropertyOverrideContext(api,address,0,0);
    Check(idle==evaluations,"idle does not evaluate or poll inventory");
    current_frame=0; Flags(&a,1|2|4|8|16|1024); ForwardEvaluate(&a);
    Check(Near(a.Value(4),0) && !NativePropertyPinMask(&a),"new run clears before native evaluation");
    RestoreAllPropertyOverrides(api);
    a.Type(19); b.Type(20); b.other=&a;
    Check(edit(DirectPropertyKind::damage,900)==0 && Near(b.Value(0),9),"twin pairing");
    RestoreAllPropertyOverrides(api);
    a.Type(35); b.Type(40);
    Check(edit(DirectPropertyKind::luck,500)==0 && Near(b.Value(4),5),"tainted forgotten uses native twin link");
    Check(g_native_active_calls==0 && g_native_eval_depth==0,"balanced hook lifetime counters");
    std::puts("PASS: production backend with mock native evaluation, plus executable x86 bridge; not game integration");
}
