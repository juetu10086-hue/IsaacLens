#include "sqlite_item_database.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

#include "text_utils.h"

namespace isaac_lens::controller::rich_database {
namespace {

struct sqlite3;
struct sqlite3_stmt;
using sqlite3_int64 = long long;
using OpenV2 = int(__cdecl*)(const char*, sqlite3**, int, const char*);
using Close = int(__cdecl*)(sqlite3*);
using Errmsg = const char*(__cdecl*)(sqlite3*);
using Prepare = int(__cdecl*)(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
using Step = int(__cdecl*)(sqlite3_stmt*);
using Finalize = int(__cdecl*)(sqlite3_stmt*);
using ColumnInt = int(__cdecl*)(sqlite3_stmt*, int);
using ColumnInt64 = sqlite3_int64(__cdecl*)(sqlite3_stmt*, int);
using ColumnDouble = double(__cdecl*)(sqlite3_stmt*, int);
using ColumnText = const unsigned char*(__cdecl*)(sqlite3_stmt*, int);
using ColumnType = int(__cdecl*)(sqlite3_stmt*, int);
using ProgressHandler = void(__cdecl*)(sqlite3*, int, int(__cdecl*)(void*), void*);

constexpr int kSqliteOk = 0;
constexpr int kSqliteRow = 100;
constexpr int kSqliteDone = 101;
constexpr int kSqliteOpenReadonly = 0x00000001;
constexpr int kSqliteNull = 5;

struct Api {
    HMODULE module = nullptr;
    OpenV2 open_v2 = nullptr;
    Close close = nullptr;
    Errmsg errmsg = nullptr;
    Prepare prepare = nullptr;
    Step step = nullptr;
    Finalize finalize = nullptr;
    ColumnInt column_int = nullptr;
    ColumnInt64 column_int64 = nullptr;
    ColumnDouble column_double = nullptr;
    ColumnText column_text = nullptr;
    ColumnType column_type = nullptr;
    ProgressHandler progress_handler = nullptr;

    ~Api() {
        if (module != nullptr) FreeLibrary(module);
    }

    bool Load(const std::filesystem::path& database_path) {
        const std::filesystem::path local = database_path.parent_path() / L"sqlite3.dll";
        module = LoadLibraryW(local.c_str());
        if (module == nullptr) module = LoadLibraryW(L"winsqlite3.dll");
        if (module == nullptr) return false;
#define ISAAC_SQLITE_PROC(member, type, symbol) \
        member = reinterpret_cast<type>(GetProcAddress(module, symbol))
        ISAAC_SQLITE_PROC(open_v2, OpenV2, "sqlite3_open_v2");
        ISAAC_SQLITE_PROC(close, Close, "sqlite3_close");
        ISAAC_SQLITE_PROC(errmsg, Errmsg, "sqlite3_errmsg");
        ISAAC_SQLITE_PROC(prepare, Prepare, "sqlite3_prepare_v2");
        ISAAC_SQLITE_PROC(step, Step, "sqlite3_step");
        ISAAC_SQLITE_PROC(finalize, Finalize, "sqlite3_finalize");
        ISAAC_SQLITE_PROC(column_int, ColumnInt, "sqlite3_column_int");
        ISAAC_SQLITE_PROC(column_int64, ColumnInt64, "sqlite3_column_int64");
        ISAAC_SQLITE_PROC(column_double, ColumnDouble, "sqlite3_column_double");
        ISAAC_SQLITE_PROC(column_text, ColumnText, "sqlite3_column_text");
        ISAAC_SQLITE_PROC(column_type, ColumnType, "sqlite3_column_type");
        ISAAC_SQLITE_PROC(progress_handler, ProgressHandler, "sqlite3_progress_handler");
#undef ISAAC_SQLITE_PROC
        return open_v2 != nullptr && close != nullptr && errmsg != nullptr &&
            prepare != nullptr && step != nullptr && finalize != nullptr &&
            column_int != nullptr && column_int64 != nullptr &&
            column_double != nullptr && column_text != nullptr && column_type != nullptr;
    }
};

std::string Utf8(const unsigned char* value) {
    return value == nullptr ? std::string{} :
        std::string(reinterpret_cast<const char*>(value));
}

std::wstring Text(Api& api, sqlite3_stmt* statement, int column) {
    return api.column_type(statement, column) == kSqliteNull
        ? std::wstring{} : text::Utf8ToWide(Utf8(api.column_text(statement, column)));
}

std::wstring ErrorText(Api& api, sqlite3* database, const wchar_t* operation) {
    const char* message = api.errmsg == nullptr ? nullptr : api.errmsg(database);
    return std::wstring(operation) + L"：" +
        (message == nullptr ? L"离线数据库未知错误" : text::Utf8ToWide(message));
}

class Connection final {
public:
    explicit Connection(Api& api) : api_(api) {}
    ~Connection() {
        if (database_ != nullptr) api_.close(database_);
    }
    bool Open(const std::filesystem::path& path, std::wstring& error) {
        const std::string utf8_path = text::WideToUtf8(path.wstring());
        if (api_.open_v2(utf8_path.c_str(), &database_, kSqliteOpenReadonly, nullptr) != kSqliteOk ||
            database_ == nullptr) {
            error = L"无法打开离线数据库";
            return false;
        }
        return true;
    }
    sqlite3* get() const noexcept { return database_; }
private:
    Api& api_;
    sqlite3* database_ = nullptr;
};

// Optional catalogue enrichment must not hold up every offline page. This
// affects this connection only; it never writes a PRAGMA or changes the DB.
class QueryBudget final {
public:
    QueryBudget(Api& api, sqlite3* database, ULONGLONG milliseconds)
        : api_(api), database_(database), deadline_(GetTickCount64() + milliseconds) {
        if (api_.progress_handler != nullptr)
            api_.progress_handler(database_, 1000, Check, this);
    }
    ~QueryBudget() {
        if (api_.progress_handler != nullptr)
            api_.progress_handler(database_, 0, nullptr, nullptr);
    }
private:
    static int __cdecl Check(void* value) {
        return GetTickCount64() >= static_cast<QueryBudget*>(value)->deadline_ ? 1 : 0;
    }
    Api& api_;
    sqlite3* database_;
    ULONGLONG deadline_;
};

template <typename Row>
bool Query(Api& api, sqlite3* database, const char* sql, Row&& row,
           std::wstring& error) {
    // Windows 自带的 32 位 winsqlite3 在长时间保持同一个文本游标时，
    // 读取几百行后可能触发运行库的 fail-fast。用小批分页读取既避免该
    // 兼容性问题，也不会改变结果顺序或数据库内容。
    constexpr int kPageSize = 64;
    const std::string prefix = "SELECT * FROM (" + std::string(sql) +
        ") LIMIT " + std::to_string(kPageSize) + " OFFSET ";
    int offset = 0;
    for (;;) {
        const std::string paged_sql = prefix + std::to_string(offset);
        sqlite3_stmt* statement = nullptr;
        const int prepared = api.prepare(database, paged_sql.c_str(), -1,
                                         &statement, nullptr);
        if (prepared != kSqliteOk || statement == nullptr) {
            error = ErrorText(api, database, L"准备离线数据库查询失败");
            return false;
        }
        int rows = 0;
        bool success = true;
        for (;;) {
            const int result = api.step(statement);
            if (result == kSqliteDone) break;
            if (result != kSqliteRow) {
                error = ErrorText(api, database, L"读取离线数据库数据失败");
                success = false;
                break;
            }
            row(statement);
            ++rows;
        }
        api.finalize(statement);
        if (!success) return false;
        if (rows < kPageSize) break;
        offset += rows;
    }
    return true;
}

ItemRichData& Ensure(std::unordered_map<int, ItemRichData>& destination, int id) {
    ItemRichData& item = destination[id];
    item.loaded = true;
    return item;
}

void AppendReview(ItemRichData& item, int priority, const std::wstring& field,
                  const std::wstring& reason, const std::wstring& status) {
    if (item.merge_state.empty()) item.merge_state = L"review_required";
    if (!item.review_summary.empty()) item.review_summary += L"\r\n";
    const std::wstring field_label = field == L"quality" ? L"品质" :
        field == L"title_zh" ? L"中文名称" :
        field == L"title_en" ? L"外文名称" :
        field == L"description_zh" ? L"中文说明" :
        field == L"description_en" ? L"外文说明" :
        field == L"icon" ? L"图标" : field;
    item.review_summary += L"• " + field_label + L"：" + reason;
    if (priority > 0) item.review_summary += L"（优先级 " + std::to_wstring(priority) + L"）";
    if (status != L"pending" && !status.empty()) {
        const std::wstring status_label = status == L"accepted" ? L"已确认" :
            status == L"rejected" ? L"已驳回" : status == L"deferred" ? L"已延期" : status;
        item.review_summary += L"（" + status_label + L"）";
    }
}

void SetIfEmpty(std::wstring& destination, const std::wstring& value) {
    if (destination.empty() && !value.empty()) destination = value;
}


int OptionalInt(Api& api, sqlite3_stmt* statement, int column, int fallback = -1) {
    return api.column_type(statement, column) == kSqliteNull
        ? fallback : api.column_int(statement, column);
}

std::optional<double> OptionalDouble(Api& api, sqlite3_stmt* statement, int column) {
    const int type = api.column_type(statement, column);
    // REAL-affinity fields arrive as SQLite INTEGER (1) or FLOAT (2).
    // Empty/non-numeric text must not be silently converted into a valid zero.
    if (type != 1 && type != 2) return std::nullopt;
    const double value = api.column_double(statement, column);
    return std::isfinite(value) ? std::optional<double>{value} : std::nullopt;
}

} // namespace

LoadResult LoadItemDetailsImpl(const std::filesystem::path& database_path,
                               std::unordered_map<int, ItemRichData>& destination) {
    destination.clear();
    LoadResult result;
    Api api;
    if (!api.Load(database_path)) {
        result.diagnostic = L"系统未提供离线数据库运行库；继续使用现有文本资料。";
        return result;
    }
    Connection connection(api);
    std::wstring error;
    if (!connection.Open(database_path, error)) {
        result.diagnostic = error + L"；继续使用现有文本资料。";
        return result;
    }
    sqlite3* database = connection.get();

    bool ok = Query(api, database,
        "SELECT item_id,effective_title_zh,effective_description_zh,effective_quality,"
        "runtime_quality,wiki_quality,runtime_dlc,wiki_source,aliases,tags,effect_summary,"
        "appearance,unlock,charge,subtype,entity,tear,shop_price,devil_price,merge_state,"
        "applied_fallbacks,source_document "
        "FROM item_catalog_merged ORDER BY item_id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemRichData& item = Ensure(destination, id);
            item.effective_title_zh = Text(api, statement, 1);
            item.effective_description_zh = Text(api, statement, 2);
            item.effective_quality = OptionalInt(api, statement, 3);
            item.runtime_quality = OptionalInt(api, statement, 4);
            item.wiki_quality = OptionalInt(api, statement, 5);
            item.runtime_dlc = Text(api, statement, 6);
            item.wiki_source = Text(api, statement, 7);
            item.aliases = Text(api, statement, 8);
            item.tags = Text(api, statement, 9);
            item.effect_summary = Text(api, statement, 10);
            item.appearance = Text(api, statement, 11);
            item.unlock = Text(api, statement, 12);
            item.charge = Text(api, statement, 13);
            item.subtype = Text(api, statement, 14);
            item.entity = Text(api, statement, 15);
            item.tear = Text(api, statement, 16);
            item.shop_price = OptionalInt(api, statement, 17);
            item.devil_price = OptionalInt(api, statement, 18);
            item.merge_state = Text(api, statement, 19);
            item.applied_fallbacks = Text(api, statement, 20);
            item.source_document = Text(api, statement, 21);
        }, error);
    ok = ok && Query(api, database,
        "SELECT record_id,field,priority,reason,current_value,offline_value,"
        "suggested_value,status,notes FROM data_review_queue "
        "WHERE domain='item' ORDER BY record_id,priority DESC,review_id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemRichData& item = Ensure(destination, id);
            ItemReviewRecord review;
            review.record_id = id;
            review.field = Text(api, statement, 1);
            review.priority = api.column_int(statement, 2);
            review.reason = Text(api, statement, 3);
            review.current_value = Text(api, statement, 4);
            review.offline_value = Text(api, statement, 5);
            review.suggested_value = Text(api, statement, 6);
            review.status = Text(api, statement, 7);
            review.notes = Text(api, statement, 8);
            AppendReview(item, review.priority, review.field, review.reason, review.status);
            item.reviews.push_back(std::move(review));
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,name_zh,desc_zh,item_type,appearance,tag,quality,craft_quality,"
        "charge,unlock,effect,source,subtype,pill_polarity,pill_class,quality_repp,"
        "tag_repp,craft_quality_repp,entity,tear,charge_repp,shop_price,devil_price,"
        "name_list "
        "FROM item_data WHERE item_id>0 AND item_type='道具' AND item_id IN "
        "(SELECT item_id FROM item_catalog_merged) ORDER BY item_id,row_id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemRichData& item = Ensure(destination, id);
            SetIfEmpty(item.wiki_official_title_zh, Text(api, statement, 1));
            SetIfEmpty(item.wiki_name_list, Text(api, statement, 23));
            SetIfEmpty(item.item_type, Text(api, statement, 3));
            SetIfEmpty(item.appearance, Text(api, statement, 4));
            SetIfEmpty(item.tags, Text(api, statement, 5));
            if (item.quality_repp < 0) item.quality_repp = OptionalInt(api, statement, 15);
            if (item.craft_quality < 0) item.craft_quality = OptionalInt(api, statement, 7);
            if (item.craft_quality_repp < 0) item.craft_quality_repp = OptionalInt(api, statement, 17);
            if (item.pill_class < 0) item.pill_class = OptionalInt(api, statement, 14);
            SetIfEmpty(item.charge, Text(api, statement, 8));
            SetIfEmpty(item.unlock, Text(api, statement, 9));
            SetIfEmpty(item.effect_summary, Text(api, statement, 10));
            SetIfEmpty(item.item_source, Text(api, statement, 11));
            SetIfEmpty(item.subtype, Text(api, statement, 12));
            SetIfEmpty(item.pill_polarity, Text(api, statement, 13));
            SetIfEmpty(item.tag_repp, Text(api, statement, 16));
            SetIfEmpty(item.entity, Text(api, statement, 18));
            SetIfEmpty(item.tear, Text(api, statement, 19));
            SetIfEmpty(item.charge_repp, Text(api, statement, 20));
            if (item.shop_price < 0) item.shop_price = OptionalInt(api, statement, 21);
            if (item.devil_price < 0) item.devil_price = OptionalInt(api, statement, 22);
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,runtime_type,runtime_quality,wiki_quality,quality_delta,runtime_dlc,"
        "wiki_source,runtime_title_zh,wiki_name_zh,name_zh_status,runtime_description_zh,"
        "wiki_desc_zh,wiki_effect,description_zh_status,runtime_icon_path,runtime_icon_sha1,"
        "icon_status,api_appearance,api_tag,api_unlock,api_charge,api_subtype,api_entity,"
        "api_tear,api_shop_price,api_devil_price FROM item_game_data ORDER BY item_id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemRichData& item = Ensure(destination, id);
            item.runtime_type = Text(api, statement, 1);
            item.runtime_quality = OptionalInt(api, statement, 2);
            item.wiki_quality = OptionalInt(api, statement, 3);
            item.quality_delta = OptionalInt(api, statement, 4, 0);
            SetIfEmpty(item.runtime_dlc, Text(api, statement, 5));
            SetIfEmpty(item.wiki_source, Text(api, statement, 6));
            item.runtime_title_zh = Text(api, statement, 7);
            item.wiki_name_zh = Text(api, statement, 8);
            item.name_zh_status = Text(api, statement, 9);
            item.runtime_description_zh = Text(api, statement, 10);
            item.wiki_desc_zh = Text(api, statement, 11);
            item.wiki_effect = Text(api, statement, 12);
            item.description_zh_status = Text(api, statement, 13);
            item.runtime_icon_path = Text(api, statement, 14);
            item.runtime_icon_sha1 = Text(api, statement, 15);
            item.icon_status = Text(api, statement, 16);
            item.api_appearance = Text(api, statement, 17);
            item.api_tag = Text(api, statement, 18);
            item.api_unlock = Text(api, statement, 19);
            item.api_charge = Text(api, statement, 20);
            item.api_subtype = Text(api, statement, 21);
            item.api_entity = Text(api, statement, 22);
            item.api_tear = Text(api, statement, 23);
            item.api_shop_price = OptionalInt(api, statement, 24);
            item.api_devil_price = OptionalInt(api, statement, 25);
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,partner_id,locale,text,confidence FROM synergies "
        "WHERE item_id>0 ORDER BY item_id,locale, id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            ItemSynergyRecord record;
            record.partner_id = api.column_type(statement, 1) == kSqliteNull
                ? 0 : api.column_int(statement, 1);
            record.locale = Text(api, statement, 2);
            record.text = Text(api, statement, 3);
            record.confidence = Text(api, statement, 4);
            if (!record.text.empty()) Ensure(destination, id).synergies.push_back(std::move(record));
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,partner_id,reason,severity,source FROM conflicts "
        "WHERE item_id>0 ORDER BY item_id,id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemConflictRecord record;
            record.partner_id = OptionalInt(api, statement, 1, 0);
            record.reason = Text(api, statement, 2);
            record.severity = Text(api, statement, 3);
            record.source = Text(api, statement, 4);
            Ensure(destination, id).conflicts.push_back(std::move(record));
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,set_name,minimum_count,bonus,source FROM transformations "
        "WHERE item_id>0 ORDER BY item_id,id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemTransformationRecord record;
            record.set_name = Text(api, statement, 1);
            record.minimum_count = OptionalInt(api, statement, 2, 0);
            record.bonus = Text(api, statement, 3);
            record.source = Text(api, statement, 4);
            Ensure(destination, id).transformations.push_back(std::move(record));
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,pool_key,pool_label,weight,decrease_by,remove_on,source_version "
        "FROM item_pool_memberships WHERE item_id>0 ORDER BY item_id,pool_key",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            ItemPoolRule record;
            record.pool_key = Text(api, statement, 1);
            record.pool_label = Text(api, statement, 2);
            record.weight = api.column_double(statement, 3);
            record.decrease_by = api.column_double(statement, 4);
            record.remove_on = api.column_double(statement, 5);
            record.source_version = Text(api, statement, 6);
            Ensure(destination, id).pool_rules.push_back(std::move(record));
        }, error);
    ok = ok && Query(api, database,
        "SELECT item_id,locale,label,url,revision,license,fetched_at "
        "FROM sources WHERE item_id>0 ORDER BY item_id,locale,id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            ItemSourceRecord record;
            record.locale = Text(api, statement, 1);
            record.label = Text(api, statement, 2);
            record.url = Text(api, statement, 3);
            record.revision = static_cast<std::uint64_t>(api.column_int64(statement, 4));
            record.license = Text(api, statement, 5);
            record.fetched_at = Text(api, statement, 6);
            Ensure(destination, id).sources.push_back(std::move(record));
        }, error);
    ok = ok && Query(api, database,
        "SELECT d.item_id,r.role,r.media_title,r.match_status,a.canonical_path,a.is_animated "
        "FROM item_data d JOIN media_structured_refs r "
        "ON r.source_kind='item_data' AND r.source_row_id=d.row_id "
        "LEFT JOIN media_assets a ON a.sha1=r.matched_sha1 "
        "WHERE d.item_id>0 ORDER BY d.item_id,r.role,r.media_title",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            ItemMediaRecord record;
            record.role = Text(api, statement, 1);
            record.title = Text(api, statement, 2);
            record.match_status = Text(api, statement, 3);
            record.local_path = Text(api, statement, 4);
            record.animated = api.column_type(statement, 5) != kSqliteNull &&
                               api.column_int(statement, 5) != 0;
            Ensure(destination, id).media.push_back(std::move(record));
        }, error);

    // The media manifest currently records collectible artwork as a runtime
    // SHA-1 on item_game_data. It is not duplicated in
    // media_structured_refs(source_kind='item_data'), so the historical join
    // above legitimately returns no rows for ordinary items. Resolve that
    // canonical relation as a second, additive projection. This keeps future
    // structured references intact while making the existing 721 icon/media
    // associations visible to the details page.
    ok = ok && Query(api, database,
        "SELECT g.item_id,g.runtime_icon_path,g.runtime_icon_sha1,"
        "a.canonical_path,a.downloaded,a.is_animated "
        "FROM item_game_data g "
        "LEFT JOIN media_assets a ON a.sha1=g.runtime_icon_sha1 "
        "WHERE g.item_id>0 AND "
        "(COALESCE(g.runtime_icon_path,'')<>'' OR COALESCE(g.runtime_icon_sha1,'')<>'') "
        "ORDER BY g.item_id",
        [&](sqlite3_stmt* statement) {
            const int id = api.column_int(statement, 0);
            if (id <= 0) return;
            ItemRichData& item = Ensure(destination, id);
            ItemMediaRecord record;
            record.role = L"icon";
            record.title = L"游戏内图标";
            const std::wstring runtime_path = Text(api, statement, 1);
            const std::wstring canonical_path = Text(api, statement, 3);
            record.local_path = canonical_path.empty() ? runtime_path : canonical_path;
            const bool has_asset = api.column_type(statement, 3) != kSqliteNull &&
                                   !canonical_path.empty();
            const bool downloaded = api.column_type(statement, 4) != kSqliteNull &&
                                    api.column_int(statement, 4) != 0;
            record.match_status = has_asset
                ? (downloaded ? L"normalized" : L"not_downloaded")
                : L"missing";
            record.animated = api.column_type(statement, 5) != kSqliteNull &&
                              api.column_int(statement, 5) != 0;
            const bool duplicate = std::any_of(
                item.media.begin(), item.media.end(), [&](const ItemMediaRecord& existing) {
                    return existing.role == record.role &&
                           existing.local_path == record.local_path;
                });
            if (!duplicate) item.media.push_back(std::move(record));
        }, error);

    if (!ok) {
        destination.clear();
        result.diagnostic = error + L"；继续使用现有文本资料。";
        return result;
    }
    for (const auto& [id, item] : destination) {
        if (item.loaded) ++result.item_count;
    }
    result.diagnostic = L"已读取详细道具资料：" +
        std::to_wstring(result.item_count) + L" 条，包含审核、协同、道具池、来源和扩展字段。";
    return result;
}

