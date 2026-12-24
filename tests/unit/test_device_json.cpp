#include "hep/control/device_json.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>

using namespace hep;
using namespace hep::control;

TEST(DeviceJson, ParsesProfile) {
    const auto r = parseIoProfile(R"({
      "version": 1, "id": "mac-4x4", "name": "4x4",
      "match": { "nameContains": "scarlett", "inputs": 4, "outputs": 4 },
      "inputs": [ { "port": 0, "name": "Guitar Hi-Z 1", "channel": 0 } ],
      "outputs": [ { "port": 0, "name": "Main L", "channel": 2 }, { "port": 6, "name": "AUX Out L", "channel": null } ]
    })");
    ASSERT_TRUE(r.profile) << r.errors.front().message;
    EXPECT_EQ(r.profile->id, "mac-4x4");
    EXPECT_EQ(r.profile->match.nameContains, "scarlett");
    EXPECT_EQ(*r.profile->match.inputChannels, 4u);
    EXPECT_EQ(r.profile->outputs[0].channel, 2u);
    EXPECT_FALSE(r.profile->outputs[1].channel.has_value());
}

TEST(DeviceJson, ReportsProfileErrors) {
    const auto r = parseIoProfile(R"({ "version": "1", "id": "", "inputs": [ { "name": "x", "port": -1 } ] })");
    EXPECT_FALSE(r.profile);
    EXPECT_GE(r.errors.size(), 4u);
    EXPECT_FALSE(parseIoProfile("not json").profile);
}

TEST(DeviceJson, ShippedProfilesAreValid) {
    std::vector<Diagnostic> errors;
    loadProfiles({HEP_SOURCE_DIR "/configs/devices"}, errors);
    EXPECT_TRUE(errors.empty()) << errors.front().path << ": " << errors.front().message;
}

TEST(DeviceJson, MissingDirectoriesAreIgnored) {
    std::vector<Diagnostic> errors;
    EXPECT_TRUE(loadProfiles({"/definitely/not/here"}, errors).empty());
    EXPECT_TRUE(errors.empty());
}

TEST(DeviceJson, ProfileMayOmitNamesAndBindings) {
    const auto r = parseIoProfile(R"({ "version": 1, "id": "mine", "match": { "uid": "abc" },
        "inputs": [ { "port": 0, "channel": 2 } ] })");
    ASSERT_TRUE(r.profile) << r.errors.front().message;
    EXPECT_EQ(r.profile->match.uid, "abc");
    EXPECT_TRUE(r.profile->inputs[0].name.empty());
    EXPECT_TRUE(r.profile->outputs.empty());
}

TEST(DeviceJson, SaveThenLoadRoundTripsAndUserDirectoryWinsTies) {
    const std::string root = std::string(HEP_TEST_TMP_DIR) + "/profiles-save";
    std::filesystem::remove_all(root);
    audio::IoProfile p;
    p.id = "umc404hd-home";
    p.name = "UMC404HD";
    p.match.uid = "uid-1";
    p.inputs = {{0, "", 2u}, {2, "Return", std::nullopt}};
    const std::string path = saveProfile(p, root + "/user");
    EXPECT_TRUE(std::filesystem::exists(path));
    EXPECT_FALSE(std::filesystem::exists(root + "/user/.umc404hd-home.json.tmp"));

    std::filesystem::create_directories(root + "/shared");
    std::ofstream(root + "/shared/x.json") << R"({ "version": 1, "id": "umc404hd-home", "match": { "inputs": 4 } })";
    std::vector<Diagnostic> errors;
    const auto loaded = loadProfiles({root + "/user", root + "/shared"}, errors);
    ASSERT_EQ(loaded.size(), 1u);
    EXPECT_EQ(errors.size(), 1u); // the shared duplicate id is reported and skipped
    EXPECT_EQ(loaded[0].match.uid, "uid-1");
    EXPECT_EQ(loaded[0].inputs[0].channel, 2u);
    EXPECT_EQ(loaded[0].inputs[1].name, "Return");
    EXPECT_FALSE(loaded[0].inputs[1].channel.has_value());
}

