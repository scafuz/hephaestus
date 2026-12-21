#include "hep/engine/nodes/phaser_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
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

namespace {

std::unique_ptr<Node> makePhaser() { return std::make_unique<PhaserNode>(); }

// Static phaser (depth 0, no feedback) at centre 1 kHz.
void makeStatic(PhaserNode& p, std::uint32_t model) {
    initNode(p);
    p.setParam(PhaserNode::kModel, model);
    p.setParam(PhaserNode::kStages, 0); // 4 (Classic)
    p.setParam(PhaserNode::kDepth, 0.0);
    p.setParam(PhaserNode::kFeedback, 0.0);
    p.setParam(PhaserNode::kCentre, 1000.0);
}

// Frequency where the Vibe's four staggered stages reach `target` (−π: the
// first notch, −3π: the second).
double vibeNotch(double target) {
    const auto phase = [](double f) {
        double sum = 0.0;
        for (double r : PhaserNode::kVibeRatios) sum -= 2.0 * std::atan(f / (1000.0 * r));
        return sum;
    };
    double lo = 10.0, hi = 20000.0;
    for (int i = 0; i < 60; ++i) {
        const double mid = std::sqrt(lo * hi);
        (phase(mid) > target ? lo : hi) = mid;
    }
    return lo;
}

} // namespace

TEST(PhaserNode, EveryModelIsAudible) { expectModelsAudible(makePhaser); }

TEST(PhaserNode, SyncFollowsTempoLikeTheRateKnob) { expectSyncFollowsTempo(makePhaser); }

TEST(PhaserNode, OutputDoesNotDependOnBlockSize) { expectBlockSizeIndependent(makePhaser); }

TEST(PhaserNode, ModelSwitchDoesNotClick) { expectModelSwitchIsSmooth(makePhaser); }

TEST(PhaserNode, VibeStaggersItsNotches) {
    // Classic's four equal stages notch at fc·tan(π/8) and fc/tan(π/8) (414 Hz
    // and 2.4 kHz); the Vibe's unequal stages spread its two notches wider.
    const double t = std::tan(std::numbers::pi / 8.0);
    const double classicNotch[2] = {1000.0 * t, 1000.0 / t};
    const double vibe[2] = {vibeNotch(-std::numbers::pi), vibeNotch(-3.0 * std::numbers::pi)};
    EXPECT_GT(vibe[1] / vibe[0], 2.0 * classicNotch[1] / classicNotch[0]);
    PhaserNode classicNode, vibeNode;
    makeStatic(classicNode, PhaserNode::kClassic);
    makeStatic(vibeNode, PhaserNode::kVibe);
    for (int k = 0; k < 2; ++k) {
        EXPECT_GT(std::abs(std::log2(vibe[k] / classicNotch[k])), 0.5) << k; // half an octave apart at least
        EXPECT_LT(gainAt(classicNode, classicNotch[k]), -25.0) << k;
        EXPECT_LT(gainAt(vibeNode, vibe[k]), -25.0) << k;
        EXPECT_GT(gainAt(vibeNode, classicNotch[k]), -10.0) << k;
        EXPECT_GT(gainAt(classicNode, vibe[k]), -10.0) << k;
    }
}

TEST(PhaserNode, VibeHasNoFeedback) {
    const auto run = [](double feedback) {
        PhaserNode p;
        initNode(p);
        p.setParam(PhaserNode::kModel, PhaserNode::kVibe);
        p.setParam(PhaserNode::kFeedback, feedback);
        p.reset();
        return render(p, [](std::uint32_t n) { return sineAt(500.0, n); }, 9600)[0];
    };
    EXPECT_EQ(run(0.0), run(90.0));
}

TEST(PhaserNode, VibePhotocellDwellsAndLags) {
    // The lamp follows the LFO; the cell's slow release and bent response
    // make the Vibe's sweep asymmetric, while Classic's sine sweep is not:
    // compare how long the notch-sensitive output stays above its mean.
    const auto aboveShare = [](std::uint32_t model) {
        PhaserNode p;
        initNode(p);
        p.setParam(PhaserNode::kModel, model);
        p.setParam(PhaserNode::kStages, 0);
        p.setParam(PhaserNode::kFeedback, 0.0);
        p.setParam(PhaserNode::kRate, 1.0);
        p.reset();
        const auto env = envelope(render(p, [](std::uint32_t n) { return sineAt(700.0, n); }, 48000 * 3)[0], 240, 48000);
        double mean = 0.0;
        for (double v : env) mean += v;
        mean /= static_cast<double>(env.size());
        std::size_t above = 0;
        for (double v : env) above += v > mean ? 1 : 0;
        return static_cast<double>(above) / static_cast<double>(env.size());
    };
    const double classic = aboveShare(PhaserNode::kClassic);
    const double vibe = aboveShare(PhaserNode::kVibe);
    EXPECT_GT(std::abs(vibe - classic), 0.08);
}

TEST(Lfo, LogShapeRisesFastAndDwellsHigh) {
    double mean = 0.0;
    for (int i = 0; i < 1000; ++i) mean += static_cast<double>(dsp::Lfo::at(dsp::LfoShape::Log, i / 1000.0));
    EXPECT_GT(mean / 1000.0, 0.2); // a triangle averages 0
    EXPECT_NEAR(dsp::Lfo::at(dsp::LfoShape::Log, 0.0), -1.0f, 1e-6f);
    EXPECT_NEAR(dsp::Lfo::at(dsp::LfoShape::Log, 0.5), 1.0f, 1e-6f);
}
