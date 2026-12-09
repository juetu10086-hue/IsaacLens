#pragma once

#include <Windows.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>

#include "controller_context.h"

namespace isaac_lens::controller::target_refresh {

struct OfflineSummary {
    std::size_t database_count = 0;
    std::size_t name_count = 0;
    std::size_t description_count = 0;
    std::size_t wiki_count = 0;
    std::size_t metadata_count = 0;
    std::size_t pool_count = 0;
};

struct VersionMatch {
    bool supported = false;
    std::wstring label;
    std::wstring diagnostic;
};

struct Context {
    ControllerContext* controller = nullptr;

    std::function<DWORD()> find_target_process;
    std::function<bool(DWORD, std::wstring&, std::wstring&)> get_process_path;
    std::function<std::filesystem::path()> executable_directory;
    std::function<OfflineSummary(const std::filesystem::path&,
                                 const std::filesystem::path&)> load_offline_data;
    std::function<void(const OfflineSummary&)> report_offline_data;
    std::function<VersionMatch(const std::wstring&)> match_version;
    std::function<void()> post_inactive_inventory;
    std::function<void()> update_mutation_controls;
    std::function<void(const std::wstring&)> post_log;
};

void Refresh(Context& context);

} // namespace isaac_lens::controller::target_refresh
