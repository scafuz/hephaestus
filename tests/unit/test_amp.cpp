#include "hep/dsp/oversampler.hpp"
#include "hep/dsp/tone_stack.hpp"
#include "hep/engine/nodes/amp_node.hpp"
#include "node_test_util.hpp"
#include "signal_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

using namespace hep;
using nodes::AmpNode;
namespace ht = hep::test;

namespace {

constexpr int kModels = static_cast<int>(AmpNode::kModelCount);

void initAmp(AmpNode& a, int model, double gain = 5.0) {
    ht::initNode(a);
    a.setParam(AmpNode::kModel, model);
    a.setParam(AmpNode::kGain, gain);
    a.reset();
}

double toneDb(const std::vector<float>& y, double hz) {
    return 20.0 * std::log10(std::max(ht::toneAmplitude(y, hz, 9600), 1e-12));
}

// 3rd harmonic / fundamental of a 220 Hz sine of peak `amplitude` (a DI note peaks around 0.1–0.2).
double thirdHarmonicRatio(int model, double gain, float amplitude) {
    AmpNode a;
    initAmp(a, model, gain);
    const auto y = ht::render(a, ht::sine(220.0, amplitude, 24000), 64);
    return ht::toneAmplitude(y, 660.0, 4800) / std::max(ht::toneAmplitude(y, 220.0, 4800), 1e-12);
}

// Level (dB) of a quiet `hz` tone through a clean, linear amp with one knob set.
double bandDb(int model, AmpNode::Param param, double value, double hz) {
    AmpNode a;
    initAmp(a, model, 1.0);
    a.setParam(AmpNode::kMaster, 2.0);
    a.setParam(AmpNode::kSag, 0.0);
    a.setParam(param, value);
    a.reset();
    return toneDb(ht::render(a, ht::sine(hz, 0.001f, 24000), 64), hz);
}

double stackDb(const dsp::ToneStackParts& parts, double bass, double mid, double treble, double hz) {
    return dsp::toneStackMagnitudeDb(parts, bass, mid, treble, hz);
}

} // namespace

TEST(AmpNode, DescriptorListsModelFirstAndDeclaresLatency) {
    AmpNode a;
    const auto& d = a.descriptor();
    EXPECT_EQ(d.typeId, "hep.amp");
    EXPECT_EQ(d.category, "amp");
    EXPECT_EQ(d.numInputs, 1u);
    EXPECT_EQ(d.numOutputs, 1u);
    const std::vector<std::string> ids = {"model", "gain",   "bass", "mid", "treble", "presence",
                                          "depth", "master", "sag",  "bright", "level"};
    ASSERT_EQ(d.params.size(), ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) EXPECT_EQ(d.params[i].id, ids[i]) << i;
    EXPECT_EQ(d.params[AmpNode::kModel].enumLabels,
              (std::vector<std::string>{"Clean", "Chime", "Crunch", "Lead", "High Gain", "Bass"}));
    for (const auto& p : d.params) EXPECT_FALSE(p.description.empty()) << p.id;
    EXPECT_TRUE(checkDescriptor(d).empty());
    EXPECT_EQ(a.latencySamples(), dsp::Oversampler2x::kLatency);
}

TEST(AmpNode, EveryModelIsFiniteOnLoudAndSilentInput) {
    for (int m = 0; m < kModels; ++m) {
        AmpNode quiet;
        initAmp(quiet, m, 10.0);
        const auto silence = ht::render(quiet, std::vector<float>(24000, 0.0f), 64);
        for (float v : silence) ASSERT_EQ(v, 0.0f) << "model " << m << ": silence must stay silent";

        AmpNode a;
        initAmp(a, m, 10.0);
        for (auto p : {AmpNode::kBass, AmpNode::kMid, AmpNode::kTreble, AmpNode::kPresence, AmpNode::kDepth,
                       AmpNode::kMaster}) {
            a.setParam(p, 10.0);
        }
        a.setParam(AmpNode::kSag, 100.0);
        a.setParam(AmpNode::kBright, 1.0);
        a.setParam(AmpNode::kLevel, 12.0);
        a.reset();
        const auto loud = ht::render(a, ht::sine(80.0, 1.0f, 9600), 64);
        EXPECT_TRUE(ht::allFinite(loud)) << m;
        EXPECT_LT(ht::rms(loud), 8.0) << m;
        const auto tail = ht::render(a, std::vector<float>(48000, 0.0f), 64);
        EXPECT_TRUE(ht::allFinite(tail)) << m;
        EXPECT_LT(std::fabs(tail.back()), 1e-4f) << m << ": no DC after a loud note";
    }
}

