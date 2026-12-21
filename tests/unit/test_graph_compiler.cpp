#include "hep/engine/compiled_graph.hpp"

#include <gtest/gtest.h>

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

bool hasError(const CompileResult& r, const std::string& pathPrefix) {
    return std::any_of(r.errors.begin(), r.errors.end(),
                       [&](const Diagnostic& d) { return d.path.rfind(pathPrefix, 0) == 0; });
}

GraphDesc simpleChain() {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 2;
    // Declared out of order on purpose: the compiler sorts topologically.
    g.nodes = {{"pan", "hep.pan", {}, {}}, {"gain", "hep.gain", {}, {{"gain_db", -6.0}}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("gain", 0)},
                     {Endpoint::node("gain", 0), Endpoint::node("pan", 0)},
                     {Endpoint::node("pan", 0), Endpoint::graphOutput(0)},
                     {Endpoint::node("pan", 1), Endpoint::graphOutput(1)}};
    return g;
}

} // namespace

TEST(GraphCompiler, CompilesValidChain) {
    const auto r = compileGraph(simpleChain(), registry(), kSpec);
    ASSERT_TRUE(r.ok()) << (r.errors.empty() ? "" : r.errors.front().message);
    EXPECT_EQ(r.graph->nodeCount(), 2u);
    EXPECT_EQ(r.graph->latencySamples(), 0u);
    EXPECT_TRUE(r.graph->findParam("gain", "gain_db").has_value());
    EXPECT_FALSE(r.graph->findParam("gain", "nope").has_value());
    EXPECT_FALSE(r.graph->findParam("nope", "gain_db").has_value());
}

TEST(GraphCompiler, RejectsUnknownTypeAndDuplicateOrReservedIds) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"a", "hep.gain", {}, {}}, {"a", "hep.gain", {}, {}}, {"in", "hep.gain", {}, {}},
               {"b", "hep.unknown", {}, {}}, {"bad id!", "hep.gain", {}, {}}};
    const auto r = compileGraph(g, registry(), kSpec);
    EXPECT_FALSE(r.ok());
    EXPECT_TRUE(hasError(r, "/nodes/1/id"));
    EXPECT_TRUE(hasError(r, "/nodes/2/id"));
    EXPECT_TRUE(hasError(r, "/nodes/3/type"));
    EXPECT_TRUE(hasError(r, "/nodes/4/id"));
}

TEST(GraphCompiler, RejectsBadParamsAndConfig) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"a", "hep.gain", {}, {{"gain_db", 99.0}}},
               {"b", "hep.gain", {}, {{"nope", 0.0}}},
               {"c", "hep.gain", {{"channels", 0}}, {}}};
    const auto r = compileGraph(g, registry(), kSpec);
    EXPECT_TRUE(hasError(r, "/nodes/0/params/gain_db"));
    EXPECT_TRUE(hasError(r, "/nodes/1/params/nope"));
    EXPECT_TRUE(hasError(r, "/nodes/2/config"));
}

TEST(GraphCompiler, RejectsBadEndpoints) {
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 2;
    g.nodes = {{"a", "hep.gain", {}, {}}};
    g.connections = {{Endpoint::graphInput(5), Endpoint::graphOutput(0)},   // input out of range
                     {Endpoint::graphOutput(0), Endpoint::graphOutput(1)},  // starts at an output
                     {Endpoint::graphInput(0), Endpoint::graphInput(1)},    // ends at an input
                     {Endpoint::graphInput(0), Endpoint::node("a", 3)},     // node port out of range
                     {Endpoint::graphInput(0), Endpoint::node("zz", 0)}};   // unknown node
    const auto r = compileGraph(g, registry(), kSpec);
    for (int i = 0; i < 5; ++i) {
        EXPECT_TRUE(hasError(r, "/connections/" + std::to_string(i))) << i;
    }
}

