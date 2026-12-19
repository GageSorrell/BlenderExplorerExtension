#include "settings.h"
#include "settings_schema.h"

#include <windows.h>
#include <nlohmann/json-schema.hpp>

#include <algorithm>
#include <limits>
#include <memory>
#include <system_error>
#include <type_traits>
#include <utility>

namespace blender_explorer {
namespace {

using nlohmann::json;
using std::filesystem::path;

constexpr wchar_t settingsFile[] = L"settings.json";
constexpr wchar_t recoveryFile[] = L"settings.last-valid.json";

struct CloseFile {
    void operator()(HANDLE file) const { CloseHandle(file); }
};
using File = std::unique_ptr<std::remove_pointer_t<HANDLE>, CloseFile>;

struct UnlockStore {
    void operator()(HANDLE file) const {
        OVERLAPPED range{};
        UnlockFileEx(file, 0, 1, 0, &range);
        CloseHandle(file);
    }
};
using StoreLock = std::unique_ptr<std::remove_pointer_t<HANDLE>, UnlockStore>;

[[noreturn]] void FileError(const char* operation, DWORD error = GetLastError()) {
    throw std::system_error(static_cast<int>(error), std::system_category(), operation);
}

StoreLock LockStore(const path& directory) {
    const HANDLE handle = CreateFileW((directory / L"settings.lock").c_str(),
        GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        FileError("Open the settings lock");
    }
    File lock(handle);
    OVERLAPPED range{};
    if (!LockFileEx(lock.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range)) {
        FileError("Lock the settings store");
    }
    return StoreLock(lock.release());
}

std::optional<std::string> ReadBytes(const path& file) {
    const HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            return std::nullopt;
        }
        FileError("Open settings", error);
    }
    File input(handle);
    std::string bytes;
    char buffer[4096];
    DWORD count;
    do {
        if (!ReadFile(input.get(), buffer, sizeof buffer, &count, nullptr)) {
            FileError("Read settings");
        }
        bytes.append(buffer, count);
    } while (count != 0);
    return bytes;
}

// The caller holds the store lock. Staging in the same directory keeps the rename on one volume.
void WriteAtomically(const path& destination, const std::string& bytes,
    const std::optional<std::string>* expected = nullptr) {
    const auto staged = destination.parent_path() / L"settings.tmp";
    const HANDLE handle = CreateFileW(staged.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        FileError("Stage settings");
    }
    try {
        File output(handle);
        for (size_t offset = 0; offset < bytes.size();) {
            const auto length = static_cast<DWORD>(std::min<size_t>(
                bytes.size() - offset, std::numeric_limits<DWORD>::max()));
            DWORD written;
            if (!WriteFile(output.get(), bytes.data() + offset, length, &written, nullptr)) {
                FileError("Write settings");
            }
            if (written == 0) {
                FileError("Write settings", ERROR_WRITE_FAULT);
            }
            offset += written;
        }
        if (!FlushFileBuffers(output.get())) {
            FileError("Flush settings");
        }
        output.reset();
        // Detect edits from programs that don't acquire the settings lock.
        if (expected && ReadBytes(destination) != *expected) {
            throw SettingsError("settings.json changed during the update. Retry with the latest file.");
        }
        if (!MoveFileExW(staged.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            FileError("Replace settings");
        }
    } catch (...) {
        DeleteFileW(staged.c_str());
        throw;
    }
}

const json& Schema() {
    static const auto schema = json::parse(settings_schema_json);
    return schema;
}

struct ValidationError : nlohmann::json_schema::error_handler {
    std::string field;
    std::string message;

    void error(const json::json_pointer& pointer, const json&, const std::string& detail) override {
        if (message.empty()) {
            field = pointer.to_string();
            message = detail;
        }
    }
};

void Validate(const json& document) {
    static const nlohmann::json_schema::json_validator validator(Schema());
    ValidationError error;
    validator.validate(document, error);
    if (!error.message.empty()) {
        if (error.field == "/blenderExecutablePath") {
            throw SettingsError("Set blenderExecutablePath to an absolute Windows path ending in blender.exe.");
        }
        if (error.field == "/supportedFormats") {
            throw SettingsError("Set supportedFormats to an array of extension strings, such as [\".obj\"].");
        }
        if (error.field.rfind("/supportedFormats/", 0) == 0) {
            throw SettingsError("Use an extension string, such as \".obj\", at " + error.field + ".");
        }
        if (error.field == "/$schema") {
            throw SettingsError("Set $schema to " + Schema().at("$id").get<std::string>() + ".");
        }
        const auto field = error.field.empty() ? "settings.json" : "settings.json" + error.field;
        throw SettingsError(field + ": " + error.message);
    }
}

json Parse(const std::string& bytes) {
    json document;
    try {
        document = json::parse(bytes);
    } catch (const json::parse_error& error) {
        throw SettingsError("settings.json contains invalid JSON at byte " + std::to_string(error.byte) + ".");
    } catch (const json::out_of_range&) {
        throw SettingsError("settings.json contains a number outside the supported range.");
    }
    Validate(document);
    return document;
}

std::string ToUtf8(const path& value) {
    const auto utf8 = value.u8string();
    return {utf8.begin(), utf8.end()};
}

std::string NormalizeExtension(std::string_view extension) {
    if (extension.empty()) {
        return {};
    }
    const auto wide = std::filesystem::u8path(extension).native();
    const auto length = static_cast<int>(wide.size());
    const auto size = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(),
        length, nullptr, 0, nullptr, nullptr, 0);
    if (size == 0) {
        FileError("Normalize the extension");
    }
    std::wstring lower(size, L'\0');
    if (!LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, wide.data(), length,
            lower.data(), size, nullptr, nullptr, 0)) {
        FileError("Normalize the extension");
    }
    const auto normalized = ToUtf8(path(lower));
    return normalized.front() == '.' ? normalized : "." + normalized;
}

