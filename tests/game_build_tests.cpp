#include "../src/shared/game_build_probe.h"
#include "../src/agent/collectible_call_adapter.h"
#include "../src/agent/health_call_adapter.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

using namespace isaac_lens::game_build;
__declspec(naked) void OneArgumentStub() {
    __asm {
        mov eax,[esp+4]
        mov [ecx],eax
        ret 4
    }
}
__declspec(naked) void TwoArgumentStub() {
    __asm {
        mov eax,[esp+4]
        mov [ecx],eax
        mov eax,[esp+8]
        mov [ecx+4],eax
        ret 8
    }
}
__declspec(naked) void ThreeArgumentStub() {
    __asm {
        mov eax,[esp+4]
        mov [ecx],eax
        mov eax,[esp+12]
        mov [ecx+8],eax
        ret 12
    }
}
// Execute minimal x86 callees in this test process, never in a game.
__declspec(naked) void FiveArgumentStub() {
    __asm {
        mov eax,[esp+4]
        mov [ecx],eax
        mov eax,[esp+8]
        mov [ecx+4],eax
        mov eax,[esp+16]
        mov [ecx+8],eax
        mov eax,[esp+20]
        mov [ecx+12],eax
        ret 20
    }
}
__declspec(naked) void SixArgumentStub() {
    __asm {
        mov eax,[esp+4]
        mov [ecx],eax
        mov eax,[esp+24]
        mov [ecx+16],eax
        ret 24
    }
}
void Check(bool ok, const char* label) {
    if (!ok) { std::printf("FAIL: %s\n", label); std::exit(1); }
}
void Put16(std::vector<unsigned char>& b, std::size_t p, std::uint16_t v) {
    b[p] = static_cast<unsigned char>(v); b[p + 1] = static_cast<unsigned char>(v >> 8);
}
void Put32(std::vector<unsigned char>& b, std::size_t p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[p + i] = static_cast<unsigned char>(v >> (8 * i));
}
std::vector<unsigned char> Fixture() {
    std::vector<unsigned char> b(1024);
    Put16(b, 0, 0x5a4d); Put32(b, 0x3c, 0x80); Put32(b, 0x80, 0x4550);
    Put16(b, 0x84, 0x14c); Put16(b, 0x86, 1); Put16(b, 0x94, 224);
    Put16(b, 0x98, 0x10b); Put32(b, 0x88, kRepentancePlus19717.image_timestamp);
    Put32(b, 0x98 + 56, kRepentancePlus19717.image_size);
    return b;
}
void Mark(std::vector<unsigned char>& b, std::string_view text, std::size_t at = 600) {
    std::copy(text.begin(), text.end(), b.begin() + at);
}
int main() {
    auto b = Fixture();
    Mark(b,kRepentancePlus19717.version);
    auto facts = InspectImage(b);
    Check(facts.valid, "valid PE fixture");
    Check(Assess(facts).injection_allowed, "current build accepted");
    Check(Assess(facts).profile == &kRepentancePlus19717, "known plus profile shown");
    facts.timestamp++;
    Check(Assess(facts).injection_allowed, "timestamp does not block connection");
    Check(Assess(InspectImage(Fixture())).injection_allowed, "unknown x86 build can request runtime capability probe");
    b = Fixture(); Mark(b, "1.7.9b.J835"); facts = InspectImage(b);
    auto result = Assess(facts);
    Check(result.profile == &kRepentance179b && result.injection_allowed, "old build recognized");
    auto old=Fixture();
    Mark(old,kRepentance179b.version);
    Put32(old,0x88,kRepentance179b.image_timestamp);
    Put32(old,0x98+56,kRepentance179b.image_size);
    Check(Assess(InspectImage(old)).injection_allowed,"old image permits capability probe");
    Check(Assess(InspectImage(old)).profile==&kRepentance179b,"old profile selected from image");
    Mark(b, kRepentancePlus19717.version, 700); result = Assess(InspectImage(b));
    Check(!result.profile && result.injection_allowed, "conflicting labels do not authorize native ABI");
    b = Fixture(); Mark(b, "1.7.9b.J835-extra");
    Check(!InspectImage(b).repentance_marker, "partial version rejected");
    b = Fixture(); Mark(b, "X1.7.9b.J835");
    Check(!InspectImage(b).repentance_marker, "prefix version rejected");
    b = Fixture(); Mark(b, "Repentance+ v1.9.7.17.J460\n");
    Check(InspectImage(b).plus_marker, "game banner version recognized");
    b = Fixture(); Mark(b, "Repentance+ v1.9.7.8\n");
    Check(InspectImage(b).plus_marker && !Assess(InspectImage(b)).profile &&
        Assess(InspectImage(b)).injection_allowed, "other plus version can request probe");
    b = Fixture(); Mark(b, "Repentance v1.7.9b.J835\n");
    Check(InspectImage(b).repentance_marker, "ordinary game banner recognized");
    b = Fixture(); Mark(b, "Repentance v1.7.9\n");
    Check(InspectImage(b).repentance_marker && Assess(InspectImage(b)).injection_allowed,
        "other ordinary version can request probe");
    b = Fixture(); Put16(b, 0x84, 0x8664); Put16(b, 0x98, 0x20b);
    Check(!Assess(InspectImage(b)).injection_allowed, "x64 rejected");
    for (std::size_t n = 0; n < 400; ++n) {
        auto truncated = Fixture(); truncated.resize(n);
        Check(!InspectImage(truncated).valid, "truncated headers rejected");
    }
    b = Fixture(); Put32(b, 0x3c, 0xfffffff0);
    Check(!InspectImage(b).valid, "overflow offset rejected");
    b = Fixture(); Put16(b, 0x94, 4);
    Check(!InspectImage(b).valid, "short optional header rejected");
    Check(!ReadImageFacts(L"Z:\\__isaac_lens_missing__\\isaac-ng.exe").valid, "missing path rejected");
    using namespace isaac_lens::agent_build;
    static_assert(!std::is_same_v<RepentanceAddCollectible, RepentancePlusAddCollectible>);
    CollectibleCallAdapter adapter;
    Check(!adapter.Available() && !adapter.Add(nullptr, 1, 0, true, 0, 0), "unbound adapter safe");
    Check(!adapter.BindRepentancePlus(kRepentance179b, nullptr), "old profile cannot bind plus ABI");
    Check(!adapter.BindRepentancePlus(kRepentancePlus19717, nullptr), "null function rejected");
    Check(!adapter.BindRepentance(kRepentancePlus19717,nullptr),"plus cannot bind old ABI");
    Check(!adapter.BindRepentance(kRepentance179b,nullptr),"old null function rejected");
    int recorded[5]={};
    Check(adapter.BindRepentance(kRepentance179b,reinterpret_cast<RepentanceAddCollectible>(&FiveArgumentStub)),"bind old stub");
    for(int i=0;i<1000;++i) Check(adapter.Add(recorded,10,3,true,2,7),"call old ABI");
    Check(recorded[0]==10 && recorded[1]==3 && recorded[2]==2 && recorded[3]==7,"five stack arguments preserved");
    recorded[4]=99;
    Check(adapter.BindRepentancePlus(kRepentancePlus19717,reinterpret_cast<RepentancePlusAddCollectible>(&SixArgumentStub)),"bind plus stub");
    for(int i=0;i<1000;++i) Check(adapter.Add(recorded,12,0,true,0,0),"call plus ABI");
    Check(recorded[0]==12 && recorded[4]==0,"sixth argument remains zero");
    Check(!adapter.BindRepentance(kRepentancePlus19717,nullptr) && !adapter.Available(),"failed rebind clears prior call target");
    RedHeartCall red;
    SoulHeartCall soul;
    Check(!red && !soul,"unbound health calls");
    red.BindOld(reinterpret_cast<RedHeartCall::Repentance>(&TwoArgumentStub));
    soul.BindOld(reinterpret_cast<SoulHeartCall::Repentance>(&OneArgumentStub));
    for(int i=0;i<1000;++i) { red(recorded,6,true,false); soul(recorded,4,false); }
    Check(recorded[0]==4 && recorded[1]==1,"old heart ABI args");
    red=reinterpret_cast<RedHeartCall::Plus>(&ThreeArgumentStub);
    soul=reinterpret_cast<SoulHeartCall::Plus>(&TwoArgumentStub);
    for(int i=0;i<1000;++i) { red(recorded,8,false,true); soul(recorded,2,true); }
    Check(recorded[0]==2 && recorded[1]==1 && recorded[2]==1,"plus health ABI preserved");

    // Multi-version Afterbirth+, SteamStub .bind, custom ImageBase, stack-cleanup ABI & directory environment
    Check(MaxCollectibleIdForFamily(Family::afterbirth_plus) == 552, "AB+ collectible max 552");
    Check(MaxCollectibleIdForFamily(Family::repentance) == 732, "Rep collectible max 732");
    Check(MaxTrinketIdForFamily(Family::afterbirth_plus) == 128, "AB+ trinket max 128");
    auto abp = Fixture();
    Put32(abp, 0x98 + 28, 0x10000000u); // custom non-0x400000 ImageBase
    Mark(abp, "Afterbirth+ v1.06.J828\n");
    auto abp_facts = InspectImage(abp);
    Check(abp_facts.preferred_image_base == 0x10000000u, "custom preferred ImageBase parsed");
    Check(abp_facts.afterbirth_plus_marker, "AB+ banner recognized");
    auto abp_assess = Assess(abp_facts);
    Check(abp_assess.injection_allowed && abp_assess.detected_family == Family::afterbirth_plus,
          "AB+ family detected and runtime probe permitted");

    for (const auto& legacy : {
             std::pair{std::string_view("Afterbirth v1.06\n"), Family::afterbirth},
             std::pair{std::string_view("Binding of Isaac: Afterbirth"), Family::afterbirth},
             std::pair{std::string_view("Rebirth v1.052\n"), Family::rebirth}}) {
        auto image = Fixture();
        Mark(image, legacy.first);
        const auto legacy_facts = InspectImage(image);
        const auto legacy_result = Assess(legacy_facts);
        Check(legacy_result.detected_family == legacy.second &&
              !legacy_result.profile && legacy_result.injection_allowed,
              "recognized legacy build allows unrestricted runtime probe");
    }
    auto p19720 = Fixture();
    Put32(p19720, 0x88, kRepentancePlus19720.image_timestamp);
    Put32(p19720, 0x98 + 56, kRepentancePlus19720.image_size);
    Mark(p19720, "Binding of Isaac: Repentance+ v1.9.7.20.J514");
    const auto f19720 = InspectImage(p19720);
    const auto a19720 = Assess(f19720);
    Check(f19720.plus_19720_known && a19720.profile == &kRepentancePlus19720 &&
          a19720.injection_allowed && a19720.detected_family == Family::repentance_plus,
          "Repentance+ 1.9.7.20.J514 profile recognized");
    auto unrelated = Fixture();
    Mark(unrelated, "Binding of Isaac: Afterbirth Soundtrack");
    Check(!InspectImage(unrelated).afterbirth_marker,
          "an extended title is not the legacy title");
    unrelated = Fixture();
    Mark(unrelated, "XBinding of Isaac: Afterbirth");
    Check(!InspectImage(unrelated).afterbirth_marker,
          "an embedded title suffix is not the legacy title");
    Mark(abp, "Binding of Isaac: Afterbirth", 700);
    Check(Assess(InspectImage(abp)).detected_family == Family::afterbirth_plus &&
          Assess(InspectImage(abp)).injection_allowed,
          "legacy title does not override AB+");
    auto modern = Fixture();
    Mark(modern, "Repentance+ v1.9.7.8\n");
    Mark(modern, "Binding of Isaac: Afterbirth", 700);
    Check(Assess(InspectImage(modern)).detected_family == Family::repentance_plus &&
          Assess(InspectImage(modern)).injection_allowed,
          "legacy title does not override Repentance+");

    auto stubbed = Fixture();
    // Section table starts at 0x80 + 24 + 224 = 0x178
    std::copy_n(".bind\0\0\0", 8, stubbed.begin() + 0x178);
    auto stub_facts = InspectImage(stubbed);
    Check(stub_facts.has_steamstub_section, ".bind SteamStub section recognized");
    auto stub_assess = Assess(stub_facts);
    Check(stub_assess.injection_allowed &&
          stub_assess.summary.find(L"SteamStub") != std::wstring::npos,
          "encrypted disk binary allows in-memory runtime probe");

    CollectibleCallAdapter dyn_adapter;
    Check(!dyn_adapter.BindByVerifiedStackCleanup(reinterpret_cast<void*>(&ThreeArgumentStub), 16),
          "unrecognized stack cleanup rejected");
    recorded[0] = recorded[2] = 0;
    Check(dyn_adapter.BindByVerifiedStackCleanup(reinterpret_cast<void*>(&ThreeArgumentStub), 12),
          "bind AB+ 12-byte cleanup");
    Check(dyn_adapter.Add(recorded, 552, 6, true, 0, 0) && recorded[0] == 552 && recorded[2] == 1,
          "call AB+ 3-arg AddCollectible");
    Check(dyn_adapter.BindByVerifiedStackCleanup(reinterpret_cast<void*>(&FiveArgumentStub), 20),
          "bind Rep 20-byte cleanup");
    Check(dyn_adapter.Add(recorded, 700, 4, true, 1, 9) && recorded[0] == 700 && recorded[3] == 9,
          "call Rep 5-arg AddCollectible");
    Check(dyn_adapter.BindByVerifiedStackCleanup(reinterpret_cast<void*>(&SixArgumentStub), 24),
          "bind Rep+ 24-byte cleanup");
    recorded[4] = 77;
    Check(dyn_adapter.Add(recorded, 732, 0, true, 0, 0) && recorded[0] == 732 && recorded[4] == 0,
          "call Rep+ 6-arg AddCollectible");

    const auto temp_dir = std::filesystem::temp_directory_path() / L"isaac_lens_env_probe_test";
    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);
    std::filesystem::create_directories(temp_dir, ec);
    { std::ofstream(temp_dir / L"libzhl.dll") << "stub"; }
    { std::ofstream(temp_dir / L"steam_emu.ini") << "[Settings]"; }
    { std::ofstream(temp_dir / L"steam_appid.txt") << "250900"; }
    const auto fake_exe = (temp_dir / L"isaac_cn.exe").wstring();
    const auto env = InspectGameDirectory(fake_exe, abp_facts);
    Check(env.repentogon_installed && env.standalone_offline_wrapper && env.unpacked_or_rebased,
          "directory environment detects REPENTOGON, standalone wrapper and custom ImageBase");
    const auto diag = DiagnosticWithEnvironment(fake_exe, abp_facts);
    Check(diag.find(L"REPENTOGON") != std::wstring::npos &&
          diag.find(L"重定位说明") != std::wstring::npos,
          "DiagnosticWithEnvironment surfaces runtime environment");
    std::filesystem::remove_all(temp_dir, ec);

    auto localized_rep = Fixture();
    Mark(localized_rep, "Binding of Isaac: Afterbirth", 600);
    Mark(localized_rep, "GetRottenHearts", 700);
    const auto localized_rep_assess = Assess(InspectImage(localized_rep));
    Check(localized_rep_assess.injection_allowed &&
          localized_rep_assess.detected_family == Family::repentance,
          "Chinese-localized Repentance without English banner allows connection");

    auto localized_abp = Fixture();
    Mark(localized_abp, "Binding of Isaac: Afterbirth", 600);
    Mark(localized_abp, "ExecuteCommand", 700);
    const auto localized_abp_assess = Assess(InspectImage(localized_abp));
    Check(localized_abp_assess.injection_allowed &&
          localized_abp_assess.detected_family == Family::afterbirth_plus,
          "Chinese-localized Afterbirth+ without English banner allows connection");

    std::puts("PASS: game-family probing, PE parsing, native ABI gates, ABI separation & multi-version checks");
}
