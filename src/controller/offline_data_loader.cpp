#include "offline_data_loader.h"

#include <array>
#include <exception>
#include <sstream>

#include "controller_context.h"
#include "offline_data_coordinator.h"

namespace isaac_lens::controller::offline_data {

BackgroundLoader::Result::Result() = default;
BackgroundLoader::Result::~Result() = default;
BackgroundLoader::~BackgroundLoader() { Stop(); }

void BackgroundLoader::Attach(HWND window, UINT start_message, UINT done_message) {
    window_ = window;
    start_message_ = start_message;
    done_message_ = done_message;
    stopping_ = false;
}

std::wstring BackgroundLoader::Identity(const std::filesystem::path& root,
                                        const std::filesystem::path& game_root) {
    std::wostringstream signature;
    signature << root.wstring() << L'\n' << game_root.wstring() << L'\n';
    const auto add_file = [&](const std::filesystem::path& file) {
        std::error_code error;
        const auto size = std::filesystem::file_size(file, error);
        signature << file.wstring() << L':' << (error ? 0 : size) << L':';
        error.clear();
        const auto written = std::filesystem::last_write_time(file, error);
        signature << (error ? 0 : written.time_since_epoch().count()) << L'\n';
    };
    for (const wchar_t* name : {L"isaac_lens.manifest.tsv", L"isaac_lens.db",
        L"item_metadata.tsv", L"item_search_aliases_zh.tsv", L"wiki_items.tsv",
        L"wiki_items_zh.tsv", L"wiki_enemies_zh.tsv", L"wiki_pocket_zh.tsv",
        L"enemy_room_locations.tsv",
        L"item_pools_repp.tsv", L"item_effects.tsv", L"recommendation_rules.tsv"})
        add_file(root / name);
    if (!game_root.empty()) {
        const auto descriptions = game_root / L"mods" /
            L"external item descriptions_836319872" / L"descriptions";
        add_file(descriptions / L"names" / L"zh_cn.lua");
        add_file(descriptions / L"rep" / L"zh_cn.lua");
        add_file(descriptions / L"ab+" / L"zh_cn.lua");
        add_file(descriptions / L"rep+" / L"zh_cn.lua");
    }
    return signature.str();
}

bool BackgroundLoader::Request(const std::filesystem::path& root,
                               const std::filesystem::path& game_root) {
    if (stopping_ || !window_) return false;
    const std::wstring identity = Identity(root, game_root);
    if (identity == requested_identity_ && (worker_.joinable() || pending_)) return false;
    if (identity == applied_identity_ && !worker_.joinable() && !pending_) return false;
    requested_identity_ = identity;
    pending_ = RequestData{++generation_, root, game_root, identity};
    // At startup this is queued after the target refresh, allowing its game
    // root to replace the initial request before expensive work begins.
    PostMessageW(window_, start_message_, 0, 0);
    return true;
}

void BackgroundLoader::StartPending() {
    if (stopping_ || worker_.joinable() || !pending_) return;
    RequestData request = std::move(*pending_);
    pending_.reset();
    try {
        worker_ = std::thread([this, request = std::move(request)] {
            auto result = std::make_unique<Result>();
            result->generation = request.generation;
            result->root = request.root;
            result->game_root = request.game_root;
            result->identity = request.identity;
            const ULONGLONG started = GetTickCount64();
            try {
                result->data = std::make_unique<ControllerContext>();
                Context context;
                context.controller = result->data.get();
                context.post_log = [&](const std::wstring& message) {
                    result->messages.push_back(message);
                };
                context.rebuild_search_index = [&] {
                    result->data->item_library.RebuildSearchIndex();
                };
                context.report_trinket_load = [&](bool loaded, const std::wstring& diagnostic) {
                    result->trinkets_loaded = loaded;
                    result->trinket_diagnostic = diagnostic;
                };
                Initialize(context, request.root);
                auto& library = result->data->item_library;
                if (!request.game_root.empty() && library.OfflineDataReady()) {
                    library.LoadNames(request.game_root);
                    library.LoadDescriptions(request.game_root);
                    library.MergeWikiFallbacksIntoLocalNames();
                    library.RebuildSearchIndex();
                    library.OfflineGameRootRef() = request.game_root;
                }
                target_refresh::OfflineSummary summary;
                summary.database_count = library.OfflineDatabase().item_count;
                summary.name_count = library.ItemNames().size();
                summary.description_count = library.LocalDescriptionCount();
                summary.wiki_count = library.WikiItems().size();
                summary.metadata_count = library.Metadata().size();
                summary.pool_count = library.PoolMemberships().size();
                Report(context, summary);
                if (!library.OfflineDataReady())
                    result->error = L"没有载入可用的离线资料；请确认运行完整发布包。";
            } catch (const std::exception&) {
                result->error = L"离线资料读取失败；本次未更新资料，可重新刷新游戏重试。";
                result->data.reset();
            } catch (...) {
                result->error = L"离线资料读取发生异常；本次未更新资料。";
                result->data.reset();
            }
            result->elapsed_ms = GetTickCount64() - started;
            std::lock_guard lock(delivery_mutex_);
            if (stopping_) return;
            ready_ = std::move(result);
            PostMessageW(window_, done_message_, 0, 0);
        });
    } catch (...) {
        auto result = std::make_unique<Result>();
        result->generation = generation_;
        result->identity = requested_identity_;
        result->error = L"无法创建离线资料读取线程，请重新刷新游戏重试。";
        {
            std::lock_guard lock(delivery_mutex_);
            ready_ = std::move(result);
        }
        PostMessageW(window_, done_message_, 0, 0);
    }
}

std::unique_ptr<BackgroundLoader::Result> BackgroundLoader::TakeReady() {
    std::unique_ptr<Result> result;
    {
        std::lock_guard lock(delivery_mutex_);
        result = std::move(ready_);
    }
    if (result && worker_.joinable()) worker_.join();
    return result;
}

bool BackgroundLoader::IsCurrent(const Result& result) const noexcept {
    return result.generation == generation_ && result.identity == requested_identity_;
}

bool BackgroundLoader::Busy() const noexcept { return worker_.joinable() || pending_.has_value(); }

void BackgroundLoader::MarkApplied(const Result& result) {
    // A partial projection must remain retryable when the user refreshes the
    // same files. Otherwise an optional-page failure is cached as success.
    if (IsCurrent(result))
        applied_identity_ = result.trinkets_loaded ? result.identity : std::wstring{};
}

void BackgroundLoader::Stop() noexcept {
    {
        std::lock_guard lock(delivery_mutex_);
        stopping_ = true;
    }
    if (worker_.joinable()) worker_.join();
    {
        std::lock_guard lock(delivery_mutex_);
        ready_.reset();
    }
    pending_.reset();
    window_ = nullptr;
}

} // namespace isaac_lens::controller::offline_data
