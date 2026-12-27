// The engine as a plugin runs it (ADR-0006 §5, local mode): no device, the DAW
// drives the audio, the state is the graph document saved in the project.

#include "hep/plugin/local_engine.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <mutex>
#include <vector>

using namespace hep::plugin;
using json = nlohmann::json;

namespace {

constexpr std::uint32_t kFrames = 64;

// Mono in on port 0, gain, both outputs: what a guitar insert looks like.
const char* kGainGraph = R"({
  "version": 1, "io": { "inputs": 1, "outputs": 2 },
  "nodes": [ { "id": "g1", "type": "hep.gain", "params": { "gain_db": 0 } } ],
  "connections": [ { "from": "in:0", "to": "g1:0" },
                   { "from": "g1:0", "to": "out:0" }, { "from": "g1:0", "to": "out:1" } ]
})";

const char* kDriveGraph = R"({
  "version": 1, "io": { "inputs": 1, "outputs": 1 },
  "nodes": [ { "id": "d1", "type": "hep.drive" } ],
  "connections": [ { "from": "in:0", "to": "d1:0" }, { "from": "d1:0", "to": "out:0" } ]
})";

LocalEngineOptions options(const char* graph = kGainGraph) {
    LocalEngineOptions o;
    o.initialGraphJson = graph;
    o.hostName = "Test DAW";
    return o;
}

// Runs one block; returns the peak of each output.
std::array<float, 2> run(LocalEngine& engine, float input, bool inPlace = false) {
    std::vector<float> left(kFrames, input), right(kFrames, 0.0f);
    std::vector<float> outL(kFrames, 0.0f), outR(kFrames, 0.0f);
    std::array<const float*, 2> in{left.data(), right.data()};
    std::array<float*, 2> out{inPlace ? left.data() : outL.data(), inPlace ? right.data() : outR.data()};
    engine.process(in.data(), 2, out.data(), 2, kFrames, false);
    const auto peak = [](const float* p) {
        float m = 0.0f;
        for (std::uint32_t i = 0; i < kFrames; ++i) m = std::max(m, std::abs(p[i]));
        return m;
    };
    return {peak(out[0]), peak(out[1])};
}

json find(const std::vector<std::string>& messages, const std::string& type) {
    for (const auto& m : messages) {
        const json j = json::parse(m);
        if (j["type"] == type) return j;
    }
    return {};
}

} // namespace

TEST(PluginEngine, RejectsAnInvalidInitialGraph) {
    auto o = options();
    o.initialGraphJson = "{ not json";
    EXPECT_THROW(LocalEngine engine(o), std::invalid_argument);
}

TEST(PluginEngine, ProcessesAudioOnceActive) {
    LocalEngine engine(options());
    EXPECT_FALSE(engine.active());
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    EXPECT_TRUE(engine.active());
    run(engine, 0.5f); // the graph is adopted at the start of the first block
    const auto peaks = run(engine, 0.5f);
    EXPECT_NEAR(peaks[0], 0.5f, 1e-3f);
    EXPECT_NEAR(peaks[1], 0.5f, 1e-3f);
}

TEST(PluginEngine, ProcessesInPlace) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    run(engine, 0.5f, true);
    const auto peaks = run(engine, 0.5f, true);
    EXPECT_NEAR(peaks[0], 0.5f, 1e-3f);
    EXPECT_NEAR(peaks[1], 0.5f, 1e-3f); // R was overwritten while L was still being read
}

TEST(PluginEngine, BlocksLargerThanAnnouncedAreSplit) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(48000.0, 16).ok); // the host then sends kFrames anyway
    run(engine, 0.25f);
    const auto peaks = run(engine, 0.25f);
    EXPECT_NEAR(peaks[0], 0.25f, 1e-3f);
}

TEST(PluginEngine, SilentUntilActive) {
    LocalEngine engine(options());
    const auto peaks = run(engine, 0.5f);
    EXPECT_EQ(peaks[0], 0.0f);
}

TEST(PluginEngine, HelloDescribesTheHost) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(44100.0, 128).ok);
    const json hello = find(engine.welcome(), "hello");
    EXPECT_EQ(hello["mode"], "plugin");
    EXPECT_EQ(hello["device"], "Test DAW");
    EXPECT_EQ(hello["sampleRate"], 44100.0);
    EXPECT_EQ(hello["bufferFrames"], 128);
}

TEST(PluginEngine, ActivatingTellsTheClientsTheNewStream) {
    LocalEngine engine(options());
    std::vector<std::string> sent;
    engine.setListener([&](const std::vector<std::string>& messages) {
        sent.insert(sent.end(), messages.begin(), messages.end());
    });
    ASSERT_TRUE(engine.activate(96000.0, 256).ok);
    EXPECT_EQ(find(sent, "hello")["sampleRate"], 96000.0);
    EXPECT_FALSE(find(sent, "graph").is_null());
}

TEST(PluginEngine, StateCarriesTheLiveGraph) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    const auto out = engine.handle(R"({"type":"param.set","id":1,"node":"g1","param":"gain_db","value":-6})");
    ASSERT_EQ(json::parse(out.reply.at(0))["type"], "ack");

    const json state = json::parse(engine.saveState());
    EXPECT_EQ(state["format"], "hephaestus.plugin");
    EXPECT_EQ(state["version"], 1);
    EXPECT_EQ(state["graph"]["nodes"][0]["params"]["gain_db"], -6.0);

    LocalEngine other(options());
    ASSERT_TRUE(other.loadState(engine.saveState()).ok);
    ASSERT_TRUE(other.activate(48000.0, kFrames).ok);
    run(other, 1.0f);
    const auto peaks = run(other, 1.0f);
    EXPECT_NEAR(peaks[0], std::pow(10.0f, -6.0f / 20.0f), 2e-2f);
}