LoadResult LoadItemDetails(const std::filesystem::path& database_path,
                           std::unordered_map<int, ItemRichData>& destination) noexcept {
    try {
        return LoadItemDetailsImpl(database_path, destination);
    } catch (const std::exception&) {
        destination.clear();
        LoadResult result;
        result.diagnostic = L"读取详细道具资料时发生异常；已自动退回现有文本资料。";
        return result;
    } catch (...) {
        destination.clear();
        LoadResult result;
        result.diagnostic = L"读取详细道具资料时发生未知异常；已自动退回现有文本资料。";
        return result;
    }
}

EnemyLoadResult LoadEnemyDataImpl(const std::filesystem::path& database_path,
                                  std::vector<EnemyEntry>& destination) {
    EnemyLoadResult result;
    Api api;
    if (!api.Load(database_path)) {
        result.diagnostic = L"系统未提供离线数据库运行库；继续使用怪物 TSV 资料。";
        return result;
    }
    Connection connection(api);
    std::wstring error;
    if (!connection.Open(database_path, error)) {
        result.diagnostic = error + L"；继续使用怪物 TSV 资料。";
        return result;
    }

    bool ok = Query(api, connection.get(),
        "SELECT type,variant,subtype,runtime_name_zh,runtime_name_en,category,hp,boss,"
        "behavior,description,url,entity_row_id,image,icon,sprite,tag,tips,bestiary,"
        "bestiary_position,stage_hp,shield_strength,unlock,entity_source,label,sp_drop,"
        "champion,collision_damage FROM enemy_catalog "
        "ORDER BY type,variant,subtype",
        [&](sqlite3_stmt* statement) {
            const int type = api.column_int(statement, 0);
            const int variant = api.column_int(statement, 1);
            const int subtype = api.column_int(statement, 2);
            auto found = std::find_if(destination.begin(), destination.end(),
                [&](const EnemyEntry& entry) {
                    return entry.type == type && entry.variant == variant &&
                           entry.subtype == subtype;
                });
            if (found == destination.end()) return;

            EnemyEntry& entry = *found;
            const std::wstring runtime_name = Text(api, statement, 3);
            const std::wstring runtime_english = Text(api, statement, 4);
            const std::wstring runtime_category = Text(api, statement, 5);
            if (!runtime_name.empty()) entry.name = runtime_name;
            if (!runtime_english.empty()) entry.english_name = runtime_english;
            if (!runtime_category.empty()) entry.category = runtime_category;
            if (api.column_type(statement, 6) != kSqliteNull)
                entry.hp = api.column_double(statement, 6);
            if (api.column_type(statement, 7) != kSqliteNull)
                entry.boss = api.column_int(statement, 7) != 0;
            // An empty TSV field can be intentional after deduplication.
            // Keep TSV prose authoritative, including its empty fields.
            const std::wstring url = Text(api, statement, 10);
            if (!url.empty()) entry.url = url;
            entry.image = Text(api, statement, 12);
            entry.icon = Text(api, statement, 13);
            entry.sprite = Text(api, statement, 14);
            entry.entity_tag = Text(api, statement, 15);
            entry.entity_tips = Text(api, statement, 16);
            entry.bestiary = api.column_type(statement, 17) != kSqliteNull &&
                             api.column_int(statement, 17) != 0;
            entry.bestiary_position = OptionalInt(api, statement, 18, 0);
            entry.stage_hp = OptionalDouble(api, statement, 19);
            entry.shield_strength = OptionalDouble(api, statement, 20);
            entry.unlock = OptionalInt(api, statement, 21, 0);
            entry.entity_source = Text(api, statement, 22);
            entry.label = Text(api, statement, 23);
            entry.special_drop = Text(api, statement, 24);
            entry.champion = OptionalInt(api, statement, 25, -1);
            entry.collision_damage = OptionalDouble(api, statement, 26);
            ++result.enemy_count;
        }, error);
    if (!ok) {
        result.enemy_count = 0;
        result.diagnostic = error + L"；继续使用怪物 TSV 资料。";
        return result;
    }
    result.diagnostic = L"已读取结构化怪物资料：" +
        std::to_wstring(result.enemy_count) +
        L" 条，包含图鉴状态、阶段生命值、护盾、碰撞伤害和来源字段。";
    return result;
}

