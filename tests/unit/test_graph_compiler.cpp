#include "hep/engine/compiled_graph.hpp"

#include <gtest/gtest.h>

#include <algorithm>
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