// Clean keeps a normal note clean at a low gain; High Gain already saturates it.
TEST(AmpNode, GainStructureFollowsTheModel) {
    EXPECT_LT(thirdHarmonicRatio(AmpNode::kClean, 3.0, 0.1f), 0.03);
    EXPECT_GT(thirdHarmonicRatio(AmpNode::kHighGain, 3.0, 0.1f), 0.15);
    for (int m = 0; m < kModels; ++m) {
        if (m == AmpNode::kBassAmp) continue;
        EXPECT_GT(thirdHarmonicRatio(m, 10.0, 0.1f), 0.1) << m;
    }
    // More gain, more saturation, model by model.
    for (int m = 0; m < kModels; ++m) {
        EXPECT_GT(thirdHarmonicRatio(m, 10.0, 0.1f), thirdHarmonicRatio(m, 1.0, 0.1f)) << m;
    }
}

TEST(AmpNode, ModelsSoundDifferentAtNoon) {
    std::vector<double> h3;
    for (int m = 0; m < kModels; ++m) h3.push_back(thirdHarmonicRatio(m, 5.0, 0.1f));
    EXPECT_LT(h3[AmpNode::kClean], h3[AmpNode::kCrunch]);
    EXPECT_LT(h3[AmpNode::kCrunch], h3[AmpNode::kHighGain] + 0.05);
    EXPECT_LT(h3[AmpNode::kBassAmp], h3[AmpNode::kLead]);
}

TEST(AmpNode, ToneStackKnobsMoveTheirBands) {
    for (int m = 0; m < kModels; ++m) {
        EXPECT_GT(bandDb(m, AmpNode::kBass, 10.0, 80.0) - bandDb(m, AmpNode::kBass, 0.0, 80.0), 6.0) << m;
        EXPECT_GT(bandDb(m, AmpNode::kMid, 10.0, 600.0) - bandDb(m, AmpNode::kMid, 0.0, 600.0), 4.0) << m;
        EXPECT_GT(bandDb(m, AmpNode::kTreble, 10.0, 4000.0) - bandDb(m, AmpNode::kTreble, 0.0, 4000.0), 6.0) << m;
    }
}

// The analytic third-order stack: the American-style family scoops the mids
// at noon far more than the British-style one; the knobs act on their bands.
TEST(ToneStack, FamiliesDifferAndKnobsAct) {
    auto dip = [](const dsp::ToneStackParts& p) {
        const double mid = stackDb(p, 0.5, 0.5, 0.5, 500.0);
        return mid - std::max(stackDb(p, 0.5, 0.5, 0.5, 80.0), stackDb(p, 0.5, 0.5, 0.5, 5000.0));
    };
    EXPECT_LT(dip(dsp::tonestack::kAmerican), dip(dsp::tonestack::kBritish) - 3.0);
    EXPECT_LT(dip(dsp::tonestack::kAmerican), -10.0);
    // Reference values shared with the editor's drawing (ui/editor/test/viz-model.test.js).
    EXPECT_NEAR(stackDb(dsp::tonestack::kAmerican, 0.5, 0.5, 0.5, 500.0), -20.155, 0.01);
    EXPECT_NEAR(stackDb(dsp::tonestack::kBritish, 0.5, 0.5, 0.5, 1000.0), -8.038, 0.01);
    for (const auto& p : {dsp::tonestack::kAmerican, dsp::tonestack::kBritish, dsp::tonestack::kTopBoost,
                          dsp::tonestack::kModern, dsp::tonestack::kBass}) {
        EXPECT_GT(stackDb(p, 1.0, 0.5, 0.5, 80.0), stackDb(p, 0.0, 0.5, 0.5, 80.0) + 6.0);
        EXPECT_GT(stackDb(p, 0.5, 1.0, 0.5, 600.0), stackDb(p, 0.5, 0.0, 0.5, 600.0) + 4.0);
        EXPECT_GT(stackDb(p, 0.5, 0.5, 1.0, 4000.0), stackDb(p, 0.5, 0.5, 0.0, 4000.0) + 6.0);
        EXPECT_LE(stackDb(p, 1.0, 1.0, 1.0, 1000.0), 0.5); // passive: never a gain
    }
}

// The discretised filter follows the analytic response (bilinear, 96 kHz).
TEST(ToneStack, DigitalFilterMatchesTheAnalyticResponse) {
    const double sr = 96000.0;
    for (double hz : {100.0, 500.0, 2000.0}) {
        dsp::ToneStack f;
        f.setCoeffs(dsp::toneStackCoeffs(dsp::tonestack::kBritish, sr, 0.5, 0.5, 0.5));
        const auto x = ht::sine(hz, 0.5f, 48000, sr);
        std::vector<float> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) y[i] = f.process(x[i]);
        const double got = 20.0 * std::log10(ht::toneAmplitude(y, hz, 9600, sr) / 0.5);
        EXPECT_NEAR(got, stackDb(dsp::tonestack::kBritish, 0.5, 0.5, 0.5, hz), 0.3) << hz;
    }
}

TEST(AmpNode, PresenceRaisesHighsAndDepthRaisesLows) {
    for (int m = 0; m < kModels; ++m) {
        EXPECT_GT(bandDb(m, AmpNode::kPresence, 10.0, 5000.0) - bandDb(m, AmpNode::kPresence, 0.0, 5000.0), 6.0) << m;
        EXPECT_GT(bandDb(m, AmpNode::kDepth, 10.0, 90.0) - bandDb(m, AmpNode::kDepth, 0.0, 90.0), 6.0) << m;
        EXPECT_NEAR(bandDb(m, AmpNode::kPresence, 10.0, 300.0), bandDb(m, AmpNode::kPresence, 0.0, 300.0), 2.0) << m;
    }
}

