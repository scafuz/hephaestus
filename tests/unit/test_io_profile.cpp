#include "hep/audio/io_profile.hpp"

#include <gtest/gtest.h>

using namespace hep;
using namespace hep::audio;

namespace {

DeviceInfo dev(std::string name, std::uint32_t in, std::uint32_t out, std::string uid = "uid-1") {
    DeviceInfo d;
    d.uid = std::move(uid);
    d.name = std::move(name);
    d.inputChannels = in;
    d.outputChannels = out;
    return d;
}

IoProfile byCount(std::string id, std::uint32_t in, std::uint32_t out) {
    IoProfile p;
    p.id = std::move(id);
    p.match.inputChannels = in;
    p.match.outputChannels = out;
    return p;
}

bool anyWarningContains(const std::vector<Diagnostic>& ws, const std::string& text) {
    for (const auto& w : ws) {
        if (w.message.find(text) != std::string::npos) return true;
    }
    return false;
}

} // namespace

// --- auto mapping: any interface, no configuration -------------------------

TEST(IoProfileAuto, FourByFourGetsTheFirstReferencePorts) {
    const auto r = buildChannelMap(nullptr, 8, 8, 4, 4);
    ASSERT_TRUE(r.map);
    const ChannelMap& m = *r.map;
    EXPECT_EQ(m.profileId, "auto");
    EXPECT_EQ(m.inputs, (std::vector<std::int32_t>{0, 1, 2, 3, -1, -1, -1, -1}));
    EXPECT_EQ(m.outputs, (std::vector<std::int32_t>{0, 1, 2, 3, -1, -1, -1, -1}));
    EXPECT_EQ(m.inputNames[0], "Guitar Hi-Z 1");
    EXPECT_EQ(m.inputNames[3], "FX Return 1 R");
    EXPECT_EQ(m.outputNames[2], "FX Send 1 L");
    ASSERT_EQ(r.warnings.size(), 2u); // one summary line per direction
    EXPECT_TRUE(anyWarningContains(r.warnings, "FX Return 2 L, FX Return 2 R, AUX In L, AUX In R"));
}

TEST(IoProfileAuto, EightByEightIsCompleteAndSilent) {
    const auto r = buildChannelMap(nullptr, 8, 8, 8, 8);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->inputs[7], 7);
    EXPECT_TRUE(r.warnings.empty());
}

TEST(IoProfileAuto, LargerInterfaceLeavesExtraChannelsFree) {
    const auto r = buildChannelMap(nullptr, 8, 8, 18, 20);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->outputs.size(), 8u);
    EXPECT_TRUE(r.warnings.empty());
}

TEST(IoProfileAuto, PortsBeyondTheReferenceGetGenericNames) {
    EXPECT_EQ(referencePortName(false, 8), "In 9");
    EXPECT_EQ(referencePortName(true, 11), "Out 12");
}

// --- profiles ----------------------------------------------------------------

TEST(IoProfile, MostSpecificMatchWins) {
    IoProfile named = byCount("named", 4, 4);
    named.match.nameContains = "umc404";
    IoProfile mine = byCount("mine", 4, 4);
    mine.match.uid = "uid-1";
    const std::vector<IoProfile> profiles = {byCount("count", 4, 4), named, mine};

    EXPECT_EQ(matchProfile(profiles, dev("UMC404HD 192k", 4, 4, "uid-1"))->id, "mine");
    EXPECT_EQ(matchProfile(profiles, dev("UMC404HD 192k", 4, 4, "uid-2"))->id, "named");
    EXPECT_EQ(matchProfile(profiles, dev("Other 4x4", 4, 4, "uid-3"))->id, "count");
    EXPECT_EQ(matchProfile(profiles, dev("Stereo", 2, 2)), nullptr);
    EXPECT_EQ(matchingProfiles(profiles, dev("UMC404HD 192k", 4, 4, "uid-1")).size(), 3u);
}

TEST(IoProfile, EmptyMatchRuleNeverMatches) {
    IoProfile any;
    any.id = "any";
    EXPECT_EQ(matchProfile({any}, dev("Anything", 2, 2)), nullptr);
}

TEST(IoProfile, UnlistedPortsKeepTheAutoMapping) {
    IoProfile p = byCount("guitar-on-3", 4, 4);
    p.inputs = {{0, "", 2u}, {2, "", std::nullopt}}; // guitar on input 3, FX return 1 L disconnected
    const auto r = buildChannelMap(&p, 8, 8, 4, 4);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->inputs, (std::vector<std::int32_t>{2, 1, -1, 3, -1, -1, -1, -1}));
    EXPECT_EQ(r.map->inputNames[0], "Guitar Hi-Z 1"); // empty name → reference name
    EXPECT_EQ(r.map->outputs[0], 0);
}

TEST(IoProfile, OutputBindingTakesItsChannelFromTheAutoMapping) {
    IoProfile p = byCount("mains-on-3-4", 4, 4);
    p.outputs = {{0, "Monitors L", 2u}, {1, "Monitors R", 3u}};
    const auto r = buildChannelMap(&p, 8, 8, 4, 4);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->outputs, (std::vector<std::int32_t>{2, 3, -1, -1, -1, -1, -1, -1}));
    EXPECT_EQ(r.map->outputNames[0], "Monitors L");
}

TEST(IoProfile, ChannelBeyondTheDeviceWarns) {
    IoProfile p = byCount("wide", 4, 4);
    p.inputs = {{0, "", 7u}};
    const auto r = buildChannelMap(&p, 8, 8, 4, 4);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->inputs[0], ChannelMap::kUnbound);
    EXPECT_TRUE(anyWarningContains(r.warnings, "device has only 4"));
}

