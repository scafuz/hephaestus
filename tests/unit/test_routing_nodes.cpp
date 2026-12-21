// hep.split / hep.mix: parallel branches. Ports of branch b, channel c sit at
// b * channels + c on the split's outputs and on the mix's inputs.

#include "hep/dsp/gain.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/node_registry.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

using namespace hep;
using hep::test::initNode;
using hep::test::setById;

namespace {

const NodeRegistry& registry() {
    static const NodeRegistry r = NodeRegistry::withBuiltins();
    return r;
}

std::unique_ptr<Node> make(const char* type, std::uint32_t branches, std::uint32_t channels) {
    return registry().create(type, {{"branches", static_cast<double>(branches)}, {"channels", static_cast<double>(channels)}});
}

// Runs `node` once on `frames` frames; input port p carries the constant inValues[p].
std::vector<std::vector<float>> runOnce(Node& node, const std::vector<float>& inValues, std::uint32_t frames) {
    const auto& d = node.descriptor();
    std::vector<std::vector<float>> in(d.numInputs), out(d.numOutputs, std::vector<float>(frames, 99.0F));
    std::vector<const float*> ip;
    std::vector<float*> op;
    for (std::uint32_t p = 0; p < d.numInputs; ++p) {
        in[p].assign(frames, inValues[p]);
        ip.push_back(in[p].data());
    }
    for (auto& o : out) op.push_back(o.data());
    node.process({frames}, {ip.data(), d.numInputs}, {op.data(), d.numOutputs});
    return out;
}

// Runs until every smoother settled (well past 20 ms), returns the last block.
std::vector<std::vector<float>> runSettled(Node& node, const std::vector<float>& inValues) {
    std::vector<std::vector<float>> out;
    for (int block = 0; block < 40; ++block) out = runOnce(node, inValues, test::kBlock);
    return out;
}

} // namespace

// ---- descriptors ------------------------------------------------------------

TEST(Routing, SplitDescriptorShapes) {
    for (std::uint32_t branches : {2u, 3u, 8u}) {
        for (std::uint32_t channels : {1u, 2u}) {
            const auto node = make("hep.split", branches, channels);
            const auto& d = node->descriptor();
            EXPECT_EQ(d.typeId, "hep.split");
            EXPECT_EQ(d.category, "routing");
            EXPECT_EQ(d.numInputs, channels);
            EXPECT_EQ(d.numOutputs, channels * branches);
            EXPECT_EQ(d.maxChannels, 2u);
            EXPECT_TRUE(d.params.empty());
            EXPECT_TRUE(checkDescriptor(d).empty()) << branches << "x" << channels;
        }
    }
}

TEST(Routing, MixDescriptorShapes) {
    for (std::uint32_t branches : {2u, 3u, 8u}) {
        for (std::uint32_t channels : {1u, 2u}) {
            const auto node = make("hep.mix", branches, channels);
            const auto& d = node->descriptor();
            EXPECT_EQ(d.typeId, "hep.mix");
            EXPECT_EQ(d.category, "routing");
            EXPECT_EQ(d.numInputs, channels * branches);
            EXPECT_EQ(d.numOutputs, channels);
            EXPECT_EQ(d.maxChannels, 2u);
            ASSERT_EQ(d.params.size(), 9u); // eight branch levels + output level, whatever the config
            for (std::uint32_t b = 0; b < 8; ++b) {
                const auto& p = d.params[b];
                EXPECT_EQ(p.id, "level_" + std::to_string(b + 1));
                EXPECT_EQ(p.unit, "dB");
                EXPECT_DOUBLE_EQ(p.minValue, -60.0);
                EXPECT_DOUBLE_EQ(p.maxValue, 12.0);
                EXPECT_DOUBLE_EQ(p.defaultValue, 0.0);
            }
            EXPECT_EQ(d.params[8].id, "level");
            EXPECT_DOUBLE_EQ(d.params[8].minValue, -30.0);
            EXPECT_DOUBLE_EQ(d.params[8].maxValue, 12.0);
            EXPECT_TRUE(checkDescriptor(d).empty()) << branches << "x" << channels;
        }
    }
}

TEST(Routing, DefaultsAreTwoMonoBranches) {
    const auto split = registry().create("hep.split", {});
    EXPECT_EQ(split->descriptor().numInputs, 1u);
    EXPECT_EQ(split->descriptor().numOutputs, 2u);
    const auto mix = registry().create("hep.mix", {});
    EXPECT_EQ(mix->descriptor().numInputs, 2u);
    EXPECT_EQ(mix->descriptor().numOutputs, 1u);
}