EnemyLoadResult LoadEnemyData(
    const std::filesystem::path& database_path,
    std::vector<EnemyEntry>& destination) noexcept {
    try {
        return LoadEnemyDataImpl(database_path, destination);
    } catch (const std::exception&) {
        EnemyLoadResult result;
        result.diagnostic = L"读取结构化怪物资料时发生异常；继续使用怪物 TSV 资料。";
        return result;
    } catch (...) {
        EnemyLoadResult result;
        result.diagnostic = L"读取结构化怪物资料时发生未知异常；继续使用怪物 TSV 资料。";
        return result;
    }
}

PocketLoadResult LoadPocketDataImpl(
    const std::filesystem::path& database_path,
    std::vector<PocketEntry>& destination) {
    PocketLoadResult result;
    Api api;
    if (!api.Load(database_path)) {
        result.diagnostic = L"系统未提供离线数据库运行库；继续使用口袋 TSV 资料。";
        return result;
    }
    Connection connection(api);
    std::wstring error;
    if (!connection.Open(database_path, error)) {
        result.diagnostic = error + L"；继续使用口袋 TSV 资料。";
        return result;
    }

    std::vector<PocketEntry> loaded;
    bool ok = Query(api, connection.get(),
        "SELECT kind,pocket_id,name_zh,name_en,effect_zh,source,polarity "
        "FROM pocket_data WHERE pocket_id>=0 ORDER BY kind,pocket_id,row_id",
        [&](sqlite3_stmt* statement) {
            const int kind = api.column_int(statement, 0);
            const int id = api.column_int(statement, 1);
            if (kind < 0 || kind > 3 || id < 0) return;
            PocketEntry entry;
            entry.kind = static_cast<PocketKind>(kind);
            entry.id = id;
            entry.name = Text(api, statement, 2);
            entry.english_name = Text(api, statement, 3);
            entry.effect = Text(api, statement, 4);
            entry.source = Text(api, statement, 5);
            entry.positive = api.column_type(statement, 6) == kSqliteNull ||
                             api.column_int(statement, 6) != 0;
            if (entry.name.empty()) return;
            entry.search_index = text::Lowercase(
                entry.name + L"\n" + entry.english_name + L"\n" +
                std::to_wstring(entry.id) + L"\n" + entry.effect);
            const bool duplicate = std::any_of(
                loaded.begin(), loaded.end(), [&](const PocketEntry& existing) {
                    return existing.kind == entry.kind && existing.id == entry.id;
                });
            if (!duplicate) loaded.push_back(std::move(entry));
        }, error);
    if (!ok) {
        result.diagnostic = error + L"；继续使用口袋 TSV 资料。";
        return result;
    }
    if (loaded.empty()) {
        result.diagnostic = L"离线数据库未找到有效口袋资料；继续使用口袋 TSV 资料。";
        return result;
    }
    destination = std::move(loaded);
    result.pocket_count = destination.size();
    result.diagnostic = L"已从结构化数据库读取口袋资料：" +
        std::to_wstring(result.pocket_count) + L" 条。";
    return result;
}

