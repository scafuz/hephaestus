#include "hep/dsp/gain.hpp"
#include "hep/engine/nodes/comp_node.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using nodes::CompNode;

namespace {

constexpr double kSr = 48000.0;
constexpr std::uint32_t kBlock = 64;

void init(CompNode& c) {
    c.prepare({kSr, kBlock});
    const auto& d = c.descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) c.setParam(p, d.params[p].defaultValue);
    c.reset();
}

// Processes `frames` samples of constant `value` and returns the output.
std::vector<float> run(CompNode& c, float value, std::uint32_t frames) {
    std::vector<float> in(kBlock, value), out(kBlock), all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        c.process({kBlock}, {ip, 1}, {op, 1});
        all.insert(all.end(), out.begin(), out.end());
    }
    return all;
}

// Hard knee, peak detector, fast ballistics: the static curve is easy to check.
void setStatic(CompNode& c, double thresholdDb, double ratio) {
    c.setParam(CompNode::kThreshold, thresholdDb);
    c.setParam(CompNode::kRatio, ratio);
    c.setParam(CompNode::kKnee, 0.0);
    c.setParam(CompNode::kAttack, 0.1);
    c.setParam(CompNode::kRelease, 10.0);
    c.setParam(CompNode::kDetector, CompNode::kPeak);
    c.setParam(CompNode::kMakeup, 0.0);
    c.reset();
}

double outDb(const std::vector<float>& y) { return dsp::gainToDb(static_cast<double>(y.back())); }

} // namespace

TEST(CompNode, DescriptorExposesGainReductionMeter) {
    CompNode c;
    const auto& d = c.descriptor();
    EXPECT_EQ(d.typeId, "hep.comp");
    ASSERT_EQ(d.meters.size(), 1u);
    EXPECT_EQ(d.meters[0].id, "gr");
    EXPECT_EQ(d.meters[0].kind, MeterKind::GainReduction);
}

TEST(CompNode, BelowThresholdIsUnity) {
    CompNode c;
    init(c);
    setStatic(c, -20.0, 4.0);
    const auto y = run(c, 0.05f, 4800); // −26 dBFS
    EXPECT_NEAR(y.back(), 0.05f, 1e-5f);
    EXPECT_NEAR(c.meter(0), 0.0f, 1e-3f);
}

TEST(CompNode, HardKneeFollowsRatioAboveThreshold) {
    CompNode c;
    init(c);
    setStatic(c, -20.0, 4.0);
    const auto y = run(c, 1.0f, 9600);   // 0 dBFS → −20 + 20/4 = −15 dBFS
    EXPECT_NEAR(outDb(y), -15.0, 0.05);
    EXPECT_NEAR(c.meter(0), -15.0f, 0.05f);
}

TEST(CompNode, RatioOneIsTransparent) {
    CompNode c;
    init(c);
    setStatic(c, -40.0, 1.0);
    EXPECT_NEAR(run(c, 0.7f, 4800).back(), 0.7f, 1e-5f);
}

TEST(CompNode, MakeupAddsGain) {
    CompNode c;
    init(c);
    setStatic(c, -20.0, 4.0);
    c.setParam(CompNode::kMakeup, 6.0);
    EXPECT_NEAR(outDb(run(c, 1.0f, 9600)), -9.0, 0.05);
}

TEST(CompNode, SoftKneeIsBetweenUnityAndHardKnee) {
    CompNode c;
    init(c);
    setStatic(c, -20.0, 4.0);
    c.setParam(CompNode::kKnee, 12.0);
    c.reset();
    // At the threshold a 12 dB knee already compresses a little:
    // (1/R − 1)·(W/2)² / (2W) = −0.75 · 36 / 24 = −1.125 dB,
    // where a hard knee would not.
    const double atThreshold = outDb(run(c, static_cast<float>(dsp::dbToGain(-20.0)), 9600));
    EXPECT_NEAR(atThreshold, -21.125, 0.05);
}

TEST(CompNode, RmsDetectorReadsSineLowerThanPeak) {
    // A 0 dBFS sine has −3 dB RMS: with an RMS detector it is compressed less.
    auto grFor = [](CompNode::Detector det) {
        CompNode c;
        init(c);
        setStatic(c, -20.0, 4.0);
        c.setParam(CompNode::kDetector, det);
        c.reset();
        std::vector<float> in(kBlock), out(kBlock);
        float minGr = 0.0f;
        for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
            for (std::uint32_t i = 0; i < kBlock; ++i) in[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * 220.0 * (pos + i) / kSr));
            const float* ip[1] = {in.data()};
            float* op[1] = {out.data()};
            c.process({kBlock}, {ip, 1}, {op, 1});
            if (pos > 24000) minGr = std::min(minGr, c.meter(0));
        }
        return minGr;
    };
    const float peakGr = grFor(CompNode::kPeak);
    const float rmsGr = grFor(CompNode::kRms);
    EXPECT_LT(peakGr, rmsGr);           // peak detector reduces more
    EXPECT_NEAR(rmsGr, -12.75f, 0.5f);  // (−3 − (−20)) · (1 − 1/4)
}

TEST(CompNode, AttackIsFasterThanRelease) {
    CompNode c;
    init(c);
    setStatic(c, -20.0, 4.0);
    c.setParam(CompNode::kAttack, 1.0);
    c.setParam(CompNode::kRelease, 200.0);
    c.reset();
    run(c, 1.0f, 480);                  // 10 ms = 10 attack constants: settled
    EXPECT_NEAR(c.meter(0), -15.0f, 0.1f);
    run(c, 0.0f, 480);                  // 10 ms of silence: release has barely started
    EXPECT_LT(c.meter(0), -10.0f);
    run(c, 0.0f, 48000);                // 1 s = 5 release constants
    EXPECT_GT(c.meter(0), -0.2f);
}

TEST(CompNode, ThresholdChangeDoesNotJump) {
    CompNode c;
    init(c);
    setStatic(c, -40.0, 8.0);
    c.setParam(CompNode::kAttack, 10.0);
    c.setParam(CompNode::kRelease, 100.0);
    c.reset();
    run(c, 0.5f, 9600);
    c.setParam(CompNode::kThreshold, 0.0); // release from ~−30 dB of GR
    const auto y = run(c, 0.5f, 256);
    for (std::size_t i = 1; i < y.size(); ++i) EXPECT_LE(std::fabs(y[i] - y[i - 1]), 0.01f);
}
