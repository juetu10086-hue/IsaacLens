#pragma once

#include "game_build_catalog.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace isaac_lens::game_build {

struct ImageFacts {
    bool valid = false;
    std::uint16_t machine = 0;
    std::uint16_t magic = 0;
    std::uint32_t timestamp = 0;
    std::uint32_t image_size = 0;
    std::uint32_t preferred_image_base = 0x400000u;
    bool has_steamstub_section = false;
    bool steamstub_encrypted_hint = false;
    bool repentance_marker = false;
    bool plus_marker = false;
    bool repentance_known = false;
    bool plus_known = false;
    bool plus_19719_known = false;
    bool plus_19720_known = false;
    bool afterbirth_plus_marker = false;
    bool afterbirth_marker = false;
    bool rebirth_marker = false;
    std::string extracted_version;
};

struct DirectoryEnvironment {
    bool standalone_offline_wrapper = false;
    bool repentogon_installed = false;
    bool unpacked_or_rebased = false;
    std::wstring wrapper_note;
};

inline ImageFacts InspectImage(std::span<const unsigned char> bytes) {
    ImageFacts result;
    const auto fits = [&](std::size_t at, std::size_t count) {
        return at <= bytes.size() && count <= bytes.size() - at;
    };
    const auto u16 = [&](std::size_t at) -> std::uint16_t {
        return static_cast<std::uint16_t>(bytes[at] | (bytes[at + 1] << 8));
    };
    const auto u32 = [&](std::size_t at) -> std::uint32_t {
        return std::uint32_t(bytes[at]) | (std::uint32_t(bytes[at + 1]) << 8) |
            (std::uint32_t(bytes[at + 2]) << 16) | (std::uint32_t(bytes[at + 3]) << 24);
    };
    if (!fits(0, 64) || u16(0) != 0x5a4d) return result;
    const std::size_t pe = u32(0x3c);
    if (pe < 64 || !fits(pe, 24) || u32(pe) != 0x4550) return result;
    const auto optional_size = u16(pe + 20);
    if (optional_size < 64 || !fits(pe + 24, optional_size)) return result;
    const auto sections = u16(pe + 6);
    if (sections == 0 || sections > 96 ||
        !fits(pe + 24 + optional_size, std::size_t(sections) * 40)) return result;
    result.machine = u16(pe + 4);
    result.timestamp = u32(pe + 8);
    result.magic = u16(pe + 24);
    if (result.magic == 0x10b) {
        result.preferred_image_base = u32(pe + 24 + 28);
    }
    result.image_size = u32(pe + 24 + 56);
    if (result.image_size == 0 || (result.magic != 0x10b && result.magic != 0x20b)) return result;
    result.valid = true;

    const std::size_t section_table = pe + 24 + optional_size;
    for (std::uint16_t idx = 0; idx < sections; ++idx) {
        const std::size_t sec = section_table + std::size_t(idx) * 40;
        if (std::memcmp(&bytes[sec], ".bind", 5) == 0) {
            result.has_steamstub_section = true;
            break;
        }
    }

    const auto contains_ascii = [&](std::string_view value) {
        return std::search(bytes.begin(), bytes.end(), value.begin(), value.end()) != bytes.end();
    };
    const auto exact_title = [&](std::string_view value) {
        auto start = bytes.begin();
        while (start != bytes.end()) {
            const auto hit = std::search(start, bytes.end(), value.begin(), value.end());
            if (hit == bytes.end()) return false;
            const auto after = hit + static_cast<std::ptrdiff_t>(value.size());
            if ((hit == bytes.begin() || *(hit - 1) == 0) &&
                after != bytes.end() && *after == 0) return true;
            start = hit + 1;
        }
        return false;
    };

    const auto marker = [&](std::string_view value) {
        auto start = bytes.begin();
        while (start != bytes.end()) {
            const auto hit = std::search(start, bytes.end(), value.begin(), value.end());
            if (hit == bytes.end()) return false;
            const auto after = hit + static_cast<std::ptrdiff_t>(value.size());
            const auto boundary = [](unsigned char c) {
                return c == 0 || c == ' ' || c == '\r' || c == '\n' || c == '\t';
            };
            const bool left = hit == bytes.begin() || boundary(*(hit - 1)) ||
                (*(hit - 1) == 'v' && (hit - bytes.begin() == 1 || boundary(*(hit - 2))));
            if (left && after != bytes.end() && boundary(*after))
                return true;
            start = hit + 1;
        }
        return false;
    };
    const auto family_banner = [&](std::string_view prefix, std::string* captured = nullptr) {
        auto start = bytes.begin();
        while (start != bytes.end()) {
            const auto hit = std::search(start, bytes.end(), prefix.begin(), prefix.end());
            if (hit == bytes.end()) return false;
            auto after = hit + static_cast<std::ptrdiff_t>(prefix.size());
            const bool left = hit == bytes.begin() || *(hit - 1) == 0 ||
                *(hit - 1) == '\r' || *(hit - 1) == '\n' || *(hit - 1) == ' ' || *(hit - 1) == ':';
            std::size_t length = 0;
            while (after != bytes.end() && length < 32) {
                const unsigned char c = *after;
                const bool part = (c >= '0' && c <= '9') ||
                    (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    c == '.' || c == '-';
                if (!part) break;
                ++after;
                ++length;
            }
            if (left && length > 0 &&
                *(hit + static_cast<std::ptrdiff_t>(prefix.size())) >= '0' &&
                *(hit + static_cast<std::ptrdiff_t>(prefix.size())) <= '9' &&
                after != bytes.end() && (*after == 0 || *after == '\r' ||
                                         *after == '\n' || *after == ' ')) {
                if (captured != nullptr && captured->empty()) {
                    const auto ver_begin = hit + static_cast<std::ptrdiff_t>(prefix.size());
                    captured->assign(reinterpret_cast<const char*>(&*ver_begin), length);
                }
                return true;
            }
            start = hit + 1;
        }
        return false;
    };
    const bool has_repentance_lua_api =
        contains_ascii("GetRottenHearts") || contains_ascii("RerollLevelCollectibles");
    const bool has_ab_plus_lua_api =
        contains_ascii("ExecuteCommand") || contains_ascii("GetBoneHearts");
    const bool has_plus_lua_api =
        contains_ascii("Repentance+") || contains_ascii("OnlineMultiplayer");

    result.repentance_known = marker(kRepentance179b.version);
    result.plus_known = marker(kRepentancePlus19717.version);
    result.plus_19719_known = marker(kRepentancePlus19719.version);
    result.plus_19720_known = marker(kRepentancePlus19720.version) || marker("1.9.7.20");
    std::string plus_ver, rep_ver, abp_ver;
    const bool has_plus_banner = family_banner("Repentance+ v", &plus_ver);
    const bool has_rep_banner = family_banner("Repentance v", &rep_ver);
    const bool has_abp_banner = family_banner("Afterbirth+ v", &abp_ver);
    result.plus_marker = result.plus_known || result.plus_19719_known || result.plus_19720_known ||
        has_plus_banner ||
        (has_repentance_lua_api && has_plus_lua_api && !result.repentance_known && !has_rep_banner);
    result.repentance_marker = result.repentance_known || has_rep_banner ||
        (has_repentance_lua_api && !result.plus_marker);
    result.afterbirth_plus_marker = !result.repentance_marker && !result.plus_marker &&
        (has_abp_banner || contains_ascii("Isaac: Afterbirth+") || has_ab_plus_lua_api);
    result.afterbirth_marker = !result.repentance_marker && !result.plus_marker &&
        !result.afterbirth_plus_marker &&
        (family_banner("Afterbirth v") || exact_title("Binding of Isaac: Afterbirth"));
    result.rebirth_marker = !result.repentance_marker && !result.plus_marker &&
        !result.afterbirth_plus_marker && !result.afterbirth_marker &&
        family_banner("Rebirth v");
    if (!plus_ver.empty()) result.extracted_version = plus_ver;
    else if (!rep_ver.empty()) result.extracted_version = rep_ver;
    else if (!abp_ver.empty()) result.extracted_version = abp_ver;
    if (result.has_steamstub_section && !result.repentance_marker && !result.plus_marker &&
        !result.afterbirth_plus_marker && !contains_ascii("GetNumPlayers")) {
        result.steamstub_encrypted_hint = true;
    }
    return result;
}

inline ImageFacts ReadImageFacts(const std::filesystem::path& path) {
    // Read bytes only. Never LoadLibrary or execute an inspected game file.
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return {};
    const auto size = stream.tellg();
    if (size < 64 || size > 128 * 1024 * 1024) return {};
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return {};
    return InspectImage(bytes);
}

inline DirectoryEnvironment InspectGameDirectory(const std::filesystem::path& exe_path,
                                                 const ImageFacts& facts = {}) {
    DirectoryEnvironment env;
    if (facts.valid && (!facts.has_steamstub_section || facts.preferred_image_base != 0x400000u)) {
        env.unpacked_or_rebased = facts.preferred_image_base != 0x400000u ||
            (facts.image_size > 0 && facts.image_size < 0x800000u);
    }
    std::error_code ec;
    const auto dir = exe_path.parent_path();
    if (dir.empty() || !std::filesystem::exists(dir, ec)) return env;
    for (const wchar_t* marker : {L"steam_settings", L"steam_emu.ini", L"ALI213.ini",
                                  L"codex.ini", L"SmartSteamEmu.ini", L"tenoke.ini",
                                  L"goldberg_steam_appid.txt", L"steam_interfaces.txt"}) {
        if (std::filesystem::exists(dir / marker, ec)) {
            env.standalone_offline_wrapper = true;
            env.wrapper_note = L"检测到独立离线运行环境（兼容学习版 / 整合包，无需启动 Steam）";
            break;
        }
    }
    if (std::filesystem::exists(dir / L"libzhl.dll", ec) ||
        std::filesystem::exists(dir / L"repentogon", ec)) {
        env.repentogon_installed = true;
    }
    return env;
}

struct Assessment {
    const Profile* profile = nullptr;
    bool injection_allowed = false;
    Family detected_family = Family::unknown;
    std::wstring summary;
};

inline Assessment Assess(const ImageFacts& facts) {
    if (!facts.valid) return {nullptr, false, Family::unknown, L"无法读取有效的游戏 PE 文件；未启用连接"};
    if (facts.machine != 0x14c || facts.magic != 0x10b)
        return {nullptr, false, Family::unknown, L"不是受支持的 32 位游戏；未启用连接"};
    const auto wide_ascii = [](std::string_view text) {
        std::wstring out;
        out.reserve(text.size());
        for (unsigned char ch : text) out.push_back(static_cast<wchar_t>(ch));
        return out;
    };
    if (facts.repentance_known && !facts.plus_marker)
        return {&kRepentance179b, true, Family::repentance,
            L"忏悔 1.7.9b：已识别系列；连接后启用动态全能力检测"};
    if (facts.plus_19720_known && !facts.repentance_marker)
        return {&kRepentancePlus19720, true, Family::repentance_plus,
            L"忏悔+ 1.9.7.20：已识别并完成全接口适配；连接后动态校验可用接口"};
    if (facts.plus_19719_known && !facts.repentance_marker)
        return {&kRepentancePlus19719, true, Family::repentance_plus,
            L"忏悔+ 1.9.7.19：已识别并完成全接口适配；连接后动态校验可用接口"};
    if (facts.plus_known && !facts.repentance_marker)
        return {&kRepentancePlus19717, true, Family::repentance_plus,
            L"忏悔+ 1.9.7.17：已识别系列；连接后检测可用接口"};
    if (facts.repentance_marker && !facts.plus_marker) {
        const std::wstring ver = facts.extracted_version.empty()
            ? L"多版本 / 整合包" : (L"v" + wide_ascii(facts.extracted_version));
        return {nullptr, true, Family::repentance,
            L"忏悔（" + ver + L"）：支持连接；连接后按内存签名与 ABI 动态绑定接口"};
    }
    if (facts.plus_marker && !facts.repentance_marker) {
        const std::wstring ver = facts.extracted_version.empty()
            ? L"多补丁版本" : (L"v" + wide_ascii(facts.extracted_version));
        return {nullptr, true, Family::repentance_plus,
            L"忏悔+（" + ver + L"）：支持连接；连接后按内存签名与 ABI 动态绑定接口"};
    }
    if (facts.afterbirth_plus_marker)
        return {&kAfterbirthPlus106, true, Family::afterbirth_plus,
            L"胎衣+（Afterbirth+）：支持连接并自动钳制道具上限（#1–#552）"};
    if (facts.afterbirth_marker)
        return {nullptr, true, Family::afterbirth,
            L"胎衣（Afterbirth）：已放开连接限制，连接后将在内存中动态探测可用接口"};
    if (facts.rebirth_marker)
        return {nullptr, true, Family::rebirth,
            L"重生（Rebirth）：已放开连接限制，连接后将在内存中动态探测可用接口"};
    if (facts.steamstub_encrypted_hint)
        return {nullptr, true, Family::unknown,
            L"检测到磁盘加壳封装（SteamStub）：支持连接，游戏运行解密后将在内存中动态识别版本与接口"};
    return {nullptr, true, Family::unknown,
        L"32 位以撒构建（含脱壳 / 学习版）：支持连接，将在运行时动态核验原生 ABI"};
}

inline std::wstring Diagnostic(const ImageFacts& facts) {
    const auto assessment = Assess(facts);
    std::wstring out = assessment.summary + L"\r\nPE 有效: " + (facts.valid ? L"是" : L"否") +
        L"\r\nMachine（十进制）: " + std::to_wstring(facts.machine) +
        L"\r\n时间戳（十进制）: " + std::to_wstring(facts.timestamp) +
        L"\r\n映像大小: " + std::to_wstring(facts.image_size) +
        L"\r\n首选基址: 0x" + ([&] {
            wchar_t buf[16]{};
            std::swprintf(buf, std::size(buf), L"%08X", facts.preferred_image_base);
            return std::wstring(buf);
        }()) +
        L"\r\n普通忏悔标记: " + (facts.repentance_marker ? L"有" : L"无") +
        L"\r\n忏悔+标记: " + (facts.plus_marker ? L"有" : L"无");
    if (!assessment.injection_allowed) return out;
    if (facts.afterbirth_plus_marker) out += L"\r\n胎衣+标记: 有（最高道具 #552）";
    if (facts.steamstub_encrypted_hint)
        out += L"\r\n加壳状态: 磁盘区段未解密（属正常现象，运行中内存会自动解密）";
    out += L"\r\n连接后将根据识别到的版本系列自动切换忏悔 / 忏悔+ 品质与充能元数据。";
    return out;
}

inline std::wstring DiagnosticWithEnvironment(const std::filesystem::path& path,
                                              const ImageFacts& facts) {
    std::wstring text = Diagnostic(facts);
    if (!Assess(facts).injection_allowed) return text;
    const auto env = InspectGameDirectory(path, facts);
    if (env.standalone_offline_wrapper) {
        text += L"\r\n运行环境: " + env.wrapper_note;
    }
    if (env.repentogon_installed) {
        text += L"\r\n模组环境: 已检测到 REPENTOGON (libzhl.dll)，代理将自动启用跳板穿透与无冲突属性同步模式";
    }
    if (env.unpacked_or_rebased && facts.preferred_image_base != 0x400000u) {
        text += L"\r\n重定位说明: 检测到自定义首选基址脱壳镜像，已启用动态 ImageBase 重定位适配";
    }
    return text;
}
} // namespace isaac_lens::game_build