TEST(Routing, InvalidConfigThrows) {
    for (const char* type : {"hep.split", "hep.mix"}) {
        EXPECT_THROW(registry().create(type, {{"branches", 1}}), std::invalid_argument) << type;
        EXPECT_THROW(registry().create(type, {{"branches", 9}}), std::invalid_argument) << type;
        EXPECT_THROW(registry().create(type, {{"branches", 2.5}}), std::invalid_argument) << type;
        EXPECT_THROW(registry().create(type, {{"channels", 0}}), std::invalid_argument) << type;
        EXPECT_THROW(registry().create(type, {{"channels", 3}}), std::invalid_argument) << type;
        EXPECT_THROW(registry().create(type, {{"nope", 1}}), std::invalid_argument) << type;
    }
}

// ---- processing -------------------------------------------------------------

TEST(Routing, SplitCopiesEveryChannelToEveryBranch) {
    const auto node = make("hep.split", 3, 2);
    initNode(*node);
    const auto out = runOnce(*node, {0.25F, -0.5F}, 17);
    ASSERT_EQ(out.size(), 6u);
    for (std::uint32_t b = 0; b < 3; ++b) {
        for (float v : out[b * 2 + 0]) EXPECT_EQ(v, 0.25F) << "branch " << b;
        for (float v : out[b * 2 + 1]) EXPECT_EQ(v, -0.5F) << "branch " << b;
    }
}

TEST(Routing, MixSumsBranchesAtUnity) {
    const auto node = make("hep.mix", 3, 1);
    initNode(*node);
    const auto out = runOnce(*node, {0.1F, 0.2F, 0.3F}, 9);
    for (float v : out[0]) EXPECT_NEAR(v, 0.6F, 1e-6F);
}

TEST(Routing, MixAppliesBranchLevelsPerChannel) {
    const auto node = make("hep.mix", 2, 2);
    initNode(*node);
    setById(*node, "level_1", -6.0);
    setById(*node, "level_2", 6.0);
    // Inputs: b0L, b0R, b1L, b1R.
    const auto out = runSettled(*node, {0.1F, 0.2F, 0.3F, 0.4F});
    const auto g1 = static_cast<float>(dsp::dbToGain(-6.0));
    const auto g2 = static_cast<float>(dsp::dbToGain(6.0));
    for (float v : out[0]) EXPECT_NEAR(v, 0.1F * g1 + 0.3F * g2, 1e-5F);
    for (float v : out[1]) EXPECT_NEAR(v, 0.2F * g1 + 0.4F * g2, 1e-5F);
}

TEST(Routing, MinimumBranchLevelIsSilence) {
    const auto node = make("hep.mix", 2, 1);
    initNode(*node);
    setById(*node, "level_2", -60.0);
    const auto out = runSettled(*node, {0.5F, 1.0F});
    for (float v : out[0]) EXPECT_EQ(v, 0.5F);
    setById(*node, "level_1", -60.0);
    const auto silent = runSettled(*node, {0.5F, 1.0F});
    for (float v : silent[0]) EXPECT_EQ(v, 0.0F);
}

TEST(Routing, MasterLevelScalesTheSum) {
    const auto node = make("hep.mix", 2, 1);
    initNode(*node);
    setById(*node, "level", -12.0);
    const auto out = runSettled(*node, {0.25F, 0.25F});
    for (float v : out[0]) EXPECT_NEAR(v, 0.5F * static_cast<float>(dsp::dbToGain(-12.0)), 1e-6F);
}

TEST(Routing, BranchLevelChangesAreSmoothed) {
    const auto node = make("hep.mix", 2, 1);
    initNode(*node);
    setById(*node, "level_1", -60.0);
    const auto out = runOnce(*node, {1.0F, 0.0F}, test::kBlock);
    // 20 ms ramp at 48 kHz: the first block is still close to unity, not muted.
    EXPECT_GT(out[0].front(), 0.9F);
    EXPECT_LT(test::maxStep(out[0]), 0.01F);
}

// ---- in a graph -------------------------------------------------------------

