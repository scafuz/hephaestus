// MIDI and the rig library through the protocol: messages from controllers
// change the graph and every client hears about it; settings, learn, rigs.

#include "hep/control/midi_service.hpp"
#include "hep/control/protocol.hpp"
#include "hep/control/rig_store.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>

using namespace hep;
using namespace hep::control;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

GraphDesc gainGraph(double db = 0.0) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"g1", "hep.gain", {}, {{"gain_db", db}}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g1", 0)}, {Endpoint::node("g1", 0), Endpoint::graphOutput(0)}};
    return g;
}

struct MidiProtocol : ::testing::Test {
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};
    fs::path dir = fs::path(HEP_TEST_TMP_DIR) / "midi-protocol";
    std::unique_ptr<MidiService> midi;
    std::unique_ptr<RigStore> rigs;

    void SetUp() override {
        fs::remove_all(dir);
        ASSERT_TRUE(plane.load(gainGraph()).ok);
        midi = std::make_unique<MidiService>(plane, dir / "midi.json");
        rigs = std::make_unique<RigStore>(dir / "rigs");
        handler.attachMidi(midi.get(), rigs.get());
    }
    json reply(const std::string& msg) {
        const auto out = handler.handle(msg);
        EXPECT_EQ(out.reply.size(), 1u);
        return json::parse(out.reply.at(0));
    }
    static std::vector<std::string> types(const std::vector<std::string>& messages) {
        std::vector<std::string> t;
        for (const auto& m : messages) t.push_back(json::parse(m)["type"]);
        return t;
    }
};

} // namespace

TEST_F(MidiProtocol, WelcomeAddsMidiAndRigs) {
    const auto t = types(handler.welcome());
    EXPECT_EQ(t.size(), 8u);
    EXPECT_EQ(t[6], "midi");
    EXPECT_EQ(t[7], "rigs");
}

TEST_F(MidiProtocol, SettingsAreValidatedSavedAndBroadcast) {
    const auto out = handler.handle(R"({"type":"midi.settings","id":1,"settings":{"mappings":[
        {"message":"cc","number":7,"action":"param","node":"g1","param":"gain_db"}]}})");
    EXPECT_EQ(json::parse(out.reply.at(0))["type"], "ack");
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(out.broadcast[0])["mappings"].size(), 1u);
    EXPECT_TRUE(fs::exists(dir / "midi.json"));
    const auto bad = reply(R"({"type":"midi.settings","settings":{"mappings":[{"message":"cc","number":999,"action":"tap"}]}})");
    EXPECT_EQ(bad["code"], "invalid_settings");
    EXPECT_EQ(bad["diagnostics"][0]["path"], "/mappings/0");
}

TEST_F(MidiProtocol, AControllerMovesAParameterForEveryone) {
    reply(R"({"type":"midi.settings","settings":{"mappings":[{"message":"cc","number":7,"action":"param","node":"g1","param":"gain_db"},
        {"message":"cc","number":8,"action":"bypass","node":"g1","mode":"toggle"}]}})");
    auto out = handler.midiInput("FCB1010", midi::Message::cc(0, 7, 127), 1.0);
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"midi.activity", "param"}));
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), 24.0);
    out = handler.midiInput("FCB1010", midi::Message::cc(0, 8, 127), 2.0);
    EXPECT_EQ(types(out.broadcast).back(), "bypass");
    EXPECT_TRUE(plane.graph().nodes[0].bypass);
}

TEST_F(MidiProtocol, LearnMakesAMappingFromTheNextController) {
    const auto out = handler.handle(R"({"type":"midi.learn","id":2,"mapping":{"action":"param","node":"g1","param":"gain_db"}})");
    EXPECT_FALSE(json::parse(out.broadcast.at(0))["learning"].is_null());
    const auto learned = handler.midiInput("FCB1010", midi::Message::cc(2, 11, 64), 1.0);
    const auto t = types(learned.broadcast);
    EXPECT_NE(std::find(t.begin(), t.end(), "midi"), t.end());
    ASSERT_EQ(midi->settings().mappings.size(), 1u);
    EXPECT_EQ(midi->settings().mappings[0].source.number, 11);
    EXPECT_EQ(reply(R"({"type":"midi.learn","mapping":{"action":"param","node":"nope","param":"x"}})")["code"], "unknown_node");
    EXPECT_EQ(reply(R"({"type":"midi.learn","mapping":{"action":"param","node":"g1","param":"x"}})")["code"], "unknown_param");
    reply(R"({"type":"midi.learn","mapping":{"action":"tap"}})");
    EXPECT_TRUE(midi->learning());
    reply(R"({"type":"midi.learn.cancel"})");
    EXPECT_FALSE(midi->learning());
}

