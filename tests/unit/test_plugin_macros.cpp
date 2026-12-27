// Host parameters of the plugin: macro slots the DAW automates, each driving one
// or more block parameters or bypasses (ADR-0006 §5). Engine side only: the
// assignment UI comes with the control-surface work.

#include "hep/plugin/local_engine.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <vector>

using namespace hep::plugin;
using json = nlohmann::json;

namespace {

constexpr std::uint32_t kFrames = 64;

const char* kGraph = R"({
  "version": 1, "io": { "inputs": 1, "outputs": 2 },
  "nodes": [ { "id": "g1", "type": "hep.gain", "params": { "gain_db": 0 } },
             { "id": "g2", "type": "hep.gain", "params": { "gain_db": 0 } } ],
  "connections": [ { "from": "in:0", "to": "g1:0" }, { "from": "g1:0", "to": "g2:0" },
                   { "from": "g2:0", "to": "out:0" }, { "from": "g2:0", "to": "out:1" } ]
})";

LocalEngineOptions options() {
    LocalEngineOptions o;
    o.initialGraphJson = kGraph;
    return o;
}

MacroSlot gainMacro(double lo = 0.0, double hi = 127.0) {
    MacroSlot slot;
    slot.name = "Level";
    slot.targets.push_back({false, "g1", "gain_db", lo, hi});
    return slot;
}

float lastSample(LocalEngine& engine, int blocks) {
    std::vector<float> in(kFrames, 1.0f), outL(kFrames), outR(kFrames);
    const float* ins[1] = {in.data()};
    float* outs[2] = {outL.data(), outR.data()};
    for (int i = 0; i < blocks; ++i) engine.process(ins, 1, outs, 2, kFrames, false);
    return outL.back();
}

json graphParam(LocalEngine& engine, const std::string& node) {
    const json state = json::parse(engine.saveState());
    for (const auto& n : state["graph"]["nodes"]) {
        if (n["id"] == node) return n;
    }
    return {};
}

} // namespace

TEST(PluginMacros, ThereAreSixteenSlotsEmptyAtFirst) {
    LocalEngine engine(options());
    EXPECT_EQ(kMacroSlots, 16u);
    EXPECT_TRUE(engine.macro(0).targets.empty());
    EXPECT_EQ(engine.macroValue(15), 0.0);
}

TEST(PluginMacros, AutomationDrivesTheParameterInTheSameBlock) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.setMacro(0, gainMacro()).ok);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    engine.beginBlock();
    engine.setMacroValue(0, 0.0); // travel 0 = -120 dB: silence
    EXPECT_EQ(engine.macroValue(0), 0.0);
    EXPECT_EQ(lastSample(engine, 100), 0.0f);
}

TEST(PluginMacros, TheRangeSpansTheKnobTravel) {
    LocalEngine engine(options());
    // gain_db is linear -120..24: travel 127 * 120/144 is 0 dB, so the macro spans -120..0 dB.
    ASSERT_TRUE(engine.setMacro(0, gainMacro(0.0, 127.0 * 120.0 / 144.0)).ok);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    engine.beginBlock();
    engine.setMacroValue(0, 1.0);
    EXPECT_NEAR(lastSample(engine, 100), 1.0f, 1e-3f);
}

TEST(PluginMacros, TheDocumentFollowsWhatTheHostDid) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.setMacro(0, gainMacro()).ok);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    std::vector<std::string> sent;
    engine.setListener([&](const std::vector<std::string>& m) { sent.insert(sent.end(), m.begin(), m.end()); });
    engine.beginBlock();
    engine.setMacroValue(0, 1.0);
    engine.telemetry(0.0); // the control side catches up
    EXPECT_NEAR(graphParam(engine, "g1")["params"]["gain_db"].get<double>(), 24.0, 1e-9);
    bool told = false;
    for (const auto& m : sent) {
        const json j = json::parse(m);
        if (j["type"] == "param" && j["node"] == "g1") told = true;
    }
    EXPECT_TRUE(told);
}

TEST(PluginMacros, OneSlotDrivesSeveralTargetsAndBypass) {
    LocalEngine engine(options());
    MacroSlot slot;
    slot.targets.push_back({false, "g1", "gain_db", 0.0, 127.0});
    slot.targets.push_back({true, "g2", "", 0.0, 127.0});
    ASSERT_TRUE(engine.setMacro(3, slot).ok);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    engine.beginBlock();
    engine.setMacroValue(3, 0.75);
    engine.telemetry(0.0);
    EXPECT_TRUE(graphParam(engine, "g2").value("bypass", false));
    engine.beginBlock();
    engine.setMacroValue(3, 0.25);
    engine.telemetry(0.0);
    EXPECT_FALSE(graphParam(engine, "g2").value("bypass", false));
}

TEST(PluginMacros, InvalidAssignmentsAreRefused) {
    LocalEngine engine(options());
    EXPECT_FALSE(engine.setMacro(16, gainMacro()).ok);
    MacroSlot slot;
    slot.targets.push_back({false, "", "gain_db", 0.0, 127.0});
    EXPECT_FALSE(engine.setMacro(0, slot).ok);
    slot.targets = {{false, "g1", "gain_db", -1.0, 127.0}};
    EXPECT_FALSE(engine.setMacro(0, slot).ok);
    slot.targets = std::vector<MacroTarget>(kMaxMacroTargets + 1, MacroTarget{false, "g1", "gain_db", 0.0, 127.0});
    EXPECT_FALSE(engine.setMacro(0, slot).ok);
}

