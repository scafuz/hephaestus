#include "hep/control/graph_json.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/sidechain.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace hep;

namespace {

const NodeRegistry& registry() {
    static const NodeRegistry r = NodeRegistry::withBuiltins();
    return r;
}

constexpr PrepareSpec kSpec{48000.0, 32};

double ampOfDb(double db) { return std::pow(10.0, db / 20.0); }

bool hasError(const CompileResult& r, const std::string& prefix) {
    return std::any_of(r.errors.begin(), r.errors.end(),
                       [&](const Diagnostic& d) { return d.path.rfind(prefix, 0) == 0; });
}

// in:0 → src → out:0 ; in:1 → dst → out:1. dst.gain_db follows src's level.
GraphDesc drivenGain(SidechainMap map, std::string source = "src") {
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 2;
    NodeSpec dst{"dst", "hep.gain", {}, {{"gain_db", 0.0}}};
    dst.sidechains["gain_db"] = SidechainSpec{std::move(source), map};
    g.nodes = {{"src", "hep.gain", {}, {}}, dst};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("src", 0)},
                     {Endpoint::node("src", 0), Endpoint::graphOutput(0)},
                     {Endpoint::graphInput(1), Endpoint::node("dst", 0)},
                     {Endpoint::node("dst", 0), Endpoint::graphOutput(1)}};
    return g;
}

// Runs `seconds` with a constant source amplitude and a constant 0.01 into dst; returns dst's last sample.
float run(CompiledGraph& g, double sourceAmp, double seconds) {
    const std::uint32_t frames = kSpec.maxBlockFrames;
    std::vector<float> a(frames, static_cast<float>(sourceAmp)), b(frames, 0.01f), o0(frames), o1(frames);
    const float* in[2] = {a.data(), b.data()};
    float* out[2] = {o0.data(), o1.data()};
    const auto blocks = static_cast<std::uint32_t>(seconds * kSpec.sampleRate / frames);
    for (std::uint32_t i = 0; i < blocks; ++i) {
        g.process(ProcessContext{frames, true, 120.0}, ConstAudioBus{in, 2}, AudioBus{out, 2});
    }
    return o1[frames - 1];
}

double gainDbOf(float out) { return 20.0 * std::log10(static_cast<double>(out) / 0.01); }

std::uint32_t indexOf(const CompiledGraph& g, const std::string& id) {
    for (std::uint32_t i = 0; i < g.nodeCount(); ++i) {
        if (g.nodeId(i) == id) return i;
    }
    return UINT32_MAX;
}

} // namespace

// ---------------------------------------------------------------- mapping --

TEST(Sidechain, LevelScaleSpansSixtyDecibels) {
    EXPECT_DOUBLE_EQ(sidechainLevel(1.0), 127.0);
    EXPECT_DOUBLE_EQ(sidechainLevel(2.0), 127.0);
    EXPECT_NEAR(sidechainLevel(ampOfDb(-30.0)), 63.5, 1e-9);
    EXPECT_NEAR(sidechainLevel(ampOfDb(-60.0)), 0.0, 1e-9);
    EXPECT_DOUBLE_EQ(sidechainLevel(0.0), 0.0);
    EXPECT_DOUBLE_EQ(sidechainLevel(-1.0), 0.0);
}

TEST(Sidechain, OutputStretchesTheInputWindowAndInverts) {
    const SidechainMap m{40.0, 100.0, 10.0, 70.0};
    EXPECT_DOUBLE_EQ(sidechainOutput(m, 0.0), 10.0);
    EXPECT_DOUBLE_EQ(sidechainOutput(m, 40.0), 10.0);
    EXPECT_DOUBLE_EQ(sidechainOutput(m, 70.0), 40.0);
    EXPECT_DOUBLE_EQ(sidechainOutput(m, 127.0), 70.0);
    const SidechainMap inverted{0.0, 127.0, 127.0, 0.0};
    EXPECT_DOUBLE_EQ(sidechainOutput(inverted, 127.0), 0.0);
    EXPECT_DOUBLE_EQ(sidechainOutput(inverted, 0.0), 127.0);
}

