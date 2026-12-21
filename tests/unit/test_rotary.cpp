#include "hep/engine/nodes/rotary_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::RotaryNode;

namespace {

std::vector<std::vector<float>> runStereo(RotaryNode& r, std::uint32_t frames) {
    std::vector<float> in(kBlock), l(kBlock), rr(kBlock);
    std::vector<std::vector<float>> all(2);
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) in[i] = static_cast<float>(0.3 * std::sin(0.2 * (pos + i)));
        const float* ip[1] = {in.data()};
        float* op[2] = {l.data(), rr.data()};
        r.process({kBlock}, {ip, 1}, {op, 2});
        all[0].insert(all[0].end(), l.begin(), l.end());
        all[1].insert(all[1].end(), rr.begin(), rr.end());
    }
    return all;
}

} // namespace

TEST(RotaryNode, AcceleratesToFastAndBrakes) {
    RotaryNode r;
    initNode(r);
    EXPECT_NEAR(r.meter(0), 0.0f, 1e-6f); // nothing processed yet
    runStereo(r, kBlock);
    EXPECT_NEAR(r.meter(0), 0.8f, 0.01f); // starts at slow speed

    r.setParam(RotaryNode::kSpeed, RotaryNode::kFast);
    runStereo(r, 48000 / 2);              // 0.5 s: horn on its way, drum lagging
    const float hornHalf = r.meter(0), drumHalf = r.meter(1);
    EXPECT_GT(hornHalf, 2.0f);
    EXPECT_LT(hornHalf, 6.5f);
    EXPECT_LT((drumHalf - 0.7f) / (5.8f - 0.7f), (hornHalf - 0.8f) / (6.6f - 0.8f));
    runStereo(r, 48000 * 8);              // well past 5 time constants of the horn
    EXPECT_NEAR(r.meter(0), 6.6f, 0.05f);

    r.setParam(RotaryNode::kSpeed, RotaryNode::kBrake);
    runStereo(r, 48000 * 25);
    EXPECT_LT(r.meter(0), 0.01f);
    EXPECT_LT(r.meter(1), 0.01f);
}

TEST(RotaryNode, MicsGiveAStereoImage) {
    RotaryNode r;
    initNode(r);
    const auto y = runStereo(r, 48000);
    double diff = 0.0;
    for (std::size_t i = 24000; i < y[0].size(); ++i) diff = std::max(diff, static_cast<double>(std::fabs(y[0][i] - y[1][i])));
    EXPECT_GT(diff, 0.02);
}

TEST(RotaryNode, ZeroMixIsDry) {
    RotaryNode r;
    initNode(r);
    r.setParam(RotaryNode::kMix, 0.0);
    r.reset();
    const auto y = runStereo(r, 4800);
    for (std::size_t i = 0; i < y[0].size(); ++i) {
        const auto dry = static_cast<float>(0.3 * std::sin(0.2 * static_cast<double>(i)));
        ASSERT_NEAR(y[0][i], dry, 1e-6f);
        ASSERT_NEAR(y[1][i], dry, 1e-6f);
    }
}