TEST(IoProfile, RejectsConflictingBindings) {
    IoProfile p = byCount("bad", 4, 4);
    p.outputs = {{0, "", 0u}, {1, "", 0u}};
    EXPECT_FALSE(buildChannelMap(&p, 2, 2, 4, 4).map);
    p.outputs = {};
    p.inputs = {{0, "", 3u}, {0, "", 2u}};
    EXPECT_FALSE(buildChannelMap(&p, 4, 4, 4, 4).map);
    p.inputs = {{0, "", 0u}, {1, "", 0u}}; // input fan-out is fine
    EXPECT_TRUE(buildChannelMap(&p, 2, 2, 4, 4).map);
}

// --- per-run overrides -------------------------------------------------------

TEST(PortOverrides, ParsesOneBasedSpec) {
    std::vector<Diagnostic> errors;
    const auto o = parsePortOverrides("in1=3,out3=none,,out2=4", errors);
    ASSERT_TRUE(errors.empty());
    ASSERT_EQ(o.size(), 3u);
    EXPECT_FALSE(o[0].isOutput);
    EXPECT_EQ(o[0].port, 0u);
    EXPECT_EQ(o[0].channel, 2u);
    EXPECT_TRUE(o[1].isOutput);
    EXPECT_FALSE(o[1].channel.has_value());
    EXPECT_EQ(o[2].port, 1u);
}

TEST(PortOverrides, RejectsMalformedItems) {
    for (const char* bad : {"in0=1", "in1=0", "x1=2", "in1", "in1=abc", "out=2", "in1=2x"}) {
        std::vector<Diagnostic> errors;
        EXPECT_TRUE(parsePortOverrides(bad, errors).empty()) << bad;
        EXPECT_EQ(errors.size(), 1u) << bad;
    }
}

TEST(PortOverrides, MovesPortsAndStealsOutputChannels) {
    const auto base = *buildChannelMap(nullptr, 8, 8, 4, 4).map;
    std::vector<Diagnostic> errors;
    const auto r = applyOverrides(base, parsePortOverrides("in1=4,out3=1", errors), 4, 4);
    ASSERT_TRUE(r.map);
    EXPECT_EQ(r.map->inputs[0], 3);
    EXPECT_EQ(r.map->inputs[3], 3); // inputs may share a channel
    EXPECT_EQ(r.map->outputs[2], 0);
    EXPECT_EQ(r.map->outputs[0], ChannelMap::kUnbound); // Main L gave channel 1 away
    EXPECT_TRUE(anyWarningContains(r.warnings, "'Main L' gave output 1 to 'FX Send 1 L'"));
    EXPECT_EQ(r.map->profileId, "auto+overrides");
}

TEST(PortOverrides, RejectsChannelsTheDeviceDoesNotHave) {
    const auto base = *buildChannelMap(nullptr, 8, 8, 4, 4).map;
    EXPECT_FALSE(applyOverrides(base, {{false, 0, 4u}}, 4, 4).map);
    EXPECT_FALSE(applyOverrides(base, {{true, 9, 0u}}, 4, 4).map);
}

// --- personal profile round trip --------------------------------------------

TEST(IoProfile, ProfileForDeviceReproducesTheMap) {
    const DeviceInfo d = dev("UMC404HD 192k", 4, 4, "AppleUSBAudioEngine:BEHRINGER:UMC404HD 192k:1");
    const auto base = *buildChannelMap(nullptr, 8, 8, 4, 4).map;
    const auto custom = *applyOverrides(base, {{false, 0, 2u}}, 4, 4).map;
    const IoProfile p = profileForDevice(custom, d);
    EXPECT_EQ(p.match.uid, d.uid);
    EXPECT_EQ(p.id.rfind("umc404hd-192k-", 0), 0u);
    const std::vector<IoProfile> saved = {p};
    EXPECT_EQ(matchProfile(saved, d), &saved[0]);
    const auto rebuilt = *buildChannelMap(&p, 8, 8, 4, 4).map;
    EXPECT_EQ(rebuilt.inputs, custom.inputs);
    EXPECT_EQ(rebuilt.outputs, custom.outputs);
}

TEST(IoProfile, ReportsConnectionsToMissingPorts) {
    const auto map = *buildChannelMap(nullptr, 8, 8, 4, 4).map;
    GraphDesc g;
    g.numInputs = 8;
    g.numOutputs = 8;
    g.connections = {{Endpoint::graphInput(0), Endpoint::graphOutput(0)},  // fine
                     {Endpoint::graphInput(6), Endpoint::graphOutput(1)},  // AUX In L missing
                     {Endpoint::graphInput(1), Endpoint::graphOutput(7)}}; // AUX Out R missing
    const auto warnings = checkGraphAgainstMap(g, map);
    ASSERT_EQ(warnings.size(), 2u);
    EXPECT_EQ(warnings[0].path, "/connections/1/from");
    EXPECT_NE(warnings[0].message.find("AUX In L"), std::string::npos);
    EXPECT_EQ(warnings[1].path, "/connections/2/to");
}

TEST(ShiftMap, MovesBoundChannelsIntoACombinedDevice) {
    const auto built = buildChannelMap(nullptr, 2, 2, 1, 2);
    ASSERT_TRUE(built.map);
    const ChannelMap shifted = shiftMap(*built.map, 0, 4);
    EXPECT_EQ(shifted.inputs, (std::vector<std::int32_t>{0, ChannelMap::kUnbound}));
    EXPECT_EQ(shifted.outputs, (std::vector<std::int32_t>{4, 5}));
    EXPECT_EQ(shifted.inputNames, built.map->inputNames);
}
