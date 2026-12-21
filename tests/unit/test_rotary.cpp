#include "hep/engine/nodes/rotary_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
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

namespace {

std::unique_ptr<Node> makeRotary() { return std::make_unique<RotaryNode>(); }

StereoOut renderRotary(std::uint32_t model, double micCm, double hz) {
    RotaryNode r;
    initNode(r);
    r.setParam(RotaryNode::kModel, model);
    r.setParam(RotaryNode::kMicDistance, micCm);
    r.reset();
    return render(r, [hz](std::uint32_t n) { return sineAt(hz, n); }, 48000 * 2);
}

// Side over mid RMS of the last second: how wide the image is.
double width(const StereoOut& y) {
    std::vector<float> side(y[0].size()), mid(y[0].size());
    for (std::size_t i = 0; i < side.size(); ++i) {
        side[i] = 0.5f * (y[0][i] - y[1][i]);
        mid[i] = 0.5f * (y[0][i] + y[1][i]);
    }
    return rms(side, 48000) / rms(mid, 48000);
}

// Peak-to-peak swing of the 10 ms envelope over the last second, relative to its mean.
double amSwing(const std::vector<float>& y) {
    const auto env = envelope(y, 480, 48000);
    const auto [lo, hi] = std::minmax_element(env.begin(), env.end());
    double mean = 0.0;
    for (double v : env) mean += v;
    return (*hi - *lo) / (mean / static_cast<double>(env.size()));
}

} // namespace

TEST(RotaryNode, EveryModelIsAudible) { expectModelsAudible(makeRotary); }

TEST(RotaryNode, OutputDoesNotDependOnBlockSize) { expectBlockSizeIndependent(makeRotary); }

TEST(RotaryNode, ModelSwitchDoesNotClick) { expectModelSwitchIsSmooth(makeRotary); }

TEST(RotaryNode, ClosedCabinetIsDarkerAndNarrower) {
    const auto openHigh = renderRotary(RotaryNode::kOpen, 40.0, 6000.0);
    const auto closedHigh = renderRotary(RotaryNode::kClosed, 40.0, 6000.0);
    EXPECT_LT(rms(closedHigh[0], 48000), 0.6 * rms(openHigh[0], 48000)); // darker
    const auto openMid = renderRotary(RotaryNode::kOpen, 40.0, 1500.0);
    const auto closedMid = renderRotary(RotaryNode::kClosed, 40.0, 1500.0);
    EXPECT_LT(width(closedMid), 0.7 * width(openMid)); // narrower
}

TEST(RotaryNode, FartherMicsHearLessModulation) {
    // The drum's tremolo on a low tone (no Doppler there to beat with the
    // room reflections).
    const auto close = renderRotary(RotaryNode::kOpen, 10.0, 150.0);
    const auto reference = renderRotary(RotaryNode::kOpen, 40.0, 150.0);
    const auto far = renderRotary(RotaryNode::kOpen, 100.0, 150.0);
    EXPECT_GT(amSwing(close[0]), amSwing(reference[0]));
    EXPECT_GT(amSwing(reference[0]), 1.5 * amSwing(far[0]));
}

TEST(RotaryNode, FartherMicsSpreadTheImage) {
    // The horn's tremolo reaches the two mics further apart in phase: the
    // left and right envelopes of a horn tone drift towards opposition.
    const auto envelopeCorrelation = [](double cm) {
        RotaryNode r;
        initNode(r);
        r.setParam(RotaryNode::kMicDistance, cm);
        r.reset();
        const auto y = render(r, [](std::uint32_t n) { return sineAt(3000.0, n); }, 48000 * 5);
        return correlation(envelope(y[0], 480, 48000), envelope(y[1], 480, 48000));
    };
    EXPECT_LT(envelopeCorrelation(100.0), envelopeCorrelation(10.0) - 0.5);
}