Settings Values(const json& document) {
    Settings settings;
    settings.blenderExecutablePath = std::filesystem::u8path(document["blenderExecutablePath"].get<std::string>());
    for (const auto& format : document["supportedFormats"]) {
        settings.supportedFormats.push_back(NormalizeExtension(format.get_ref<const std::string&>()));
    }
    auto& formats = settings.supportedFormats;
    std::sort(formats.begin(), formats.end());
    formats.erase(std::unique(formats.begin(), formats.end()), formats.end());
    return settings;
}

std::string RepairMessage(const path& file, const std::exception& error) {
    return "Open " + ToUtf8(file) + " and correct the settings or restore it from settings.last-valid.json "
        "if a recovery copy is available. " + error.what();
}

void Remember(const path& directory, const std::string& bytes) {
    const auto file = directory / recoveryFile;
    if (ReadBytes(file) != bytes) {
        WriteAtomically(file, bytes);
    }
}

void Save(const path& directory, const json& document, const std::optional<std::string>& previous) {
    const auto bytes = document.dump(2) + '\n';
    WriteAtomically(directory / settingsFile, bytes, &previous);
    try {
        Remember(directory, bytes);
    } catch (const std::system_error& error) {
        throw SettingsError(std::string("settings.json was saved, but its recovery copy could not be updated. ")
            + error.what());
    }
}

}

bool Settings::SupportsExtension(std::string_view extension) const {
    const auto normalized = NormalizeExtension(extension);
    return std::find(supportedFormats.begin(), supportedFormats.end(), normalized) != supportedFormats.end();
}

SettingsStore::SettingsStore(path installDirectory) : directory_(std::move(installDirectory)) {
    if (!directory_.is_absolute()) {
        throw SettingsError("The installation directory must be an absolute path.");
    }
}

SettingsReadResult SettingsStore::Read() const {
    const auto file = directory_ / settingsFile;
    SettingsReadResult result;
    try {
        const auto lock = LockStore(directory_);
        try {
            if (const auto bytes = ReadBytes(file)) {
                result.settings = Values(Parse(*bytes));
                Remember(directory_, *bytes);
                return result;
            }
        } catch (const std::runtime_error& error) {
            if (result.settings) {
                result.repairMessage = std::string("The settings recovery copy could not be updated. ") + error.what();
                return result;
            }
            result.repairMessage = RepairMessage(file, error);
        }
        if (const auto backup = ReadBytes(directory_ / recoveryFile)) {
            result.settings = Values(Parse(*backup));
            if (!result.repairMessage) {
                result.repairMessage = "Restore the missing " + ToUtf8(file) + " from settings.last-valid.json.";
            }
        }
    } catch (const std::runtime_error& error) {
        if (!result.repairMessage) {
            result.repairMessage = RepairMessage(file, error);
        }
    }
    return result;
}

bool SettingsStore::InitializeAfterProbe(const path& executable, const Probe& probe) const {
    const auto file = directory_ / settingsFile;
    const auto backup = directory_ / recoveryFile;
    {
        const auto lock = LockStore(directory_);
        if (ReadBytes(file) || ReadBytes(backup)) {
            return false;
        }
    }
    json document = {
        {"$schema", Schema().at("$id")},
        {"blenderExecutablePath", ToUtf8(executable)},
        {"supportedFormats", json::array()}
    };
    Validate(document);
    const auto formats = probe(executable);
    if (!formats) {
        return false;
    }
    document["supportedFormats"] = *formats;
    Validate(document);
    document["supportedFormats"] = Values(document).supportedFormats;
    const auto lock = LockStore(directory_);
    if (ReadBytes(file) || ReadBytes(backup)) {
        return false;
    }
    Save(directory_, document, std::nullopt);
    return true;
}

void SettingsStore::UpdateExecutablePath(const path& executable) const {
    const auto lock = LockStore(directory_);
    const auto file = directory_ / settingsFile;
    const auto bytes = ReadBytes(file);
    json document;
    try {
        if (!bytes) {
            throw SettingsError("settings.json is missing.");
        }
        document = Parse(*bytes);
    } catch (const SettingsError& error) {
        throw SettingsError(RepairMessage(file, error));
    }
    document["blenderExecutablePath"] = ToUtf8(executable);
    Validate(document);
    Remember(directory_, *bytes);
    Save(directory_, document, bytes);
}

}
