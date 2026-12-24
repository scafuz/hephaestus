#pragma once

// Where Hephaestus keeps the user's files on each system:
//   macOS    ~/Library/Application Support/Hephaestus      (data and config)
//   Windows  %APPDATA%\Hephaestus                          (data and config)
//   Linux    $XDG_DATA_HOME/hephaestus, $XDG_CONFIG_HOME/hephaestus
//            (defaults ~/.local/share/hephaestus, ~/.config/hephaestus)
// Assets and block presets live under `data`, device profiles under `config`.

#include <filesystem>
#include <functional>
#include <optional>

namespace hep::control {

enum class Platform { MacOS, Windows, Linux };

struct UserDirectories {
    std::filesystem::path data;
    std::filesystem::path config;
};

// Environment variable by name, as a path (wide on Windows, so accented user
// names survive); empty when unset.
using EnvLookup = std::function<std::filesystem::path(const char* name)>;

// The folders for `platform`, reading variables through `env`; empty when the
// user's home cannot be found.
std::optional<UserDirectories> userDirectories(Platform platform, const EnvLookup& env);

// The same for this process: the host platform and its environment.
std::optional<UserDirectories> userDirectories();

} // namespace hep::control
