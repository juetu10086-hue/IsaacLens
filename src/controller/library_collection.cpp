#include "library_collection.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

#include "collection_journal_rules.h"
#include "collection_replay_state.h"
#include "win32_utils.h"

namespace isaac_lens::controller::library_collection {
namespace {
bool Number(std::string_view text, int& value) noexcept {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

void ApplyTo(std::vector<Key>& favorites, std::vector<Key>& recent, char operation, const Key& key) {
    auto& values = operation == 'v' ? recent : favorites;
    const auto found = std::find(values.begin(), values.end(), key);
    if (found != values.end()) values.erase(found);
    if (operation == '+') values.push_back(key);
    else if (operation == 'v') {
        values.insert(values.begin(), key);
        if (values.size() > Store::kRecentLimit) values.resize(Store::kRecentLimit);
    }
}

bool ReadAt(HANDLE file, std::uint64_t offset, char* buffer, std::size_t length) noexcept {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    return SetFilePointerEx(file, position, nullptr, FILE_BEGIN) != FALSE &&
        (length == 0 || win32::ReadExact(file, buffer, static_cast<DWORD>(length)));
}

struct Observation {
    std::uint64_t bytes = 0;
    std::uint64_t index = 0;
    std::uint32_t volume = 0;
    std::array<char, 64> tail{};
    std::size_t tail_size = 0;
};

bool Observe(HANDLE file, Observation& result, std::wstring& error) {
    BY_HANDLE_FILE_INFORMATION information{};
    if (!GetFileInformationByHandle(file, &information) ||
        (information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        error = L"无法核对收藏记录文件；当前设置未改动。"; return false;
    }
    result.bytes = (static_cast<std::uint64_t>(information.nFileSizeHigh) << 32) | information.nFileSizeLow;
    if (result.bytes > journal::kMaximumBytes) {
        error = L"收藏设置文件超过 32 MiB；当前设置和原文件已保留。"; return false;
    }
    result.index = (static_cast<std::uint64_t>(information.nFileIndexHigh) << 32) | information.nFileIndexLow;
    result.volume = information.dwVolumeSerialNumber;
    result.tail_size = static_cast<std::size_t>((std::min)(result.bytes, static_cast<std::uint64_t>(result.tail.size())));
    if (!ReadAt(file, result.bytes - result.tail_size, result.tail.data(), result.tail_size)) {
        error = L"收藏记录读取中断；当前设置未改动。"; return false;
    }
    return true;
}

// Never allocate an entire malformed/oversized line. The file handle denies
// writers while replaying, so its bounded byte count cannot change mid-read.
class Reader final {
public:
    enum class Result { line, end, failed };
    Reader(HANDLE file, std::uint64_t bytes) : file_(file), remaining_(bytes) {}
    Result NextLine(std::string& line, bool& oversized) {
        line.clear(); oversized = false;
        bool seen = false;
        char character = 0;
        while (Next(character)) {
            seen = true;
            if (character == '\n') break;
            if (line.size() < journal::kMaximumLineBytes) line.push_back(character);
            else oversized = true;
        }
        if (failed_) return Result::failed;
        return seen ? Result::line : Result::end;
    }
private:
    bool Next(char& character) noexcept {
        if (offset_ == count_) {
            if (remaining_ == 0) return false;
            const DWORD wanted = static_cast<DWORD>((std::min)(remaining_, static_cast<std::uint64_t>(buffer_.size())));
            DWORD received = 0;
            if (!ReadFile(file_, buffer_.data(), wanted, &received, nullptr) || received == 0 || received > wanted) {
                failed_ = true; return false;
            }
            remaining_ -= received; count_ = received; offset_ = 0;
        }
        character = buffer_[offset_++]; return true;
    }
    HANDLE file_;
    std::uint64_t remaining_;
    std::array<char, 16384> buffer_{};
    std::size_t offset_ = 0, count_ = 0;
    bool failed_ = false;
};

bool ReadHeader(Reader& reader, std::string& line, std::wstring& error) {
    bool oversized = false;
    if (reader.NextLine(line, oversized) != Reader::Result::line || oversized) {
        error = L"无法完整读取收藏设置头部；当前设置未改动。"; return false;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != journal::kHeader) {
        error = L"收藏设置格式不受支持；当前设置和原文件已保留。"; return false;
    }
    return true;
}

bool Replay(HANDLE file, std::uint64_t bytes, std::vector<Key>& favorites,
    std::vector<Key>& recent, std::uint64_t& revision, std::wstring& error) {
    if (bytes == 0) { favorites.clear(); recent.clear(); revision = 0; return true; }
    if (!ReadAt(file, 0, nullptr, 0)) {
        error = L"无法定位收藏记录；当前设置未改动。"; return false;
    }
    Reader reader(file, bytes);
    std::string line;
    line.reserve(journal::kMaximumLineBytes);
    if (!ReadHeader(reader, line, error)) return false;
    journal::ReplayState replay;
    bool oversized = false;
    Reader::Result result;
    while ((result = reader.NextLine(line, oversized)) == Reader::Result::line) {
        journal::Record record;
        if (oversized || !journal::Parse(line, replay.Revision(), record)) continue;
        if (!replay.Apply(record)) continue;
    }
    if (result == Reader::Result::failed) {
        error = L"收藏设置读取中断；当前设置和原文件已保留。"; return false;
    }
    replay.Export(favorites, recent);
    revision = replay.Revision();
    return true;
}
} // namespace

bool Valid(const Key& key) noexcept {
    constexpr int maximum = 10000000;
    if (key.id < 0 || key.id > maximum || key.variant < 0 || key.variant > maximum ||
        key.subtype < 0 || key.subtype > maximum) return false;
    switch (key.kind) {
    case Kind::item:
        return key.id > 0 && key.variant == 0 && key.subtype == 0 && key.pocket_kind == 0;
    case Kind::enemy:
        return key.id > 0 && key.pocket_kind == 0;
    case Kind::pocket:
        return key.pocket_kind >= 0 && key.pocket_kind <= 3 &&
            (key.id > 0 || key.pocket_kind == 3) && key.variant == 0 && key.subtype == 0;
    case Kind::pickup:
        return key.id == 0 && key.variant > 0 && key.pocket_kind == 0;
    }
    return false;
}

std::string Encode(const Key& key) {
    if (!Valid(key)) return {};
    switch (key.kind) {
    case Kind::item: return "c:" + std::to_string(key.id);
    case Kind::enemy: return "e:" + std::to_string(key.id) + ":" +
        std::to_string(key.variant) + ":" + std::to_string(key.subtype);
    case Kind::pocket: return "p:" + std::to_string(key.pocket_kind) + ":" + std::to_string(key.id);
    case Kind::pickup: return "d:" + std::to_string(key.variant) + ":" + std::to_string(key.subtype);
    }
    return {};
}

std::optional<Key> Decode(std::string_view encoded) noexcept {
    if (encoded.size() < 3 || encoded.size() > 64 || encoded[1] != ':') return {};
    std::array<int, 3> numbers{};
    std::size_t count = 0, begin = 2;
    while (begin < encoded.size()) {
        if (count == numbers.size()) return {};
        const std::size_t end = encoded.find(':', begin);
        const std::size_t length = (end == std::string_view::npos ? encoded.size() : end) - begin;
        if (!Number(encoded.substr(begin, length), numbers[count++])) return {};
        if (end == std::string_view::npos) break;
        begin = end + 1;
        if (begin == encoded.size()) return {};
    }
    Key key;
    switch (encoded.front()) {
    case 'c': if (count != 1) return {}; key = {Kind::item, numbers[0]}; break;
    case 'e': if (count != 3) return {}; key = {Kind::enemy, numbers[0], numbers[1], numbers[2]}; break;
    case 'p': if (count != 2) return {}; key = {Kind::pocket, numbers[1], 0, 0, numbers[0]}; break;
    case 'd': if (count != 2) return {}; key = {Kind::pickup, 0, numbers[0], numbers[1]}; break;
    default: return {};
    }
    return Valid(key) ? std::optional<Key>(key) : std::nullopt;
}

bool Store::Load(const std::filesystem::path& path, std::wstring& error) try {
    error.clear();
    if (path.empty()) { error = L"收藏设置路径为空。"; return false; }
    std::error_code ec;
    Store candidate;
    candidate.path_ = std::filesystem::absolute(path, ec);
    if (ec) { error = L"无法解析收藏设置路径；当前设置未改动。"; return false; }
    candidate.writable_ = true;
    win32::UniqueHandle file(CreateFileW(candidate.path_.c_str(), GENERIC_READ,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid()) {
        const DWORD open_error = GetLastError();
        if (open_error != ERROR_FILE_NOT_FOUND && open_error != ERROR_PATH_NOT_FOUND) {
            error = L"无法读取收藏设置文件；当前设置和原文件已保留。"; return false;
        }
        Commit(candidate); return true;
    }
    Observation observed;
    if (!Observe(file.value, observed, error) || !Replay(file.value, observed.bytes,
        candidate.favorites_, candidate.recent_, candidate.revision_, error)) return false;
    candidate.observed_bytes_ = observed.bytes;
    candidate.file_index_ = observed.index;
    candidate.volume_serial_ = observed.volume;
    candidate.observed_tail_ = observed.tail;
    candidate.observed_tail_size_ = observed.tail_size;
    candidate.identity_known_ = true;
    Commit(candidate);
    return true;
} catch (...) {
    error = L"载入收藏设置时发生异常；当前设置和原文件已保留。"; return false;
}

bool Store::IsFavorite(const Key& key) const noexcept {
    return std::find(favorites_.begin(), favorites_.end(), key) != favorites_.end();
}

void Store::Commit(Store& candidate) noexcept {
    path_.swap(candidate.path_);
    favorites_.swap(candidate.favorites_);
    recent_.swap(candidate.recent_);
    std::swap(revision_, candidate.revision_);
    std::swap(writable_, candidate.writable_);
    std::swap(observed_bytes_, candidate.observed_bytes_);
    std::swap(file_index_, candidate.file_index_);
    std::swap(volume_serial_, candidate.volume_serial_);
    observed_tail_.swap(candidate.observed_tail_);
    std::swap(observed_tail_size_, candidate.observed_tail_size_);
    std::swap(identity_known_, candidate.identity_known_);
}

bool Store::Append(char operation, const Key& key, std::wstring& error) try {
    error.clear();
    if (!writable_ || path_.empty() || !Valid(key) ||
        (operation != '+' && operation != '-' && operation != 'v')) {
        error = L"收藏设置不可写或条目编号无效；原设置未改动。"; return false;
    }
    std::error_code ec;
    if (!path_.parent_path().empty()) std::filesystem::create_directories(path_.parent_path(), ec);
    if (ec) { error = L"无法创建用户收藏目录；原设置未改动。"; return false; }
    // Deny other writers/deleters until the observed journal and append are
    // committed. Do not recreate a removed non-empty journal behind the user.
    win32::UniqueHandle file(CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file.valid() && observed_bytes_ == 0 && GetLastError() == ERROR_FILE_NOT_FOUND) {
        file.reset(CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!file.valid() && GetLastError() == ERROR_FILE_EXISTS)
            file.reset(CreateFileW(path_.c_str(), GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    }
    if (!file.valid()) {
        error = L"无法保存收藏设置；请检查目录权限或是否有其他程序正在写入。"; return false;
    }
    Observation observed;
    if (!Observe(file.value, observed, error)) return false;
    if (observed_bytes_ > 0) {
        std::array<char, 64> previous_tail{};
        if ((identity_known_ && (file_index_ != observed.index || volume_serial_ != observed.volume)) ||
            observed.bytes < observed_bytes_ ||
            !ReadAt(file.value, observed_bytes_ - observed_tail_size_, previous_tail.data(), observed_tail_size_) ||
            previous_tail != observed_tail_) {
            error = L"已读取的收藏记录被替换或改动；当前设置保留，请重新载入后再保存。"; return false;
        }
    }
    Store candidate = *this;
    if (observed.bytes != observed_bytes_) {
        if (!Replay(file.value, observed.bytes, candidate.favorites_, candidate.recent_, candidate.revision_, error))
            return false;
    } else if (observed.bytes > 0) {
        if (!ReadAt(file.value, 0, nullptr, 0)) {
            error = L"无法定位收藏记录；当前设置未改动。"; return false;
        }
        Reader reader(file.value, observed.bytes);
        std::string header;
        header.reserve(journal::kMaximumLineBytes);
        if (!ReadHeader(reader, header, error)) return false;
    }
    // Prepare every allocation before publishing bytes. Commit only swaps
    // prepared state, so a successful disk write cannot be followed by a
    // vector allocation failure that leaves disk/memory disagreeing.
    ApplyTo(candidate.favorites_, candidate.recent_, operation, key);
    std::string payload = observed.bytes == 0 ? std::string(journal::kHeader) + '\n' : std::string{};
    payload += '\n' + std::to_string(candidate.revision_ + 1) + ' ' + operation + ' ' + Encode(key) + '\n';
    if (!journal::FitsAppend(observed.bytes, payload.size(), candidate.revision_)) {
        error = L"收藏记录容量或修订号已到上限；当前设置和原文件已保留。"; return false;
    }
    ++candidate.revision_;
    candidate.observed_bytes_ = observed.bytes + payload.size();
    candidate.file_index_ = observed.index;
    candidate.volume_serial_ = observed.volume;
    candidate.identity_known_ = true;
    candidate.observed_tail_ = {};
    candidate.observed_tail_size_ = static_cast<std::size_t>((std::min)(candidate.observed_bytes_, static_cast<std::uint64_t>(candidate.observed_tail_.size())));
    const std::size_t tail_begin = observed.tail_size + payload.size() - candidate.observed_tail_size_;
    for (std::size_t i = 0; i < candidate.observed_tail_size_; ++i) {
        const std::size_t source = tail_begin + i;
        candidate.observed_tail_[i] = source < observed.tail_size ? observed.tail[source] : payload[source - observed.tail_size];
    }
    LARGE_INTEGER end{};
    end.QuadPart = static_cast<LONGLONG>(observed.bytes);
    if (!SetFilePointerEx(file.value, end, nullptr, FILE_BEGIN) ||
        !win32::WriteExact(file.value, payload.data(), static_cast<DWORD>(payload.size())) ||
        (operation != 'v' && !FlushFileBuffers(file.value))) {
        error = L"收藏记录未能确认保存；当前内存设置保留，原记录未截断。"; return false;
    }
    Commit(candidate);
    return true;
} catch (...) {
    error = L"保存收藏设置时发生异常；当前内存设置和原记录已保留。"; return false;
}

bool Store::SetFavorite(const Key& key, bool favorite, std::wstring& error) {
    error.clear();
    if (!Valid(key)) { error = L"条目编号无效，不能收藏。"; return false; }
    if (IsFavorite(key) == favorite) return true;
    const char operation = favorite ? '+' : '-';
    return Append(operation, key, error);
}

bool Store::ToggleFavorite(const Key& key, std::wstring& error) {
    return SetFavorite(key, !IsFavorite(key), error);
}

bool Store::RecordVisit(const Key& key, std::wstring& error) {
    error.clear();
    if (!Valid(key)) { error = L"条目编号无效，不能记录最近浏览。"; return false; }
    if (!recent_.empty() && recent_.front() == key) return true;
    return Append('v', key, error);
}
} // namespace isaac_lens::controller::library_collection
