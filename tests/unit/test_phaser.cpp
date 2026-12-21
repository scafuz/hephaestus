#include "hep/engine/nodes/phaser_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::PhaserNode;

namespace {

double gainAt(PhaserNode& p, double hz) {
    p.reset();
    std::vector<float> in(kBlock), l(kBlock), r(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 24000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * hz * (pos + i) / kSr));
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        p.process({kBlock}, {ip, 2}, {op, 2});
        if (pos >= 12000) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                ein += static_cast<double>(in[i] * in[i]);
                eout += static_cast<double>(l[i] * l[i]);
            }
        }
    }
    return 10.0 * std::log10(eout / ein);
}

} // namespace

TEST(PhaserNode, StaticFourStagesNotchAtCentre) {
    // One stage shifts by −2·atan(f/fc): −90° at fc. Four stages give −180°
    // (cancels the dry signal at mix 50 %) where each stage is at −45° or −135°,
    // i.e. at fc·tan(π/8) and fc/tan(π/8); at fc they total −360°, in phase.
    PhaserNode p;
    initNode(p);
    p.setParam(PhaserNode::kStages, 0); // 4
    p.setParam(PhaserNode::kDepth, 0.0);
    p.setParam(PhaserNode::kFeedback, 0.0);
    p.setParam(PhaserNode::kCentre, 1000.0);
    const double t = std::tan(std::numbers::pi / 8.0);
    EXPECT_LT(gainAt(p, 1000.0 * t), -25.0);
    EXPECT_LT(gainAt(p, 1000.0 / t), -25.0);
    EXPECT_NEAR(gainAt(p, 1000.0), 0.0, 0.2); // −360°: in phase with the dry signal
}

TEST(PhaserNode, ZeroMixIsDry) {
    PhaserNode p;
    initNode(p);
    p.setParam(PhaserNode::kMix, 0.0);
    EXPECT_NEAR(gainAt(p, 700.0), 0.0, 1e-6);
}
