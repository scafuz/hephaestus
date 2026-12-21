#include "hep/engine/nodes/gate_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::GateNode;

namespace {

constexpr std::uint32_t kMs = 48; // samples per millisecond at kSr

// Threshold −40 dB, hysteresis 6 dB (closes below −46), range −60 dB,
// short times so the tests settle quickly.
void setUp(GateNode& g) {
    initNode(g);
    g.setParam(GateNode::kThreshold, -40.0);
    g.setParam(GateNode::kHysteresis, 6.0);
    g.setParam(GateNode::kRange, -60.0);
    g.setParam(GateNode::kAttack, 0.5);
    g.setParam(GateNode::kHold, 20.0);
    g.setParam(GateNode::kRelease, 10.0);
    g.reset();
}

float dbToLin(double db) { return static_cast<float>(std::pow(10.0, db / 20.0)); }

} // namespace

TEST(GateNode, DescriptorExposesGainReductionMeter) {
    GateNode g;
    const auto& d = g.descriptor();
    EXPECT_EQ(d.typeId, "hep.gate");
    ASSERT_EQ(d.meters.size(), 1u);
    EXPECT_EQ(d.meters[0].id, "gr");
    EXPECT_EQ(d.meters[0].kind, MeterKind::GainReduction);
}

TEST(GateNode, StartsClosedOnSilenceAndOpensOnSignal) {
    GateNode g;
    setUp(g);
    runMono(g, 0.0f, 10 * kMs);
    EXPECT_NEAR(g.meter(0), -60.0f, 0.01f);
    const auto y = runMono(g, 0.1f, 10 * kMs); // −20 dB: opens, attack 0.5 ms
    EXPECT_NEAR(y.back(), 0.1f, 1e-5f);
    EXPECT_NEAR(g.meter(0), 0.0f, 0.01f);
}

TEST(GateNode, AttenuatesByRangeBelowThreshold) {
    GateNode g;
    setUp(g);
    const float quiet = dbToLin(-55.0);
    const auto y = runMono(g, quiet, 100 * kMs);
    EXPECT_NEAR(y.back(), quiet * dbToLin(-60.0), 1e-8f);
}

TEST(GateNode, HysteresisKeepsItOpenJustBelowThreshold) {
    GateNode g;
    setUp(g);
    runMono(g, 0.1f, 10 * kMs);
    runMono(g, dbToLin(-43.0), 200 * kMs); // below −40, above −46: stays open
    EXPECT_NEAR(g.meter(0), 0.0f, 0.01f);
    runMono(g, dbToLin(-50.0), 200 * kMs); // below −46: closes
    EXPECT_NEAR(g.meter(0), -60.0f, 0.01f);
}

TEST(GateNode, HoldKeepsItOpenAfterTheSignalStops) {
    GateNode g;
    setUp(g);
    runMono(g, 0.1f, 10 * kMs);
    runMono(g, 0.0f, 15 * kMs); // inside 20 ms hold (plus detector decay)
    EXPECT_NEAR(g.meter(0), 0.0f, 0.01f);
    runMono(g, 0.0f, 200 * kMs);
    EXPECT_NEAR(g.meter(0), -60.0f, 0.01f);
}

TEST(GateNode, ClosesSmoothlyWithoutClicks) {
    GateNode g;
    setUp(g);
    g.setParam(GateNode::kRelease, 90.0);
    runMono(g, 0.1f, 10 * kMs);
    const auto y = runMono(g, dbToLin(-54.0), 400 * kMs); // closes during this run
    EXPECT_LT(y.back(), dbToLin(-54.0) * dbToLin(-50.0));  // really closed
    for (std::size_t i = 1; i < y.size(); ++i) EXPECT_LE(std::fabs(y[i] - y[i - 1]), 2e-5f) << i;
}

TEST(GateNode, ZeroRangeIsTransparent) {
    GateNode g;
    setUp(g);
    g.setParam(GateNode::kRange, 0.0);
    const float quiet = dbToLin(-70.0);
    EXPECT_NEAR(runMono(g, quiet, 50 * kMs).back(), quiet, 1e-9f);
}
