#include "offline_data_coordinator.h"

#include <mutex>
#include <utility>
#include <vector>

#include "item_library_controller.h"
#include "sqlite_item_database.h"
#include "text_utils.h"
#include "ui_helpers.h"

namespace isaac_lens::controller::offline_data {
namespace {

void Log(const Context& context, const std::wstring& message) {
    if (context.post_log) context.post_log(message);
}

ItemLibraryViewContext ViewContext(ControllerContext& controller) {
    return ItemLibraryViewContext{&controller.app};
}

void ApplyProviderStatus(ItemLibraryController& library,
                         const Provider& provider) {
    OfflineDatabaseInfo& database = library.OfflineDatabaseRef();
    const VerificationStatus& status = provider.StatusInfo();
    database.status = status.code;
    database.manifest_verified = status.manifest_valid;
    database.required_files_complete = status.required_files_complete;
    database.database_verified = status.database_verified;
    database.required_files_present = status.required_files_present;
    database.required_files_total = status.required_files_total;
    database.actual_database_sha256 = status.actual_database_sha256;
}

bool HasLoadedData(const target_refresh::OfflineSummary& summary,
                   std::size_t rich_count) noexcept {
    return summary.database_count != 0 || rich_count != 0 ||
        summary.name_count != 0 || summary.description_count != 0 ||
        summary.wiki_count != 0 || summary.metadata_count != 0 ||
        summary.pool_count != 0;
}

std::size_t LoadPocketProjection(ControllerContext& controller,
                                 const Provider& provider,
                                 const Context& context) {
    constexpr std::size_t kExpectedPocketCount = 148;
    std::vector<PocketEntry> structured;
    const rich_database::PocketLoadResult result =
        rich_database::LoadPocketData(provider.File(L"isaac_lens.db"), structured);
    if (result.pocket_count >= kExpectedPocketCount) {
        const std::size_t count = controller.encyclopedia.UsePocketData(std::move(structured));
        Log(context, result.diagnostic + L"（优先使用结构化口袋数据）");
        return count;
    }
    if (!result.diagnostic.empty()) Log(context, result.diagnostic);
    return controller.encyclopedia.LoadPockets(
        provider.File(L"wiki_pocket_zh.tsv"));
}

std::size_t LoadPickupProjection(ControllerContext& controller,
                                 const Provider& provider,
                                 const Context& context) {
    std::vector<pickups::Entry> structured;
    const rich_database::PickupLoadResult result =
        rich_database::LoadPickupCatalog(
            provider.File(L"isaac_lens.db"), structured);
    if (result.pickup_count != 0) {
        controller.pickup_catalog.MergeDatabaseEntries(
            std::move(structured), result.diagnostic);
    }
    controller.pickup_catalog.ResolveLocalImages(provider.Root());
    if (!result.diagnostic.empty()) Log(context, result.diagnostic);
    Log(context, L"基础掉落中文目录已就绪：" +
        std::to_wstring(controller.pickup_catalog.Entries().size()) +
        L" 个可查看条目，安全与生成方式按本地规则校验。");
    return result.pickup_count;
}

void LoadTrinketProjection(ControllerContext& controller,
                           const Provider& provider, const Context& context) {
    // New optional pages cannot invalidate the already loaded item, enemy,
    // pocket and pickup projections. No game connection is involved.
    bool loaded = false;
    std::wstring diagnostic;
    try {
        std::vector<trinkets::Entry> entries;
        const auto result = rich_database::LoadTrinkets(
            provider.File(L"isaac_lens.db"), entries);
        diagnostic = result.diagnostic;
        if (result.item_count == 188) {
            trinkets::Catalog candidate;
            candidate.Adopt(std::move(entries), controller.pickup_catalog);
            if (candidate.Entries().size() == 188) {
                controller.trinket_catalog = std::move(candidate);
                loaded = true;
            } else {
                diagnostic = L"饰品仓库资料校验未通过：有效条目不足 188，本次未更新资料。";
            }
        }
    } catch (...) {
        diagnostic = L"饰品扩展资料读取失败；本次未更新资料，其余离线图鉴仍可正常浏览。";
    }
    // The background projection is isolated and cannot know whether the UI
    // already has a catalog. Let the adopter decide if old data can be kept.
    if (!loaded) {
        text::ReplaceAll(diagnostic, L"保留已有资料", L"本次未更新资料");
        if (diagnostic.empty()) diagnostic = L"饰品仓库读取失败；本次未更新资料。";
    }
    if (context.report_trinket_load) context.report_trinket_load(loaded, diagnostic);
    if (!diagnostic.empty()) Log(context, diagnostic);
}

} // namespace

target_refresh::OfflineSummary LoadForTarget(
    Context& context, const std::filesystem::path& offline_root,
    const std::filesystem::path& game_root) {
    target_refresh::OfflineSummary summary;
    if (context.controller == nullptr) return summary;
    ControllerContext& controller = *context.controller;
    ItemLibraryController& library = controller.item_library;
    Provider provider;
    provider.Open(offline_root);
    if (!provider.Diagnostic().empty()) Log(context, provider.Diagnostic());
    summary.database_count = library.OfflineDatabase().item_count;
    summary.name_count = library.ItemNames().size();
    summary.description_count = library.LocalDescriptionCount();
    summary.wiki_count = library.WikiItems().size();
    summary.metadata_count = library.Metadata().size();
    summary.pool_count = library.PoolMemberships().size();
    if (!provider.Ready()) {
        if (!library.OfflineDataReady()) library.OfflineDataReadyRef() = false;
        return summary;
    }
    const OfflineDatabaseInfo& loaded_database = library.OfflineDatabase();
    const VerificationStatus& current_status = provider.StatusInfo();
    const bool identity_matches =
        loaded_database.status == current_status.code &&
        loaded_database.actual_database_sha256 ==
            current_status.actual_database_sha256;
    const bool reuse = library.OfflineDataReady() &&
        library.OfflineDataRoot() == offline_root &&
        library.OfflineGameRoot() == game_root && identity_matches;
    if (!reuse) {
        summary.database_count = library.LoadManifest(
            provider.File(L"isaac_lens.manifest.tsv"), ViewContext(controller));
        ApplyProviderStatus(library, provider);
        const std::size_t rich_count =
            library.LoadRichDatabase(provider.File(L"isaac_lens.db"));
        if (provider.Complete() && rich_count == 0) {
            library.OfflineDatabaseRef().status =
                OfflineDataStatus::sqlite_unavailable;
        }
        if (context.post_log && !library.RichDatabaseDiagnostic().empty())
            context.post_log(library.RichDatabaseDiagnostic());
        summary.name_count = library.LoadNames(game_root);
        summary.description_count = library.LoadDescriptions(game_root);
        summary.wiki_count = library.LoadWikiCaches(
            provider.Root(), ViewContext(controller));
        library.LoadSearchAliases(provider.File(L"item_search_aliases_zh.tsv"));
        summary.metadata_count = library.LoadMetadata(
            provider.File(L"item_metadata.tsv"));
        library.LoadItemEffects(provider.File(L"item_effects.tsv"));
        summary.pool_count = library.LoadItemPools(
            provider.File(L"item_pools_repp.tsv"));
        library.LoadRecommendationRules(
            provider.File(L"recommendation_rules.tsv"));
        LoadPickupProjection(controller, provider, context);
        if (context.rebuild_search_index) context.rebuild_search_index();
        library.OfflineDataRootRef() = offline_root;
        library.OfflineGameRootRef() = game_root;
        library.OfflineDataReadyRef() = HasLoadedData(summary, rich_count);
        LoadTrinketProjection(controller, provider, context);
    } else {
        Log(context, L"已复用离线资料和搜索索引；运行期不重复解析文件。");
    }
    return summary;
}

void Report(Context& context, const target_refresh::OfflineSummary& summary) {
    if (context.controller == nullptr) return;
    ItemLibraryController& library = context.controller->item_library;
    const OfflineDatabaseInfo& verification = library.OfflineDatabase();
    Log(context, L"离线资料状态：" +
        std::wstring(OfflineDataStatusLabel(verification.status)) + L"。");
    if (summary.database_count != 0) {
        Log(context, L"已载入离线数据库清单：版本 " +
            std::to_wstring(library.OfflineDatabase().schema_version) + L"，" +
            std::to_wstring(summary.database_count) +
            L" 条道具，运行期不联网。");
    } else {
        Log(context, L"未找到离线资料清单；继续使用文本降级资料源。");
    }
    if (summary.name_count != 0) {
        Log(context, L"已从本地 EID 模组载入 " +
            std::to_wstring(summary.name_count) + L" 个中文名称和 " +
            std::to_wstring(summary.description_count) + L" 条说明。");
        if (context.request_refresh) {
            context.request_refresh(
                UiDirty::recommendations | UiDirty::search_results);
        }
    } else {
        Log(context, L"未找到离线中文名称源，将暂时显示数字 ID。");
    }
    if (summary.metadata_count != 0) {
        Log(context, L"已载入 " + std::to_wstring(summary.metadata_count) +
            L" 条品质、类型、标签和内容版本元数据。");
    } else {
        Log(context, L"未找到 item_metadata.tsv；品质和筛选将退回维基缓存。");
    }
    if (summary.pool_count != 0) {
        Log(context, L"已载入忏悔+道具池归属：" +
            std::to_wstring(summary.pool_count) + L" 个道具。");
    }
    Log(context, L"已载入结构化道具效果 " +
        std::to_wstring(library.ItemEffects().size()) + L" 条，版本 " +
        library.ItemEffectVersion() + L"。");
    for (const auto& diagnostic : library.ItemEffectDiagnostics()) {
        Log(context, L"结构化效果检查：" + diagnostic);
    }
    Log(context, L"已载入推荐规则 " +
        std::to_wstring(library.RecommendationRules().size()) + L" 条，版本 " +
        library.RecommendationRuleVersion() + L"。");
    Log(context, L"已建立维基反向协同索引：" +
        std::to_wstring(library.WikiSynergySourceCount()) + L" 个来源道具，" +
        std::to_wstring(library.WikiSynergyPairCount()) + L" 组候选关系；"
        L"状态刷新不再扫描完整道具库。");
    for (const auto& diagnostic : library.RecommendationRuleDiagnostics()) {
        Log(context, L"推荐规则检查：" + diagnostic);
    }
    Log(context, library.RunRecommendationRuleSelfCheck()
        ? L"推荐规则语义自检通过：ID、任务道具、重复项、条件与致命冲突均正常。"
        : L"推荐规则语义自检发现问题：无效规则已隔离，致命风险仍具有最高优先级。");
    if (library.OfflineDatabase().loaded) {
        const OfflineDatabaseInfo& manifest = library.OfflineDatabase();
        std::vector<std::wstring> mismatches;
        if (manifest.alias_count != 0 &&
            manifest.alias_count != library.SearchAliases().size()) {
            mismatches.push_back(L"别名 " + std::to_wstring(library.SearchAliases().size()) +
                                 L"/" + std::to_wstring(manifest.alias_count));
        }
        if (manifest.metadata_count != 0 &&
            manifest.metadata_count != summary.metadata_count) {
            mismatches.push_back(L"元数据 " + std::to_wstring(summary.metadata_count) +
                                 L"/" + std::to_wstring(manifest.metadata_count));
        }
        if (manifest.english_wiki_count != 0 &&
            manifest.english_wiki_count != library.EnglishWikiItems().size()) {
            mismatches.push_back(L"英文维基 " +
                                 std::to_wstring(library.EnglishWikiItems().size()) +
                                 L"/" + std::to_wstring(manifest.english_wiki_count));
        }
        if (manifest.chinese_wiki_count != 0 &&
            manifest.chinese_wiki_count != library.ChineseWikiCount()) {
            mismatches.push_back(L"中文维基 " +
                                 std::to_wstring(library.ChineseWikiCount()) +
                                 L"/" + std::to_wstring(manifest.chinese_wiki_count));
        }
        if (manifest.enemy_count != 0 &&
            manifest.enemy_count != context.controller->encyclopedia.EnemyCount()) {
            mismatches.push_back(L"怪物 " +
                                 std::to_wstring(context.controller->encyclopedia.EnemyCount()) +
                                 L"/" + std::to_wstring(manifest.enemy_count));
        }
        if (mismatches.empty()) {
            Log(context, L"离线资料一致性检查通过：清单、索引和已载入记录数量一致。");
        } else {
            std::wstring detail;
            for (const auto& mismatch : mismatches) {
                if (!detail.empty()) detail += L"；";
                detail += mismatch;
            }
            Log(context, L"离线资料一致性存在差异（实际/清单）：“" + detail +
                L"”。保留当前离线数据，不在运行期自动覆盖。"
            );
        }
    }
    Log(context, library.RunSearchSortSelfCheck()
        ? L"排序自检通过：ID、品质和中文名称顺序正常。"
        : L"排序自检失败：请使用默认 ID 顺序。");
    std::wstring failed_query;
    if (library.RunSearchIndexSelfCheck(failed_query)) {
        Log(context, L"检索自检通过：中文、英文、ID、全拼、首字母和别名均正常。");
    } else {
        Log(context, L"检索自检失败：无法用“" + failed_query +
            L"”定位预期道具。");
    }
    Log(context, library.RunRecommendationContextSelfCheck()
        ? L"推荐自检通过：短板、变身进度与重复评分结果稳定。"
        : L"推荐自检失败：已保留维基协同，状态加权结果需要检查。");
    if (summary.wiki_count != 0) {
        Log(context, L"已载入 " + std::to_wstring(summary.wiki_count) +
            L" 条离线收藏品资料（运行期保持断网）。");
        if (library.ChineseWikiCount() != 0) {
            Log(context, L"已优先载入 " +
                std::to_wstring(library.ChineseWikiCount()) +
                L" 条中文维基离线记录，英文缓存仅用于补缺。");
        } else {
            Log(context, L"未找到 wiki_items_zh.tsv；当前使用本地 EID 中文简述并以英文维基补缺。");
        }
    } else {
        Log(context, L"未找到离线维基缓存；需要时可手动运行 tools/update_zh_wiki_cache.py。");
    }
}

void PreparePage(Context& context) {
    if (context.controller == nullptr) return;
    ControllerContext& controller = *context.controller;
    ItemLibraryController& library = controller.item_library;
    std::size_t name_count = 0;
    std::size_t description_count = 0;
    {
        std::lock_guard lock(library.NamesMutex());
        name_count = library.ItemNames().size();
        description_count = library.ItemDescriptions().size();
    }
    const OfflineDatabaseInfo& database = library.OfflineDatabase();
    const bool fully_verified = database.status == OfflineDataStatus::ready;
    const std::wstring digest = !database.actual_database_sha256.empty()
        ? database.actual_database_sha256 : database.database_sha256;
    const std::wstring headline = fully_verified
        ? L"离线资料库运行正常"
        : database.loaded ? L"离线资料已载入 · 校验警告"
                          : L"离线资料降级运行";
    const std::wstring database_summary = database.loaded
        ? L"离线数据库 v" + std::to_wstring(database.schema_version) +
            L" · 记录 " + std::to_wstring(database.item_count) +
            L" 条道具 / " + std::to_wstring(database.alias_count) +
            L" 条索引 / " + std::to_wstring(database.source_count) + L" 条来源\r\n"
            L"生成时间 " + database.generated_at + L"\r\n"
            L"校验 " + OfflineDataStatusLabel(database.status) +
            L" · 摘要 " + digest.substr(0, 16) + L"...\r\n"
        : L"数据库未完整载入；当前保留可用的本地文本资料。\r\n"
          L"校验 " + std::wstring(OfflineDataStatusLabel(database.status)) + L"\r\n";
    const std::wstring recovery_hint = fully_verified ? L"" :
        L"请使用同一发布包内的资料文件，不要混用其他版本。\r\n";
    ui::SetText(controller.app.page_message,
        headline + L"\r\n\r\n" + database_summary + recovery_hint + L"\r\n"
        L"中文名称 " + std::to_wstring(name_count) +
        L" · 本地说明 " + std::to_wstring(description_count) +
        L" · 完整中文维基 " + std::to_wstring(library.ChineseWikiCount()) + L"\r\n"
        L"合并收藏品 " + std::to_wstring(library.WikiItems().size()) +
        L" · 怪物图鉴 " + std::to_wstring(controller.encyclopedia.EnemyCount()) +
        L" · 口袋图鉴 " + std::to_wstring(controller.encyclopedia.PocketCount()) + L"\r\n"
        L"品质/类型元数据 " + std::to_wstring(library.Metadata().size()) +
        L" · 离线像素图 720\r\n\r\n"
        L"中文来源许可 " +
            (database.license_zh.empty() ? L"以缓存头信息为准" : database.license_zh) +
        L"\r\n英文来源许可 " +
            (database.license_en.empty() ? L"以缓存头信息为准" : database.license_en) +
        L"\r\n运行时离线；更新器只在手动运行时联网。");
}

void Initialize(Context& context, const std::filesystem::path& offline_root) {
    if (context.controller == nullptr) return;
    ControllerContext& controller = *context.controller;
    ItemLibraryController& library = controller.item_library;
    Provider provider;
    provider.Open(offline_root);
    if (!provider.Diagnostic().empty()) Log(context, provider.Diagnostic());
    if (!provider.Ready()) {
        library.OfflineDataReadyRef() = false;
        return;
    }
    library.LoadManifest(
        provider.File(L"isaac_lens.manifest.tsv"), ViewContext(controller));
    ApplyProviderStatus(library, provider);
    const std::size_t rich_count =
        library.LoadRichDatabase(provider.File(L"isaac_lens.db"));
    if (provider.Complete() && rich_count == 0) {
        library.OfflineDatabaseRef().status = OfflineDataStatus::sqlite_unavailable;
    }
    if (context.post_log && !library.RichDatabaseDiagnostic().empty())
        context.post_log(library.RichDatabaseDiagnostic());
    library.LoadWikiCaches(provider.Root(), ViewContext(controller));
    library.MergeWikiFallbacksIntoLocalNames();
    library.LoadSearchAliases(provider.File(L"item_search_aliases_zh.tsv"));
    library.LoadMetadata(provider.File(L"item_metadata.tsv"));
    library.LoadItemEffects(provider.File(L"item_effects.tsv"));
    library.LoadItemPools(provider.File(L"item_pools_repp.tsv"));
    library.LoadRecommendationRules(provider.File(L"recommendation_rules.tsv"));
    if (context.rebuild_search_index) context.rebuild_search_index();
    ui::SetText(controller.app.data_text,
        L"资料 · " + std::to_wstring(library.WikiItems().size()) + L" 条中文记录");
    library.OfflineDataRootRef() = offline_root;
    library.OfflineGameRootRef().clear();
    const std::size_t enemy_count =
        controller.encyclopedia.LoadEnemies(provider.File(L"wiki_enemies_zh.tsv"));
    const std::size_t pocket_count =
        LoadPocketProjection(controller, provider, context);
    const std::size_t pickup_count =
        LoadPickupProjection(controller, provider, context);
    target_refresh::OfflineSummary summary;
    summary.database_count = library.OfflineDatabase().item_count;
    summary.wiki_count = library.WikiItems().size();
    summary.metadata_count = library.Metadata().size();
    summary.pool_count = library.PoolMemberships().size();
    library.OfflineDataReadyRef() = HasLoadedData(summary, rich_count) ||
        enemy_count != 0 || pocket_count != 0 || pickup_count != 0;
    LoadTrinketProjection(controller, provider, context);
}

} // namespace isaac_lens::controller::offline_data
