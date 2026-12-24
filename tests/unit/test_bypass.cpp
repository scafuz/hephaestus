// Per-node bypass (spec §7.2): the node's inputs go straight to its outputs,
// with a short crossfade so a footswitch never clicks.

#include "hep/control/graph_json.hpp"
#include "hep/engine/engine.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;

namespace {

const NodeRegistry& registry() {
    static const NodeRegistry r = NodeRegistry::withBuiltins();
    return r;
}

// Mono in → gain (-20 dB) → out.
GraphDesc quietChain(bool bypassed) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    NodeSpec gain{"g", "hep.gain", {}, {{"gain_db", -20.0}}};
    gain.bypass = bypassed;
    g.nodes = {gain};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g", 0)}, {Endpoint::node("g", 0), Endpoint::graphOutput(0)}};
    return g;
}

std::vector<float> renderOnes(Engine& e, std::uint32_t frames, std::uint32_t block = 32) {
    std::vector<float> in(frames, 1.0f);
    std::vector<float> out(frames, 0.0f);
    for (std::uint32_t pos = 0; pos < frames; pos += block) {
        const float* ip = in.data() + pos;
        float* op = out.data() + pos;
        e.process(&ip, 1, &op, 1, std::min(block, frames - pos));
        e.collectGarbage();
    }
    return out;
}

std::unique_ptr<CompiledGraph> compile(const GraphDesc& g) {
    auto r = compileGraph(g, registry(), {48000.0, 32});
    EXPECT_TRUE(r.ok());
    return std::move(r.graph);
}

constexpr float kQuiet = 0.1f; // -20 dB

} // namespace

TEST(Bypass, ABypassedNodePassesItsInputThrough) {
    Engine e;
    e.publish(compile(quietChain(true)));
    const auto out = renderOnes(e, 4800);
    EXPECT_FLOAT_EQ(out.front(), 1.0f) << "bypassed from the first sample: no fade at load";
    EXPECT_FLOAT_EQ(out.back(), 1.0f);
}

TEST(Bypass, SwitchingFadesWithoutAJump) {
    Engine e;
    auto graph = compile(quietChain(false));
    const auto node = *graph->findNode("g");
    const auto gen = e.publish(std::move(graph));
    auto out = renderOnes(e, 4800);
    EXPECT_NEAR(out.back(), kQuiet, 1e-5f);

    ASSERT_TRUE(e.setBypass(gen, node, true));
    out = renderOnes(e, 4800);
    float biggestStep = 0.0f;
    for (std::size_t i = 1; i < out.size(); ++i) biggestStep = std::max(biggestStep, std::fabs(out[i] - out[i - 1]));
    EXPECT_LT(biggestStep, 0.01f) << "a 10 ms fade moves less than 1% per sample";
    EXPECT_FLOAT_EQ(out.back(), 1.0f);

    ASSERT_TRUE(e.setBypass(gen, node, false));
    out = renderOnes(e, 4800);
    EXPECT_NEAR(out.back(), kQuiet, 1e-5f);
}

TEST(Bypass, ExtraOutputsRepeatTheInputs) {
    // A mono-in, stereo-out block (pan) bypassed: both sides get the input.
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 2;
    NodeSpec pan{"p", "hep.pan", {}, {{"pan", 1.0}}};
    pan.bypass = true;
    g.nodes = {pan};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("p", 0)},
                     {Endpoint::node("p", 0), Endpoint::graphOutput(0)},
                     {Endpoint::node("p", 1), Endpoint::graphOutput(1)}};
    Engine e;
    e.publish(compile(g));
    std::vector<float> in(64, 0.5f), left(64), right(64);
    const float* ip = in.data();
    float* op[2] = {left.data(), right.data()};
    e.process(&ip, 1, op, 2, 64);
    EXPECT_FLOAT_EQ(left.back(), 0.5f);
    EXPECT_FLOAT_EQ(right.back(), 0.5f);
}

TEST(Bypass, UnknownNodesAndStaleGraphsAreRefused) {
    Engine e;
    auto graph = compile(quietChain(false));
    EXPECT_FALSE(graph->findNode("nope").has_value());
    const auto gen = e.publish(std::move(graph));
    EXPECT_FALSE(e.setBypass(gen + 5, 0, true));
}

TEST(Bypass, IsSavedInTheGraphDocument) {
    const auto text = control::graphToJson(quietChain(true), -1);
    EXPECT_NE(text.find("\"bypass\":true"), std::string::npos);
    const auto parsed = control::parseGraphJson(text);
    ASSERT_TRUE(parsed.errors.empty());
    EXPECT_TRUE(parsed.graph->nodes[0].bypass);
    EXPECT_EQ(control::graphToJson(quietChain(false), -1).find("bypass"), std::string::npos) << "omitted when off";
    const auto bad = control::parseGraphJson(R"({"version":1,"io":{"inputs":1,"outputs":1},
      "nodes":[{"id":"g","type":"hep.gain","bypass":1}],"connections":[]})");
    EXPECT_FALSE(bad.errors.empty());
}