TEST(Sidechain, ParamTravelHonoursTaperStepsAndChoices) {
    const auto hz = continuousParam("f", "F", "Hz", 20.0, 20000.0, 1000.0, 0.0).withTaper(ParamTaper::Logarithmic);
    EXPECT_NEAR(paramFromNormalized(hz, 0.5), std::sqrt(20.0 * 20000.0), 1e-6);
    const auto db = continuousParam("g", "G", "dB", -12.0, 12.0, 0.0, 0.0).withStep(0.5);
    EXPECT_DOUBLE_EQ(paramFromNormalized(db, 0.51), 0.0);
    const auto choice = enumParam("m", "M", {"a", "b", "c"}, 0);
    EXPECT_DOUBLE_EQ(paramFromNormalized(choice, 0.4), 1.0);
    EXPECT_DOUBLE_EQ(paramFromNormalized(choice, 0.9), 2.0);
    const auto onOff = boolParam("b", "B", false, 0.0);
    EXPECT_DOUBLE_EQ(paramFromNormalized(onOff, 0.4), 0.0);
    EXPECT_DOUBLE_EQ(paramFromNormalized(onOff, 0.6), 1.0);
    EXPECT_DOUBLE_EQ(paramFromNormalized(db, 7.0), 12.0);
}

TEST(Sidechain, MapChecksRangesAndOrder) {
    EXPECT_TRUE(checkSidechainMap({}).empty());
    EXPECT_TRUE(checkSidechainMap({0, 127, 127, 0}).empty());
    EXPECT_FALSE(checkSidechainMap({60, 60, 0, 127}).empty());
    EXPECT_FALSE(checkSidechainMap({80, 20, 0, 127}).empty());
    EXPECT_FALSE(checkSidechainMap({-1, 127, 0, 127}).empty());
    EXPECT_FALSE(checkSidechainMap({0, 127, 0, 128}).empty());
    EXPECT_FALSE(checkSidechainMap({0, std::nan(""), 0, 127}).empty());
    EXPECT_FALSE(canSidechain(triggerParam("t", "T")));
    EXPECT_TRUE(canSidechain(enumParam("m", "M", {"a", "b"}, 0)));
}

// ------------------------------------------------------------- validation --

TEST(Sidechain, CompilerRejectsBadRoutes) {
    EXPECT_TRUE(hasError(compileGraph(drivenGain({}, "nope"), registry(), kSpec), "/nodes/1/sidechain/gain_db/source"));
    EXPECT_TRUE(hasError(compileGraph(drivenGain({90, 10, 0, 127}), registry(), kSpec), "/nodes/1/sidechain/gain_db"));

    GraphDesc unknownParam = drivenGain({});
    unknownParam.nodes[1].sidechains["nope"] = SidechainSpec{"src", {}};
    EXPECT_TRUE(hasError(compileGraph(unknownParam, registry(), kSpec), "/nodes/1/sidechain/nope"));

    EXPECT_TRUE(compileGraph(drivenGain({}, "dst"), registry(), kSpec).ok()) << "a block may follow itself";
}

TEST(Sidechain, CompilerCapsTheRouteCount) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    for (std::uint32_t i = 0; i <= kMaxSidechains / 2; ++i) {
        NodeSpec n{"n" + std::to_string(i), "hep.gain", {}, {}};
        n.sidechains["gain_db"] = SidechainSpec{"n0", {}};
        n.sidechains["mute"] = SidechainSpec{"n0", {}};
        g.nodes.push_back(n);
    }
    g.connections = {{Endpoint::node("n0", 0), Endpoint::graphOutput(0)}};
    EXPECT_TRUE(hasError(compileGraph(g, registry(), kSpec), "/nodes"));
}

// ---------------------------------------------------------------- runtime --

TEST(Sidechain, ParameterFollowsTheSourceLevel) {
    auto r = compileGraph(drivenGain({0, 127, 0, 127}), registry(), kSpec);
    ASSERT_TRUE(r.ok()) << r.errors.front().message;
    // -30 dBFS → 63.5 → middle of -120..+24 dB = -48 dB (step 0.1).
    EXPECT_NEAR(gainDbOf(run(*r.graph, ampOfDb(-30.0), 0.5)), -48.0, 0.2);
    // Full scale → top of the range.
    EXPECT_NEAR(gainDbOf(run(*r.graph, 1.0, 0.5)), 24.0, 0.2);
}

TEST(Sidechain, ReleaseIsSlowerThanAttack) {
    auto r = compileGraph(drivenGain({0, 127, 0, 127}), registry(), kSpec);
    ASSERT_TRUE(r.ok());
    run(*r.graph, 1.0, 0.3);
    const double after10ms = gainDbOf(run(*r.graph, ampOfDb(-30.0), 0.01));
    EXPECT_GT(after10ms, 0.0) << "the envelope still holds most of the peak";
    EXPECT_NEAR(gainDbOf(run(*r.graph, ampOfDb(-30.0), 1.0)), -48.0, 0.3);
}

