#include "settings.h"

#include <nlohmann/json.hpp>
#include <windows.h>

#include <chrono>
#include <fstream>
#include <iostream>
#include <system_error>

namespace {

using blender_explorer::SettingsError;
using blender_explorer::SettingsStore;
using nlohmann::json;
namespace fs = std::filesystem;

constexpr char schemaUrl[] =
    "https://github.com/GageSorrell/BlenderExplorerExtension/blob/Master/schemas/settings.schema.json";

struct TestDirectory {
    fs::path path = fs::temp_directory_path() /
        ("blender-explorer-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    TestDirectory() {
        if (!fs::create_directory(path)) {
            throw std::runtime_error("Cannot create test directory");
        }
    }

    ~TestDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void Check(bool condition, const char* failure) {
    if (!condition) {
        throw std::runtime_error(failure);
    }
}

void EditFile(const fs::path& path, const std::string& text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output << text;
    output.close();
}

json ReadJson(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    return json::parse(input);
}

void TestSettings() {
    const TestDirectory install;
    const auto file = install.path / "settings.json";
    const SettingsStore store(install.path);
    const fs::path blender = LR"(C:\Program Files\Blender\blender.exe)";
    const fs::path replacement = LR"(D:\Portable\BLENDER.EXE)";

    Check(!store.Read().settings, "A fresh directory must have no settings");
    Check(!store.InitializeAfterProbe(blender,
        [](const fs::path&) -> std::optional<std::vector<std::string>> { return std::nullopt; }),
        "An unsuccessful probe must not initialize settings");
    Check(!fs::exists(file), "An unsuccessful probe wrote settings.json");
    Check(store.InitializeAfterProbe(blender, [&](const fs::path& path) {
        Check(path == blender, "The probe must receive the selected executable");
        return std::optional<std::vector<std::string>>{{"FBX", ".obj", ".fbx"}};
    }), "A successful probe must initialize settings");

    auto document = ReadJson(file);
    Check(document["$schema"] == schemaUrl, "The installed schema URL must be the exact GitHub blob URL");
    Check(document["blenderExecutablePath"] == blender.string(), "The selected executable was not stored");
    Check(document["supportedFormats"] == json::array({".fbx", ".obj"}),
        "Initial formats must be normalized and deduplicated");
    Check(!store.InitializeAfterProbe(replacement, [](const fs::path&)
        -> std::optional<std::vector<std::string>> { throw std::runtime_error("Unexpected probe"); }),
        "Initialization must not replace existing settings");

    document["supportedFormats"] = {"USD", ".usd", ".Fbx"};
    document["futureField"] = {{"enabled", true}, {"level", 2}};
    EditFile(file, document.dump());
    auto result = store.Read();
    Check(result.settings && !result.repairMessage &&
        result.settings->supportedFormats.size() == 2 &&
        result.settings->SupportsExtension(".uSd") && result.settings->SupportsExtension("FBX") &&
        !result.settings->SupportsExtension(".obj"),
        "The next menu request must reflect the edited allowlist");

    const auto handle = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    Check(handle != INVALID_HANDLE_VALUE, "Could not hold settings.json open for the replacement test");
    bool replacementFailed = false;
    try {
        store.UpdateExecutablePath(replacement);
    } catch (const std::system_error&) {
        replacementFailed = true;
    }
    CloseHandle(handle);
    Check(replacementFailed && ReadJson(file) == document && !fs::exists(install.path / "settings.tmp"),
        "A failed replacement must leave the previous settings intact and clear the staging file");

    store.UpdateExecutablePath(replacement);
    document["blenderExecutablePath"] = replacement.string();
    Check(ReadJson(file) == document, "A path-only update must preserve the allowlist and unknown fields");

    EditFile(file, "{");
    result = SettingsStore(install.path).Read();
    Check(result.settings && result.repairMessage &&
        result.settings->blenderExecutablePath == replacement && result.settings->SupportsExtension(".usd"),
        "Malformed edits must retain the last valid settings across store instances");
    bool rejectedUpdate = false;
    try {
        store.UpdateExecutablePath(blender);
    } catch (const SettingsError&) {
        rejectedUpdate = true;
    }
    Check(rejectedUpdate && std::ifstream(file).peek() == '{', "Path recovery must leave malformed edits available for repair");

    for (const auto& invalid : {json("obj"), json::array({17}), json::array({".bad.ext"}), json(nullptr)}) {
        auto bad = document;
        bad["supportedFormats"] = invalid;
        EditFile(file, bad.dump());
        result = store.Read();
        Check(result.settings && result.repairMessage && result.settings->SupportsExtension(".usd"),
            "The validator must reject invalid format arrays and keep the recovery copy");
    }
    for (const auto& invalid : {json(42), json("relative/blender.exe"), json("C:blender.exe"),
            json(R"(C:\Blender\other.exe)")}) {
        auto bad = document;
        bad["blenderExecutablePath"] = invalid;
        EditFile(file, bad.dump());
        result = store.Read();
        Check(result.settings && result.repairMessage && result.settings->blenderExecutablePath == replacement,
            "The validator must reject invalid executable paths");
    }

    auto bad = document;
    bad["$schema"] = "https://example.com/settings.schema.json";
    EditFile(file, bad.dump());
    result = store.Read();
    Check(result.repairMessage && result.repairMessage->find(schemaUrl) != std::string::npos,
        "An invalid schema URL must produce a repair message with the correct URL");

    document["supportedFormats"] = json::array();
    document["blenderExecutablePath"] = R"(\\server\share\Blender\blender.exe)";
    EditFile(file, document.dump());
    result = store.Read();
    Check(result.settings && !result.repairMessage && result.settings->supportedFormats.empty() &&
        !result.settings->SupportsExtension(".usd"), "An empty array must hide the command for every extension");
    store.UpdateExecutablePath(blender);
    Check(ReadJson(file)["supportedFormats"] == json::array(), "A path repair must preserve an empty allowlist");

    fs::remove(file);
    result = SettingsStore(install.path).Read();
    Check(result.settings && result.repairMessage && result.settings->supportedFormats.empty(),
        "A deleted settings file must fall back to the last valid edit");
}

}

int main() {
    try {
        TestSettings();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
