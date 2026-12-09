#include "hotkey_manager.h"

#include <algorithm>
#include <array>
#include <cwctype>
#include <cwchar>
#include <string_view>
#include <utility>
#include "hotkey_config_rules.h"
#include "win32_utils.h"

namespace isaac_lens::controller {
namespace {

constexpr UINT kModifierCtrl = 0x0001;
constexpr UINT kModifierShift = 0x0002;
constexpr UINT kModifierAlt = 0x0004;
constexpr UINT kModifierWin = 0x0008;

bool ContainsControlCharacter(std::wstring_view value) noexcept {
    return std::any_of(value.begin(), value.end(), [](wchar_t character) {
        return character < L' ';
    });
}

bool IsValidPresetName(std::wstring_view value) noexcept {
    return !value.empty() && value.size() <= 32 && !ContainsControlCharacter(value) &&
        std::any_of(value.begin(), value.end(), [](wchar_t character) {
            return !std::iswspace(character);
        });
}

bool IsSafeLoadoutFile(std::wstring_view value) noexcept {
    if (value.empty() || value.size() > 128 || ContainsControlCharacter(value) ||
        value.find(L"..") != std::wstring_view::npos ||
        value.find_first_of(L"\\/:*?\"<>|") != std::wstring_view::npos ||
        value.front() == L' ' || value.back() == L' ' || value.back() == L'.') return false;
    const auto dot = value.rfind(L'.');
    if (dot == std::wstring_view::npos) return false;
    std::wstring extension(value.substr(dot));
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return extension == L".json";
}

const wchar_t* ResourceLabel(int option) noexcept {
    switch (option) {
    case static_cast<int>(HotkeyPresetOption::coins): return L"硬币";
    case static_cast<int>(HotkeyPresetOption::bombs): return L"炸弹";
    case static_cast<int>(HotkeyPresetOption::keys): return L"钥匙";
    default: return L"未知资源";
    }
}

} // namespace

bool IsPresetAction(HotkeyAction action) noexcept {
    return action >= HotkeyAction::preset_1 && action <= HotkeyAction::preset_8;
}

std::optional<std::size_t> PresetIndexForAction(HotkeyAction action) noexcept {
    if (!IsPresetAction(action)) return std::nullopt;
    return static_cast<std::size_t>(static_cast<int>(action) -
                                    static_cast<int>(HotkeyAction::preset_1));
}

HotkeyAction PresetActionAt(std::size_t index) noexcept {
    if (index >= kHotkeyPresetSlotCount) return HotkeyAction::preset_1;
    return static_cast<HotkeyAction>(static_cast<int>(HotkeyAction::preset_1) +
                                     static_cast<int>(index));
}

const wchar_t* HotkeyPresetTypeLabel(HotkeyPresetType type) noexcept {
    switch (type) {
    case HotkeyPresetType::none: return L"未配置";
    case HotkeyPresetType::add_collectible: return L"添加指定道具";
    case HotkeyPresetType::remove_collectible: return L"删除指定道具";
    case HotkeyPresetType::spawn_collectible: return L"生成指定道具底座";
    case HotkeyPresetType::spawn_basic_pickup: return L"生成指定基础掉落";
    case HotkeyPresetType::add_resource: return L"增加指定资源";
    case HotkeyPresetType::teleport_room: return L"传送到指定房间";
    case HotkeyPresetType::spawn_enemy: return L"生成指定怪物";
    case HotkeyPresetType::apply_loadout_items: return L"应用指定配装道具";
    case HotkeyPresetType::apply_loadout_values: return L"应用指定配装属性";
    case HotkeyPresetType::use_active_slot: return L"使用指定主动槽";
    case HotkeyPresetType::full_charge_active_slot: return L"充满指定主动槽";
    case HotkeyPresetType::use_pocket_slot: return L"使用指定口袋槽";
    case HotkeyPresetType::drop_pocket_slot: return L"丢弃指定口袋槽";
    case HotkeyPresetType::drop_trinket_slot: return L"丢弃指定饰品槽";
    }
    return L"未配置";
}

std::wstring DescribeHotkeyPreset(const HotkeyPreset& preset) {
    switch (preset.type) {
    case HotkeyPresetType::none:
        return L"请选择固定动作并填写参数。";
    case HotkeyPresetType::add_collectible:
    case HotkeyPresetType::remove_collectible:
        return L"道具 #" + std::to_wstring(preset.values[0]) + L" × " +
            std::to_wstring(preset.values[1]);
    case HotkeyPresetType::spawn_collectible:
        return L"底座道具 #" + std::to_wstring(preset.values[0]) + L" × " +
            std::to_wstring(preset.values[1]);
    case HotkeyPresetType::spawn_basic_pickup:
        return std::wstring(preset.option == static_cast<int>(HotkeyPresetOption::player)
            ? L"玩家脚边 · " : L"玩家右侧 · ") + L"5." +
            std::to_wstring(preset.values[0]) + L"." +
            std::to_wstring(preset.values[1]) + L" × " +
            std::to_wstring(preset.values[2]);
    case HotkeyPresetType::add_resource:
        return std::wstring(ResourceLabel(preset.option)) + L" +" +
            std::to_wstring(preset.values[0]);
    case HotkeyPresetType::teleport_room:
        return L"房间 #" + std::to_wstring(preset.values[0]);
    case HotkeyPresetType::spawn_enemy:
        return L"实体 " + std::to_wstring(preset.values[0]) + L"," +
            std::to_wstring(preset.values[1]) + L"," +
            std::to_wstring(preset.values[2]) + L" × " +
            std::to_wstring(preset.values[3]);
    case HotkeyPresetType::apply_loadout_items:
    case HotkeyPresetType::apply_loadout_values:
        return L"快照 " + preset.text;
    case HotkeyPresetType::use_active_slot:
        return L"使用主动道具槽 " + std::to_wstring(preset.values[0]);
    case HotkeyPresetType::full_charge_active_slot:
        return L"充满主动道具槽 " + std::to_wstring(preset.values[0]);
    case HotkeyPresetType::use_pocket_slot:
        return L"使用口袋槽 " + std::to_wstring(preset.values[0]);
    case HotkeyPresetType::drop_pocket_slot:
        return L"丢弃口袋槽 " + std::to_wstring(preset.values[0]);
    case HotkeyPresetType::drop_trinket_slot:
        return L"丢弃饰品槽 " + std::to_wstring(preset.values[0]);
    }
    return L"参数不可识别";
}

bool ValidateHotkeyPreset(const HotkeyPreset& preset,
                          std::wstring& error) noexcept {
    if (!IsValidPresetName(preset.name)) {
        error = L"预设名称需为 1–32 个可见字符。";
        return false;
    }
    switch (preset.type) {
    case HotkeyPresetType::none:
        error = L"请选择一个固定动作。";
        return false;
    case HotkeyPresetType::add_collectible:
    case HotkeyPresetType::remove_collectible:
        if (preset.values[0] < 1 || preset.values[0] > 732 ||
            preset.values[1] < 1 || preset.values[1] > 64) {
            error = L"道具 ID 需为 1–732，数量需为 1–64。";
            return false;
        }
        break;
    case HotkeyPresetType::spawn_collectible:
        if (preset.values[0] < 1 || preset.values[0] > 732 ||
            preset.values[1] < 1 || preset.values[1] > 16) {
            error = L"道具 ID 需为 1–732，底座数量需为 1–16。";
            return false;
        }
        break;
    case HotkeyPresetType::spawn_basic_pickup:
        if (preset.values[0] < 1 || preset.values[0] > 1000 ||
            preset.values[1] < 0 || preset.values[1] > 10000 ||
            preset.values[2] < 1 || preset.values[2] > 16 ||
            (preset.option != static_cast<int>(HotkeyPresetOption::room) &&
             preset.option != static_cast<int>(HotkeyPresetOption::player))) {
            error = L"基础掉落参数无效；数量需为 1–16。";
            return false;
        }
        break;
    case HotkeyPresetType::add_resource:
        if (preset.values[0] < 1 || preset.values[0] > 999 ||
            preset.option < static_cast<int>(HotkeyPresetOption::coins) ||
            preset.option > static_cast<int>(HotkeyPresetOption::keys)) {
            error = L"资源增量需为 1–999，并选择硬币、炸弹或钥匙。";
            return false;
        }
        break;
    case HotkeyPresetType::teleport_room:
        if (preset.values[0] < -20 || preset.values[0] > 168) {
            error = L"房间号需为 -20–168。";
            return false;
        }
        break;
    case HotkeyPresetType::spawn_enemy:
        if (preset.values[0] < 1 || preset.values[0] > 1000 ||
            preset.values[1] < 0 || preset.values[1] > 1000 ||
            preset.values[2] < 0 || preset.values[2] > 10000 ||
            preset.values[3] < 1 || preset.values[3] > 16) {
            error = L"怪物参数无效；类型至少为 1，数量需为 1–16。";
            return false;
        }
        break;
    case HotkeyPresetType::apply_loadout_items:
    case HotkeyPresetType::apply_loadout_values:
        if (!IsSafeLoadoutFile(preset.text)) {
            error = L"请选择有效的本地配装 JSON。";
            return false;
        }
        break;
    case HotkeyPresetType::use_active_slot:
    case HotkeyPresetType::full_charge_active_slot:
        if (preset.values[0] < 1 || preset.values[0] > 3) {
            error = L"主动道具槽位需为 1–3。";
            return false;
        }
        break;
    case HotkeyPresetType::use_pocket_slot:
    case HotkeyPresetType::drop_pocket_slot:
        if (preset.values[0] < 1 || preset.values[0] > 2) {
            error = L"口袋槽位需为 1–2。";
            return false;
        }
        break;
    case HotkeyPresetType::drop_trinket_slot:
        if (preset.values[0] < 1 || preset.values[0] > 2) {
            error = L"饰品槽位需为 1–2。";
            return false;
        }
        break;
    default:
        error = L"快捷操作类型无法识别，请重新选择动作并保存。";
        return false;
    }
    error.clear();
    return true;
}

std::vector<HotkeyManager::HotkeyBinding> HotkeyManager::DefaultBindings() {
    const auto binding = [](int id, UINT modifiers, UINT virtual_key,
                            HotkeyAction action, const wchar_t* display_name,
                            bool enabled, int cooldown_ms) {
        return HotkeyBinding{id, modifiers, virtual_key, action, display_name,
                             enabled, false, ERROR_SUCCESS,
                             std::chrono::milliseconds(cooldown_ms)};
    };
    return {
        binding(1, kModifierCtrl | kModifierAlt, 'L', HotkeyAction::toggle_portrait,
                L"切换竖版布局", true, 250),
        binding(2, kModifierCtrl | kModifierAlt, 'F', HotkeyAction::focus_search,
                L"聚焦搜索", true, 250),
        binding(3, kModifierCtrl | kModifierAlt, 'G', HotkeyAction::toggle_god_mode,
                L"临时无敌", true, 600),
        binding(4, kModifierCtrl | kModifierAlt, 'R', HotkeyAction::previous_room,
                L"返回上一房间", true, 800),
        // A small set of practical defaults keeps the feature discoverable.
        // The remaining actions are intentionally unbound until the user records them.
        binding(5, kModifierCtrl | kModifierAlt, 'K', HotkeyAction::clear_room,
                L"清空当前房间", true, 800),
        binding(6, kModifierCtrl | kModifierAlt, 'O', HotkeyAction::open_doors,
                L"打开房间门", true, 600),
        binding(7, kModifierCtrl | kModifierAlt, 'Y', HotkeyAction::reroll_room,
                L"重随当前房间", true, 800),
        binding(8, kModifierCtrl | kModifierAlt, 'N', HotkeyAction::reset_room,
                L"重置当前房间", true, 800),
        binding(9, kModifierCtrl | kModifierShift, 'V', HotkeyAction::apply_speed,
                L"应用移动速度", true, 500),
        binding(10, kModifierCtrl | kModifierShift, 'C', HotkeyAction::apply_resources,
                L"应用资源修改", true, 500),
        binding(11, kModifierCtrl | kModifierShift, 'H', HotkeyAction::apply_health,
                L"应用生命修改", true, 500),
        binding(12, kModifierCtrl | kModifierAlt, 'A', HotkeyAction::loadout_apply_items,
                L"配装应用道具", true, 900),
        binding(13, kModifierCtrl | kModifierAlt, 'Z', HotkeyAction::loadout_apply_values,
                L"配装应用属性", true, 900),
        binding(14, 0, 0, HotkeyAction::teleport_room,
                L"传送到目标房间", false, 900),
        binding(15, 0, 0, HotkeyAction::spawn_enemy,
                L"生成怪物", false, 700),
        binding(16, 0, 0, HotkeyAction::spawn_basic_pickup,
                L"生成基础掉落", false, 700),
        binding(17, 0, 0, HotkeyAction::spawn_collectible,
                L"生成道具", false, 700),
        binding(18, 0, 0, HotkeyAction::restore_speed,
                L"恢复移动速度", false, 500),
        binding(19, 0, 0, HotkeyAction::apply_life,
                L"应用额外生命", false, 500),
        binding(20, 0, 0, HotkeyAction::apply_charge,
                L"应用主动充能", false, 500),
        binding(21, 0, 0, HotkeyAction::apply_trinket,
                L"应用饰品", false, 700),
        binding(22, 0, 0, HotkeyAction::apply_card,
                L"应用卡牌", false, 700),
        binding(23, 0, 0, HotkeyAction::apply_pill,
                L"应用胶囊", false, 700),
        binding(24, 0, 0, HotkeyAction::quick_resource_targets,
                L"应用快捷资源", false, 500),
        binding(25, 0, 0, HotkeyAction::loadout_save,
                L"保存当前配装", false, 700),
        binding(26, 0, 0, HotkeyAction::loadout_refresh,
                L"刷新配装列表", false, 400),
        binding(27, 0, 0, HotkeyAction::loadout_diff,
                L"预览配装差异", false, 500),
        binding(28, 0, 0, HotkeyAction::loadout_apply_resources,
                L"配装应用资源", false, 900),
        binding(29, 0, 0, HotkeyAction::loadout_apply_health,
                L"配装应用生命", false, 900),
        binding(30, 0, 0, HotkeyAction::loadout_apply_charge,
                L"配装应用充能", false, 900),
        binding(31, 0, 0, HotkeyAction::loadout_apply_trinkets,
                L"配装应用饰品", false, 900),
        binding(32, 0, 0, HotkeyAction::loadout_apply_cards,
                L"配装应用卡牌", false, 900),
        binding(33, 0, 0, HotkeyAction::loadout_apply_pills,
                L"配装应用胶囊", false, 900),
        binding(34, 0, 0, HotkeyAction::add_collectible,
                L"添加选中道具", false, 700),
        binding(35, 0, 0, HotkeyAction::remove_collectible,
                L"删除选中道具", false, 700),
        binding(36, 0, 0, HotkeyAction::batch_add_collectibles,
                L"批量添加道具", false, 900),
        binding(37, 0, 0, HotkeyAction::batch_remove_collectibles,
                L"批量删除道具", false, 900),
        binding(38, 0, 0, HotkeyAction::quick_coins_plus,
                L"硬币加一", false, 400),
        binding(39, 0, 0, HotkeyAction::quick_coins_minus,
                L"硬币减一", false, 400),
        binding(40, 0, 0, HotkeyAction::quick_bombs_plus,
                L"炸弹加一", false, 400),
        binding(41, 0, 0, HotkeyAction::quick_bombs_minus,
                L"炸弹减一", false, 400),
        binding(42, 0, 0, HotkeyAction::quick_keys_plus,
                L"钥匙加一", false, 400),
        binding(43, 0, 0, HotkeyAction::quick_keys_minus,
                L"钥匙减一", false, 400),
        binding(44, 0, 0, HotkeyAction::preset_1,
                L"快捷操作 1", false, 800),
        binding(45, 0, 0, HotkeyAction::preset_2,
                L"快捷操作 2", false, 800),
        binding(46, 0, 0, HotkeyAction::preset_3,
                L"快捷操作 3", false, 800),
        binding(47, 0, 0, HotkeyAction::preset_4,
                L"快捷操作 4", false, 800),
        binding(48, 0, 0, HotkeyAction::preset_5,
                L"快捷操作 5", false, 800),
        binding(49, 0, 0, HotkeyAction::preset_6,
                L"快捷操作 6", false, 800),
        binding(50, 0, 0, HotkeyAction::preset_7,
                L"快捷操作 7", false, 800),
        binding(51, 0, 0, HotkeyAction::preset_8,
                L"快捷操作 8", false, 800),
    };
}

std::array<HotkeyPreset, kHotkeyPresetSlotCount>
HotkeyManager::DefaultPresets() {
    std::array<HotkeyPreset, kHotkeyPresetSlotCount> result{};
    for (std::size_t index = 0; index < result.size(); ++index) {
        result[index].name = L"快捷操作 " + std::to_wstring(index + 1);
    }
    return result;
}

namespace {

const wchar_t* SectionName() noexcept { return L"hotkeys"; }

std::wstring PresetSectionName(std::size_t index) {
    return L"preset_" + std::to_wstring(index + 1);
}

std::optional<std::wstring> ReadProfileField(const std::filesystem::path& path,
    const std::wstring& section, const wchar_t* key, bool& complete) {
    constexpr wchar_t missing[] = L"{isaac_lens_absent_field_55}";
    std::array<wchar_t, 260> buffer{};
    const DWORD length = GetPrivateProfileStringW(section.c_str(), key, missing,
        buffer.data(), static_cast<DWORD>(buffer.size()), path.c_str());
    if (length >= buffer.size() - 1) complete = false;
    if (std::wstring_view(buffer.data(), length) == missing) return std::nullopt;
    return std::wstring(buffer.data(), length);
}

struct TemporaryProfile final {
    const wchar_t* name;
    bool published = false;
    ~TemporaryProfile() { if (!published) DeleteFileW(name); }
};

} // namespace

HotkeyManager::HotkeyManager()
    : bindings_(DefaultBindings()),
      presets_(DefaultPresets()),
      last_triggered_(bindings_.size()) {}

bool HotkeyManager::Apply(HWND window, bool enabled) noexcept {
    if (window_ != window) {
        Shutdown();
        window_ = window;
    }

    UnregisterBindings();
    if (!enabled) return true;
    if (window_ == nullptr) return false;

    std::size_t enabled_count = 0;
    std::size_t registered = 0;
    for (HotkeyBinding& binding : bindings_) {
        if (!binding.enabled) continue;
        ++enabled_count;
        if (const auto index = PresetIndexForAction(binding.action)) {
            std::wstring error;
            if (!ValidateHotkeyPreset(presets_[*index], error)) {
                binding.registration_error = ERROR_INVALID_DATA;
                binding.registered = false;
                continue;
            }
        }
        if (RegisterHotKey(window_, binding.id, ToWindowsModifiers(binding.modifiers),
                           binding.virtual_key) == FALSE) {
            binding.registration_error = GetLastError();
            binding.registered = false;
            continue;
        }
        binding.registration_error = ERROR_SUCCESS;
        binding.registered = true;
        ++registered;
    }
    return registered == enabled_count;
}

void HotkeyManager::Shutdown() noexcept {
    UnregisterBindings();
    window_ = nullptr;
}

std::optional<HotkeyAction> HotkeyManager::Resolve(WPARAM hotkey_id) const noexcept {
    for (const HotkeyBinding& binding : bindings_) {
        if (hotkey_id == static_cast<WPARAM>(binding.id) && binding.enabled &&
            binding.registered) {
            return binding.action;
        }
    }
    return std::nullopt;
}

std::optional<HotkeyAction> HotkeyManager::Resolve(WPARAM hotkey_id, LPARAM payload) const noexcept {
    for (const auto& binding : bindings_) {
        if (hotkey_id == static_cast<WPARAM>(binding.id) && binding.enabled && binding.registered &&
            hotkey_config::MatchesMessage(binding.virtual_key, binding.modifiers, payload))
            return binding.action;
    }
    return std::nullopt;
}

std::size_t HotkeyManager::BindingCount() const noexcept {
    return bindings_.size();
}

HotkeyBindingInfo HotkeyManager::BindingAt(std::size_t index) const noexcept {
    if (index >= bindings_.size()) return {};
    const HotkeyBinding& binding = bindings_[index];
    const std::wstring status = binding.registered ? L"已注册" :
        (binding.enabled
            ? (binding.registration_error == ERROR_SUCCESS
                ? L"待注册" : RegistrationErrorText(binding.registration_error))
            : (binding.virtual_key == 0 ? L"未绑定" : L"已关闭"));
    return {binding.action, DisplayName(binding.action), binding.modifiers,
            binding.virtual_key, binding.enabled, binding.registered,
            binding.registration_error, status};
}

std::wstring HotkeyManager::BindingText(HotkeyAction action) const {
    const HotkeyBinding* binding = FindBinding(action);
    if (binding == nullptr) return L"未设置";
    const std::wstring key = GetHotkeyString(binding->virtual_key, binding->modifiers);
    if (binding->virtual_key == 0) return L"未设置";
    if (!binding->enabled) return key + L"（已关闭）";
    if (!binding->registered && binding->registration_error != ERROR_SUCCESS) {
        return key + L"（" + RegistrationErrorText(binding->registration_error) + L"）";
    }
    return key;
}

std::wstring HotkeyManager::RegistrationSummary() const {
    std::wstring result;
    for (const HotkeyBinding& binding : bindings_) {
        if (!binding.enabled || binding.registered ||
            binding.registration_error == ERROR_SUCCESS) continue;
        if (!result.empty()) result += L"；";
        result += DisplayName(binding.action) + L"：" +
            RegistrationErrorText(binding.registration_error);
    }
    return result;
}

bool HotkeyManager::SetBinding(HotkeyAction action, UINT virtual_key,
                               UINT modifiers, std::wstring& error) noexcept {
    if (const auto index = PresetIndexForAction(action)) {
        if (!ValidateHotkeyPreset(presets_[*index], error)) return false;
    }
    if (virtual_key == 0 || virtual_key > 255 ||
        virtual_key == VK_CONTROL || virtual_key == VK_SHIFT ||
        virtual_key == VK_MENU || virtual_key == VK_LWIN || virtual_key == VK_RWIN ||
        virtual_key == VK_LCONTROL || virtual_key == VK_RCONTROL ||
        virtual_key == VK_LSHIFT || virtual_key == VK_RSHIFT ||
        virtual_key == VK_LMENU || virtual_key == VK_RMENU) {
        error = L"请选择一个主按键，不能只使用修饰键。";
        return false;
    }
    if ((modifiers & ~(kModifierCtrl | kModifierShift | kModifierAlt | kModifierWin)) != 0) {
        error = L"快捷键修饰键无效。";
        return false;
    }

    const HotkeyBinding* existing = nullptr;
    for (const HotkeyBinding& binding : bindings_) {
        if (binding.action != action && binding.enabled &&
            binding.virtual_key == virtual_key && binding.modifiers == modifiers) {
            existing = &binding;
            break;
        }
    }
    if (existing != nullptr) {
        error = L"与“" + DisplayName(existing->action) + L"”冲突，请换一个组合。";
        return false;
    }

    HotkeyBinding* binding = FindBinding(action);
    if (binding == nullptr) {
        error = L"找不到要修改的快捷键。";
        return false;
    }
    // A changed key must not continue resolving an old queued WM_HOTKEY by
    // the same action ID before the next Apply registers the new combination.
    if (binding->registered && (binding->virtual_key != virtual_key || binding->modifiers != modifiers)) {
        if (window_ != nullptr) UnregisterHotKey(window_, binding->id);
        binding->registered = false;
    }
    binding->virtual_key = virtual_key;
    binding->modifiers = modifiers;
    binding->enabled = true;
    binding->registration_error = ERROR_SUCCESS;
    error.clear();
    return true;
}

bool HotkeyManager::SetEnabled(HotkeyAction action, bool enabled) noexcept {
    HotkeyBinding* binding = FindBinding(action);
    if (binding == nullptr) return false;
    if (enabled && binding->virtual_key == 0) return false;
    if (enabled) {
        if (const auto index = PresetIndexForAction(action)) {
            std::wstring error;
            if (!ValidateHotkeyPreset(presets_[*index], error)) return false;
        }
        for (const HotkeyBinding& other : bindings_) {
            if (other.action != action && other.enabled &&
                other.virtual_key == binding->virtual_key && other.modifiers == binding->modifiers)
                return false;
        }
    }
    if (binding->enabled == enabled) return true;
    if (!enabled && binding->registered && window_ != nullptr) {
        UnregisterHotKey(window_, binding->id);
        binding->registered = false;
    }
    binding->enabled = enabled;
    binding->registration_error = ERROR_SUCCESS;
    return true;
}

HotkeyPreset HotkeyManager::PresetAt(std::size_t index) const {
    if (index >= presets_.size()) return {};
    return presets_[index];
}

std::optional<HotkeyPreset> HotkeyManager::PresetForAction(
    HotkeyAction action) const {
    const auto index = PresetIndexForAction(action);
    if (!index || *index >= presets_.size()) return std::nullopt;
    return presets_[*index];
}

bool HotkeyManager::SetPreset(std::size_t index, HotkeyPreset preset,
                              std::wstring& error) noexcept {
    if (index >= presets_.size()) {
        error = L"快捷操作槽不存在。";
        return false;
    }
    if (preset.type == HotkeyPresetType::none) {
        if (!IsValidPresetName(preset.name)) {
            error = L"预设名称需为 1–32 个可见字符。";
            return false;
        }
        preset.values = {};
        preset.option = 0;
        preset.text.clear();
    } else if (!ValidateHotkeyPreset(preset, error)) {
        return false;
    }
    if (auto* binding = FindBinding(PresetActionAt(index))) {
        if (binding->registered && window_ != nullptr) UnregisterHotKey(window_, binding->id);
        binding->registered = false;
        if (preset.type == HotkeyPresetType::none) binding->enabled = false;
    }
    presets_[index] = std::move(preset);
    error.clear();
    return true;
}

bool HotkeyManager::TryConsumeCooldown(WPARAM hotkey_id,
                                       std::wstring& error) noexcept {
    const auto it = std::find_if(bindings_.begin(), bindings_.end(),
        [hotkey_id](const HotkeyBinding& binding) {
            return hotkey_id == static_cast<WPARAM>(binding.id);
        });
    if (it == bindings_.end()) {
        error = L"快捷键不存在。";
        return false;
    }
    if (!it->enabled || !it->registered) {
        error = L"此快捷键未启用或未注册。";
        return false;
    }
    if (last_triggered_.size() != bindings_.size()) {
        last_triggered_.assign(bindings_.size(), std::chrono::steady_clock::time_point{});
    }
    const std::size_t index = static_cast<std::size_t>(it - bindings_.begin());
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = now - last_triggered_[index];
    if (last_triggered_[index].time_since_epoch().count() != 0 &&
        elapsed < it->cooldown) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            it->cooldown - elapsed).count();
        error = DisplayName(it->action) + L"正在冷却，请等待 " +
            std::to_wstring((std::max)(1LL, remaining)) + L" ms。";
        return false;
    }
    last_triggered_[index] = now;
    return true;
}

