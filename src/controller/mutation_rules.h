#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "ui_types.h"
#include "protocol.h"

namespace isaac_lens::controller::mutation_rules {

// Pure presentation and mapping rules shared by the modification controls.
// These functions do not access UI handles, application state, or the pipe.
std::wstring TrinketDisplayLabel(std::int32_t value);
std::wstring FormatModifierNumber(double value, int decimals = 2);
double TearRangeDisplayValue(float internal);
std::wstring FormatHalfHearts(int half_hearts);

std::uint32_t BuildBlackHeartMask(int total_soul_half_units,
                                  int target_black_half_units);
std::uint32_t BuildBoneHeartMask(int total_soul_half_units, int bones);

bool ModifierRowUsesBasicPickup(ModifierRow row, int& variant, int& subtype);
bool ModifierRowUsesBasicPickup(ModifierRow row);
bool ModifierRowUsesBrokenHearts(ModifierRow row);
bool ModifierRowIsGeneratedResource(ModifierRow row);
bool ModifierRowSupportsPin(ModifierRow row);
bool ModifierRowSupportsActions(ModifierRow row);

int PropertyMutationKindForRow(ModifierRow row);
int PropertyPinIndexForMutationKind(std::int32_t kind);
int PropertyPinIndexForRow(ModifierRow row);

const wchar_t* MutationValueLabel(std::int32_t kind);
std::uint64_t MutationCapabilityForKind(std::int32_t kind);

struct ModifierWriteContext {
    bool writable = false;
    bool transaction_busy = false;
    bool advanced_mode = false;
    bool active_pipe_session = false;
    bool inventory_active = false;
    bool capabilities_known = false;
    bool dispatcher_ready = false;
    std::uint64_t capabilities = isaac_lens::mutation_capability_none;
    std::uint32_t selected_player_index = 0;
    std::uint32_t player_count = 0;
    const isaac_lens::PlayerState* selected_player = nullptr;
};

bool SupportsWrite(ModifierRow row, const ModifierWriteContext& context);

std::wstring LockReason(ModifierRow row, const ModifierWriteContext& context);

struct ModifierDisplayContext {
    bool god_mode_active = false;
    std::uint32_t god_mode_player = isaac_lens::kMaxPlayers;
    std::uint32_t selected_player_index = 0;
    std::function<std::wstring(int)> item_display_name;
    std::function<std::wstring(ModifierRow, int)> equipment_display_name;
};

std::wstring DisplayValue(ModifierRow row,
                          const isaac_lens::PlayerState* player,
                          const ModifierDisplayContext& context);

} // namespace isaac_lens::controller::mutation_rules
