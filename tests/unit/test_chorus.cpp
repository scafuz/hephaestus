#include "hep/engine/nodes/chorus_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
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

namespace {

std::unique_ptr<Node> makeChorus() { return std::make_unique<ChorusNode>(); }

// Left output of a model on a 440 Hz sine, fully wet, depth 100 %, 1 Hz.
std::vector<float> wetVoice(std::uint32_t model, double rate = 1.0) {
    ChorusNode c;
    initNode(c);
    c.setParam(ChorusNode::kModel, model);
    c.setParam(ChorusNode::kMix, 100.0);
    c.setParam(ChorusNode::kDepth, 100.0);
    c.setParam(ChorusNode::kRate, rate);
    c.reset();
    return render(c, [](std::uint32_t n) { return sineAt(440.0, n); }, 48000 * 3)[0];
}

// Standard deviation of the periods between upward zero crossings (samples).
double periodWobble(const std::vector<float>& y, std::size_t from) {
    std::vector<double> at;
    for (std::size_t i = from; i < y.size(); ++i)
        if (y[i - 1] < 0.0f && y[i] >= 0.0f) at.push_back(static_cast<double>(i) - static_cast<double>(y[i]) / static_cast<double>(y[i] - y[i - 1]));
    double mean = 0.0, var = 0.0;
    for (std::size_t k = 1; k < at.size(); ++k) mean += at[k] - at[k - 1];
    mean /= static_cast<double>(at.size() - 1);
    for (std::size_t k = 1; k < at.size(); ++k) var += (at[k] - at[k - 1] - mean) * (at[k] - at[k - 1] - mean);
    return std::sqrt(var / static_cast<double>(at.size() - 1));
}

double variation(const std::vector<double>& env) {
    double mean = 0.0, var = 0.0;
    for (double v : env) mean += v;
    mean /= static_cast<double>(env.size());
    for (double v : env) var += (v - mean) * (v - mean);
    return std::sqrt(var / static_cast<double>(env.size())) / mean;
}

} // namespace

TEST(ChorusNode, EveryModelIsAudible) { expectModelsAudible(makeChorus); }

TEST(ChorusNode, SyncFollowsTempoLikeTheRateKnob) { expectSyncFollowsTempo(makeChorus); }

TEST(ChorusNode, OutputDoesNotDependOnBlockSize) { expectBlockSizeIndependent(makeChorus); }

TEST(ChorusNode, ModelSwitchDoesNotClick) { expectModelSwitchIsSmooth(makeChorus); }

TEST(ChorusNode, VibratoHasNoDryComponent) {
    // Vibrato ignores Mix: at mix 0 it is still the wet voice alone, the same
    // signal Classic gives at mix 100 %.
    ChorusNode vib;
    initNode(vib);
    vib.setParam(ChorusNode::kModel, ChorusNode::kVibrato);
    vib.setParam(ChorusNode::kMix, 0.0);
    vib.reset();
    ChorusNode wet;
    initNode(wet);
    wet.setParam(ChorusNode::kMix, 100.0);
    wet.reset();
    const auto a = runSine(vib);
    const auto b = runSine(wet);
    EXPECT_LT(maxDiff(a[0], b[0]), 1e-5);
    std::vector<float> dry;
    for (std::uint32_t i = 24000; i < 48000; ++i) dry.push_back(static_cast<float>(0.5 * std::sin(0.0576 * i)));
    EXPECT_GT(maxDiff(a[0], dry), 0.3);
}

TEST(ChorusNode, TriVoicesBeatSixTimesPerCycle) {
    // One voice keeps a steady envelope; three voices 120° apart beat, and
    // the beating pattern repeats every sixth of the LFO cycle (1 Hz → 8000 samples).
    constexpr std::size_t kWindow = 160;
    const auto classic = envelope(wetVoice(ChorusNode::kClassic), kWindow, 48000);
    const auto tri = envelope(wetVoice(ChorusNode::kTri), kWindow, 48000);
    EXPECT_LT(variation(classic), 0.03);
    EXPECT_GT(variation(tri), 0.1);
    EXPECT_GT(correlation(tri, tri, 8000 / kWindow), 0.95); // swapping voices repeats it every 1/6 cycle
    EXPECT_LT(correlation(tri, tri, 2000 / kWindow), 0.6);
}

TEST(ChorusNode, DimensionBarelyWobblesThePitch) {
    const double classic = periodWobble(wetVoice(ChorusNode::kClassic, 2.0), 48000);
    const double dimension = periodWobble(wetVoice(ChorusNode::kDimension, 2.0), 48000);
    EXPECT_GT(classic, 1.0); // samples of period swing
    EXPECT_LT(dimension, 0.25 * classic);
}

TEST(ChorusNode, DimensionCrossMixWidensTheImage) {
    // Same voice modulation (two voices in antiphase, Dimension's depth
    // fraction): subtracting the opposite voice makes the side signal larger.
    const auto sideShare = [](std::uint32_t model) {
        ChorusNode c;
        initNode(c);
        c.setParam(ChorusNode::kModel, model);
        c.setParam(ChorusNode::kMix, 100.0);
        c.setParam(ChorusNode::kSpread, 100.0);
        c.setParam(ChorusNode::kDepth, model == ChorusNode::kDimension ? 100.0 : 100.0 * ChorusNode::kDimensionDepth);
        c.reset();
        const auto y = render(c, [](std::uint32_t n) { return sineAt(440.0, n) + sineAt(1700.0, n, 0.2); }, 48000 * 2);
        std::vector<float> side(y[0].size()), mid(y[0].size());
        for (std::size_t i = 0; i < side.size(); ++i) {
            side[i] = 0.5f * (y[0][i] - y[1][i]);
            mid[i] = 0.5f * (y[0][i] + y[1][i]);
        }
        return rms(side, 48000) / rms(mid, 48000);
    };
    EXPECT_GT(sideShare(ChorusNode::kDimension), 2.0 * sideShare(ChorusNode::kClassic));
}