PocketLoadResult LoadPocketData(
    const std::filesystem::path& database_path,
    std::vector<PocketEntry>& destination) noexcept {
    try {
        return LoadPocketDataImpl(database_path, destination);
    } catch (const std::exception&) {
        PocketLoadResult result;
        result.diagnostic = L"读取结构化口袋资料时发生异常；继续使用口袋 TSV 资料。";
        return result;
    } catch (...) {
        PocketLoadResult result;
        result.diagnostic = L"读取结构化口袋资料时发生未知异常；继续使用口袋 TSV 资料。";
        return result;
    }
}

PickupLoadResult LoadPickupCatalogImpl(
    const std::filesystem::path& database_path,
    std::vector<pickups::Entry>& destination) {
    PickupLoadResult result;
    Api api;
    if (!api.Load(database_path)) {
        result.diagnostic = L"系统未提供离线数据库运行库；拾取物目录使用内置中文回退。";
        return result;
    }
    Connection connection(api);
    std::wstring error;
    if (!connection.Open(database_path, error)) {
        result.diagnostic = error + L"；拾取物目录使用内置中文回退。";
        return result;
    }

    std::vector<pickups::Entry> loaded;
    bool ok = Query(api, connection.get(),
        "SELECT e.variant,e.subtype,e.name_zh,e.name_en,e.source,e.page,"
        "COALESCE((SELECT a.canonical_path FROM media_structured_refs m "
        "JOIN media_assets a ON a.sha1=m.matched_sha1 "
        "WHERE m.source_kind='entity' AND m.source_row_id=e.row_id "
        "AND a.downloaded=1 AND m.role IN ('image','icon') "
        "ORDER BY CASE m.role WHEN 'image' THEN 0 ELSE 1 END LIMIT 1),'') "
        "FROM entity_data e WHERE e.entity_type=5 AND e.variant NOT IN (0,300,350) "
        "ORDER BY e.variant,e.subtype,e.row_id",
        [&](sqlite3_stmt* statement) {
            pickups::Entry entry;
            entry.variant = api.column_int(statement, 0);
            entry.subtype = api.column_int(statement, 1);
            entry.name = Text(api, statement, 2);
            entry.english_name = Text(api, statement, 3);
            entry.source = Text(api, statement, 4);
            if (entry.source.empty()) entry.source = Text(api, statement, 5);
            entry.image_relative_path = Text(api, statement, 6);
            if (entry.variant == 10) entry.category = pickups::Category::hearts;
            else if (entry.variant == 20) entry.category = pickups::Category::coins;
            else if (entry.variant == 30) entry.category = pickups::Category::keys;
            else if (entry.variant == 40 || entry.variant == 41)
                entry.category = pickups::Category::bombs;
            else if (entry.variant == 50 || (entry.variant >= 51 && entry.variant <= 58) ||
                     entry.variant == 60 || entry.variant == 360 || entry.variant == 390)
                entry.category = pickups::Category::chests;
            else if (entry.variant == 69) entry.category = pickups::Category::sacks;
            else if (entry.variant == 70) entry.category = pickups::Category::pills;
            else if (entry.variant == 90) entry.category = pickups::Category::batteries;
            else entry.category = pickups::Category::special;
            if (!entry.name.empty()) loaded.push_back(std::move(entry));
        }, error);
    if (!ok) {
        result.diagnostic = error + L"；拾取物目录使用内置中文回退。";
        return result;
    }

    ok = Query(api, connection.get(),
        "SELECT kind,pocket_id,name_zh,name_en,source FROM pocket_data "
        "WHERE kind IN (0,1,2) AND pocket_id>0 ORDER BY kind,pocket_id,row_id",
        [&](sqlite3_stmt* statement) {
            const int kind = api.column_int(statement, 0);
            pickups::Entry entry;
            entry.variant = 300;
            entry.subtype = api.column_int(statement, 1);
            entry.name = Text(api, statement, 2);
            entry.english_name = Text(api, statement, 3);
            entry.source = Text(api, statement, 4);
            entry.category = kind == 1 ? pickups::Category::runes :
                kind == 2 ? pickups::Category::souls : pickups::Category::cards;
            if (!entry.name.empty()) loaded.push_back(std::move(entry));
        }, error);
    if (!ok) {
        result.diagnostic = error + L"；拾取物目录使用内置中文回退。";
        return result;
    }

    ok = Query(api, connection.get(),
        "SELECT item_id,name_zh,name_en,source FROM item_data "
        "WHERE item_type='饰品' AND item_id>0 ORDER BY item_id,row_id",
        [&](sqlite3_stmt* statement) {
            pickups::Entry entry;
            entry.category = pickups::Category::trinkets;
            entry.variant = 350;
            entry.subtype = api.column_int(statement, 0);
            entry.name = Text(api, statement, 1);
            entry.english_name = Text(api, statement, 2);
            entry.source = Text(api, statement, 3);
            if (!entry.name.empty()) loaded.push_back(std::move(entry));
        }, error);
    if (!ok) {
        result.diagnostic = error + L"；拾取物目录使用内置中文回退。";
        return result;
    }
    if (loaded.empty()) {
        result.diagnostic = L"离线数据库没有结构化拾取物记录；已保留完整内置中文回退。";
        return result;
    }

    destination = std::move(loaded);
    result.pickup_count = destination.size();
    result.diagnostic = L"已读取结构化拾取物资料 " +
        std::to_wstring(result.pickup_count) +
        L" 条，并与内置安全映射合并。";
    return result;
}

