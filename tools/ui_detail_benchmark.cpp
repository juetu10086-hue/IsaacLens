#include <Windows.h>
#include <CommCtrl.h>
#include <Richedit.h>
#include <DbgHelp.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "detail_renderer.h"
#include "item_library_controller.h"

using namespace isaac_lens::controller;
using Clock = std::chrono::steady_clock;
namespace {
void Require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
double Elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
std::string Sha256(const void* bytes, std::size_t size) {
    std::array<UCHAR, 32> digest{};
    Require(size <= ULONG_MAX && BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        const_cast<PUCHAR>(static_cast<const UCHAR*>(bytes)), static_cast<ULONG>(size),
        digest.data(), static_cast<ULONG>(digest.size())) >= 0, "cannot hash fidelity sample");
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (UCHAR value : digest) { result += digits[value >> 4]; result += digits[value & 15]; }
    return result;
}
DWORD CALLBACK CollectRtf(DWORD_PTR cookie, LPBYTE data, LONG length, LONG* copied) noexcept {
    try {
        reinterpret_cast<std::string*>(cookie)->append(reinterpret_cast<const char*>(data), length);
        *copied = length;
        return 0;
    } catch (...) { *copied = 0; return 1; }
}
struct Counts { unsigned format = 0, selection = 0, set_text = 0, changes = 0; };
LRESULT CALLBACK Count(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto& counts = *reinterpret_cast<Counts*>(data);
    if (message == EM_SETCHARFORMAT || message == EM_SETPARAFORMAT) ++counts.format;
    if (message == EM_SETSEL || message == EM_EXSETSEL) ++counts.selection;
    if (message == WM_SETTEXT) ++counts.set_text;
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, Count, id);
    return DefSubclassProc(window, message, wp, lp);
}
struct Fixture {
    HMODULE rich = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    AppState app;
    Counts counts;
    std::vector<isaac_lens::CollectibleStack> inventory;
    ItemLibraryViewContext context;
    int selected = 0;
    explicit Fixture(bool visible) {
        Require(rich != nullptr, "cannot load system RichEdit");
        app.window = CreateWindowExW(0, L"STATIC", L"isolated detail benchmark",
            WS_POPUP | WS_CLIPCHILDREN | (visible ? WS_VISIBLE : 0),
            -30000, -30000, 800, 700, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        Require(app.window != nullptr, "cannot create isolated benchmark host");
        app.item_details = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
            ES_AUTOVSCROLL | ES_NOHIDESEL, 0, 0, 420, 450,
            app.window, nullptr, nullptr, nullptr);
        Require(app.item_details != nullptr, "cannot create real production-class detail control");
        SendMessageW(app.item_details, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(12, 12));
        Require(SetWindowSubclass(app.item_details, Count, 1,
            reinterpret_cast<DWORD_PTR>(&counts)), "cannot instrument RichEdit");
        app.item_header = Make(L"STATIC");
        for (HWND& tab : app.detail_tabs) tab = Make(L"BUTTON");
        app.item_id_edit = Make(L"EDIT");
        app.detail_search = Make(L"EDIT");
        app.detail_clear = Make(L"BUTTON");
        app.source_copy = Make(L"BUTTON");
        app.detail_filter_status = Make(L"STATIC");
        app.search_edit = Make(L"EDIT");
        app.search_filter_status = Make(L"STATIC");
        app.search_filter_reset = Make(L"BUTTON");
        app.search_results = CreateWindowExW(0, L"LISTBOX", L"",
            WS_CHILD | LBS_OWNERDRAWFIXED | LBS_NODATA | LBS_NOINTEGRALHEIGHT,
            430, 0, 300, 400, app.window, nullptr, nullptr, nullptr);
        Require(app.search_results != nullptr, "cannot create production virtual list");
        app.active_page = PageId::library;
        context.app = &app;
        context.selected_item_id = &selected;
        context.rich_edit_module = rich;
        context.collectibles = &inventory;
    }
    ~Fixture() {
        detail::InvalidateRender(app.item_details);
        if (app.window) DestroyWindow(app.window);
        if (rich) FreeLibrary(rich);
    }
    HWND Make(const wchar_t* type) const {
        const HWND window = CreateWindowExW(0, type, L"", WS_CHILD,
            0, 0, 1, 1, app.window, nullptr, nullptr, nullptr);
        Require(window != nullptr, "cannot create library fixture control");
        return window;
    }
    LRESULT Length() const {
        GETTEXTLENGTHEX info{GTL_NUMCHARS | GTL_PRECISE, 1200};
        return SendMessageW(app.item_details, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&info), 0);
    }
    std::pair<std::string, std::string> Fidelity() const {
        std::wstring text(static_cast<std::size_t>(Length()) + 1, L'\0');
        GETTEXTEX read{};
        read.cb = static_cast<DWORD>(text.size() * sizeof(wchar_t));
        read.codepage = 1200;
        const auto copied = SendMessageW(app.item_details, EM_GETTEXTEX,
            reinterpret_cast<WPARAM>(&read), reinterpret_cast<LPARAM>(text.data()));
        Require(copied >= 0, "cannot read fidelity text");
        text.resize(static_cast<std::size_t>(copied));
        std::string rtf;
        EDITSTREAM stream{reinterpret_cast<DWORD_PTR>(&rtf), 0, CollectRtf};
        SendMessageW(app.item_details, EM_STREAMOUT, SF_RTF, reinterpret_cast<LPARAM>(&stream));
        Require(stream.dwError == 0 && !rtf.empty(), "cannot read full styled RTF");
        return {Sha256(text.data(), text.size() * sizeof(wchar_t)), Sha256(rtf.data(), rtf.size())};
    }
};
struct Record {
    int id, tab; LRESULT length; double ms; Counts counts;
    std::string text_hash, rtf_hash;
};
void Print(const char* phase, const Record& record) {
    std::cout << phase << ',' << record.id << ',' << record.tab << ',' << record.length << ','
        << record.ms << ',' << record.counts.format << ',' << record.counts.selection << ','
        << record.counts.set_text << ',' << record.text_hash << ',' << record.rtf_hash << '\n';
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || argc > 3) return 2;
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* fault) -> LONG {
        const HANDLE process = GetCurrentProcess();
        SymInitialize(process, nullptr, TRUE);
        alignas(SYMBOL_INFO) char storage[sizeof(SYMBOL_INFO) + MAX_SYM_NAME]{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(storage);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = MAX_SYM_NAME;
        DWORD64 offset = 0;
        const auto address = reinterpret_cast<DWORD64>(fault->ExceptionRecord->ExceptionAddress);
        std::cerr << "benchmark exception 0x" << std::hex << fault->ExceptionRecord->ExceptionCode;
        if (SymFromAddr(process, address, &offset, symbol))
            std::cerr << " at " << symbol->Name << "+0x" << offset;
        std::cerr << std::dec << '\n';
        std::cout.flush();
        SymCleanup(process);
        return EXCEPTION_EXECUTE_HANDLER;
    });
    try {
        const bool visible = argc < 3 || std::wstring(argv[2]) != L"hidden";
        const bool fidelity = argc == 3 && std::wstring(argv[2]) == L"fidelity";
        Fixture fixture(visible);
        ItemLibraryController library;
        const std::filesystem::path root = std::filesystem::absolute(argv[1]);
        const auto load_start = Clock::now();
        const auto rich_count = library.LoadRichDatabase(root / L"isaac_lens.db");
        const auto wiki_count = library.LoadWikiCaches(root, fixture.context);
        library.MergeWikiFallbacksIntoLocalNames();
        library.LoadMetadata(root / L"item_metadata.tsv");
        library.LoadSearchAliases(root / L"item_search_aliases_zh.tsv");
        library.LoadItemPools(root / L"item_pools_repp.tsv");
        library.LoadItemEffects(root / L"item_effects.tsv");
        library.RebuildSearchIndex();
        Require(rich_count >= 720 && wiki_count >= 720 && library.SearchIndex().size() >= 720,
            "real offline item data is incomplete");
        std::cout << std::fixed << std::setprecision(6);
        std::cout << "# real_library_items=" << library.SearchIndex().size() << " rich=" << rich_count
            << " visible_fixture=" << visible << " load_ms=" << Elapsed(load_start) << '\n';
        std::cout << "phase,id,tab,utf16,total_ms,format_messages,selection_messages,set_text_messages,text_sha256,rtf_sha256\n";
        std::vector<Record> records;
        std::vector<int> ids;
        for (const auto& entry : library.SearchIndex()) ids.push_back(entry.id);
        std::sort(ids.begin(), ids.end());
        for (int id : ids) {
            for (int tab = 0; tab != 4; ++tab) {
                fixture.context.detail_tab = static_cast<DetailTab>(tab);
                fixture.counts = {};
                const auto start = Clock::now();
                library.ShowItemDetails(id, fixture.context);
                Record record{id, tab, 0, Elapsed(start), fixture.counts};
                record.length = fixture.Length();
                if (fidelity) {
                    const auto hashes = fixture.Fidelity();
                    record.text_hash = hashes.first;
                    record.rtf_hash = hashes.second;
                }
                records.push_back(record);
                Print("first", record);
            }
        }
        std::sort(records.begin(), records.end(), [](const Record& a, const Record& b) {
            return a.ms > b.ms;
        });
        // Measure alternate revisits, not just the already-cached identical call.
        for (std::size_t index = 0; index != 12 && index < records.size(); ++index) {
            const auto& target = records[index];
            for (int pass = 0; pass != 3; ++pass) {
                fixture.context.detail_tab = DetailTab::notes;
                library.ShowItemDetails(target.id == 1 ? 2 : 1, fixture.context);
                fixture.context.detail_tab = static_cast<DetailTab>(target.tab);
                fixture.counts = {};
                auto start = Clock::now();
                library.ShowItemDetails(target.id, fixture.context);
                Print("revisit", {target.id, target.tab, fixture.Length(), Elapsed(start), fixture.counts});
                fixture.counts = {};
                start = Clock::now();
                library.ShowItemDetails(target.id, fixture.context);
                Print("identical", {target.id, target.tab, fixture.Length(), Elapsed(start), fixture.counts});
            }
        }
        int query_id = 0;
        for (const wchar_t* query : {L"", L"狗头", L"硫磺火", L"伤害", L"Rock-Bottom", L"619", L"妈刀", L"sxyc"}) {
            SetWindowTextW(fixture.app.search_edit, query);
            for (int repeat = 0; repeat != 2; ++repeat) {
                const auto start = Clock::now();
                library.RefreshSearchResults(fixture.context);
                const double ms = Elapsed(start);
                std::cout << (repeat ? "search_identical" : "search") << ',' << query_id << ",0,"
                    << library.SearchResultIds().size() << ',' << ms << ",0,0,0,,\n";
            }
            ++query_id;
        }
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
