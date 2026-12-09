#pragma once

#include <filesystem>
#include <string>

#include "controller_types.h"

namespace isaac_lens::controller::offline_data {

struct VerificationStatus {
    OfflineDataStatus code = OfflineDataStatus::unavailable;
    bool root_valid = false;
    bool manifest_valid = false;
    bool required_files_complete = false;
    bool database_verified = false;
    std::size_t required_files_present = 0;
    std::size_t required_files_total = 0;
    std::wstring expected_database_sha256;
    std::wstring actual_database_sha256;
};

// Resolves every runtime data file from one immutable root.  The provider is
// deliberately read-only: it never creates, updates, or replaces database
// files.  TSV readers remain the compatibility fallback for older packages.
class Provider final {
public:
    Provider() = default;

    // Returns true when the root can be used for the SQLite/TSV loaders.  A
    // true result does not imply that the SQLite database is complete or
    // identity-verified; inspect Complete()/StatusInfo() for that distinction.
    bool Open(const std::filesystem::path& root) noexcept;
    [[nodiscard]] bool Ready() const noexcept { return ready_; }
    [[nodiscard]] bool Complete() const noexcept {
        return status_.code == OfflineDataStatus::ready;
    }
    [[nodiscard]] bool DatabaseVerified() const noexcept { return database_verified_; }
    [[nodiscard]] const std::filesystem::path& Root() const noexcept { return root_; }
    [[nodiscard]] const OfflineDatabaseInfo& Manifest() const noexcept { return manifest_; }
    [[nodiscard]] const VerificationStatus& StatusInfo() const noexcept { return status_; }
    [[nodiscard]] const std::wstring& Diagnostic() const noexcept { return diagnostic_; }

    [[nodiscard]] std::filesystem::path File(const wchar_t* name) const;

private:
    std::filesystem::path root_;
    OfflineDatabaseInfo manifest_;
    VerificationStatus status_;
    std::wstring diagnostic_;
    bool ready_ = false;
    bool database_verified_ = false;
};

} // namespace isaac_lens::controller::offline_data