void HotkeyManager::RestoreDefaults() noexcept {
    const bool was_bound = window_ != nullptr;
    if (was_bound) UnregisterBindings();
    bindings_ = DefaultBindings();
    last_triggered_.assign(bindings_.size(), std::chrono::steady_clock::time_point{});
}

void HotkeyManager::ClearPresets() noexcept {
    presets_ = DefaultPresets();
    for (HotkeyBinding& binding : bindings_) {
        if (IsPresetAction(binding.action)) {
            if (binding.registered && window_ != nullptr)
                UnregisterHotKey(window_, binding.id);
            binding.enabled = false;
            binding.registered = false;
            binding.registration_error = ERROR_SUCCESS;
        }
    }
}

bool HotkeyManager::LoadConfig(const std::filesystem::path& input_path) noexcept try {
    config_load_warnings_.clear();
    if (input_path.empty()) return false;
    std::error_code path_error;
    const auto path = std::filesystem::absolute(input_path, path_error);
    if (path_error) {
        config_load_warnings_ = L"快捷键配置路径无法解析，当前设置未更改。"; return false;
    }

    // A missing file is a valid first-run state. Defaults remain active.
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
            config_path_ = path; return true;
        }
        config_load_warnings_ = L"快捷键配置无法读取，未覆盖当前设置。";
        return false;
    }
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        config_load_warnings_ = L"快捷键配置路径是目录，当前设置未更改。"; return false;
    }
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE |
        FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        config_load_warnings_ = L"快捷键配置无法打开，当前设置未更改。"; return false;
    }
    LARGE_INTEGER file_size{};
    const bool bounded = GetFileSizeEx(file, &file_size) != FALSE && file_size.QuadPart >= 0 &&
        file_size.QuadPart <= hotkey_config::kMaximumFileBytes;
    CloseHandle(file);
    if (!bounded) {
        config_load_warnings_ = L"快捷键配置大小不可读或超过 128 KiB，当前设置未更改。"; return false;
    }
    // A deliberately empty first-run file has no overrides; preserve live
    // settings and registrations rather than resetting them to defaults.
    if (file_size.QuadPart == 0) { config_path_ = path; return true; }
    // Reject files with no recognizable configuration sections instead of
    // silently replacing a user's live bindings with first-run defaults.
    std::array<wchar_t, 32768> sections{};
    const DWORD size = GetPrivateProfileSectionNamesW(sections.data(),
        static_cast<DWORD>(sections.size()), path.c_str());
    if (size == 0 || size >= sections.size() - 2) {
        config_load_warnings_ = L"快捷键配置未包含完整设置段，当前设置未更改。"; return false;
    }
    bool known = false;
    for (const wchar_t* section = sections.data(); *section != L'\0'; section += std::wcslen(section) + 1)
        known = known || _wcsicmp(section, SectionName()) == 0 || _wcsicmp(section, L"meta") == 0 ||
            (_wcsnicmp(section, L"preset_", 7) == 0 && std::wcslen(section) == 8 && section[7] >= L'1' && section[7] <= L'8');
    if (!known) {
        config_load_warnings_ = L"快捷键配置未包含可识别的设置，当前设置未更改。"; return false;
    }
    bool version_complete = true;
    const auto version_field = ReadProfileField(path, L"meta", L"version", version_complete);
    int version = 0;
    if (!version_complete || (version_field && (!hotkey_config::Integer(*version_field, version) || version < 1 || version > 3))) {
        config_load_warnings_ = L"快捷键配置格式版本无效或来自较新的格式，当前设置未更改。"; return false;
    }

    // Parse every configured key and enabled flag before checking conflicts.
    // Comparing against another action's not-yet-loaded default would discard
    // legitimate reassignments and swaps on the next launch.
    auto loaded_bindings = DefaultBindings();
    auto loaded_presets = DefaultPresets();
    const auto warn = [&](const std::wstring& text) {
        if (!config_load_warnings_.empty()) config_load_warnings_ += L"\r\n";
        config_load_warnings_ += text;
    };
    for (HotkeyBinding& binding : loaded_bindings) {
        bool complete = true;
        const auto value = ReadProfileField(path, SectionName(), ActionKey(binding.action).c_str(), complete);
        if (!value) continue;
        hotkey_config::BindingFields parsed;
        if (!complete || !hotkey_config::ParseBinding(*value, binding.enabled, parsed)) {
            warn(std::wstring(binding.display_name) + L"：配置按键无效，保留默认按键。");
            continue;
        }
        binding.modifiers = parsed.modifiers;
        binding.virtual_key = parsed.key;
        binding.enabled = parsed.enabled;
    }
    std::vector<bool> conflicting(loaded_bindings.size(), false);
    for (std::size_t first = 0; first < loaded_bindings.size(); ++first) {
        const auto& one = loaded_bindings[first];
        if (!one.enabled || one.virtual_key == 0) continue;
        for (std::size_t second = first + 1; second < loaded_bindings.size(); ++second) {
            const auto& other = loaded_bindings[second];
            if (other.enabled && other.virtual_key == one.virtual_key && other.modifiers == one.modifiers) {
                conflicting[first] = conflicting[second] = true;
            }
        }
    }
    for (std::size_t index = 0; index < loaded_bindings.size(); ++index) {
        if (!conflicting[index]) continue;
        auto& binding = loaded_bindings[index];
        binding.enabled = false;
        warn(std::wstring(binding.display_name) + L"：配置与其他动作重复，已暂停此绑定，请重新录制。");
    }
    for (std::size_t index = 0; index < loaded_presets.size(); ++index) {
        const std::wstring section = PresetSectionName(index);
        hotkey_config::PresetFields fields;
        fields.name = ReadProfileField(path, section, L"name", fields.complete_read);
        fields.type = ReadProfileField(path, section, L"type", fields.complete_read);
        fields.option = ReadProfileField(path, section, L"option", fields.complete_read);
        for (std::size_t value_index = 0; value_index < fields.values.size(); ++value_index) {
            const std::wstring key = L"value_" + std::to_wstring(value_index + 1);
            fields.values[value_index] = ReadProfileField(path, section, key.c_str(), fields.complete_read);
        }
        fields.text = ReadProfileField(path, section, L"text", fields.complete_read);
        HotkeyPreset candidate;
        std::wstring error;
        if (hotkey_config::ParsePreset(fields, loaded_presets[index], candidate, error))
            loaded_presets[index] = std::move(candidate);
        else warn(L"快捷操作 " + std::to_wstring(index + 1) + L"：参数无效，未启用。" + error);
    }
    for (std::size_t index = 0; index < loaded_presets.size(); ++index) {
        std::wstring error;
        if (!ValidateHotkeyPreset(loaded_presets[index], error)) {
            for (auto& binding : loaded_bindings)
                if (binding.action == PresetActionAt(index)) binding.enabled = false;
        }
    }
    // Allocate all commit state before suspending live registrations.
    auto loaded_path = path;
    std::vector<std::chrono::steady_clock::time_point> loaded_cooldowns(loaded_bindings.size());
    UnregisterBindings();
    bindings_ = std::move(loaded_bindings);
    presets_ = std::move(loaded_presets);
    config_path_.swap(loaded_path);
    last_triggered_.swap(loaded_cooldowns);
    return true;
} catch (...) {
    return false;
}

