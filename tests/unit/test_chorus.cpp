#include "hep/engine/nodes/chorus_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::ChorusNode;

namespace {

// Runs a 440 Hz sine and returns {L, R} outputs of the last half second.
std::vector<std::vector<float>> runSine(ChorusNode& c, std::uint32_t frames = 48000) {
    std::vector<float> in(kBlock), l(kBlock), r(kBlock);
    std::vector<std::vector<float>> all(2);
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) in[i] = static_cast<float>(0.5 * std::sin(0.0576 * (pos + i)));
        const float* ip[1] = {in.data()};
        float* op[2] = {l.data(), r.data()};
        c.process({kBlock}, {ip, 1}, {op, 2});
        if (pos >= frames / 2) {
            all[0].insert(all[0].end(), l.begin(), l.end());
            all[1].insert(all[1].end(), r.begin(), r.end());
        }
    }
    return all;
}

double maxDiff(const std::vector<float>& a, const std::vector<float>& b) {
    double m = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) m = std::max(m, static_cast<double>(std::fabs(a[i] - b[i])));
    return m;
}

} // namespace

TEST(ChorusNode, ZeroMixIsDryOnBothSides) {
    ChorusNode c;
    initNode(c);
    c.setParam(ChorusNode::kMix, 0.0);
    c.reset();
    const auto y = runSine(c);
    std::vector<float> dry;
    for (std::uint32_t i = 24000; i < 48000; ++i) dry.push_back(static_cast<float>(0.5 * std::sin(0.0576 * i)));
    EXPECT_LT(maxDiff(y[0], dry), 1e-6);
    EXPECT_LT(maxDiff(y[1], dry), 1e-6);
}

TEST(ChorusNode, SpreadMakesItStereo) {
    ChorusNode mono;
    initNode(mono);
    mono.setParam(ChorusNode::kSpread, 0.0);
    mono.reset();
    auto y = runSine(mono);
    EXPECT_LT(maxDiff(y[0], y[1]), 1e-6);

    ChorusNode wide;
    initNode(wide);
    y = runSine(wide);
    EXPECT_GT(maxDiff(y[0], y[1]), 0.05);
}

TEST(ChorusNode, ModulationChangesTheSignal) {
    ChorusNode c;
    initNode(c);
    c.setParam(ChorusNode::kMix, 100.0); // vibrato: only the modulated voice
    c.setParam(ChorusNode::kDepth, 0.0);
    c.reset();
    const auto still = runSine(c);
    ChorusNode m;
    initNode(m);
    m.setParam(ChorusNode::kMix, 100.0);
    m.reset();
    const auto moving = runSine(m);
    EXPECT_GT(maxDiff(still[0], moving[0]), 0.05);
}
