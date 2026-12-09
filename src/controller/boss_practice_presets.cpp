#include "boss_practice_presets.h"

#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <sstream>
#include <system_error>

namespace isaac_lens::controller::boss_practice_presets {
namespace {
constexpr std::size_t kMaxBytes = 16384;
constexpr std::string_view kHeader = "IsaacLensBossPracticePlan\t1";

bool NameValid(const std::wstring& name) {
    if (name.empty() || name.size() > 80) return false;
    bool visible = false;
    for (wchar_t ch : name) {
        if (ch < 0x20 || ch == 0x7f) return false;
        visible = visible || !iswspace(ch);
    }
    return visible;
}
std::string Utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}
std::wstring Wide(std::string_view text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), result.data(), size);
    return result;
}
bool BossKeyValid(const std::string& key) {
    return !key.empty() && key.size() <= 32 &&
        std::all_of(key.begin(), key.end(), [](unsigned char ch) {
            return (ch >= 'a' && ch <= 'z') || ch == '_';
        });
}
bool Number(std::string_view text, int& number) {
    if (text.empty()) return false;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc{} && end == text.data() + text.size();
}
std::vector<std::string_view> Fields(std::string_view row) {
    std::vector<std::string_view> result;
    while (true) {
        const auto pos = row.find('\t');
        result.push_back(row.substr(0, pos));
        if (pos == std::string_view::npos) break;
        row.remove_prefix(pos + 1);
    }
    return result;
}
bool Structural(const Plan& plan, std::wstring& error) {
    if (!NameValid(plan.name) || Utf8(plan.name).empty()) {
        error = L"方案名称请填写 1–80 个字，不要换行。"; return false;
    }
    if (!BossKeyValid(plan.layout.boss) || plan.layout.route <= 0 ||
        plan.layout.file < 0 || plan.layout.type <= 0 || plan.layout.variant < 0) {
        error = L"方案的 Boss 或布局编号无效。"; return false;
    }
    if (plan.items.size() > 8 || std::any_of(plan.items.begin(), plan.items.end(),
        [](int id) { return id <= 0; })) {
        error = L"配装清单最多 8 件，道具编号必须为正数。"; return false;
    }
    if (plan.quantity < 1 || plan.quantity > 16 || plan.enemy.type < 0 ||
        plan.enemy.variant < 0 || plan.enemy.subtype < 0 ||
        (plan.enemy.type == 0 && (plan.enemy.variant != 0 || plan.enemy.subtype != 0))) {
        error = L"小怪编号无效，数量必须为 1–16。"; return false;
    }
    return true;
}
std::wstring FileError(const wchar_t* action, DWORD code) {
    return std::wstring(action) + L"（系统状态码 " + std::to_wstring(code) + L"）。";
}
} // namespace

bool Validate(const Plan& plan, const Catalog& catalog, std::wstring& error) {
    error.clear();
    if (!Structural(plan, error)) return false;
    const bool layout_found = std::any_of(catalog.layouts.begin(), catalog.layouts.end(),
        [&](const Layout& layout) {
            return layout.boss == plan.layout.boss && layout.route == plan.layout.route &&
                layout.file == plan.layout.file && layout.type == plan.layout.type &&
                layout.variant == plan.layout.variant;
        });
    if (!layout_found) { error = L"当前离线目录没有这个 Boss 布局，请选择现有布局后另存。"; return false; }
    for (int id : plan.items) if (std::find(catalog.items.begin(), catalog.items.end(), id) == catalog.items.end()) {
        error = L"当前资料库没有道具 #" + std::to_wstring(id) + L"；方案未载入。"; return false;
    }
    if (plan.enemy.type != 0 && std::find(catalog.enemies.begin(), catalog.enemies.end(), plan.enemy) == catalog.enemies.end()) {
        error = L"当前资料库没有此小怪编号；方案未载入。"; return false;
    }
    return true;
}

bool Serialize(const Plan& plan, std::string& bytes, std::wstring& error) {
    error.clear();
    if (!Structural(plan, error)) return false;
    std::ostringstream stream;
    stream << kHeader << '\n' << "name\t" << Utf8(plan.name) << '\n'
        << "boss\t" << plan.layout.boss << '\n'
        << "layout\t" << plan.layout.route << '\t' << plan.layout.file << '\t'
        << plan.layout.type << '\t' << plan.layout.variant << '\n' << "items";
    for (int id : plan.items) stream << '\t' << id;
    stream << '\n' << "enemy\t" << plan.enemy.type << '\t' << plan.enemy.variant
        << '\t' << plan.enemy.subtype << '\t' << plan.quantity << '\n';
    bytes = stream.str();
    return true;
}