TEST(PluginMacros, ATargetMissingFromTheGraphIsKeptAndIgnored) {
    LocalEngine engine(options());
    MacroSlot slot;
    slot.targets.push_back({false, "gone", "gain_db", 0.0, 127.0}); // a rig without it, maybe the next one has it
    ASSERT_TRUE(engine.setMacro(0, slot).ok);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    engine.beginBlock();
    engine.setMacroValue(0, 1.0);
    engine.telemetry(0.0);
    EXPECT_EQ(engine.macro(0).targets.size(), 1u);
}

TEST(PluginMacros, SlotsAndValuesTravelWithTheState) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.setMacro(2, gainMacro(10.0, 100.0)).ok);
    engine.setMacroValue(2, 0.4); // inactive: the host restores values before activating
    LocalEngine other(options());
    ASSERT_TRUE(other.loadState(engine.saveState()).ok);
    EXPECT_EQ(other.macro(2).name, "Level");
    ASSERT_EQ(other.macro(2).targets.size(), 1u);
    EXPECT_EQ(other.macro(2).targets[0].rangeLo, 10.0);
    EXPECT_EQ(other.macro(2).targets[0].rangeHi, 100.0);
    EXPECT_NEAR(other.macroValue(2), 0.4, 1e-6);
}

TEST(PluginMacros, AnOlderStateWithoutMacrosStillLoads) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.setMacro(0, gainMacro()).ok);
    const json state = json::parse(R"({"format":"hephaestus.plugin","version":1})");
    json full = state;
    full["graph"] = json::parse(kGraph);
    ASSERT_TRUE(engine.loadState(full.dump()).ok);
    EXPECT_TRUE(engine.macro(0).targets.empty()); // the project's state wins, macros included
}

TEST(PluginMacros, TheProtocolListsAndSetsSlots) {
    LocalEngine engine(options());
    auto out = engine.handle(R"({"type":"macro.set","id":1,"index":4,"name":"Drive",
        "targets":[{"node":"g1","param":"gain_db","range":[0,127]},{"node":"g2","bypass":true}]})");
    ASSERT_EQ(json::parse(out.reply.at(0))["type"], "ack");
    ASSERT_FALSE(out.broadcast.empty());
    EXPECT_EQ(json::parse(out.broadcast[0])["type"], "macros");
    EXPECT_EQ(engine.macro(4).targets.size(), 2u);
    EXPECT_TRUE(engine.macro(4).targets[1].bypass);

    out = engine.handle(R"({"type":"macro.list","id":2})");
    const json macros = json::parse(out.reply.at(0));
    EXPECT_EQ(macros["type"], "macros");
    ASSERT_EQ(macros["macros"].size(), 16u);
    EXPECT_EQ(macros["macros"][4]["name"], "Drive");

    out = engine.handle(R"({"type":"macro.set","id":3,"index":99,"targets":[]})");
    EXPECT_EQ(json::parse(out.reply.at(0))["code"], "invalid_value");
    out = engine.handle(R"({"type":"macro.set","id":4,"index":"x"})");
    EXPECT_EQ(json::parse(out.reply.at(0))["code"], "bad_request");
}

TEST(PluginMacros, TheWelcomeIncludesTheSlots) {
    LocalEngine engine(options());
    bool found = false;
    for (const auto& m : engine.welcome()) found = found || json::parse(m)["type"] == "macros";
    EXPECT_TRUE(found);
}

TEST(PluginMacros, ChangesAreAnnouncedToThePlugin) {
    LocalEngine engine(options());
    int calls = 0;
    engine.setMacrosChanged([&] { ++calls; });
    ASSERT_TRUE(engine.setMacro(0, gainMacro()).ok);
    engine.handle(R"({"type":"macro.set","index":1,"name":"x","targets":[]})");
    EXPECT_EQ(calls, 2);
}

TEST(PluginTempo, TheHostTempoReachesTheEngineAndTheDocument) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    std::vector<std::string> sent;
    engine.setListener([&](const std::vector<std::string>& m) { sent.insert(sent.end(), m.begin(), m.end()); });
    engine.setHostTempo(97.5); // audio thread, from the transport
    engine.setHostTempo(97.5); // unchanged: nothing more to tell
    engine.telemetry(0.0);
    EXPECT_EQ(json::parse(engine.saveState())["graph"]["tempo"], 97.5);
    int tempos = 0;
    for (const auto& m : sent) {
        const json j = json::parse(m);
        if (j["type"] == "tempo") {
            ++tempos;
            EXPECT_EQ(j["bpm"], 97.5);
        }
    }
    EXPECT_EQ(tempos, 1);
}

TEST(PluginTempo, OutOfRangeTempoIsClamped) {
    LocalEngine engine(options());
    engine.setHostTempo(1000.0);
    engine.telemetry(0.0);
    EXPECT_EQ(json::parse(engine.saveState())["graph"]["tempo"], 300.0);
    engine.setHostTempo(std::nan(""));
    engine.telemetry(0.0);
    EXPECT_EQ(json::parse(engine.saveState())["graph"]["tempo"], 300.0);
}