TEST(DeviceJson, SaveRejectsIdsThatEscapeTheDirectory) {
    audio::IoProfile p;
    p.match.uid = "x";
    for (const char* id : {"", "../evil", "a/b", ".hidden"}) {
        p.id = id;
        EXPECT_THROW(saveProfile(p, std::string(HEP_TEST_TMP_DIR) + "/profiles-bad"), std::runtime_error) << id;
    }
}

TEST(DeviceJson, StreamSetupListsPortsWithNullForUnavailable) {
    audio::StreamConfig cfg;
    cfg.device.name = "USB 4x4";
    cfg.sampleRate = 48000.0;
    cfg.bufferFrames = 32;
    cfg.inputChannels = 4;
    cfg.outputChannels = 4;
    const auto map = *audio::buildChannelMap(nullptr, 8, 2, 4, 4).map;
    const auto j = nlohmann::json::parse(streamSetupToJson(cfg, map, {}));
    EXPECT_EQ(j["deviceInputs"], 4);
    EXPECT_EQ(j["inputPorts"][3]["channel"], 3);
    EXPECT_TRUE(j["inputPorts"][5]["channel"].is_null());
    EXPECT_EQ(j["profile"], "auto");
}

TEST(DeviceJson, RejectsProfilesWithoutMatchOrWithDuplicates) {
    EXPECT_FALSE(parseIoProfile(R"({ "version": 1, "id": "x", "name": "x", "match": {},
        "inputs": [], "outputs": [] })").profile);
    EXPECT_FALSE(parseIoProfile(R"({ "version": 1, "id": "x", "name": "x", "match": { "inputs": 2 },
        "inputs": [ { "port": 0, "name": "a", "channel": 0 }, { "port": 0, "name": "b", "channel": 1 } ],
        "outputs": [] })").profile);
    EXPECT_FALSE(parseIoProfile(R"({ "version": 1, "id": "x", "name": "x", "match": { "inputs": 2 },
        "inputs": [],
        "outputs": [ { "port": 0, "name": "a", "channel": 1 }, { "port": 1, "name": "b", "channel": 1 } ] })").profile);
}

TEST(DeviceJson, DuplicateProfileIdsInDirectoryAreRejected) {
    const std::string dir = std::string(HEP_TEST_TMP_DIR) + "/profiles-dup";
    std::filesystem::create_directories(dir);
    const char* doc = R"({ "version": 1, "id": "same", "name": "x", "match": { "inputs": 2 },
        "inputs": [], "outputs": [] })";
    std::ofstream(dir + "/a.json") << doc;
    std::ofstream(dir + "/b.json") << doc;
    std::vector<Diagnostic> errors;
    EXPECT_EQ(loadProfiles({dir}, errors).size(), 1u);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_NE(errors[0].message.find("duplicate profile id"), std::string::npos);
}

TEST(DeviceJson, DeviceListCarriesTheCommonRatesEachDeviceOffers) {
    audio::DeviceInfo d;
    d.uid = "x";
    d.name = "Range";
    d.inputChannels = d.outputChannels = 2;
    d.sampleRates = {{44100, 44100}, {88200, 96000}};
    const auto j = nlohmann::json::parse(devicesToJson({d}));
    EXPECT_EQ(j["devices"][0]["commonSampleRates"], nlohmann::json::array({44100.0, 88200.0, 96000.0}));
}

TEST(DeviceJson, DeviceListSaysWhichDriver) {
    audio::DeviceInfo d;
    d.uid = "BuiltIn";
    d.name = "MacBook Pro Speakers";
    d.driver = "coreaudio";
    const auto doc = nlohmann::json::parse(devicesToJson({d}));
    ASSERT_TRUE(doc.contains("devices"));
    EXPECT_EQ(doc["devices"][0]["driver"], "coreaudio");
}