TEST_F(MidiProtocol, RigsAreSavedLoadedByProgramChangeAndRemoved) {
    plane.setParam("g1", "gain_db", -6.0);
    auto out = handler.handle(R"({"type":"rig.save","id":3,"name":"Quiet"})");
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"rigs"}));
    plane.setParam("g1", "gain_db", 6.0);
    reply(R"({"type":"midi.settings","settings":{"mappings":[{"message":"pc","number":4,"action":"rig","rig":"Quiet"}]}})");
    out = handler.midiInput("FCB1010", midi::Message::program(0, 4), 1.0);
    EXPECT_EQ(types(out.broadcast).back(), "graph");
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), -6.0);
    EXPECT_EQ(plane.graph().name, "Quiet");

    EXPECT_EQ(reply(R"({"type":"rig.load","name":"Quiet"})")["type"], "ack");
    EXPECT_EQ(reply(R"({"type":"rig.load","name":"Missing"})")["code"], "not_found");
    EXPECT_EQ(reply(R"({"type":"rig.save","name":""})")["code"], "invalid_name");
    const auto graph = json::parse(handler.graphMessage())["graph"];
    EXPECT_EQ(reply(json{{"type", "rig.save"}, {"name", "From editor"}, {"graph", graph}}.dump())["type"], "ack");
    EXPECT_EQ(rigs->names().size(), 2u);
    EXPECT_EQ(reply(R"({"type":"rig.remove","name":"Quiet"})")["type"], "ack");
    EXPECT_EQ(reply(R"({"type":"rig.list"})")["rigs"], (json{"From editor"}));
}

TEST_F(MidiProtocol, WithoutMidiTheMessagesAreRefused) {
    ProtocolHandler bare{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};
    const auto out = bare.handle(R"({"type":"rig.list"})");
    EXPECT_EQ(json::parse(out.reply.at(0))["code"], "unavailable");
    EXPECT_EQ(bare.welcome().size(), 6u);
}

namespace {
// A LIVE show in the graph's ui: two snapshots of g1's gain.
const char* kShowUi = R"({"type":"graph.ui","ui":{"kind":"live","current":-1,"snapshots":[
    {"name":"Soft","values":{"g1":{"gain_db":-12}}},{"name":"Loud","values":{"g1":{"gain_db":6},"gone":{"x":1}}}]}})";
} // namespace

TEST_F(MidiProtocol, SnapshotRecallAppliesTheValuesAndTheCurrentOne) {
    reply(kShowUi);
    auto out = handler.handle(R"({"type":"snapshot.recall","id":2,"index":1})");
    const json ack = json::parse(out.reply.at(0));
    ASSERT_EQ(ack["type"], "ack") << ack.dump();
    EXPECT_EQ(ack["applied"], 1);
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"params", "ui"}));
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), 6.0);
    EXPECT_EQ(json::parse(plane.graph().uiJson)["current"], 1);
    out = handler.handle(R"({"type":"snapshot.recall","id":3,"index":1})");
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"ui"})) << "nothing differs: no params";
    EXPECT_EQ(reply(R"({"type":"snapshot.recall","index":5})")["code"], "not_found");
    EXPECT_EQ(reply(R"({"type":"snapshot.recall","index":"x"})")["code"], "bad_request");
}

TEST_F(MidiProtocol, SnapshotRecallNeedsAShow) {
    EXPECT_EQ(reply(R"({"type":"snapshot.recall","index":0})")["code"], "no_show");
}

TEST_F(MidiProtocol, ControllersRecallSnapshotsAndStepThroughThem) {
    reply(kShowUi);
    reply(R"({"type":"midi.settings","settings":{"mappings":[{"message":"pc","number":9,"action":"snapshot","snapshot":2},
        {"message":"cc","number":80,"action":"snapshot.next"},{"message":"cc","number":81,"action":"snapshot.prev"}]}})");
    auto out = handler.midiInput("FCB1010", midi::Message::program(0, 9), 1.0);
    EXPECT_EQ(types(out.broadcast).back(), "ui");
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), 6.0);
    handler.midiInput("FCB1010", midi::Message::cc(0, 81, 127), 2.0);
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), -12.0);
    EXPECT_EQ(json::parse(plane.graph().uiJson)["current"], 0);
    handler.midiInput("FCB1010", midi::Message::cc(0, 81, 0), 2.5);
    out = handler.midiInput("FCB1010", midi::Message::cc(0, 81, 127), 3.0);
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"midi.activity"})) << "no snapshot before the first";
    handler.midiInput("FCB1010", midi::Message::cc(0, 80, 127), 4.0);
    EXPECT_EQ(json::parse(plane.graph().uiJson)["current"], 1);
    const auto saved = json::parse(reply(R"({"type":"midi.state"})").dump());
    EXPECT_EQ(saved["mappings"][0]["snapshot"], 2);
}

TEST_F(MidiProtocol, AMalformedShowNeverThrowsFromAPedal) {
    reply(R"({"type":"midi.settings","settings":{"mappings":[{"message":"cc","number":80,"action":"snapshot.next"},
        {"message":"cc","number":81,"action":"snapshot.prev"}]}})");
    reply(R"({"type":"graph.ui","ui":{"kind":5}})");
    EXPECT_NO_THROW(handler.midiInput("FCB1010", midi::Message::cc(0, 80, 127), 1.0));
    reply(R"({"type":"graph.ui","ui":{"kind":"live","current":9223372036854775807,"snapshots":[{"values":{}}]}})");
    EXPECT_NO_THROW(handler.midiInput("FCB1010", midi::Message::cc(0, 80, 0), 2.0));
    EXPECT_NO_THROW(handler.midiInput("FCB1010", midi::Message::cc(0, 80, 127), 3.0));
    reply(R"({"type":"graph.ui","ui":{"kind":"live","current":-9223372036854775807,"snapshots":[{"values":{}}]}})");
    handler.midiInput("FCB1010", midi::Message::cc(0, 81, 127), 4.0);
    EXPECT_EQ(reply(R"({"type":"snapshot.recall","index":0})")["type"], "ack");
}
