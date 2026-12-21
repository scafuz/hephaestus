#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/gain_node.hpp"
#include "hep/engine/nodes/pan_node.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

using namespace hep;

namespace {

constexpr double kSr = 48000.0;
constexpr std::uint32_t kBlock = 64;

// Runs a node over `blocks` blocks of constant input and returns all outputs.
std::vector<std::vector<float>> run(Node& node, float inputValue, int blocks) {
    const auto& d = node.descriptor();
    std::vector<std::vector<float>> in(d.numInputs, std::vector<float>(kBlock, inputValue));
    std::vector<std::vector<float>> out(d.numOutputs, std::vector<float>(kBlock));
    std::vector<std::vector<float>> all(d.numOutputs);
    std::vector<const float*> ip;
    std::vector<float*> op;
    for (auto& c : in) ip.push_back(c.data());
    for (auto& c : out) op.push_back(c.data());
    for (int b = 0; b < blocks; ++b) {
        node.process({kBlock, false}, {ip.data(), d.numInputs}, {op.data(), d.numOutputs});
        for (std::uint32_t c = 0; c < d.numOutputs; ++c) {
            all[c].insert(all[c].end(), out[c].begin(), out[c].end());
        }
    }
    return all;
}

void init(Node& node) {
    node.prepare({kSr, kBlock});
    for (std::uint32_t p = 0; p < node.descriptor().params.size(); ++p) {
        node.setParam(p, node.descriptor().params[p].defaultValue);
    }
    node.reset();
}

} // namespace

TEST(GainNode, UnityByDefaultAndBitExact) {
    nodes::GainNode g(2);
    init(g);
    const auto out = run(g, 0.123456f, 2);
    for (const auto& ch : out) {
        for (float v : ch) {
            EXPECT_EQ(v, 0.123456f);
        }
    }
}

TEST(GainNode, RampsToNewGainWithoutJumps) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kGainDb, -6.0206);
    const auto out = run(g, 1.0f, 30); // 30*64 = 1920 samples > 20 ms (960)
    const auto& ch = out[0];
    for (std::size_t i = 1; i < ch.size(); ++i) {
        EXPECT_LE(std::fabs(ch[i] - ch[i - 1]), 0.5f / 960.0f + 1e-6f);
    }
    EXPECT_NEAR(ch.back(), 0.5f, 1e-5f);
}

TEST(GainNode, MuteAndInvert) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kMute, 1.0);
    EXPECT_EQ(run(g, 1.0f, 20)[0].back(), 0.0f);
    g.setParam(nodes::GainNode::kMute, 0.0);
    g.setParam(nodes::GainNode::kInvert, 1.0);
    EXPECT_FLOAT_EQ(run(g, 1.0f, 20)[0].back(), -1.0f);
}

TEST(GainNode, MinimumGainIsSilence) {
    nodes::GainNode g(1);
    init(g);
    g.setParam(nodes::GainNode::kGainDb, -120.0);
    g.reset();
    EXPECT_EQ(run(g, 1.0f, 1)[0].back(), 0.0f);
}

TEST(GainNode, ConfigValidation) {
    EXPECT_EQ(nodes::GainNode::create({{"channels", 8}})->descriptor().numInputs, 8u);
    EXPECT_THROW(nodes::GainNode::create({{"channels", 0}}), std::invalid_argument);
    EXPECT_THROW(nodes::GainNode::create({{"channels", 2.5}}), std::invalid_argument);
    EXPECT_THROW(nodes::GainNode::create({{"bogus", 1}}), std::invalid_argument);
}

TEST(PanNode, ConstantPowerLaw) {
    nodes::PanNode p;
    init(p);
    auto out = run(p, 1.0f, 1);
    EXPECT_NEAR(out[0].back(), std::sqrt(0.5f), 1e-6f); // -3 dB centre
    EXPECT_NEAR(out[1].back(), std::sqrt(0.5f), 1e-6f);

    for (double pan : {-1.0, -0.5, 0.3, 1.0}) {
        p.setParam(nodes::PanNode::kPan, pan);
        p.reset();
        out = run(p, 1.0f, 1);
        const float l = out[0].back();
        const float r = out[1].back();
        EXPECT_NEAR(l * l + r * r, 1.0f, 1e-6f) << "pan " << pan;
    }
    p.setParam(nodes::PanNode::kPan, -1.0);
    p.reset();
    out = run(p, 1.0f, 1);
    EXPECT_NEAR(out[0].back(), 1.0f, 1e-6f);
    EXPECT_NEAR(out[1].back(), 0.0f, 1e-6f);
}

TEST(NodeRegistry, BuiltinsAndErrors) {
    const auto r = NodeRegistry::withBuiltins();
    EXPECT_TRUE(r.contains("hep.gain"));
    EXPECT_TRUE(r.contains("hep.pan"));
    EXPECT_THROW(r.create("hep.nope", {}), std::invalid_argument);
    NodeRegistry r2 = r;
    EXPECT_THROW(r2.add("hep.gain", &nodes::GainNode::create), std::invalid_argument);
}