TEST(AmpNode, MasterPushesThePowerAmp) {
    auto h3 = [](double master) {
        AmpNode a;
        initAmp(a, AmpNode::kClean, 4.0);
        a.setParam(AmpNode::kMaster, master);
        a.setParam(AmpNode::kSag, 0.0);
        a.reset();
        const auto y = ht::render(a, ht::sine(220.0, 0.1f, 24000), 64);
        return ht::toneAmplitude(y, 660.0, 4800) / ht::toneAmplitude(y, 220.0, 4800);
    };
    EXPECT_LT(h3(2.0), 0.03);
    EXPECT_GT(h3(10.0), 0.1);
}

TEST(AmpNode, BrightCapLiftsHighsAtLowGain) {
    EXPECT_GT(bandDb(AmpNode::kClean, AmpNode::kBright, 1.0, 4000.0) - bandDb(AmpNode::kClean, AmpNode::kBright, 0.0, 4000.0),
              3.0);
}

// Sag: the supply droops on a hard hit, so loud notes lose more level than quiet ones.
TEST(AmpNode, SagCompressesLoudHits) {
    auto levelDb = [](double sag, float amplitude) {
        AmpNode a;
        initAmp(a, AmpNode::kCrunch, 5.0);
        a.setParam(AmpNode::kMaster, 8.0);
        a.setParam(AmpNode::kSag, sag);
        a.reset();
        return ht::rmsDb(ht::render(a, ht::pluck(amplitude, 24000), 64), 0, 24000);
    };
    const double loudDrop = levelDb(0.0, 0.5f) - levelDb(100.0, 0.5f);
    const double quietDrop = levelDb(0.0, 0.005f) - levelDb(100.0, 0.005f);
    EXPECT_GT(loudDrop, 1.5);
    EXPECT_GT(loudDrop, quietDrop + 1.0);
}

TEST(AmpNode, SagMeterShowsTheDroop) {
    AmpNode a;
    initAmp(a, AmpNode::kCrunch, 8.0);
    a.setParam(AmpNode::kMaster, 9.0);
    a.setParam(AmpNode::kSag, 100.0);
    a.reset();
    ASSERT_EQ(a.descriptor().meters.size(), 1u);
    EXPECT_EQ(a.descriptor().meters[0].kind, MeterKind::GainReduction);
    ht::render(a, ht::sine(110.0, 0.5f, 9600), 64);
    EXPECT_LT(a.meter(0), -1.0f);
    ht::render(a, std::vector<float>(48000, 0.0f), 64);
    EXPECT_GT(a.meter(0), -0.1f);
}

// Level 0 dB: a typical DI note comes out about as loud as it went in, every model at noon.
TEST(AmpNode, LevelZeroIsAboutUnity) {
    const auto in = ht::pluck(0.16f, 48000); // rms ≈ −24 dBFS
    const double inDb = ht::rmsDb(in, 0, 24000);
    for (int m = 0; m < kModels; ++m) {
        AmpNode a;
        initAmp(a, m, 5.0);
        EXPECT_NEAR(ht::rmsDb(ht::render(a, in, 64), 0, 24000), inDb, 4.0) << m;
    }
}

TEST(AmpNode, OutputDoesNotDependOnBlockSize) {
    const auto in = ht::pluck(0.4f, 24000);
    for (int m = 0; m < kModels; ++m) {
        auto renderWith = [&](std::uint32_t block) {
            AmpNode a;
            initAmp(a, m, 6.0);
            a.setParam(AmpNode::kSag, 70.0);
            a.reset();
            return ht::render(a, in, block, [&](std::uint32_t pos) {
                if (pos == 8960) a.setParam(AmpNode::kModel, (m + 1) % kModels); // 20 · 448 = 20 · 7 · 64
                if (pos == 12096) a.setParam(AmpNode::kTreble, 8.0);              // 27 · 448
                if (pos == 13440) a.setParam(AmpNode::kBright, 1.0);              // 30 · 448
            });
        };
        EXPECT_EQ(renderWith(64), renderWith(7)) << m;
    }
}

TEST(AmpNode, ModelSwitchWhilePlayingDoesNotClick) {
    const auto in = ht::sine(110.0, 0.2f, 48000);
    for (int from = 0; from < kModels; ++from) {
        const int to = (from + 2) % kModels;
        AmpNode a;
        initAmp(a, from, 6.0);
        const auto y = ht::render(a, in, 64, [&](std::uint32_t pos) {
            if (pos == 24000) a.setParam(AmpNode::kModel, to);
        });
        const float steady = std::max(ht::maxStep(y, 12000, 24000), ht::maxStep(y, 36000, 48000));
        EXPECT_LE(ht::maxStep(y, 24000, 36000), steady * 1.2f + 0.01f) << from << "->" << to;
    }
}
