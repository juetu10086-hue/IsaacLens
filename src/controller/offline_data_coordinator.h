#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "controller_context.h"
#include "offline_data_provider.h"
#include "target_refresh.h"

namespace isaac_lens::controller::offline_data {

struct Context {
    ControllerContext* controller = nullptr;
    std::function<void(const std::wstring&)> post_log;
    std::function<void(UiDirty)> request_refresh;
    std::function<void()> rebuild_search_index;
    std::function<void(bool, const std::wstring&)> report_trinket_load;
};

target_refresh::OfflineSummary LoadForTarget(
    Context& context, const std::filesystem::path& offline_root,
    const std::filesystem::path& game_root);
void Report(Context& context, const target_refresh::OfflineSummary& summary);
void PreparePage(Context& context);
void Initialize(Context& context, const std::filesystem::path& offline_root);

} // namespace isaac_lens::controller::offline_data