bool HotkeyManager::SaveConfig() const noexcept try {
    if (config_path_.empty()) return false;
    const std::filesystem::path parent = config_path_.parent_path().empty()
        ? std::filesystem::current_path() : config_path_.parent_path();
    wchar_t temporary_name[MAX_PATH]{};
    if (GetTempFileNameW(parent.c_str(), L"isl", 0, temporary_name) == 0) return false;
    TemporaryProfile temporary{temporary_name};
    const std::filesystem::path temporary_path(temporary_name);
    // An empty profile file defaults to the machine's ANSI codepage. Start it
    // as UTF-16 so Chinese names and filenames survive on non-Chinese Windows.
    win32::UniqueHandle unicode_file(CreateFileW(temporary_path.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!unicode_file.valid()) return false;
    constexpr wchar_t bom = L'\xfeff';
    DWORD written = 0;
    const bool unicode_ready = WriteFile(unicode_file.value, &bom, sizeof(bom), &written, nullptr) != FALSE &&
        written == sizeof(bom);
    unicode_file.reset();
    if (!unicode_ready) return false;
    if (!WritePrivateProfileStringW(L"meta", L"version", L"3",
                                    temporary_path.c_str())) {
        return false;
    }
    for (const HotkeyBinding& binding : bindings_) {
        const std::wstring value = std::to_wstring(binding.modifiers) + L"," +
            std::to_wstring(binding.virtual_key) + L"," +
            (binding.enabled ? L"1" : L"0");
        if (!WritePrivateProfileStringW(SectionName(), ActionKey(binding.action).c_str(),
                                        value.c_str(), temporary_path.c_str())) {
            return false;
        }
    }
    for (std::size_t index = 0; index < presets_.size(); ++index) {
        const std::wstring section = PresetSectionName(index);
        const HotkeyPreset& preset = presets_[index];
        const auto write = [&](const wchar_t* key, const std::wstring& value) {
            return WritePrivateProfileStringW(
                section.c_str(), key, value.c_str(), temporary_path.c_str()) != FALSE;
        };
        if (!write(L"name", preset.name) ||
            !write(L"type", std::to_wstring(static_cast<int>(preset.type))) ||
            !write(L"option", std::to_wstring(preset.option)) ||
            !write(L"text", preset.text)) {
            return false;
        }
        for (std::size_t value_index = 0;
             value_index < preset.values.size(); ++value_index) {
            const std::wstring key = L"value_" + std::to_wstring(value_index + 1);
            if (!write(key.c_str(), std::to_wstring(preset.values[value_index]))) {
                return false;
            }
        }
    }
    // The profile API documents zero for both a successful cache flush and
    // failure, so its flush return value is not a persistence success flag.
    // Each field write above is checked; the file-level flush below must also
    // succeed before the old configuration is atomically replaced.
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporary_path.c_str());
    win32::UniqueHandle flush_file(CreateFileW(temporary_path.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!flush_file.valid()) return false;
    const bool flushed = FlushFileBuffers(flush_file.value) != FALSE;
    flush_file.reset();
    if (!flushed) return false;
    if (!MoveFileExW(temporary_path.c_str(), config_path_.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return false;
    }
    temporary.published = true;
    return true;
} catch (...) {
    return false;
}

void HotkeyManager::UnregisterBindings() noexcept {
    if (window_ == nullptr) return;
    for (HotkeyBinding& binding : bindings_) {
        UnregisterHotKey(window_, binding.id);
        binding.registered = false;
    }
    // This window's WM_HOTKEY messages belong to this manager. Disable/reload
    // must not leave queued events that can execute after the same ID and key
    // are registered again with different preset parameters.
    MSG message{};
    while (PeekMessageW(&message, window_, WM_HOTKEY, WM_HOTKEY, PM_REMOVE)) {}
}

HotkeyManager::HotkeyBinding* HotkeyManager::FindBinding(HotkeyAction action) noexcept {
    for (HotkeyBinding& binding : bindings_) {
        if (binding.action == action) return &binding;
    }
    return nullptr;
}

const HotkeyManager::HotkeyBinding* HotkeyManager::FindBinding(HotkeyAction action) const noexcept {
    for (const HotkeyBinding& binding : bindings_) {
        if (binding.action == action) return &binding;
    }
    return nullptr;
}

UINT HotkeyManager::ToWindowsModifiers(UINT modifiers) noexcept {
    UINT result = MOD_NOREPEAT;
    if ((modifiers & kModifierCtrl) != 0) result |= MOD_CONTROL;
    if ((modifiers & kModifierShift) != 0) result |= MOD_SHIFT;
    if ((modifiers & kModifierAlt) != 0) result |= MOD_ALT;
    if ((modifiers & kModifierWin) != 0) result |= MOD_WIN;
    return result;
}

std::wstring HotkeyManager::ActionKey(HotkeyAction action) {
    switch (action) {
    // Keep the persisted key for existing user hotkeys; only the action's
    // behavior and visible name changed from mini to full portrait layout.
    case HotkeyAction::toggle_portrait: return L"toggle_mini";
    case HotkeyAction::focus_search: return L"focus_search";
    case HotkeyAction::toggle_god_mode: return L"toggle_god_mode";
    case HotkeyAction::previous_room: return L"previous_room";
    case HotkeyAction::clear_room: return L"clear_room";
    case HotkeyAction::open_doors: return L"open_doors";
    case HotkeyAction::reroll_room: return L"reroll_room";
    case HotkeyAction::reset_room: return L"reset_room";
    case HotkeyAction::teleport_room: return L"teleport_room";
    case HotkeyAction::spawn_enemy: return L"spawn_enemy";
    case HotkeyAction::spawn_basic_pickup: return L"spawn_basic_pickup";
    case HotkeyAction::spawn_collectible: return L"spawn_collectible";
    case HotkeyAction::add_collectible: return L"add_collectible";
    case HotkeyAction::remove_collectible: return L"remove_collectible";
    case HotkeyAction::batch_add_collectibles: return L"batch_add_collectibles";
    case HotkeyAction::batch_remove_collectibles: return L"batch_remove_collectibles";
    case HotkeyAction::apply_speed: return L"apply_speed";
    case HotkeyAction::restore_speed: return L"restore_speed";
    case HotkeyAction::apply_resources: return L"apply_resources";
    case HotkeyAction::apply_health: return L"apply_health";
    case HotkeyAction::apply_life: return L"apply_life";
    case HotkeyAction::apply_charge: return L"apply_charge";
    case HotkeyAction::apply_trinket: return L"apply_trinket";
    case HotkeyAction::apply_card: return L"apply_card";
    case HotkeyAction::apply_pill: return L"apply_pill";
    case HotkeyAction::quick_resource_targets: return L"quick_resource_targets";
    case HotkeyAction::quick_coins_plus: return L"quick_coins_plus";
    case HotkeyAction::quick_coins_minus: return L"quick_coins_minus";
    case HotkeyAction::quick_bombs_plus: return L"quick_bombs_plus";
    case HotkeyAction::quick_bombs_minus: return L"quick_bombs_minus";
    case HotkeyAction::quick_keys_plus: return L"quick_keys_plus";
    case HotkeyAction::quick_keys_minus: return L"quick_keys_minus";
    case HotkeyAction::loadout_save: return L"loadout_save";
    case HotkeyAction::loadout_refresh: return L"loadout_refresh";
    case HotkeyAction::loadout_diff: return L"loadout_diff";
    case HotkeyAction::loadout_apply_items: return L"loadout_apply_items";
    case HotkeyAction::loadout_apply_values: return L"loadout_apply_values";
    case HotkeyAction::loadout_apply_resources: return L"loadout_apply_resources";
    case HotkeyAction::loadout_apply_health: return L"loadout_apply_health";
    case HotkeyAction::loadout_apply_charge: return L"loadout_apply_charge";
    case HotkeyAction::loadout_apply_trinkets: return L"loadout_apply_trinkets";
    case HotkeyAction::loadout_apply_cards: return L"loadout_apply_cards";
    case HotkeyAction::loadout_apply_pills: return L"loadout_apply_pills";
    case HotkeyAction::preset_1: return L"preset_1";
    case HotkeyAction::preset_2: return L"preset_2";
    case HotkeyAction::preset_3: return L"preset_3";
    case HotkeyAction::preset_4: return L"preset_4";
    case HotkeyAction::preset_5: return L"preset_5";
    case HotkeyAction::preset_6: return L"preset_6";
    case HotkeyAction::preset_7: return L"preset_7";
    case HotkeyAction::preset_8: return L"preset_8";
    }
    return L"unknown";
}

std::wstring HotkeyManager::DisplayName(HotkeyAction action) const {
    const auto preset_index = PresetIndexForAction(action);
    if (preset_index && *preset_index < presets_.size() &&
        !presets_[*preset_index].name.empty()) {
        return presets_[*preset_index].name;
    }
    const HotkeyBinding* binding = FindBinding(action);
    return binding == nullptr ? L"未知快捷键" : std::wstring(binding->display_name);
}

std::wstring HotkeyManager::KeyName(UINT virtual_key) {
    if (virtual_key >= 'A' && virtual_key <= 'Z') {
        return std::wstring(1, static_cast<wchar_t>(virtual_key));
    }
    if (virtual_key >= '0' && virtual_key <= '9') {
        return std::wstring(1, static_cast<wchar_t>(virtual_key));
    }
    if (virtual_key >= VK_F1 && virtual_key <= VK_F24) {
        return L"F" + std::to_wstring(virtual_key - VK_F1 + 1);
    }
    switch (virtual_key) {
    case VK_SPACE: return L"Space";
    case VK_RETURN: return L"Enter";
    case VK_ESCAPE: return L"Esc";
    case VK_TAB: return L"Tab";
    case VK_BACK: return L"Backspace";
    case VK_DELETE: return L"Delete";
    case VK_INSERT: return L"Insert";
    case VK_HOME: return L"Home";
    case VK_END: return L"End";
    case VK_PRIOR: return L"PageUp";
    case VK_NEXT: return L"PageDown";
    case VK_UP: return L"Up";
    case VK_DOWN: return L"Down";
    case VK_LEFT: return L"Left";
    case VK_RIGHT: return L"Right";
    case VK_OEM_COMMA: return L",";
    case VK_OEM_PERIOD: return L".";
    case VK_OEM_MINUS: return L"-";
    case VK_OEM_PLUS: return L"=";
    default: return L"[" + std::to_wstring(virtual_key) + L"]";
    }
}

std::wstring HotkeyManager::GetHotkeyString(UINT virtual_key, UINT modifiers) {
    if (virtual_key == 0) return L"未设置";
    std::wstring result;
    if ((modifiers & kModifierCtrl) != 0) result += L"Ctrl+";
    if ((modifiers & kModifierShift) != 0) result += L"Shift+";
    if ((modifiers & kModifierAlt) != 0) result += L"Alt+";
    if ((modifiers & kModifierWin) != 0) result += L"Win+";
    result += KeyName(virtual_key);
    return result;
}

std::wstring HotkeyManager::RegistrationErrorText(DWORD error) {
    switch (error) {
    case ERROR_HOTKEY_ALREADY_REGISTERED:
        return L"已被其他程序占用";
    case ERROR_INVALID_PARAMETER:
        return L"系统拒绝此组合";
    case ERROR_INVALID_DATA:
        return L"快捷操作参数不完整";
    case ERROR_ACCESS_DENIED:
        return L"权限不足";
    case ERROR_SUCCESS:
        return L"待注册";
    default:
        return L"注册失败（错误码 " + std::to_wstring(error) + L"）";
    }
}

} // namespace isaac_lens::controller
