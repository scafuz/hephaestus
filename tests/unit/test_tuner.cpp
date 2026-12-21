#include "hep/engine/nodes/tuner_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::TunerNode;

namespace {

// Feeds a guitar-like tone (fundamental + two harmonics) for `seconds`.
void play(TunerNode& t, double hz, double seconds, double amp = 0.3) {
    std::vector<float> in(kBlock), out(kBlock);
    const auto frames = static_cast<std::uint32_t>(seconds * kSr);
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            const double ph = 2.0 * std::numbers::pi * hz * (pos + i) / kSr;
            in[i] = static_cast<float>(amp * (std::sin(ph) + 0.5 * std::sin(2.0 * ph) + 0.3 * std::sin(3.0 * ph)));
        }
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        t.process({kBlock}, {ip, 1}, {op, 1});
    }
}

} // namespace

TEST(TunerNode, DetectsGuitarAndBassStrings) {
    struct Case { double hz; float midi; };
    for (const Case c : {Case{82.41, 40.0f}, Case{110.0, 45.0f}, Case{329.63, 64.0f}, Case{41.20, 28.0f}}) {
        TunerNode t;
        initNode(t);
        play(t, c.hz, 0.5);
        EXPECT_EQ(t.meter(TunerNode::kMeterMidi), c.midi) << c.hz;
        EXPECT_NEAR(t.meter(TunerNode::kMeterCents), 0.0f, 3.0f) << c.hz;
        EXPECT_NEAR(t.meter(TunerNode::kMeterFreq), c.hz, c.hz * 0.002) << c.hz;
    }
}

TEST(TunerNode, ReportsCentsAndFollowsTheReference) {
    TunerNode t;
    initNode(t);
    play(t, 440.0 * std::exp2(20.0 / 1200.0), 0.5); // A4 + 20 cents
    EXPECT_EQ(t.meter(TunerNode::kMeterMidi), 69.0f);
    EXPECT_NEAR(t.meter(TunerNode::kMeterCents), 20.0f, 3.0f);

    t.setParam(TunerNode::kReference, 445.0);
    play(t, 445.0, 0.5);
    EXPECT_NEAR(t.meter(TunerNode::kMeterCents), 0.0f, 3.0f);
}

TEST(TunerNode, SilenceIsNoNote) {
    TunerNode t;
    initNode(t);
    play(t, 110.0, 0.5, 0.0);
    EXPECT_EQ(t.meter(TunerNode::kMeterMidi), -1.0f);
}

TEST(TunerNode, MuteSilencesTheOutputOnly) {
    TunerNode t;
    initNode(t);
    t.setParam(TunerNode::kMute, 1.0);
    t.reset();
    EXPECT_EQ(runMono(t, 0.5f, 4800).back(), 0.0f);
    t.setParam(TunerNode::kMute, 0.0);
    EXPECT_NEAR(runMono(t, 0.5f, 4800).back(), 0.5f, 1e-6f);
}
