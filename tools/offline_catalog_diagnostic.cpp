#include <Windows.h>
#include <filesystem>
#include <iostream>
#include <memory>
#include <gdiplus.h>
#include <dbghelp.h>
#include <cstdio>
#include "ui_assets.h"

#include "controller_context.h"
#include "offline_data_coordinator.h"
#include "text_utils.h"

namespace {
LONG WINAPI ReportUnhandled(EXCEPTION_POINTERS* exception) {
    const HANDLE process = GetCurrentProcess(), thread = GetCurrentThread();
    SymInitialize(process, nullptr, TRUE);
    CONTEXT context = *exception->ContextRecord;
    STACKFRAME64 frame{};
    frame.AddrPC.Offset = context.Eip;
    frame.AddrFrame.Offset = context.Ebp;
    frame.AddrStack.Offset = context.Esp;
    frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
    std::fprintf(stderr, "diagnostic_exception=0x%08lx\n", exception->ExceptionRecord->ExceptionCode);
    for (int i = 0; i < 24; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_I386, process, thread, &frame, &context, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 1024]{};
        auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO); symbol->MaxNameLen = 1023;
        DWORD64 displacement = 0; DWORD line_displacement = 0;
        IMAGEHLP_LINE64 line{}; line.SizeOfStruct = sizeof(line);
        if (SymFromAddr(process, frame.AddrPC.Offset, &displacement, symbol))
            std::fprintf(stderr, "%s + %llu", symbol->Name, static_cast<unsigned long long>(displacement));
        else std::fprintf(stderr, "0x%llx", static_cast<unsigned long long>(frame.AddrPC.Offset));
        if (SymGetLineFromAddr64(process, frame.AddrPC.Offset, &line_displacement, &line))
            std::fprintf(stderr, " %s:%lu", line.FileName, line.LineNumber);
        std::fprintf(stderr, "\n");
    }
    SymCleanup(process);
    return EXCEPTION_EXECUTE_HANDLER;
}
}
// Headless, read-only diagnostic of the exact startup data-loading path.
// It never creates a window, discovers/injects into a game or loads Steam.
int wmain(int argc, wchar_t** argv) {
    SetUnhandledExceptionFilter(ReportUnhandled);
    using namespace isaac_lens::controller;
    if (argc != 2) {
        std::cerr << "Usage: OfflineCatalogDiagnostic <complete-package-directory>\n";
        return 2;
    }
    try {
        const std::filesystem::path root = std::filesystem::absolute(argv[1]);
        auto controller = std::make_unique<ControllerContext>();
        offline_data::Context context;
        context.controller = controller.get();
        context.post_log = [](const std::wstring& message) {
            std::cout << text::WideToUtf8(message) << std::endl;
        };
        context.rebuild_search_index = [&] { controller->item_library.RebuildSearchIndex(); };
        const auto started = GetTickCount64();
        offline_data::Initialize(context, root);
        const auto elapsed = GetTickCount64() - started;
        std::size_t images = 0, effects = 0, sources = 0, notes = 0, synergies = 0;
        for (const auto& entry : controller->trinket_catalog.Entries()) {
            std::error_code error;
            if (!entry.image.empty() && std::filesystem::is_regular_file(root / entry.image, error)) ++images;
            if (!entry.effect.empty()) ++effects;
            if (!entry.wiki_url.empty()) ++sources;
            if (!entry.notes.empty()) ++notes;
            if (!entry.synergies.empty()) ++synergies;
        }
        const auto& library = controller->item_library;
        Gdiplus::GdiplusStartupInput gdiplus_input;
        ULONG_PTR token = 0;
        const bool graphics_ready = Gdiplus::GdiplusStartup(&token, &gdiplus_input, nullptr) == Gdiplus::Ok;
        std::size_t framed = 0, invalid_frames = 0;
        if (graphics_ready) {
            for (const auto& entry : controller->pickup_catalog.Entries()) {
                if (entry.image_frame[2] <= 0) continue;
                ++framed;
                Gdiplus::Bitmap sheet((root / entry.image_relative_path).c_str());
                const auto& frame = entry.image_frame;
                bool visible = false;
                const bool bounds = sheet.GetLastStatus() == Gdiplus::Ok && frame[0] >= 0 && frame[1] >= 0 &&
                    frame[0]+frame[2] <= static_cast<int>(sheet.GetWidth()) &&
                    frame[1]+frame[3] <= static_cast<int>(sheet.GetHeight());
                if (bounds) for (int y = frame[1]; y < frame[1]+frame[3] && !visible; ++y)
                    for (int x = frame[0]; x < frame[0]+frame[2]; ++x) {
                        Gdiplus::Color pixel;
                        if (sheet.GetPixel(x,y,&pixel) == Gdiplus::Ok && pixel.GetAlpha() > 0) { visible = true; break; }
                    }
                if (!bounds || !visible) {
                    ++invalid_frames;
                    std::cout << "invalid_frame=" << entry.variant << "." << entry.subtype << std::endl;
                }
            }
            Gdiplus::GdiplusShutdown(token);
        }
        std::cout << "offline_ready=" << library.OfflineDataReady()
                  << "\ncollectibles=" << library.WikiItems().size()
                  << "\nsearch_index=" << library.SearchIndex().size()
                  << "\nenemies=" << controller->encyclopedia.EnemyCount()
                  << "\npockets=" << controller->encyclopedia.PocketCount()
                  << "\npickups=" << controller->pickup_catalog.Entries().size()
                  << "\ntrinkets=" << controller->trinket_catalog.Entries().size()
                  << "\ntrinket_images=" << images
                  << "\ntrinket_effects=" << effects
                  << "\ntrinket_wiki_pages=" << sources
                  << "\ntrinket_notes=" << notes
                  << "\ntrinket_synergies=" << synergies
                  << "\npickup_frames=" << framed
                  << "\ninvalid_pickup_frames=" << invalid_frames
                  << "\ngame_state_packet_bytes=" << sizeof(isaac_lens::GameStatePacket)
                  << "\nload_ms=" << elapsed << std::endl;
        return library.OfflineDataReady() && library.WikiItems().size() >= 700 &&
            !library.SearchIndex().empty() && controller->encyclopedia.EnemyCount() >= 600 &&
            controller->encyclopedia.PocketCount() >= 148 &&
            controller->trinket_catalog.Entries().size() == 188 &&
            images == 188 && effects == 188 && sources == 188 && graphics_ready && invalid_frames == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "Offline load exception: " << error.what() << std::endl;
        return 1;
    }
}
