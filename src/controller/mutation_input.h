#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace isaac_lens::controller::mutation_input {

std::vector<int> ParseTargetValues(std::wstring_view text, std::size_t expected,
                                   int minimum, int maximum, std::wstring& error);
bool ParseTrinketValueToken(std::wstring token, int& value);

enum class EditorTargetKind { resource, health, life, charge, trinket, card, pill };

// Shared by admission and execution: bad input must never supersede a valid
// queued intent, and no part of a malformed grouped target may be written.
std::vector<int> ParseEditorTarget(EditorTargetKind kind, std::wstring_view text,
    bool life_spawn_fallback, std::wstring& error);

} // namespace isaac_lens::controller::mutation_input