TEST(PluginEngine, LoadingAStateTellsTheClients) {
    LocalEngine source(options());
    source.handle(R"({"type":"param.set","node":"g1","param":"gain_db","value":-12})");
    LocalEngine engine(options());
    std::vector<std::string> sent;
    engine.setListener([&](const std::vector<std::string>& m) { sent.insert(sent.end(), m.begin(), m.end()); });
    ASSERT_TRUE(engine.loadState(source.saveState()).ok);
    EXPECT_EQ(find(sent, "graph")["graph"]["nodes"][0]["params"]["gain_db"], -12.0);
}

TEST(PluginEngine, ABadStateChangesNothing) {
    LocalEngine engine(options());
    engine.handle(R"({"type":"param.set","node":"g1","param":"gain_db","value":-3})");
    const std::string before = engine.saveState();
    EXPECT_FALSE(engine.loadState("garbage").ok);
    EXPECT_FALSE(engine.loadState(R"({"format":"other","version":1,"graph":{}})").ok);
    EXPECT_FALSE(engine.loadState(R"({"format":"hephaestus.plugin","version":99,"graph":{}})").ok);
    const auto bad = engine.loadState(R"({"format":"hephaestus.plugin","version":1,"graph":{"version":1,"nodes":[{"id":"x","type":"nope"}]}})");
    EXPECT_FALSE(bad.ok);
    EXPECT_FALSE(bad.message.empty());
    EXPECT_EQ(engine.saveState(), before);
}

TEST(PluginEngine, ReportsTheGraphLatency) {
    LocalEngine gain(options());
    ASSERT_TRUE(gain.activate(48000.0, kFrames).ok);
    EXPECT_EQ(gain.latencySamples(), 0u);

    LocalEngine drive(options(kDriveGraph));
    ASSERT_TRUE(drive.activate(48000.0, kFrames).ok);
    EXPECT_GT(drive.latencySamples(), 0u);
}

TEST(PluginEngine, DeviceSelectionIsRefused) {
    LocalEngine engine(options());
    const auto out = engine.handle(R"({"type":"device.select","id":3,"device":"hep.sim"})");
    const json reply = json::parse(out.reply.at(0));
    EXPECT_EQ(reply["type"], "error");
    EXPECT_EQ(reply["code"], "unsupported");
}

TEST(PluginEngine, TelemetryIsAMessage) {
    LocalEngine engine(options());
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    run(engine, 0.5f);
    const json t = json::parse(engine.telemetry(10.0));
    EXPECT_EQ(t["type"], "telemetry");
    EXPECT_EQ(t["host"]["sampleRate"], 48000.0);
}

TEST(PluginEngine, OpensTheRigLibraryOfTheApp) {
    const std::filesystem::path dir = std::filesystem::path(HEP_TEST_TMP_DIR) / "plugin-rigs";
    std::filesystem::remove_all(dir);
    auto o = options();
    o.rigsDir = dir / "rigs";
    o.midiFile = dir / "plugin-midi.json";
    LocalEngine engine(o);
    ASSERT_TRUE(engine.activate(48000.0, kFrames).ok);
    engine.handle(R"({"type":"param.set","node":"g1","param":"gain_db","value":-4})");
    const auto saved = engine.handle(R"({"type":"rig.save","id":1,"name":"Clean"})");
    ASSERT_EQ(json::parse(saved.reply.at(0))["type"], "ack");
    EXPECT_TRUE(std::filesystem::exists(dir / "rigs"));

    LocalEngine other(o); // another instance, another project: same library
    const json rigs = find(other.welcome(), "rigs");
    ASSERT_EQ(rigs["rigs"].size(), 1u);
    const auto loaded = other.handle(R"({"type":"rig.load","id":2,"name":"Clean"})");
    ASSERT_EQ(json::parse(loaded.reply.at(0))["type"], "ack");
    EXPECT_EQ(json::parse(other.saveState())["graph"]["nodes"][0]["params"]["gain_db"], -4.0);
}

TEST(PluginEngine, WithoutALibraryRigsAreUnavailable) {
    LocalEngine engine(options());
    const auto out = engine.handle(R"({"type":"rig.list","id":1})");
    EXPECT_EQ(json::parse(out.reply.at(0))["code"], "unavailable");
}

TEST(PluginEngine, AStateWithWrongTypesIsRefusedWithoutThrowing) {
    LocalEngine engine(options());
    const std::string before = engine.saveState();
    for (const char* bad : {R"({"format":5,"version":1,"graph":{}})",
                            R"({"format":"hephaestus.plugin","version":"1","graph":{}})",
                            R"({"format":"hephaestus.plugin","version":1.5,"graph":{}})",
                            R"({"format":"hephaestus.plugin","version":1,"graph":[]})", "[]", "null", ""}) {
        Outcome outcome;
        EXPECT_NO_THROW(outcome = engine.loadState(bad)) << bad;
        EXPECT_FALSE(outcome.ok) << bad;
    }
    EXPECT_EQ(engine.saveState(), before);
}
