#include "hep/engine/nodes/tremolo_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::TremoloNode;

namespace {

// DC input on both channels; returns {min, max} of each output over 1 s.
struct Range { float lo[2]; float hi[2]; };
Range run(TremoloNode& t) {
    std::vector<float> in(kBlock, 1.0f), l(kBlock), r(kBlock);
    Range out{{2.0f, 2.0f}, {-2.0f, -2.0f}};
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        t.process({kBlock}, {ip, 2}, {op, 2});
        if (pos < 4800) continue; // let the softening filter settle
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            out.lo[0] = std::min(out.lo[0], l[i]); out.hi[0] = std::max(out.hi[0], l[i]);
            out.lo[1] = std::min(out.lo[1], r[i]); out.hi[1] = std::max(out.hi[1], r[i]);
        }
    }
    return out;
}

} // namespace

TEST(TremoloNode, GainSwingsByDepth) {
    TremoloNode t;
    initNode(t); // depth 65 %
    const auto r = run(t);
    EXPECT_NEAR(r.hi[0], 1.0f, 0.01f);
    EXPECT_NEAR(r.lo[0], 0.35f, 0.01f);
}

TEST(TremoloNode, AutoPanOpposesTheChannels) {
    TremoloNode t;
    initNode(t);
    t.setParam(TremoloNode::kStereo, 180.0);
    t.setParam(TremoloNode::kDepth, 100.0);
    t.reset();
    std::vector<float> in(kBlock, 1.0f), l(kBlock), r(kBlock);
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        t.process({kBlock}, {ip, 2}, {op, 2});
        if (pos < 4800) continue;
        for (std::uint32_t i = 0; i < kBlock; ++i) EXPECT_NEAR(l[i] + r[i], 1.0f, 0.03f); // complementary
    }
}

TEST(TremoloNode, ZeroDepthIsLevelOnly) {
    TremoloNode t;
    initNode(t);
    t.setParam(TremoloNode::kDepth, 0.0);
    t.setParam(TremoloNode::kLevel, -6.0206);
    t.reset();
    const auto r = run(t);
    EXPECT_NEAR(r.lo[0], 0.5f, 1e-4f);
    EXPECT_NEAR(r.hi[1], 0.5f, 1e-4f);
}

namespace {

std::unique_ptr<Node> makeTremolo() { return std::make_unique<TremoloNode>(); }

// Gain envelope: the output for a constant input of 1.
std::vector<float> gainCurve(TremoloNode& t, std::uint32_t frames, const RenderOptions& opt = {}) {
    return render(t, [](std::uint32_t) { return 1.0f; }, frames, opt)[0];
}

// Mean distance between downward crossings of `level`, from sample `from`.
double meanPeriod(const std::vector<float>& g, float level, std::size_t from, std::size_t to) {
    std::vector<std::size_t> at;
    for (std::size_t i = std::max<std::size_t>(from, 1); i < std::min(to, g.size()); ++i)
        if (g[i - 1] >= level && g[i] < level) at.push_back(i);
    if (at.size() < 2) return 0.0;
    return static_cast<double>(at.back() - at.front()) / static_cast<double>(at.size() - 1);
}

} // namespace

TEST(TremoloNode, EveryModelIsAudible) { expectModelsAudible(makeTremolo); }

TEST(TremoloNode, SyncedPeriodIsTheDivisionAtTheTempo) {
    TremoloNode t;
    initNode(t);
    t.setParam(TremoloNode::kSync, 1.0);
    t.setParam(TremoloNode::kDivision, 3.0); // 1/4
    t.setParam(TremoloNode::kDepth, 100.0);
    t.reset();
    RenderOptions opt;
    opt.bpm = [](std::uint32_t pos) { return pos < 96000 ? 120.0 : 90.0; };
    const auto g = gainCurve(t, 96000 + 192000, opt);
    EXPECT_NEAR(meanPeriod(g, 0.5f, 4800, 96000), 24000.0, 2.0);           // 0.5 s at 120 BPM
    EXPECT_NEAR(meanPeriod(g, 0.5f, 96000 + 4800, g.size()), 32000.0, 2.0); // follows 90 BPM
}

