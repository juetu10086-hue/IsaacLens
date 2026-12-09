#include "offline_data_provider.h"

#include <array>
#include <cwchar>
#include <system_error>

#include "database.h"
#include "win32_utils.h"

namespace isaac_lens::controller::offline_data {

namespace {

constexpr int kMaxSupportedManifestSchema = 3;

} // namespace

bool Provider::Open(const std::filesystem::path& root) noexcept {
    *this = Provider{};
    if (root.empty()) {
        status_.code = OfflineDataStatus::root_invalid;
        diagnostic_ = L"离线资料根目录为空。";
        return false;
    }
    root_ = root;

    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error) {
        status_.code = OfflineDataStatus::root_invalid;
        diagnostic_ = L"离线资料根目录不存在：" + root.wstring();
        return false;
    }
    status_.root_valid = true;
    const std::size_t manifest_count = database::LoadManifest(
        File(L"isaac_lens.manifest.tsv"), manifest_);
    status_.manifest_valid = manifest_count != 0 && manifest_.loaded;
    status_.expected_database_sha256 = manifest_.database_sha256;
    const std::array<const wchar_t*, 8> required = {
        L"isaac_lens.db", L"item_metadata.tsv", L"item_search_aliases_zh.tsv",
        L"wiki_items.tsv", L"wiki_items_zh.tsv", L"wiki_enemies_zh.tsv",
        L"wiki_pocket_zh.tsv", L"item_pools_repp.tsv"};
    status_.required_files_total = required.size();
    std::size_t present = 0;
    for (const wchar_t* name : required) {
        if (std::filesystem::is_regular_file(File(name), error) && !error) ++present;
        error.clear();
    }
    status_.required_files_present = present;
    status_.required_files_complete = present == required.size();
    // A valid root remains usable for older TSV-only packages.  Completeness
    // is exposed separately, so callers can keep compatibility without
    // claiming that the package is fully verified.
    ready_ = status_.root_valid;

    if (!status_.manifest_valid) {
        status_.code = OfflineDataStatus::manifest_missing;
        diagnostic_ = L"离线资料清单未载入；保留可用的本地 TSV 回退。";
        return ready_;
    }
    if (!status_.required_files_complete) {
        status_.code = OfflineDataStatus::required_files_missing;
        diagnostic_ = L"离线资料文件不完整（" +
            std::to_wstring(status_.required_files_present) + L"/" +
            std::to_wstring(status_.required_files_total) +
            L"）；保留可用的本地 TSV 回退。";
        // Continue to the hash check only when the database itself exists.
        if (!std::filesystem::is_regular_file(File(L"isaac_lens.db"), error) || error)
            return ready_;
    }
    if (manifest_.schema_version <= 0 ||
        manifest_.schema_version > kMaxSupportedManifestSchema) {
        status_.code = OfflineDataStatus::schema_unsupported;
        diagnostic_ = L"离线资料清单版本不受支持（" +
            std::to_wstring(manifest_.schema_version) +
            L"）；保留可用的本地 TSV 回退。";
        return ready_;
    }
    if (manifest_.database_sha256.empty()) {
        status_.code = OfflineDataStatus::database_hash_missing;
        diagnostic_ = L"离线资料清单未提供数据库摘要；保留 TSV 回退。";
        return ready_;
    }

    std::wstring digest;
    std::wstring hash_error;
    if (!win32::ComputeSha256(File(L"isaac_lens.db").wstring(), digest, hash_error)) {
        status_.code = OfflineDataStatus::database_hash_unavailable;
        diagnostic_ = L"无法校验离线数据库：" + hash_error + L"；保留 TSV 回退。";
        return ready_;
    }
    status_.actual_database_sha256 = digest;
    database_verified_ = _wcsicmp(digest.c_str(), manifest_.database_sha256.c_str()) == 0;
    status_.database_verified = database_verified_;
    if (!database_verified_) {
        status_.code = OfflineDataStatus::database_hash_mismatch;
        diagnostic_ = L"离线数据库摘要与清单不一致；保留 TSV 回退。";
    } else if (!status_.required_files_complete) {
        status_.code = OfflineDataStatus::required_files_missing;
        diagnostic_ = L"离线数据库摘要校验通过，但运行资料文件不完整（" +
            std::to_wstring(status_.required_files_present) + L"/" +
            std::to_wstring(status_.required_files_total) +
            L"）；保留可用的本地资料。";
    } else {
        status_.code = OfflineDataStatus::ready;
        diagnostic_ = L"离线数据库摘要校验通过；所有资料从同一根目录解析。";
    }
    return ready_;
}

std::filesystem::path Provider::File(const wchar_t* name) const {
    return root_ / (name == nullptr ? L"" : name);
}

} // namespace isaac_lens::controller::offline_data
