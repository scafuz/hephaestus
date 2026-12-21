#include "hep/engine/nodes/eq_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::EqNode;

namespace {

// Gain in dB of the node at `hz` (RMS out / RMS in over the second half second).
double gainAt(EqNode& eq, double hz) {
    eq.reset();
    std::vector<float> in(kBlock), out(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * hz * (pos + i) / kSr));
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        eq.process({kBlock}, {ip, 1}, {op, 1});
        if (pos >= 24000) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                ein += static_cast<double>(in[i] * in[i]);
                eout += static_cast<double>(out[i] * out[i]);
            }
        }
    }
    return 10.0 * std::log10(eout / ein);
}

} // namespace

TEST(EqNode, FlatByDefault) {
    EqNode eq;
    initNode(eq);
    for (double hz : {100.0, 1000.0, 5000.0}) EXPECT_NEAR(gainAt(eq, hz), 0.0, 0.1) << hz;
}

TEST(EqNode, PeakBandBoostsItsFrequency) {
    EqNode eq;
    initNode(eq);
    eq.setParam(EqNode::kMid2Gain, 6.0);
    eq.setParam(EqNode::kMid2Freq, 1000.0);
    EXPECT_NEAR(gainAt(eq, 1000.0), 6.0, 0.1);
    EXPECT_NEAR(gainAt(eq, 100.0), 0.0, 0.3);
}

TEST(EqNode, ShelvesAndFilters) {
    EqNode eq;
    initNode(eq);
    eq.setParam(EqNode::kLowGain, -9.0);
    eq.setParam(EqNode::kHighGain, 4.0);
    EXPECT_NEAR(gainAt(eq, 40.0), -9.0, 0.5);
    EXPECT_NEAR(gainAt(eq, 15000.0), 4.0, 0.5);

    EqNode f;
    initNode(f);
    f.setParam(EqNode::kHpf, 200.0);
    f.setParam(EqNode::kLpf, 2000.0);
    EXPECT_LT(gainAt(f, 50.0), -20.0);  // two octaves below, 12 dB/oct
    EXPECT_LT(gainAt(f, 8000.0), -20.0);
    EXPECT_NEAR(gainAt(f, 630.0), 0.0, 0.5);
}

TEST(EqNode, OutputLevel) {
    EqNode eq;
    initNode(eq);
    eq.setParam(EqNode::kOutput, -6.0);
    EXPECT_NEAR(gainAt(eq, 1000.0), -6.0, 0.1);
}

TEST(EqNode, CoefficientsSettleOnTheTargetAfterARamp) {
    // A move while running must end exactly where a fresh node with the same
    // settings is, even when the ramp ends between two control ticks.
    EqNode moved;
    initNode(moved);
    runMono(moved, 0.0f, 4800);
    moved.setParam(EqNode::kMid2Freq, 1000.0);
    moved.setParam(EqNode::kMid2Gain, 15.0);
    std::vector<float> in(kBlock), out(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * 1000.0 * (pos + i) / kSr));
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        moved.process({kBlock}, {ip, 1}, {op, 1});
        if (pos >= 24000) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                ein += static_cast<double>(in[i] * in[i]);
                eout += static_cast<double>(out[i] * out[i]);
            }
        }
    }
    EXPECT_NEAR(10.0 * std::log10(eout / ein), 15.0, 0.02);
}