PickupLoadResult LoadPickupCatalog(
    const std::filesystem::path& database_path,
    std::vector<pickups::Entry>& destination) noexcept {
    try {
        return LoadPickupCatalogImpl(database_path, destination);
    } catch (const std::exception&) {
        PickupLoadResult result;
        result.diagnostic = L"读取结构化拾取物资料时发生异常；已保留完整内置中文回退。";
        return result;
    } catch (...) {
        PickupLoadResult result;
        result.diagnostic = L"读取结构化拾取物资料时发生未知异常；已保留完整内置中文回退。";
        return result;
    }
}

LoadResult LoadTrinkets(const std::filesystem::path& database_path,
                       std::vector<trinkets::Entry>& destination) noexcept {
    LoadResult result;
    try {
        Api api;
        if (!api.Load(database_path)) {
            result.diagnostic = L"饰品仓库：离线数据库运行库不可用。";
            return result;
        }
        Connection connection(api);
        std::wstring error;
        if (!connection.Open(database_path, error)) {
            result.diagnostic = L"饰品仓库：" + error;
            return result;
        }
        QueryBudget budget(api, connection.get(), 3000);
        std::vector<trinkets::Entry> loaded;
        // Load the small authoritative projection first. Notes and aliases
        // are optional, and must not discard all 188 core rows on failure.
        const bool ok = Query(api, connection.get(),
            "SELECT d.item_id,d.name_zh,d.name_en,d.desc_zh,d.effect,d.source,"
            "COALESCE((SELECT a.unlock_requirement FROM achievement_data a "
            "WHERE a.achievement_id=d.unlock AND d.unlock>0 LIMIT 1),''),"
            "d.name_list FROM item_data d "
            "WHERE d.item_type='饰品' AND d.item_id BETWEEN 1 AND 189 AND d.item_id<>47 "
            "ORDER BY d.item_id,d.row_id",
            [&](sqlite3_stmt* statement) {
                trinkets::Entry entry;
                entry.id = api.column_int(statement, 0);
                entry.name = Text(api, statement, 1);
                entry.english_name = Text(api, statement, 2);
                entry.subtitle = Text(api, statement, 3);
                entry.effect = Text(api, statement, 4);
                entry.source = Text(api, statement, 5);
                entry.unlock = Text(api, statement, 6);
                entry.aliases = Text(api, statement, 7);
                if (!entry.name.empty() && !entry.effect.empty() &&
                    std::none_of(loaded.begin(), loaded.end(), [&](const auto& old) { return old.id == entry.id; }))
                    loaded.push_back(std::move(entry));
            }, error);
        if (!ok || loaded.size() != 188) {
            result.diagnostic = L"饰品仓库资料不完整，保留已有资料：" + error +
                L"（读取 " + std::to_wstring(loaded.size()) + L" / 188）。";
            return result;
        }
        // pages_title_idx uses NOCASE. Without the same collation SQLite
        // builds an automatic covering index containing ALL page content
        // on every 64-row batch (139 MB of text), blocking the shared loader.
        std::wstring enrichment_error;
        const bool wiki_ok = Query(api, connection.get(),
            "SELECT d.item_id,COALESCE(p.content,''),COALESCE(p.url,'') "
            "FROM item_data d LEFT JOIN pages p ON "
            "p.title COLLATE NOCASE=('T'||CAST(d.item_id AS TEXT)) "
            "WHERE d.item_type='饰品' AND d.item_id BETWEEN 1 AND 189 AND d.item_id<>47 "
            "ORDER BY d.item_id,d.row_id",
            [&](sqlite3_stmt* statement) {
                const int id = api.column_int(statement, 0);
                for (auto& entry : loaded) if (entry.id == id) {
                    const auto wiki = Text(api, statement, 1);
                    entry.notes = trinkets::WikiSection(wiki, L"注意", entry.name);
                    entry.synergies = trinkets::WikiSection(wiki, L"协同效应", entry.name);
                    const auto interactions = trinkets::WikiSection(wiki, L"相互作用", entry.name);
                    if (!interactions.empty())
                        entry.synergies += L"\r\n\r\n相互作用\r\n" + interactions;
                    entry.wiki_url = Text(api, statement, 2);
                    break;
                }
            }, enrichment_error);
        // Aliases are search-only. Official Wiki names are never replaced.
        const bool aliases_ok = Query(api, connection.get(),
            "SELECT d.item_id,a.alias FROM item_aliases a JOIN item_data d ON d.row_id=a.row_id "
            "WHERE d.item_type='饰品' ORDER BY d.item_id,a.ordinal",
            [&](sqlite3_stmt* statement) {
                const int id = api.column_int(statement, 0);
                for (auto& entry : loaded) if (entry.id == id) {
                    entry.aliases += L" " + Text(api, statement, 1); break;
                }
            }, error);
        destination = std::move(loaded);
        result.item_count = destination.size();
        result.diagnostic = L"饰品仓库已读取 188 种饰品：正式中文名与效果（离线浏览无需连接游戏）。";
        if (wiki_ok && aliases_ok)
            result.diagnostic += L"维基注意事项、协同和别名已载入。";
        else
            result.diagnostic += L"部分扩展资料未载入；不影响基础资料和其他图鉴。";
    } catch (...) {
        result.diagnostic = L"饰品仓库读取失败；保留已有资料，不修改数据库。";
    }
    return result;
}

} // namespace isaac_lens::controller::rich_database
