#pragma once

#include <Windows.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace isaac_lens::controller {

class HotkeyManager;

struct HotkeyCatalogEntry {
    std::wstring label;
    std::wstring detail;
    std::array<int, 4> values{};
};

// Small modeless settings window for recording the built-in action catalog.
// It deliberately lives outside the main page so the existing settings layout
// remains stable while still providing a discoverable customization surface.
class HotkeySettingsDialog {
public:
    HotkeySettingsDialog() = default;
    HotkeySettingsDialog(const HotkeySettingsDialog&) = delete;
    HotkeySettingsDialog& operator=(const HotkeySettingsDialog&) = delete;

    bool Show(HWND owner, HotkeyManager* manager, std::function<void()> on_closed,
              std::function<std::vector<std::wstring>()> loadout_files = {},
              std::function<std::vector<HotkeyCatalogEntry>(int)> catalog_entries = {});
    void Close() noexcept;
    [[nodiscard]] bool IsOpen() const noexcept { return window_ != nullptr; }
    [[nodiscard]] bool IsRecording() const noexcept { return recording_; }
    // The controller message loop forwards key messages here while recording,
    // even when a child list/button currently owns keyboard focus.
    bool HandleKeyMessage(UINT message, WPARAM virtual_key);
    // Call after the recording path and before the main window's shortcuts.
    bool HandleDialogMessage(MSG& message) noexcept;

private:
    enum ControlId : int {
        list = 1,
        record = 2,
        restore = 3,
        close = 4,
        status = 5,
        toggle_enabled = 6,
        preset_name = 7,
        preset_type = 8,
        preset_option = 9,
        preset_value_1 = 10,
        preset_value_2 = 11,
        preset_value_3 = 12,
        preset_value_4 = 13,
        preset_loadout = 14,
        preset_save = 15,
        preset_catalog = 16,
        clear_presets = 17,
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message,
                                       WPARAM w_param, LPARAM l_param);
    LRESULT HandleMessage(HWND window, UINT message, WPARAM w_param,
                          LPARAM l_param);
    void CreateControls(HWND window);
    void ApplyFont();
    void RefreshList();
    void UpdateSelectionStatus();
    void UpdatePresetEditor();
    void UpdatePresetFields(bool load_values);
    void RefreshCatalogSelector(int preset_type, const std::array<int, 4>& values,
                                bool load_values);
    void ApplyCatalogSelection();
    void SavePreset();
    void BeginRecording();
    void Finish(bool restore_defaults);
    void CloseFromWindow();

    HWND window_ = nullptr;
    HWND owner_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    HWND help_ = nullptr;
    HWND action_header_ = nullptr;
    HWND binding_header_ = nullptr;
    HWND state_header_ = nullptr;
    HWND list_ = nullptr;
    HWND record_ = nullptr;
    HWND restore_ = nullptr;
    HWND clear_presets_ = nullptr;
    HWND close_ = nullptr;
    HWND toggle_enabled_ = nullptr;
    HWND status_ = nullptr;
    HWND preset_group_ = nullptr;
    HWND preset_name_label_ = nullptr;
    HWND preset_name_ = nullptr;
    HWND preset_type_label_ = nullptr;
    HWND preset_type_ = nullptr;
    HWND preset_option_label_ = nullptr;
    HWND preset_option_ = nullptr;
    HWND preset_catalog_label_ = nullptr;
    HWND preset_catalog_ = nullptr;
    HWND preset_loadout_label_ = nullptr;
    HWND preset_loadout_ = nullptr;
    std::array<HWND, 4> preset_value_labels_{};
    std::array<HWND, 4> preset_values_{};
    HWND preset_save_ = nullptr;
    HWND preset_help_ = nullptr;
    HotkeyManager* manager_ = nullptr;
    std::function<void()> on_closed_;
    std::function<std::vector<std::wstring>()> loadout_files_;
    std::function<std::vector<HotkeyCatalogEntry>(int)> catalog_entries_loader_;
    std::vector<HotkeyCatalogEntry> catalog_entries_;
    int selected_index_ = 0;
    bool recording_ = false;
    bool catalog_syncing_ = false;
    bool list_valid_ = false;
};

} // namespace isaac_lens::controller