bool Parse(std::string_view bytes, Plan& plan, std::wstring& error) {
    error.clear();
    if (bytes.empty() || bytes.size() > kMaxBytes || bytes.find('\0') != std::string_view::npos) {
        error = L"方案文件为空、过大或含无效内容。"; return false;
    }
    if (bytes.starts_with("\xEF\xBB\xBF")) bytes.remove_prefix(3);
    std::vector<std::string_view> rows;
    while (!bytes.empty()) {
        const auto end = bytes.find('\n');
        auto row = bytes.substr(0, end);
        if (!row.empty() && row.back() == '\r') row.remove_suffix(1);
        rows.push_back(row);
        if (end == std::string_view::npos) break;
        bytes.remove_prefix(end + 1);
    }
    if (rows.size() != 6 || rows[0] != kHeader) {
        error = L"不是可用的 Boss 练习方案，或方案版本不受支持。"; return false;
    }
    Plan draft;
    const auto name = Fields(rows[1]), boss = Fields(rows[2]), layout = Fields(rows[3]);
    const auto items = Fields(rows[4]), enemy = Fields(rows[5]);
    if (name.size() != 2 || name[0] != "name" || boss.size() != 2 || boss[0] != "boss" ||
        layout.size() != 5 || layout[0] != "layout" || items.empty() || items[0] != "items" ||
        items.size() > 9 || enemy.size() != 5 || enemy[0] != "enemy") {
        error = L"方案字段缺失或格式不正确。"; return false;
    }
    draft.name = Wide(name[1]); draft.layout.boss = std::string(boss[1]);
    if (!Number(layout[1], draft.layout.route) || !Number(layout[2], draft.layout.file) ||
        !Number(layout[3], draft.layout.type) || !Number(layout[4], draft.layout.variant) ||
        !Number(enemy[1], draft.enemy.type) || !Number(enemy[2], draft.enemy.variant) ||
        !Number(enemy[3], draft.enemy.subtype) || !Number(enemy[4], draft.quantity)) {
        error = L"方案的编号或数量不是有效整数。"; return false;
    }
    for (std::size_t i = 1; i < items.size(); ++i) {
        int id = 0;
        if (!Number(items[i], id)) { error = L"方案的道具编号不是有效整数。"; return false; }
        draft.items.push_back(id);
    }
    if (!Structural(draft, error)) return false;
    plan = std::move(draft);
    return true;
}

bool SaveNew(const std::filesystem::path& directory, const Plan& plan,
             const Catalog& catalog, std::filesystem::path& saved, std::wstring& error) {
    saved.clear();
    if (!Validate(plan, catalog, error)) return false;
    std::string bytes;
    if (!Serialize(plan, bytes, error)) return false;
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec) { error = L"无法创建方案目录；请检查发布包所在目录的写入权限。"; return false; }
    SYSTEMTIME now{}; GetLocalTime(&now);
    static std::atomic<unsigned> revision{0};
    for (int attempt = 0; attempt < 64; ++attempt) {
        wchar_t filename[128]{};
        swprintf_s(filename, L"Plan_%04u%02u%02u_%02u%02u%02u_%03u_%lu_%u.ilbossplan",
            now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
            now.wMilliseconds, GetCurrentProcessId(), ++revision);
        const auto path = directory / filename;
        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
            error = FileError(L"无法新建方案；请检查目录写入权限", code); return false;
        }
        DWORD written = 0;
        const bool wrote = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) != FALSE;
        DWORD code = wrote ? ERROR_SUCCESS : GetLastError();
        const bool flushed = wrote && written == bytes.size() && FlushFileBuffers(file) != FALSE;
        if (wrote && written == bytes.size() && !flushed) code = GetLastError();
        CloseHandle(file);
        if (!flushed) {
            error = FileError(L"方案写入未完成；已保留文件，不会覆盖旧方案", code == ERROR_SUCCESS ? ERROR_WRITE_FAULT : code);
            return false;
        }
        saved = path;
        return true;
    }
    error = L"无法建立唯一的方案文件名；旧方案未被覆盖。";
    return false;
}

bool Load(const std::filesystem::path& path, const Catalog& catalog, Plan& plan, std::wstring& error) {
    std::error_code ec;
    const auto stamp = std::filesystem::last_write_time(path, ec);
    if (ec) { error = L"方案文件无法读取；当前草稿没有变化。"; return false; }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size == 0 || size > kMaxBytes) { error = L"方案文件无法读取、为空或过大。"; return false; }
    std::ifstream input(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) {
        error = L"方案文件读取不完整；当前草稿没有变化。"; return false;
    }
    if (input.peek() != std::char_traits<char>::eof() || !input.eof() || input.bad()) {
        error = L"方案文件读取期间发生变化或读取失败；当前草稿没有变化。"; return false;
    }
    const auto after_stamp = std::filesystem::last_write_time(path, ec);
    if (ec || after_stamp != stamp) {
        error = L"方案文件读取期间发生变化；请重新载入，当前草稿没有变化。"; return false;
    }
    const auto after_size = std::filesystem::file_size(path, ec);
    if (ec || after_size != size) {
        error = L"方案文件读取期间发生变化；请重新载入，当前草稿没有变化。"; return false;
    }
    Plan draft;
    if (!Parse(bytes, draft, error) || !Validate(draft, catalog, error)) return false;
    plan = std::move(draft);
    return true;
}

std::vector<SavedPlan> List(const std::filesystem::path& directory, const Catalog& catalog,
                            std::wstring& error, bool* enumeration_complete) {
    error.clear();
    if (enumeration_complete) *enumeration_complete = false;
    std::vector<SavedPlan> plans;
    std::error_code ec;
    if (!std::filesystem::exists(directory, ec)) {
        if (ec) error = L"无法读取方案目录；请检查目录权限。";
        else if (enumeration_complete) *enumeration_complete = true;
        return plans;
    }
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        const bool regular = entry.is_regular_file(ec);
        // Do not let iterator.increment overwrite an entry inspection error.
        if (ec) break;
        if (regular && entry.path().extension() == L".ilbossplan") files.push_back(entry.path());
    }
    if (enumeration_complete) *enumeration_complete = !ec;
    if (ec) error = L"有部分方案文件无法读取；可用方案仍会列出。";
    std::sort(files.begin(), files.end(), std::greater<>());
    std::size_t skipped = 0;
    for (const auto& file : files) {
        Plan plan; std::wstring reason;
        if (Load(file, catalog, plan, reason)) plans.push_back({file, std::move(plan)});
        else ++skipped;
    }
    if (skipped) error = L"另有 " + std::to_wstring(skipped) +
        L" 份方案的格式或资料编号不可用，未载入；原文件已保留。";
    return plans;
}
} // namespace isaac_lens::controller::boss_practice_presets
