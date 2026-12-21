#include "hep/dsp/gain.hpp"
#include "hep/engine/nodes/comp_node.hpp"
#include "node_test_util.hpp"
#include "signal_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::CompNode;

namespace {

void init(CompNode& c) { initNode(c); }
std::vector<float> run(CompNode& c, float value, std::uint32_t frames) { return runMono(c, value, frames); }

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

// ---- models, mix, sidechain, release mode ----------------------------------

namespace {

// Strong, easy-to-measure compression: −30 dB threshold, 8:1.
void initModel(CompNode& c, double model) {
    init(c);
    c.setParam(CompNode::kModel, model);
    c.setParam(CompNode::kThreshold, -30.0);
    c.setParam(CompNode::kRatio, 8.0);
    c.reset();
}

// GR left after `burstMs` of a 0 dBFS tone followed by `silenceMs` of silence.
float grAfter(double model, double burstMs, double silenceMs, double releaseMode = CompNode::kManual) {
    CompNode c;
    initModel(c, model);
    c.setParam(CompNode::kReleaseMode, releaseMode);
    run(c, 1.0f, static_cast<std::uint32_t>(burstMs * 48.0));
    run(c, 0.0f, static_cast<std::uint32_t>(silenceMs * 48.0));
    return c.meter(0);
}

} // namespace

TEST(CompNode, DescriptorHasModelsMixSidechainAndReleaseMode) {
    CompNode c;
    const auto& d = c.descriptor();
    ASSERT_EQ(d.params.size(), 11u);
    EXPECT_EQ(d.params[CompNode::kModel].id, "model");
    EXPECT_EQ(d.params[CompNode::kModel].enumLabels.size(), 5u);
    EXPECT_EQ(d.params[CompNode::kMix].defaultValue, 100.0);
    EXPECT_EQ(d.params[CompNode::kScHpf].taper, ParamTaper::Logarithmic);
    EXPECT_EQ(d.params[CompNode::kReleaseMode].enumLabels.size(), 2u);
    EXPECT_EQ(d.version, 2u);
}

TEST(CompNode, EveryModelIsFiniteOnLoudAndSilentInput) {
    for (int m = 0; m < 5; ++m) {
        for (double mode : {0.0, 1.0}) {
            CompNode c;
            initModel(c, m);
            c.setParam(CompNode::kReleaseMode, mode);
            c.setParam(CompNode::kMakeup, 24.0);
            c.setParam(CompNode::kScHpf, 200.0);
            const auto loud = render(c, sine(100.0, 1.0f, 9600), 64);
            EXPECT_TRUE(allFinite(loud)) << m;
            EXPECT_LE(c.meter(0), 0.0f);
            const auto silent = render(c, std::vector<float>(9600, 0.0f), 64);
            EXPECT_TRUE(allFinite(silent)) << m;
            EXPECT_EQ(silent.back(), 0.0f) << m;
        }
    }
}

TEST(CompNode, OptoReleasesSlowerAfterALongBurstThanVca) {
    EXPECT_LT(grAfter(CompNode::kOpto, 2000.0, 400.0), grAfter(CompNode::kStudioVca, 2000.0, 400.0) - 3.0f);
}

TEST(CompNode, OptoReleaseDependsOnTheProgram) {
    // Same depth, longer compression → slower release.
    EXPECT_LT(grAfter(CompNode::kOpto, 2000.0, 300.0), grAfter(CompNode::kOpto, 60.0, 300.0) - 2.0f);
}

TEST(CompNode, FetAttacksFasterThanVca) {
    auto grAfterOneBlock = [](double model) {
        CompNode c;
        initModel(c, model);
        run(c, 1.0f, kBlock); // 1.3 ms of a step: VCA (8 ms attack) has barely started
        return c.meter(0);
    };
    EXPECT_LT(grAfterOneBlock(CompNode::kFet), grAfterOneBlock(CompNode::kStudioVca) - 6.0f);
}

TEST(CompNode, FetColoursTheSignal) {
    auto thirdHarmonic = [](double model) {
        CompNode c;
        initModel(c, model);
        c.setParam(CompNode::kRatio, 1.0); // no reduction: only the gain element's colour remains
        const auto y = render(c, sine(500.0, 0.8f, 24000), 64);
        return toneAmplitude(y, 1500.0, 4800) / toneAmplitude(y, 500.0, 4800);
    };
    EXPECT_LT(thirdHarmonic(CompNode::kStudioVca), 1e-4);
    EXPECT_GT(thirdHarmonic(CompNode::kFet), 0.01);
}

TEST(CompNode, AutoReleaseIsProgramDependentWhateverTheModel) {
    // Manual VCA: the release does not care how long the burst was.
    EXPECT_NEAR(grAfter(CompNode::kStudioVca, 2000.0, 200.0), grAfter(CompNode::kStudioVca, 60.0, 200.0), 0.5f);
    EXPECT_LT(grAfter(CompNode::kStudioVca, 2000.0, 200.0, CompNode::kAuto),
              grAfter(CompNode::kStudioVca, 60.0, 200.0, CompNode::kAuto) - 2.0f);
}

TEST(CompNode, BusHasATwoStageRelease) {
    // Fast first stage after a short hit, slow tail after sustained compression.
    EXPECT_LT(grAfter(CompNode::kBus, 2000.0, 300.0), grAfter(CompNode::kBus, 60.0, 300.0) - 3.0f);
    EXPECT_LT(grAfter(CompNode::kBus, 2000.0, 300.0), grAfter(CompNode::kStudioVca, 2000.0, 300.0) - 3.0f);
}

TEST(CompNode, SustainerHoldsItsGainInTheNoiseFloor) {
    auto grAfterTail = [](double model) {
        CompNode c;
        initModel(c, model);
        run(c, 0.5f, 48000);
        run(c, 1e-4f, 96000); // −80 dBFS: noise floor, 2 s
        return c.meter(0);
    };
    EXPECT_GT(grAfterTail(CompNode::kStudioVca), -0.5f);
    EXPECT_LT(grAfterTail(CompNode::kSustainer), -15.0f);
}

TEST(CompNode, MixZeroIsTheDrySignal) {
    CompNode c;
    initModel(c, CompNode::kFet);
    c.setParam(CompNode::kMix, 0.0);
    c.setParam(CompNode::kMakeup, 12.0);
    c.reset();
    const auto in = sine(220.0, 0.9f, 9600);
    EXPECT_EQ(render(c, in, 64), in);
}

TEST(CompNode, HalfMixIsParallelCompression) {
    auto level = [](double mix) {
        CompNode c;
        initModel(c, CompNode::kStudioVca);
        c.setParam(CompNode::kMix, mix);
        c.reset();
        return run(c, 1.0f, 9600).back();
    };
    const float wet = level(100.0);
    EXPECT_NEAR(level(50.0), 0.5f * (1.0f + wet), 1e-4f);
}

TEST(CompNode, SidechainHighPassIgnoresTheLows) {
    auto gr = [](double hz) {
        CompNode c;
        initModel(c, CompNode::kStudioVca);
        c.setParam(CompNode::kScHpf, hz);
        render(c, sine(50.0, 0.5f, 24000), 64);
        return c.meter(0);
    };
    EXPECT_LT(gr(20.0), -10.0f);
    EXPECT_GT(gr(500.0), gr(20.0) + 10.0f);
}

TEST(CompNode, ModelSwitchWhilePlayingDoesNotClick) {
    const auto in = sine(110.0, 0.5f, 48000);
    for (int from = 0; from < 5; ++from) {
        const int to = (from + 2) % 5;
        CompNode c;
        initModel(c, from);
        c.setParam(CompNode::kMakeup, 12.0);
        const auto y = render(c, in, 64, [&](std::uint32_t pos) {
            if (pos == 24000) c.setParam(CompNode::kModel, to);
        });
        // The crossfade passes through the dry signal: no step larger than the
        // dry or either model's steady output takes, plus the fade's own slope.
        const float steady = std::max({maxStep(y, 12000, 24000), maxStep(y, 36000, 48000), maxStep(in, 0, in.size())});
        EXPECT_LE(maxStep(y, 24000, 36000), steady * 1.2f + 0.005f) << from << "->" << to;
    }
}

TEST(CompNode, OutputDoesNotDependOnBlockSize) {
    const auto in = pluck(0.8f, 24000);
    for (int m = 0; m < 5; ++m) {
        auto renderWith = [&](std::uint32_t block) {
            CompNode c;
            initModel(c, m);
            c.setParam(CompNode::kScHpf, 120.0);
            c.setParam(CompNode::kMix, 70.0);
            return render(c, in, block, [&](std::uint32_t pos) {
                if (pos == 8960) c.setParam(CompNode::kModel, (m + 3) % 5); // 20 · 7 · 64
                if (pos == 12096) c.setParam(CompNode::kReleaseMode, 1.0);  // 27 · 7 · 64
            });
        };
        EXPECT_EQ(renderWith(64), renderWith(7)) << m;
    }
}