TEST(Sidechain, InvertedMapLowersTheValueWhenLoud) {
    auto r = compileGraph(drivenGain({0, 127, 127, 0}), registry(), kSpec);
    ASSERT_TRUE(r.ok());
    EXPECT_LT(gainDbOf(run(*r.graph, 1.0, 0.5)), -100.0);
}

TEST(Sidechain, ManualChangesWaitUntilTheSidechainIsRemoved) {
    auto r = compileGraph(drivenGain({0, 127, 0, 127}), registry(), kSpec);
    ASSERT_TRUE(r.ok());
    const auto addr = r.graph->findParam("dst", "gain_db");
    ASSERT_TRUE(addr.has_value());
    run(*r.graph, ampOfDb(-30.0), 0.3);
    r.graph->setParam(*addr, 12.0);
    EXPECT_NEAR(gainDbOf(run(*r.graph, ampOfDb(-30.0), 0.01)), -48.0, 0.2);
}

TEST(Sidechain, TelemetryReportsTheDrivenValue) {
    auto r = compileGraph(drivenGain({0, 127, 0, 127}), registry(), kSpec);
    ASSERT_TRUE(r.ok());
    run(*r.graph, ampOfDb(-30.0), 0.5);
    const NodeReading dst = r.graph->readNode(indexOf(*r.graph, "dst"));
    ASSERT_EQ(dst.modIds, std::vector<std::string>{"gain_db"});
    ASSERT_EQ(dst.mods.size(), 1u);
    EXPECT_NEAR(dst.mods[0], -48.0, 0.2);
    EXPECT_TRUE(r.graph->readNode(indexOf(*r.graph, "src")).modIds.empty());
}

TEST(Sidechain, DownstreamSourceDrivesWithOneBlockDelay) {
    // dst is processed before src: it reads src's envelope of the block before.
    GraphDesc g = drivenGain({0, 127, 0, 127});
    g.connections.push_back({Endpoint::node("dst", 0), Endpoint::node("src", 1)});
    g.nodes[0].config["channels"] = 2.0;
    auto r = compileGraph(g, registry(), kSpec);
    ASSERT_TRUE(r.ok()) << r.errors.front().message;
    EXPECT_NEAR(gainDbOf(run(*r.graph, ampOfDb(-30.0), 0.5)), -48.0, 0.5);
}

// ------------------------------------------------------------------- JSON --

TEST(SidechainJson, RoundTrips) {
    const std::string text = control::graphToJson(drivenGain({10, 100, 127, 20}));
    const auto doc = nlohmann::json::parse(text);
    const auto& sc = doc["nodes"][1]["sidechain"]["gain_db"];
    EXPECT_EQ(sc["source"], "src");
    EXPECT_EQ(sc["in"], nlohmann::json::array({10.0, 100.0}));
    EXPECT_EQ(sc["out"], nlohmann::json::array({127.0, 20.0}));
    EXPECT_FALSE(doc["nodes"][0].contains("sidechain"));

    const auto back = control::parseGraphJson(text);
    ASSERT_TRUE(back.graph.has_value()) << back.errors.front().message;
    const SidechainSpec& s = back.graph->nodes[1].sidechains.at("gain_db");
    EXPECT_EQ(s.source, "src");
    EXPECT_DOUBLE_EQ(s.map.inMin, 10.0);
    EXPECT_DOUBLE_EQ(s.map.inMax, 100.0);
    EXPECT_DOUBLE_EQ(s.map.outMin, 127.0);
    EXPECT_DOUBLE_EQ(s.map.outMax, 20.0);
}

TEST(SidechainJson, DefaultsTheRangesAndRejectsBadShapes) {
    const std::string base = R"({"version":1,"io":{"inputs":1,"outputs":1},"nodes":[{"id":"g","type":"hep.gain","sidechain":)";
    const auto ok = control::parseGraphJson(base + R"({"gain_db":{"source":"g"}}}]})");
    ASSERT_TRUE(ok.graph.has_value()) << ok.errors.front().message;
    EXPECT_DOUBLE_EQ(ok.graph->nodes[0].sidechains.at("gain_db").map.outMax, 127.0);

    for (const char* bad : {R"([])", R"({"gain_db":3})", R"({"gain_db":{}})", R"({"gain_db":{"source":"g","in":[1]}})",
                            R"({"gain_db":{"source":"g","out":["a","b"]}})"}) {
        const auto r = control::parseGraphJson(base + bad + "}]}");
        EXPECT_FALSE(r.graph.has_value()) << bad;
    }
}