TEST(GraphCompiler, RejectsFeedbackLoops) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"a", "hep.gain", {}, {}}, {"b", "hep.gain", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("a", 0)},
                     {Endpoint::node("a", 0), Endpoint::node("b", 0)},
                     {Endpoint::node("b", 0), Endpoint::node("a", 0)},
                     {Endpoint::node("b", 0), Endpoint::graphOutput(0)}};
    const auto r = compileGraph(g, registry(), kSpec);
    ASSERT_FALSE(r.ok());
    EXPECT_NE(r.errors.front().message.find("feedback"), std::string::npos);
}

TEST(GraphCompiler, RejectsInvalidIoAndSpec) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 0;
    EXPECT_TRUE(hasError(compileGraph(g, registry(), kSpec), "/io/outputs"));
    g.numOutputs = 1;
    EXPECT_FALSE(compileGraph(g, registry(), PrepareSpec{0.0, 32}).ok());
    EXPECT_FALSE(compileGraph(g, registry(), PrepareSpec{48000.0, 0}).ok());
}

TEST(GraphCompiler, RejectsOutOfRangeConnectionGain) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.connections = {{Endpoint::graphInput(0), Endpoint::graphOutput(0), 40.0}};
    EXPECT_TRUE(hasError(compileGraph(g, registry(), kSpec), "/connections/0/gainDb"));
}

namespace {

// in:0/in:1 → <type> → out:0/out:1, with the node's config left empty.
GraphDesc stereoThrough(const std::string& type, NodeConfig config = {}) {
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 2;
    g.nodes = {{"fx", type, std::move(config), {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("fx", 0)},
                     {Endpoint::graphInput(1), Endpoint::node("fx", 1)},
                     {Endpoint::node("fx", 0), Endpoint::graphOutput(0)},
                     {Endpoint::node("fx", 1), Endpoint::graphOutput(1)}};
    return g;
}

} // namespace

TEST(GraphCompiler, MonoInputNodeFedOnTheRightBecomesStereo) {
    // No config: wiring the right input is enough (dual mono and stereo-input nodes alike).
    for (const char* type : {"hep.comp", "hep.drive", "hep.eq", "hep.chorus", "hep.delay", "hep.reverb"}) {
        const auto r = compileGraph(stereoThrough(type), registry(), kSpec);
        EXPECT_TRUE(r.ok()) << type << ": " << (r.errors.empty() ? "" : r.errors.front().path + " " + r.errors.front().message);
    }
}

TEST(GraphCompiler, InferredStereoKeepsTheTwoSidesApart) {
    auto g = stereoThrough("hep.gain");
    g.nodes[0].type = "hep.drive"; // dual mono: a signal on the left must not leak to the right
    const auto r = compileGraph(g, registry(), kSpec);
    ASSERT_TRUE(r.ok());
    std::vector<float> l(kSpec.maxBlockFrames, 0.5F), rIn(kSpec.maxBlockFrames, 0.0F);
    std::vector<float> outL(kSpec.maxBlockFrames), outR(kSpec.maxBlockFrames);
    const float* ins[2] = {l.data(), rIn.data()};
    float* outs[2] = {outL.data(), outR.data()};
    float peakL = 0.0F, peakR = 0.0F;
    for (int block = 0; block < 64; ++block) {
        r.graph->process({kSpec.maxBlockFrames}, {ins, 2}, {outs, 2});
        for (std::uint32_t i = 0; i < kSpec.maxBlockFrames; ++i) {
            peakL = std::max(peakL, std::abs(outL[i]));
            peakR = std::max(peakR, std::abs(outR[i]));
        }
    }
    EXPECT_GT(peakL, 0.01F);
    EXPECT_EQ(peakR, 0.0F);
}

TEST(GraphCompiler, ExplicitChannelsStillWinOverTheWiring) {
    // channels 1 written on purpose: the right input does not exist.
    EXPECT_TRUE(hasError(compileGraph(stereoThrough("hep.comp", {{"channels", 1}}), registry(), kSpec), "/connections"));
    // A node that cannot take a third channel still rejects port 2.
    auto g = stereoThrough("hep.comp");
    g.numInputs = 3;
    g.connections.push_back({Endpoint::graphInput(2), Endpoint::node("fx", 2)});
    EXPECT_TRUE(hasError(compileGraph(g, registry(), kSpec), "/connections"));
}
