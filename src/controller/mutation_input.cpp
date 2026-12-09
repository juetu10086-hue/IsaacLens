#include "mutation_input.h"

#include <cwchar>
#include <cerrno>
#include <sstream>
#include <utility>

#include "protocol.h"
#include "health_layout_rules.h"
#include "text_utils.h"

namespace isaac_lens::controller::mutation_input {

std::vector<int> ParseTargetValues(std::wstring_view text, std::size_t expected,
                                   int minimum, int maximum, std::wstring& error) {
    error.clear();
    std::vector<int> values;
    if (text.empty() || text.size() > 256) {
        error = L"请输入目标数值";
        return values;
    }
    std::wstring normalized(text);
    for (wchar_t& ch : normalized) {
        if (ch == L',' || ch == L'，' || ch == L';' || ch == L'；') ch = L' ';
    }
    std::wistringstream stream(normalized);
    std::wstring token;
    while (stream >> token) {
        wchar_t* end = nullptr;
        errno = 0;
        const long value = std::wcstol(token.c_str(), &end, 10);
        if (end == token.c_str() || end != token.c_str() + token.size() ||
            errno == ERANGE || value < minimum || value > maximum) {
            error = L"数值必须在 " + std::to_wstring(minimum) + L"-" +
                std::to_wstring(maximum) + L" 之间";
            values.clear();
            return values;
        }
        values.push_back(static_cast<int>(value));
    }
    if (values.size() != expected) {
        error = L"需要填写 " + std::to_wstring(expected) +
            L" 个数值（可用逗号分隔）";
        values.clear();
    }
    return values;
}

bool ParseTrinketValueToken(std::wstring token, int& value) {
    token = isaac_lens::controller::text::TrimDetailText(std::move(token));
    if (token.empty()) return false;
    bool golden = false;
    const auto consume_prefix = [&](const std::wstring& prefix) {
        if (token.size() < prefix.size() ||
            isaac_lens::controller::text::Lowercase(token.substr(0, prefix.size())) !=
                isaac_lens::controller::text::Lowercase(prefix)) {
            return false;
        }
        token.erase(0, prefix.size());
        return true;
    };
    if (consume_prefix(L"黄金") || consume_prefix(L"金色") ||
        consume_prefix(L"golden") || consume_prefix(L"金") || consume_prefix(L"g")) {
        golden = true;
    }
    while (!token.empty() && (token.front() == L':' || token.front() == L'：' ||
                              token.front() == L'#')) {
        token.erase(token.begin());
    }
    if (token.empty()) return false;
    wchar_t* end = nullptr;
    errno = 0;
    const long parsed = std::wcstol(token.c_str(), &end, 10);
    if (end == token.c_str() || end != token.c_str() + token.size() || errno == ERANGE) return false;
    int candidate = 0;
    if (golden) {
        if (parsed < 1 || parsed > isaac_lens::kMaxSupportedTrinketId) return false;
        candidate = static_cast<int>(parsed) | isaac_lens::kTrinketGoldenFlag;
    } else {
        if (parsed < 0 || parsed > 0xFFFF) return false;
        candidate = static_cast<int>(parsed);
    }
    if (!isaac_lens::IsValidTrinketValue(candidate)) return false;
    value = candidate;
    return true;
}

std::vector<int> ParseEditorTarget(EditorTargetKind kind, std::wstring_view text,
    bool life_spawn_fallback, std::wstring& error) {
    error.clear();
    const auto fail = [&](const wchar_t* message) -> std::vector<int> {
        error = message;
        return {};
    };
    switch (kind) {
    case EditorTargetKind::resource: {
        auto values = ParseTargetValues(text, 3, 0, 999, error);
        if (!values.empty() && (values[1] > 99 || values[2] > 99))
            return fail(L"硬币必须在 0-999、炸弹和钥匙必须在 0-99 之间");
        return values;
    }
    case EditorTargetKind::life:
        return ParseTargetValues(text, 1, life_spawn_fallback ? 1 : 0,
            life_spawn_fallback ? 16 : 1000, error);
    case EditorTargetKind::charge:
    case EditorTargetKind::card:
    case EditorTargetKind::pill: {
        auto values = ParseTargetValues(text, 2, 0,
            kind == EditorTargetKind::charge ? 9999 : 4095, error);
        if (values.empty()) return values;
        if (kind == EditorTargetKind::charge) {
            if (values[0] >= static_cast<int>(kActiveSlotCount))
                return fail(L"主动充能格式为 槽位, 充能；槽位必须为 0、1 或 2");
        } else if (values[0] >= static_cast<int>(kPocketSlotCount)) {
            return fail(L"口袋槽位必须为 0、1、2 或 3");
        } else if (kind == EditorTargetKind::card && !IsValidCardValue(values[1])) {
            return fail(L"卡牌格式为 槽位, 卡牌 ID（0-97；0 表示清空）");
        } else if (kind == EditorTargetKind::pill && !IsValidPillValue(values[1])) {
            return fail(L"胶囊格式为 槽位, 颜色值（1-14，可加 2048 巨型药丸标志；0 表示清空）");
        }
        return values;
    }
    case EditorTargetKind::health:
    case EditorTargetKind::trinket: {
        if (text.empty() || text.size() > (kind == EditorTargetKind::trinket ? 128u : 256u))
            return fail(L"请输入完整的目标数值");
        std::wstring normalized(text);
        for (auto& ch : normalized)
            if (ch == L',' || ch == L'，' || ch == L';' || ch == L'；') ch = L' ';
        std::wistringstream stream(normalized);
        std::vector<int> values;
        std::wstring token;
        while (stream >> token) {
            int value = 0;
            if (kind == EditorTargetKind::trinket) {
                if (!ParseTrinketValueToken(token, value))
                    return fail(L"饰品请使用 0、1-189 或“金123”");
            } else {
                wchar_t* end = nullptr;
                errno = 0;
                const auto parsed = std::wcstoll(token.c_str(), &end, 0);
                if (end == token.c_str() || end != token.c_str() + token.size() ||
                    errno == ERANGE || parsed < 0 || parsed > 0x7fffffffLL)
                    return fail(L"心状态包含无效数值或超出安全范围");
                value = static_cast<int>(parsed);
            }
            values.push_back(value);
        }
        if (kind == EditorTargetKind::trinket) {
            if (values.size() != 2) return fail(L"饰品需要两个槽位，例如“1, 0”");
            if (values[0] == 0 && values[1] != 0)
                return fail(L"饰品槽 0 为空时槽 1 不能单独占用");
        } else {
            if (values.size() != 5 || !health_layout::RedValid(values[0], values[4]) ||
                !health_layout::NonRedValid(values[1], static_cast<std::uint32_t>(values[2]),
                    static_cast<std::uint32_t>(values[3])))
                return fail(L"心状态格式为 红心半心数, 魂/黑心总半心数, 黑心位图, 骨心槽位图, 腐心整颗数量；位图需与心量对应，腐心不能超过红心容量");
        }
        return values;
    }
    }
    return fail(L"未知修改输入类型");
}

} // namespace isaac_lens::controller::mutation_input
