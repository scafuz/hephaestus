#pragma once

// Unit profiles (ADR-0006 §1): one software, editions are hardware profiles.
// configs/units/<id>.json says which edition a board is and what it can do;
// the machine is matched by platform and board model, and local audio by its
// sound cards. Nothing is locked: a profile only sets defaults and tells the
// UI what to offer.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

struct UnitCapabilities {
    bool localAudio = false;    // an instrument interface: RIG and LIVE on the unit itself
    bool networkInsert = false; // DAW inserts over Ethernet (the remote plugin)
    bool display = false;       // a screen can show the UI (kiosk)
    std::uint32_t maxSessions = 1;
};

struct UnitProfile {
    std::string id;
    std::string edition;
    std::string platform;                // "linux", "macos", "windows", or "*"
    std::string model;                   // part of the board model; empty matches any
    std::vector<std::string> audioCards; // card ids giving local audio; "*" = any, "x*" = prefix
    std::vector<std::string> ignoreCards;
    std::string home = "rig"; // the app the unit starts on: "rig" or "live"
    UnitCapabilities capabilities;
};

// What the machine reports about itself.
struct MachineFacts {
    std::string platform;
    std::string model;                   // e.g. /proc/device-tree/model
    std::vector<std::string> duplexCards; // ids of sound cards with inputs and outputs
    std::string hostname;
};

struct UnitInfo {
    std::string profile; // id of the matched profile, empty for none
    std::string edition;
    std::string platform;
    std::string model;
    std::string hostname;
    std::string home;
    UnitCapabilities capabilities;
};

std::optional<UnitProfile> parseUnitProfile(std::string_view text, std::vector<std::string>& errors);
// Every *.json of `dir`, in name order; errors name the file.
std::vector<UnitProfile> loadUnitProfiles(const std::filesystem::path& dir, std::vector<std::string>& errors);

// The most specific profile that matches (an exact platform beats "*", a model
// beats none); "generic" with local audio from any card when none does.
UnitInfo detectUnit(const std::vector<UnitProfile>& profiles, const MachineFacts& machine);

// {"unit": {...}, "capabilities": {...}}, the fields hello carries.
std::string unitToJson(const UnitInfo& unit);

} // namespace hep::control
