#include "hep/engine/nodes/wah_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::WahNode;

namespace {

double gainAt(WahNode& w, double hz, double amp = 0.25) {
    std::vector<float> in(kBlock), out(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 24000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * hz * (pos + i) / kSr));
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        w.process({kBlock}, {ip, 1}, {op, 1});
        if (pos >= 12000) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                ein += static_cast<double>(in[i] * in[i]);
                eout += static_cast<double>(out[i] * out[i]);
            }
        }
    }
    return 10.0 * std::log10(eout / ein);
}

} // namespace

TEST(WahNode, PedalSweepsBetweenMinAndMax) {
    WahNode heel;
    initNode(heel);
    heel.setParam(WahNode::kPosition, 0.0);
    heel.reset();
    EXPECT_NEAR(gainAt(heel, 350.0), 6.0, 0.5);  // resonance at freq_min
    EXPECT_LT(gainAt(heel, 2200.0), -6.0);

    WahNode toe;
    initNode(toe);
    toe.setParam(WahNode::kPosition, 100.0);
    toe.reset();
    EXPECT_NEAR(gainAt(toe, 2200.0), 6.0, 0.5);
    EXPECT_LT(gainAt(toe, 350.0), -6.0);
    EXPECT_NEAR(toe.meter(0), 100.0f, 0.01f);
}

TEST(WahNode, AutoModeOpensWithLevel) {
    WahNode w;
    initNode(w);
    w.setParam(WahNode::kMode, WahNode::kAuto);
    w.reset();
    gainAt(w, 500.0, 0.001);
    const float quiet = w.meter(0);
    gainAt(w, 500.0, 0.3);
    EXPECT_GT(w.meter(0), quiet + 50.0f);
}

TEST(WahNode, LfoModeMoves) {
    WahNode w;
    initNode(w);
    w.setParam(WahNode::kMode, WahNode::kLfo);
    w.setParam(WahNode::kRate, 2.0);
    w.reset();
    float lo = 100.0f, hi = 0.0f;
    for (int b = 0; b < 750; ++b) { // 1 s
        runMono(w, 0.1f, kBlock);
        lo = std::min(lo, w.meter(0));
        hi = std::max(hi, w.meter(0));
    }
    EXPECT_LT(lo, 5.0f);
    EXPECT_GT(hi, 95.0f);
}

TEST(WahNode, ZeroMixIsDry) {
    WahNode w;
    initNode(w);
    w.setParam(WahNode::kMix, 0.0);
    w.reset();
    EXPECT_NEAR(gainAt(w, 3000.0), 0.0, 1e-6);
}