namespace {

// in → split → gain a (-6 dB) / gain b (+3 dB) → mix → out, on `channels` channels.
GraphDesc parallelGraph(std::uint32_t channels) {
    GraphDesc g;
    g.numInputs = channels;
    g.numOutputs = channels;
    const NodeConfig routing = {{"branches", 2}, {"channels", channels}};
    const NodeConfig gain = {{"channels", static_cast<double>(channels)}};
    g.nodes = {{"split", "hep.split", routing, {}},
               {"a", "hep.gain", gain, {{"gain_db", -6.0}}},
               {"b", "hep.gain", gain, {{"gain_db", 3.0}}},
               {"mix", "hep.mix", routing, {}}};
    for (std::uint32_t c = 0; c < channels; ++c) {
        g.connections.push_back({Endpoint::graphInput(c), Endpoint::node("split", c)});
        g.connections.push_back({Endpoint::node("split", c), Endpoint::node("a", c)});
        g.connections.push_back({Endpoint::node("split", channels + c), Endpoint::node("b", c)});
        g.connections.push_back({Endpoint::node("a", c), Endpoint::node("mix", c)});
        g.connections.push_back({Endpoint::node("b", c), Endpoint::node("mix", channels + c)});
        g.connections.push_back({Endpoint::node("mix", c), Endpoint::graphOutput(c)});
    }
    return g;
}

std::vector<std::vector<float>> renderGraph(const GraphDesc& g, const std::vector<float>& inValues) {
    constexpr PrepareSpec kSpec{48000.0, 32};
    const auto r = compileGraph(g, registry(), kSpec);
    EXPECT_TRUE(r.ok()) << (r.errors.empty() ? "" : r.errors.front().path + " " + r.errors.front().message);
    if (!r.ok()) return {};
    const auto channels = static_cast<std::uint32_t>(inValues.size());
    std::vector<std::vector<float>> in(channels), out(g.numOutputs, std::vector<float>(kSpec.maxBlockFrames));
    std::vector<const float*> ip;
    std::vector<float*> op;
    for (std::uint32_t c = 0; c < channels; ++c) {
        in[c].assign(kSpec.maxBlockFrames, inValues[c]);
        ip.push_back(in[c].data());
    }
    for (auto& o : out) op.push_back(o.data());
    for (int block = 0; block < 64; ++block) {
        r.graph->process({kSpec.maxBlockFrames}, {ip.data(), channels}, {op.data(), g.numOutputs});
    }
    return out;
}

} // namespace

TEST(Routing, ParallelGainsSumInAMonoGraph) {
    const auto out = renderGraph(parallelGraph(1), {0.2F});
    ASSERT_EQ(out.size(), 1u);
    const double expected = 0.2 * (dsp::dbToGain(-6.0) + dsp::dbToGain(3.0));
    for (float v : out[0]) EXPECT_NEAR(v, expected, 1e-5);
}

TEST(Routing, ParallelGainsSumInAStereoGraph) {
    const auto out = renderGraph(parallelGraph(2), {0.2F, -0.1F});
    ASSERT_EQ(out.size(), 2u);
    const double sum = dsp::dbToGain(-6.0) + dsp::dbToGain(3.0);
    for (float v : out[0]) EXPECT_NEAR(v, 0.2 * sum, 1e-5);
    for (float v : out[1]) EXPECT_NEAR(v, -0.1 * sum, 1e-5);
}

TEST(Routing, MonoMixWithoutChannelsConfigStaysMono) {
    // Port 1 of a two-branch mono mix is branch 2, not a right channel: the
    // wiring must not turn the mix stereo.
    auto g = parallelGraph(1);
    g.nodes[3].config = {{"branches", 2}};
    const auto r = compileGraph(g, registry(), {48000.0, 32});
    ASSERT_TRUE(r.ok()) << (r.errors.empty() ? "" : r.errors.front().path + " " + r.errors.front().message);
    const auto out = renderGraph(g, {0.2F});
    const double expected = 0.2 * (dsp::dbToGain(-6.0) + dsp::dbToGain(3.0));
    for (float v : out[0]) EXPECT_NEAR(v, expected, 1e-5);
    // A mix port beyond the two mono branches does not exist.
    g.connections.push_back({Endpoint::node("b", 0), Endpoint::node("mix", 2)});
    EXPECT_FALSE(compileGraph(g, registry(), {48000.0, 32}).ok());
}

TEST(Routing, SplitFedOnTheRightBecomesStereo) {
    // Like any mono-input node: wiring port 1 is enough, no channels config.
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 4;
    g.nodes = {{"split", "hep.split", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("split", 0)},
                     {Endpoint::graphInput(1), Endpoint::node("split", 1)}};
    for (std::uint32_t p = 0; p < 4; ++p) g.connections.push_back({Endpoint::node("split", p), Endpoint::graphOutput(p)});
    const auto out = renderGraph(g, {0.3F, -0.7F});
    ASSERT_EQ(out.size(), 4u);
    for (std::uint32_t b = 0; b < 2; ++b) {
        for (float v : out[b * 2]) EXPECT_EQ(v, 0.3F);
        for (float v : out[b * 2 + 1]) EXPECT_EQ(v, -0.7F);
    }
}
