// Unit profiles (ADR-0006 §1): which edition this machine is and what it can
// do, from the board model and the sound cards, never from a licence check.

#include "hep/control/unit_profile.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

using namespace hep::control;
namespace fs = std::filesystem;

namespace {

UnitProfile profile(const char* text) {
    std::vector<std::string> errors;
    auto p = parseUnitProfile(text, errors);
    EXPECT_TRUE(p.has_value()) << (errors.empty() ? "" : errors[0]);
    return p.value_or(UnitProfile{});
}

const char* kPi5 = R"({
  "format": "hephaestus.unit", "version": 1, "id": "pi5", "edition": "free",
  "platform": "linux", "model": "Raspberry Pi 5",
  "audioCards": ["*"], "ignoreCards": ["vc4hdmi*"],
  "networkInsert": true, "display": true, "maxSessions": 2, "home": "rig"
})";

const char* kDesktop = R"({
  "format": "hephaestus.unit", "version": 1, "id": "desktop", "edition": "desktop",
  "platform": "*", "audioCards": ["*"], "networkInsert": false, "display": true, "maxSessions": 1, "home": "rig"
})";

} // namespace

TEST(UnitProfile, APi5WithAHatHasLocalAudio) {
    const auto unit = detectUnit({profile(kPi5), profile(kDesktop)},
                                 {"linux", "Raspberry Pi 5 Model B Rev 1.0", {"vc4hdmi0", "sndrpihat"}, "heph"});
    EXPECT_EQ(unit.profile, "pi5");
    EXPECT_EQ(unit.edition, "free");
    EXPECT_TRUE(unit.capabilities.localAudio);
    EXPECT_TRUE(unit.capabilities.networkInsert);
    EXPECT_EQ(unit.capabilities.maxSessions, 2u);
    EXPECT_EQ(unit.hostname, "heph");
}

TEST(UnitProfile, APi5WithoutAHatIsDspOnly) {
    const auto unit = detectUnit({profile(kPi5), profile(kDesktop)}, {"linux", "Raspberry Pi 5 Model B", {"vc4hdmi0", "vc4hdmi1"}, "h"});
    EXPECT_EQ(unit.edition, "free");
    EXPECT_FALSE(unit.capabilities.localAudio); // HDMI is not an instrument interface
}

TEST(UnitProfile, AComputerIsTheDesktopEdition) {
    const auto unit = detectUnit({profile(kPi5), profile(kDesktop)}, {"macos", "", {"BuiltInMic"}, "mac"});
    EXPECT_EQ(unit.edition, "desktop");
    EXPECT_TRUE(unit.capabilities.localAudio);
    EXPECT_FALSE(unit.capabilities.networkInsert);
}

TEST(UnitProfile, NoMatchingProfileIsAGenericUnit) {
    const auto unit = detectUnit({profile(kPi5)}, {"linux", "Some board", {"usbaudio"}, "x"});
    EXPECT_EQ(unit.profile, "");
    EXPECT_EQ(unit.edition, "generic");
    EXPECT_TRUE(unit.capabilities.localAudio);
    EXPECT_EQ(unit.capabilities.maxSessions, 1u);
}

TEST(UnitProfile, MalformedProfilesSayWhy) {
    std::vector<std::string> errors;
    EXPECT_FALSE(parseUnitProfile("{ nope", errors));
    EXPECT_FALSE(errors.empty());
    errors.clear();
    EXPECT_FALSE(parseUnitProfile(R"({"format":"hephaestus.unit","version":1,"id":"x","edition":"free","platform":"linux","maxSessions":0})", errors));
    EXPECT_FALSE(errors.empty());
    errors.clear();
    EXPECT_FALSE(parseUnitProfile(R"({"format":"other","version":1})", errors));
}

TEST(UnitProfile, TheShippedProfilesAreValid) {
    const auto dir = fs::path(HEP_SOURCE_DIR) / "configs" / "units";
    std::vector<std::string> errors;
    const auto all = loadUnitProfiles(dir, errors);
    EXPECT_TRUE(errors.empty()) << errors[0];
    EXPECT_GE(all.size(), 2u);
}

TEST(UnitProfile, TheUnitAsJson) {
    const auto unit = detectUnit({profile(kPi5)}, {"linux", "Raspberry Pi 5", {"sndrpihat"}, "heph"});
    const auto j = nlohmann::json::parse(unitToJson(unit));
    EXPECT_EQ(j["unit"]["edition"], "free");
    EXPECT_EQ(j["unit"]["model"], "Raspberry Pi 5");
    EXPECT_EQ(j["capabilities"]["localAudio"], true);
    EXPECT_EQ(j["capabilities"]["maxSessions"], 2);
}

TEST(UnitProfile, TheMostSpecificProfileWinsWhateverTheOrder) {
    const auto unit = detectUnit({profile(kDesktop), profile(kPi5)}, {"linux", "Raspberry Pi 5", {}, "h"});
    EXPECT_EQ(unit.profile, "pi5");
}

// dsp-cli's view of the machine (apps/dsp-cli/machine_facts.cpp).
#include "machine_facts.hpp"

TEST(MachineFacts, AlsaCardIdsAndPairableDevices) {
    hep::audio::DeviceInfo hat;
    hat.uid = "hw:CARD=sndrpihat,DEV=0";
    hat.inputChannels = hat.outputChannels = 8;
    EXPECT_EQ(hep::cli::cardIdOf(hat), "sndrpihat");
    EXPECT_EQ(hep::cli::machineFacts({hat}, false).duplexCards, std::vector<std::string>{"sndrpihat"});

    hep::audio::DeviceInfo mic, speakers;
    mic.uid = "mic";
    mic.inputChannels = 1;
    speakers.uid = "spk";
    speakers.outputChannels = 2;
    EXPECT_EQ(hep::cli::machineFacts({mic, speakers}, true).duplexCards, std::vector<std::string>{"paired"});
    EXPECT_TRUE(hep::cli::machineFacts({mic, speakers}, false).duplexCards.empty()); // ALSA: two clocks
}
