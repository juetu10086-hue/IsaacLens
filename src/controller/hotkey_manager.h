#pragma once

#include <Windows.h>

#include <cstddef>
#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <chrono>
#include <cstdint>

namespace isaac_lens::controller {

enum class HotkeyAction {
    toggle_portrait,
    focus_search,
    toggle_god_mode,
    previous_room,
    clear_room,
    open_doors,
    reroll_room,
    reset_room,
    teleport_room,
    spawn_enemy,
    spawn_basic_pickup,
    spawn_collectible,
    add_collectible,
    remove_collectible,
    batch_add_collectibles,
    batch_remove_collectibles,
    apply_speed,
    restore_speed,
    apply_resources,
    apply_health,
    apply_life,
    apply_charge,
    apply_trinket,
    apply_card,
    apply_pill,
    quick_resource_targets,
    quick_coins_plus,
    quick_coins_minus,
    quick_bombs_plus,
    quick_bombs_minus,
    quick_keys_plus,
    quick_keys_minus,
    loadout_save,
    loadout_refresh,
    loadout_diff,
    loadout_apply_items,
    loadout_apply_values,
    loadout_apply_resources,
    loadout_apply_health,
    loadout_apply_charge,
    loadout_apply_trinkets,
    loadout_apply_cards,
    loadout_apply_pills,
    preset_1,
    preset_2,
    preset_3,
    preset_4,
    preset_5,
    preset_6,
    preset_7,
    preset_8,
};

inline constexpr std::size_t kHotkeyPresetSlotCount = 8;

enum class HotkeyPresetType : std::uint8_t {
    none = 0,
    add_collectible,
    remove_collectible,
    spawn_collectible,
    spawn_basic_pickup,
    add_resource,
    teleport_room,
    spawn_enemy,
    apply_loadout_items,
    apply_loadout_values,
    use_active_slot,
    full_charge_active_slot,
    use_pocket_slot,
    drop_pocket_slot,
    drop_trinket_slot,
};

enum class HotkeyPresetOption : std::int32_t {
    room = 0,
    player = 1,
    coins = 0,
    bombs = 1,
    keys = 2,
};

struct HotkeyPreset {
    std::wstring name;
    HotkeyPresetType type = HotkeyPresetType::none;
    std::array<int, 4> values{};
    int option = 0;
    std::wstring text;
};

[[nodiscard]] bool IsPresetAction(HotkeyAction action) noexcept;
[[nodiscard]] std::optional<std::size_t> PresetIndexForAction(
    HotkeyAction action) noexcept;
[[nodiscard]] HotkeyAction PresetActionAt(std::size_t index) noexcept;
[[nodiscard]] const wchar_t* HotkeyPresetTypeLabel(
    HotkeyPresetType type) noexcept;
[[nodiscard]] std::wstring DescribeHotkeyPreset(const HotkeyPreset& preset);
[[nodiscard]] bool ValidateHotkeyPreset(const HotkeyPreset& preset,
                                        std::wstring& error) noexcept;

struct HotkeyBindingInfo {
    HotkeyAction action = HotkeyAction::toggle_portrait;
    std::wstring display_name;
    UINT modifiers = 0;
    UINT virtual_key = 0;
    bool enabled = true;
    bool registered = false;
    DWORD registration_error = ERROR_SUCCESS;
    std::wstring registration_status;
};

class HotkeyManager {
public:
    HotkeyManager();
    HotkeyManager(const HotkeyManager&) = delete;
    HotkeyManager& operator=(const HotkeyManager&) = delete;

    bool Apply(HWND window, bool enabled) noexcept;
    void Shutdown() noexcept;
    [[nodiscard]] std::optional<HotkeyAction> Resolve(WPARAM hotkey_id) const noexcept;
    [[nodiscard]] std::optional<HotkeyAction> Resolve(WPARAM hotkey_id, LPARAM payload) const noexcept;

    [[nodiscard]] std::size_t BindingCount() const noexcept;
    [[nodiscard]] HotkeyBindingInfo BindingAt(std::size_t index) const noexcept;
    [[nodiscard]] std::wstring BindingText(HotkeyAction action) const;
    [[nodiscard]] std::wstring RegistrationSummary() const;
    [[nodiscard]] static std::wstring GetHotkeyString(UINT virtual_key,
                                                      UINT modifiers);
    [[nodiscard]] bool SetBinding(HotkeyAction action, UINT virtual_key,
                                  UINT modifiers, std::wstring& error) noexcept;
    [[nodiscard]] bool SetEnabled(HotkeyAction action, bool enabled) noexcept;
    [[nodiscard]] HotkeyPreset PresetAt(std::size_t index) const;
    [[nodiscard]] std::optional<HotkeyPreset> PresetForAction(
        HotkeyAction action) const;
    [[nodiscard]] bool SetPreset(std::size_t index, HotkeyPreset preset,
                                 std::wstring& error) noexcept;
    [[nodiscard]] bool TryConsumeCooldown(WPARAM hotkey_id,
                                           std::wstring& error) noexcept;
    void RestoreDefaults() noexcept;
    // Clearing parameterized operations is deliberately separate from restoring keys.
    void ClearPresets() noexcept;
    [[nodiscard]] bool LoadConfig(const std::filesystem::path& path) noexcept;
    [[nodiscard]] bool SaveConfig() const noexcept;
    [[nodiscard]] const std::wstring& ConfigLoadWarnings() const noexcept {
        return config_load_warnings_;
    }

private:
    struct HotkeyBinding {
        int id;
        UINT modifiers;
        UINT virtual_key;
        HotkeyAction action;
        const wchar_t* display_name;
        bool enabled;
        bool registered;
        DWORD registration_error;
        std::chrono::milliseconds cooldown;
    };

    void UnregisterBindings() noexcept;
    [[nodiscard]] static std::vector<HotkeyBinding> DefaultBindings();
    [[nodiscard]] static std::array<HotkeyPreset, kHotkeyPresetSlotCount>
        DefaultPresets();
    [[nodiscard]] HotkeyBinding* FindBinding(HotkeyAction action) noexcept;
    [[nodiscard]] const HotkeyBinding* FindBinding(HotkeyAction action) const noexcept;
    [[nodiscard]] static UINT ToWindowsModifiers(UINT modifiers) noexcept;
    [[nodiscard]] static std::wstring ActionKey(HotkeyAction action);
    [[nodiscard]] static std::wstring KeyName(UINT virtual_key);
    [[nodiscard]] static std::wstring RegistrationErrorText(DWORD error);
    [[nodiscard]] std::wstring DisplayName(HotkeyAction action) const;

    HWND window_ = nullptr;
    std::vector<HotkeyBinding> bindings_;
    std::array<HotkeyPreset, kHotkeyPresetSlotCount> presets_{};
    std::filesystem::path config_path_;
    std::wstring config_load_warnings_;
    std::vector<std::chrono::steady_clock::time_point> last_triggered_;
};

} // namespace isaac_lens::controller
