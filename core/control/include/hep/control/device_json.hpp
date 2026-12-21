#pragma once

// JSON and storage for the device layer: I/O profiles, device lists and the
// negotiated stream setup shown to the user/UI.
//
// Profile document, version 1. Ports are logical graph ports, channels are
// physical device channels, both 0-based in the file (the CLI and the UI show
// them 1-based). Ports not listed keep the auto mapping; "name" is optional.
// {
//   "version": 1, "id": "umc404hd-home", "name": "UMC404HD, guitar on input 3",
//   "match": { "uid": "AppleUSBAudioEngine:...", "nameContains": "UMC404HD", "inputs": 4, "outputs": 4 },
//   "inputs":  [ { "port": 0, "channel": 2 }, { "port": 2, "channel": null } ],
//   "outputs": [ { "port": 0, "name": "Monitors L", "channel": 0 } ]
// }
// "match" needs at least one criterion; the most specific match wins
// (uid > nameContains > channel counts).

#include "hep/audio/device.hpp"
#include "hep/audio/io_profile.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

struct ProfileParseResult {
    std::optional<audio::IoProfile> profile;
    std::vector<Diagnostic> errors;
};

ProfileParseResult parseIoProfile(std::string_view text);
std::string profileToJson(const audio::IoProfile& profile, int indent = 2);

// Per-user profile directory: macOS ~/Library/Application Support/Hephaestus/devices,
// Linux $XDG_CONFIG_HOME/hephaestus/devices (default ~/.config/...). Empty if
// the home directory is unknown.
std::string userProfileDirectory();

// Search order: user directory first (personal profiles win ties), then the
// project's configs/devices.
std::vector<std::string> defaultProfileDirectories();

// Loads every *.json profile of each directory (files sorted by name). Invalid
// files and duplicate ids are skipped and reported; missing directories are
// silently ignored.
std::vector<audio::IoProfile> loadProfiles(const std::vector<std::string>& directories,
                                           std::vector<Diagnostic>& errors);

// Writes <directory>/<profile.id>.json atomically (temp file + rename),
// creating the directory. Returns the path. Throws std::runtime_error.
std::string saveProfile(const audio::IoProfile& profile, const std::string& directory);

std::string devicesToJson(const std::vector<audio::DeviceInfo>& devices, int indent = 2);

std::string streamSetupToJson(const audio::StreamConfig& config, const audio::ChannelMap& map,
                              const std::vector<Diagnostic>& notes, int indent = 2);

} // namespace hep::control
