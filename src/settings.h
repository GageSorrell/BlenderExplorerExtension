#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace blender_explorer {

struct Settings {
    std::filesystem::path blenderExecutablePath;
    std::vector<std::string> supportedFormats;

    bool SupportsExtension(std::string_view extension) const;
};

struct SettingsReadResult {
    std::optional<Settings> settings;
    // Explorer can use the available settings silently. Setup and the launcher can show this message.
    std::optional<std::string> repairMessage;
};

class SettingsError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class SettingsStore {
public:
    // All processes pass the same absolute path to the existing per-user installation directory.
    explicit SettingsStore(std::filesystem::path installDirectory);

    SettingsReadResult Read() const;

    // A successful probe returns discovered extensions, including an empty list when appropriate.
    // Returns false if the probe failed or settings already exist. Existing files are preserved.
    using Probe = std::function<std::optional<std::vector<std::string>>(const std::filesystem::path&)>;
    bool InitializeAfterProbe(const std::filesystem::path& executable, const Probe& probe) const;

    // Call after a successful replacement probe. Throws SettingsError if the edit needs repair.
    void UpdateExecutablePath(const std::filesystem::path& executable) const;

private:
    std::filesystem::path directory_;
};

}
