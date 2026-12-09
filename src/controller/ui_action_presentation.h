#pragma once
#include <string>
#include <string_view>

namespace isaac_lens::controller::ui {
// Keep the native disabled state, but make its reason readable without
// clicking an unavailable command. The full reason remains in page feedback.
inline std::wstring ActionMenuLabel(std::wstring_view action, bool allowed,
                                    std::wstring_view reason) {
    std::wstring result(action);
    if (allowed) return result;
    const auto end = reason.find_first_of(L"；\r\n");
    auto summary = reason.substr(0, end);
    while (!summary.empty() && summary.back() == L'。') summary.remove_suffix(1);
    if (summary.empty()) summary = L"当前不可执行";
    if (summary.size() > 32) summary = summary.substr(0, 32);
    // Never split a UTF-16 surrogate pair at the display limit.
    if (!summary.empty() && summary.back() >= 0xd800 && summary.back() <= 0xdbff)
        summary.remove_suffix(1);
    result += L"（";
    result += summary;
    if (reason.substr(0, end).size() > 32) result += L"…";
    return result + L"）";
}
} // namespace isaac_lens::controller::ui
