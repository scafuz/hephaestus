#include "hep/engine/nodes/flanger_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::FlangerNode;

namespace {

// Output energy / input energy at `hz` on the left channel, sine on both inputs.
double gainAt(FlangerNode& f, double hz) {
    f.reset();
    std::vector<float> in(kBlock), l(kBlock), r(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 24000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * hz * (pos + i) / kSr));
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        f.process({kBlock}, {ip, 2}, {op, 2});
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

TEST(FlangerNode, StaticCombHasNotchAtHalfDelayFrequency) {
    // Depth 0, no feedback, mix 50 %: y = (x + x·z^−D) / 2, first notch at 1/(2·D).
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kDepth, 0.0);
    f.setParam(FlangerNode::kFeedback, 0.0);
    f.setParam(FlangerNode::kManual, 1.0); // notch at 500 Hz, peak at 1 kHz
    EXPECT_LT(gainAt(f, 500.0), -30.0);
    EXPECT_NEAR(gainAt(f, 1000.0), 0.0, 0.2);
}

TEST(FlangerNode, FeedbackDeepensTheResonance) {
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kDepth, 0.0);
    f.setParam(FlangerNode::kManual, 1.0);
    f.setParam(FlangerNode::kFeedback, 0.0);
    const double plain = gainAt(f, 1000.0);
    f.setParam(FlangerNode::kFeedback, 80.0);
    EXPECT_GT(gainAt(f, 1000.0), plain + 6.0);
}

TEST(FlangerNode, ZeroMixIsDry) {
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kMix, 0.0);
    EXPECT_NEAR(gainAt(f, 700.0), 0.0, 1e-6);
}

TEST(FlangerNode, FeedbackThroughZeroDoesNotClick) {
    // Sweeping feedback from + to − flips the wet voice; the flip must glide.
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kDepth, 0.0);
    f.setParam(FlangerNode::kFeedback, 20.0);
    std::vector<float> in(kBlock), l(kBlock), r(kBlock);
    float prev = 0.0f;
    float maxStep = 0.0f;
    for (std::uint32_t pos = 0; pos < 24000; pos += kBlock) {
        if (pos == 12032) f.setParam(FlangerNode::kFeedback, -20.0); // a block boundary
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = 0.5f; // constant: the wet voice is steady, so a polarity flip is a step
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        f.process({kBlock}, {ip, 2}, {op, 2});
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            if (pos >= 6000) maxStep = std::max(maxStep, std::abs(l[i] - prev)); // after the line fills
            prev = l[i];
        }
    }
    // An instant flip at mix 50 % jumps by |wet| ≈ 0.5; gliding over 5 ms keeps
    // each sample step tiny.
    EXPECT_LT(maxStep, 0.01f);
}

namespace {

std::unique_ptr<Node> makeFlanger() { return std::make_unique<FlangerNode>(); }

// Quietest 20 ms window of a 100 Hz sine through the cancelling (negative)
// flanger, in dB relative to the input, over two sweeps.
double deepestNotchDb(std::uint32_t model) {
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kModel, model);
    f.setParam(FlangerNode::kDepth, 100.0);
    f.setParam(FlangerNode::kFeedback, -1.0); // inverted wet voice, next to no feedback
    f.setParam(FlangerNode::kMix, 50.0);
    f.setParam(FlangerNode::kRate, 0.5);
    f.reset();
    const auto y = render(f, [](std::uint32_t n) { return sineAt(100.0, n); }, 48000 * 4)[0];
    const auto env = envelope(y, 960, 4800);
    return 20.0 * std::log10(*std::min_element(env.begin(), env.end()) / (0.5 / std::sqrt(2.0)));
}

} // namespace

TEST(FlangerNode, EveryModelIsAudible) { expectModelsAudible(makeFlanger); }

TEST(FlangerNode, SyncFollowsTempoLikeTheRateKnob) { expectSyncFollowsTempo(makeFlanger); }

TEST(FlangerNode, OutputDoesNotDependOnBlockSize) { expectBlockSizeIndependent(makeFlanger); }

TEST(FlangerNode, ModelSwitchDoesNotClick) { expectModelSwitchIsSmooth(makeFlanger); }

TEST(FlangerNode, ThroughZeroSweepsThroughZeroDelay) {
    // Classic never gets below manual/4 = 0.45 ms: at 100 Hz the inverted
    // voice cancels only to sin(π·100·0.45 ms) ≈ −17 dB. Through-zero crosses
    // the reference delay, where the two paths cancel completely.
    EXPECT_GT(deepestNotchDb(FlangerNode::kClassic), -20.0);
    EXPECT_LT(deepestNotchDb(FlangerNode::kThroughZero), -30.0);
}

TEST(FlangerNode, WetHighPassKeepsTheBassOutOfTheComb) {
    FlangerNode f;
    initNode(f);
    f.setParam(FlangerNode::kDepth, 0.0);
    f.setParam(FlangerNode::kFeedback, 0.0);
    f.setParam(FlangerNode::kManual, 5.0); // first notch at 100 Hz
    EXPECT_LT(gainAt(f, 100.0), -30.0);   // 20 Hz: off
    f.setParam(FlangerNode::kWetHpf, 1000.0);
    EXPECT_NEAR(gainAt(f, 100.0), -6.0, 0.5); // the wet voice is gone, the dry half stays
}
