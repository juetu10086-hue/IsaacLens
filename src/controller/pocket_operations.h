#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "controller_types.h"

namespace isaac_lens::controller::pockets {

const wchar_t* KindLabel(PocketKind kind);
const wchar_t* KindSource(PocketKind kind);
std::vector<std::size_t> FilterResults(const std::vector<PocketEntry>& database,
                                       PocketKind kind, std::wstring_view query);

} // namespace isaac_lens::controller::pockets
