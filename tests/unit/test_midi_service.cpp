#include "hep/control/midi_json.hpp"
#include "hep/control/midi_service.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>

using namespace hep;
using namespace hep::control;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

GraphDesc gainGraph() {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"g1", "hep.gain", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g1", 0)}, {Endpoint::node("g1", 0), Endpoint::graphOutput(0)}};
    return g;
}

midi::Mapping gainCc(int cc) {
    midi::Mapping m;
    m.source = {"", midi::kOmni, midi::SourceType::ControlChange, cc, midi::kAnyBank};
    m.node = "g1";
    m.param = "gain_db";
    return m;
}

struct MidiServiceTest : ::testing::Test {
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    fs::path file = fs::path(HEP_TEST_TMP_DIR) / "midi-service.json";

    void SetUp() override {
        fs::remove(file);
        ASSERT_TRUE(plane.load(gainGraph()).ok);
    }
};

} // namespace

TEST_F(MidiServiceTest, MappedMessagesBecomeCommandsWithPlainValues) {
    MidiService midi(plane, file);
    ASSERT_TRUE(midi.setSettings({{}, {gainCc(7)}}));
    const auto r = midi.receive("FCB1010", midi::Message::cc(0, 7, 127), 0.0);
    ASSERT_EQ(r.commands.size(), 1u);
    EXPECT_EQ(r.commands[0].param, "gain_db");
    EXPECT_DOUBLE_EQ(r.commands[0].value, 24.0); // hep.gain tops out at +24 dB
    EXPECT_TRUE(r.activity);
}

TEST_F(MidiServiceTest, SettingsAreSavedAndReadBack) {
    {
        MidiService midi(plane, file);
        ASSERT_TRUE(midi.setSettings({{{"FCB1010", true, 2}}, {gainCc(7)}}));
    }
    MidiService again(plane, file);
    ASSERT_EQ(again.settings().mappings.size(), 1u);
    EXPECT_EQ(again.settings().ports[0].channel, 2);
    EXPECT_TRUE(parseMidiSettings(R"({"version":1})").errors.empty());
}

TEST_F(MidiServiceTest, LearnTakesTheNextControllerAsTheSource) {
    MidiService midi(plane, file);
    midi::Mapping pending;
    pending.action = midi::Action::Bypass;
    pending.node = "g1";
    pending.mode = midi::Mode::Toggle;
    midi.learn(pending);
    EXPECT_TRUE(midi.learning());
    EXPECT_FALSE(midi.receive("FCB1010", midi::Message::noteOff(0, 3), 0.0).learned) << "a release does not teach";
    const auto r = midi.receive("FCB1010", midi::Message::cc(4, 21, 127), 0.1);
    EXPECT_TRUE(r.learned);
    EXPECT_TRUE(r.commands.empty()) << "the teaching press does not act";
    EXPECT_FALSE(midi.learning());
    ASSERT_EQ(midi.settings().mappings.size(), 1u);
    const auto& m = midi.settings().mappings[0];
    EXPECT_TRUE(m.source.port.empty()) << "any port: names change with the USB socket";
    EXPECT_EQ(m.source.channel, 5);
    EXPECT_EQ(m.source.number, 21);
    EXPECT_EQ(m.mode, midi::Mode::Toggle);
}

TEST_F(MidiServiceTest, LearningAgainReplacesTheSameTarget) {
    MidiService midi(plane, file);
    ASSERT_TRUE(midi.setSettings({{}, {gainCc(7)}}));
    midi.learn(gainCc(0));
    midi.receive("p", midi::Message::cc(0, 9, 1), 0.0);
    ASSERT_EQ(midi.settings().mappings.size(), 1u) << "one controller per learned target: relearning moves it";
    EXPECT_EQ(midi.settings().mappings[0].source.number, 9);
}

TEST_F(MidiServiceTest, ActivityIsThrottledPerPort) {
    MidiService midi(plane, file);
    EXPECT_TRUE(midi.receive("a", midi::Message::cc(0, 1, 1), 1.000).activity);
    EXPECT_FALSE(midi.receive("a", midi::Message::cc(0, 1, 2), 1.010).activity);
    EXPECT_TRUE(midi.receive("b", midi::Message::cc(0, 1, 2), 1.010).activity);
    EXPECT_TRUE(midi.receive("a", midi::Message::cc(0, 1, 3), 1.060).activity);
    const auto doc = json::parse(MidiService::activityMessage("a", midi::Message::program(2, 4)));
    EXPECT_EQ(doc["message"], "pc");
    EXPECT_EQ(doc["channel"], 3);
    EXPECT_EQ(doc["number"], 4);
}

TEST_F(MidiServiceTest, StateListsConnectedAndConfiguredPorts) {
    MidiService midi(plane, file);
    ASSERT_TRUE(midi.setSettings({{{"Old pedal", false, 0}}, {}}));
    EXPECT_TRUE(midi.setConnectedPorts({"FCB1010"}));
    EXPECT_FALSE(midi.setConnectedPorts({"FCB1010"}));
    const auto doc = json::parse(midi.stateMessage());
    EXPECT_EQ(doc["type"], "midi");
    ASSERT_EQ(doc["ports"].size(), 2u);
    EXPECT_EQ(doc["ports"][0]["port"], "FCB1010");
    EXPECT_EQ(doc["ports"][0]["connected"], true);
    EXPECT_EQ(doc["ports"][0]["enabled"], true);
    EXPECT_EQ(doc["ports"][1]["connected"], false);
    EXPECT_TRUE(doc["learning"].is_null());
}
