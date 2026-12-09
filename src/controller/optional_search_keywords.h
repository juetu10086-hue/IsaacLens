#pragma once

#include <string_view>

#if __has_include("isaacbox_search_keywords.h")
#include "isaacbox_search_keywords.h"
#else
// A source-only checkout still searches the local catalogue and its aliases.
namespace isaac_lens::controller::isaacbox_search {
inline std::wstring_view KeywordsFor(char, int) noexcept { return {}; }
}
#endif