TEST(TremoloNode, SyncFollowsTempoLikeTheRateKnob) { expectSyncFollowsTempo(makeTremolo); }

TEST(TremoloNode, OutputDoesNotDependOnBlockSize) { expectBlockSizeIndependent(makeTremolo); }

TEST(TremoloNode, ModelSwitchDoesNotClick) { expectModelSwitchIsSmooth(makeTremolo); }

TEST(TremoloNode, SampleAndHoldIsStepwiseAndRepeatable) {
    const auto run = [] {
        TremoloNode t;
        initNode(t);
        t.setParam(TremoloNode::kShape, 3.0); // S&H
        t.setParam(TremoloNode::kRate, 4.0);  // 12000 samples per step
        t.setParam(TremoloNode::kDepth, 100.0);
        t.reset();
        return gainCurve(t, 12000 * 10);
    };
    const auto g = run();
    std::vector<float> levels;
    for (std::size_t k = 0; k < 10; ++k) {
        const auto first = g.begin() + static_cast<long>(k * 12000 + 1500); // past the 2 ms edge (~15 time constants)
        const auto last = g.begin() + static_cast<long>((k + 1) * 12000 - 2);
        const auto [lo, hi] = std::minmax_element(first, last);
        EXPECT_LT(*hi - *lo, 1e-4f) << "step " << k << " is not flat";
        levels.push_back(*lo);
    }
    std::size_t changes = 0;
    for (std::size_t k = 1; k < levels.size(); ++k) changes += std::fabs(levels[k] - levels[k - 1]) > 0.02f ? 1 : 0;
    EXPECT_GE(changes, 7u); // a new random level (almost) every step
    const auto [lo, hi] = std::minmax_element(levels.begin(), levels.end());
    EXPECT_GT(*hi - *lo, 0.3f);
    EXPECT_EQ(g, run()); // deterministic
}

TEST(TremoloNode, OpticalDipsFastAndRecoversSlowly) {
    const auto fallingShare = [](std::uint32_t model) {
        TremoloNode t;
        initNode(t);
        t.setParam(TremoloNode::kModel, model);
        t.setParam(TremoloNode::kRate, 2.0);
        t.setParam(TremoloNode::kDepth, 100.0);
        t.reset();
        const auto g = gainCurve(t, 48000 * 3);
        std::size_t down = 0, total = 0;
        for (std::size_t i = 48000; i < g.size(); ++i) {
            if (g[i] == g[i - 1]) continue;
            down += g[i] < g[i - 1] ? 1 : 0;
            ++total;
        }
        return static_cast<double>(down) / static_cast<double>(total);
    };
    EXPECT_NEAR(fallingShare(TremoloNode::kBias), 0.5, 0.02); // symmetric
    EXPECT_LT(fallingShare(TremoloNode::kOptical), 0.42);     // the dip is quicker than the recovery
}

TEST(TremoloNode, HarmonicModulatesLowsAndHighsInAntiphase) {
    const auto bandEnvelope = [](std::uint32_t model, double hz) {
        TremoloNode t;
        initNode(t);
        t.setParam(TremoloNode::kModel, model);
        t.setParam(TremoloNode::kRate, 2.0);
        t.setParam(TremoloNode::kDepth, 100.0);
        t.reset();
        const auto y = render(t, [hz](std::uint32_t n) { return sineAt(hz, n); }, 48000 * 2)[0];
        return envelope(y, 480, 24000);
    };
    EXPECT_LT(correlation(bandEnvelope(TremoloNode::kHarmonic, 100.0), bandEnvelope(TremoloNode::kHarmonic, 6000.0)), -0.9);
    EXPECT_GT(correlation(bandEnvelope(TremoloNode::kBias, 100.0), bandEnvelope(TremoloNode::kBias, 6000.0)), 0.9);
}
