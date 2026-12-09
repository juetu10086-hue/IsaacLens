#include "../src/controller/boss_practice_presets.h"

#include <Windows.h>
#include <array>
#include <fstream>

#include <stdexcept>
#include <string>

namespace isaac_lens::controller::tests {
namespace {
void Require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}
std::filesystem::path NewPlanFixture() {
    std::array<wchar_t, 32768> executable{};
    const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    Require(length != 0 && length < executable.size(), "Cannot locate isolated build fixtures");
    std::array<wchar_t, MAX_PATH> path{};
    Require(GetTempFileNameW(std::filesystem::path(executable.data()).parent_path().c_str(),
        L"ilb", 0, path.data()) != 0, "Cannot create a unique plan fixture");
    return path.data();
}
void AppendFixture(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream output(path, std::ios::binary | std::ios::app);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    Require(static_cast<bool>(output), "Cannot append isolated plan fixture");
}
}

void RunBossPracticePresetTests() {
    namespace plans = boss_practice_presets;
    plans::Catalog catalog;
    catalog.layouts = {{"hush", 13, 13, 5, 0}, {"mom", 43, 0, 5, 1060}};
    catalog.items = {1, 2, 3, 105};
    catalog.enemies = {{10, 0, 0}, {10, 1, 2}};
    plans::Plan original;
    original.name = L"死寂练习 · 两份狗头";
    original.layout = catalog.layouts[0];
    original.items = {1, 1, 105};
    original.enemy = catalog.enemies[1]; original.quantity = 16;
    std::wstring error;
    std::string bytes;
    Require(plans::Validate(original, catalog, error), "known stable ids must validate");
    Require(plans::Serialize(original, bytes, error), "valid plan must serialize");
    plans::Plan loaded;
    Require(plans::Parse(bytes, loaded, error), "UTF-8 plan must roundtrip");
    Require(loaded.name == original.name && loaded.items == original.items &&
        loaded.enemy == original.enemy && loaded.quantity == 16 &&
        loaded.layout.boss == "hush" && loaded.layout.variant == 0,
        "roundtrip must retain Chinese names, duplicate items and variant zero");
    Require(plans::Validate(loaded, catalog, error), "parsed plan must validate against current catalog");
    auto changed = original;
    changed.layout.boss = "mom";
    Require(!plans::Validate(changed, catalog, error), "Boss identity cannot be inferred from room index");
    changed = original; changed.layout.variant = 1;
    Require(!plans::Validate(changed, catalog, error), "unknown room variant must reject");
    changed = original; changed.items.push_back(47);
    Require(!plans::Validate(changed, catalog, error), "unknown item must reject without silent removal");
    changed = original; changed.items.assign(9, 1);
    Require(!plans::Serialize(changed, bytes, error), "queue limit must be enforced on save");
    changed = original; changed.quantity = 17;
    Require(!plans::Validate(changed, catalog, error), "enemy maximum quantity must be enforced");
    changed = original; changed.quantity = 0;
    Require(!plans::Validate(changed, catalog, error), "enemy zero quantity must reject");
    changed = original; changed.enemy = {10, 1, 3};
    Require(!plans::Validate(changed, catalog, error), "enemy subtype must be validated, not only type");
    changed = original; changed.enemy = {}; changed.items.clear();
    Require(plans::Validate(changed, catalog, error), "layout-only plan must work without any spawn capability");
    changed.name = L"   ";
    Require(!plans::Serialize(changed, bytes, error), "blank plan name must reject");
    changed.name = L"错误\n名称";
    Require(!plans::Serialize(changed, bytes, error), "name cannot inject a new field");
    Require(plans::Serialize(original, bytes, error), "serialize again before malformed input checks");
    const auto unchanged = loaded.name;
    Require(!plans::Parse("IsaacLensBossPracticePlan\t2\n", loaded, error), "unknown format version must reject");
    Require(loaded.name == unchanged, "failed parse must not change the current draft");
    auto corrupt = bytes; corrupt += "enemy\t10\t0\t0\t1\n";
    Require(!plans::Parse(corrupt, loaded, error), "duplicate or extra fields must reject");
    corrupt = bytes; corrupt.replace(corrupt.find("enemy\t10\t1\t2\t16"), 16, "enemy\t10\t1\t2\t1x");
    Require(!plans::Parse(corrupt, loaded, error), "partial integer parsing must reject");
    corrupt = bytes; corrupt.insert(corrupt.begin(), '\0');
    Require(!plans::Parse(corrupt, loaded, error), "embedded null bytes must reject");
    Require(plans::Parse("\xEF\xBB\xBF" + bytes, loaded, error), "UTF-8 BOM must be accepted");
    std::string crlf;
    for (char c : bytes) { if (c == '\n') crlf.push_back('\r'); crlf.push_back(c); }
    Require(plans::Parse(crlf, loaded, error), "Windows CRLF must be accepted");
    const auto fixture = NewPlanFixture();
    AppendFixture(fixture, bytes);
    Require(plans::Load(fixture, catalog, loaded, error) && loaded.name == original.name &&
        loaded.items == original.items, "Complete plan file failed stable identifier round-trip");
    const auto before_invalid = loaded;
    AppendFixture(fixture, "unexpected trailing field\n");
    Require(!plans::Load(fixture, catalog, loaded, error) && loaded.name == before_invalid.name &&
        loaded.items == before_invalid.items, "Trailing plan content replaced the previous draft");
    bool complete = true;
    Require(plans::List(fixture, catalog, error, &complete).empty() && !complete && !error.empty(),
        "Non-directory scan was mistaken for a completed empty plan directory");
    const auto missing = std::filesystem::path(fixture.wstring() + L".not-created");
    Require(!std::filesystem::exists(missing), "Missing-directory fixture already exists");
    complete = false;
    Require(plans::List(missing, catalog, error, &complete).empty() && complete && error.empty(),
        "Not-yet-created plan directory should be a valid empty state");
}
} // namespace isaac_lens::controller::tests
