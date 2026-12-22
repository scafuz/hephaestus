#include "hep/dsp/oversampler.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/preamp_node.hpp"
#include "node_test_util.hpp"
#include "signal_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace hep;
using nodes::PreampNode;
namespace ht = hep::test;

namespace {

constexpr int kDevices = static_cast<int>(PreampNode::kDeviceCount);
constexpr int kClips = static_cast<int>(PreampNode::kClipCount);

void initPreamp(PreampNode& p, int device, int stages, double drive, int clip = PreampNode::kClipOff) {
    ht::initNode(p);
    p.setParam(PreampNode::kDevice, device);
    p.setParam(PreampNode::kStages, stages - 1);
    p.setParam(PreampNode::kDrive, drive);
    p.setParam(PreampNode::kClip, clip);
    p.reset();
}

// Harmonic `n` of a 220 Hz sine of peak `amplitude`, relative to the fundamental.
double harmonicRatio(PreampNode& p, int n, float amplitude = 0.25f) {
    const auto y = ht::render(p, ht::sine(220.0, amplitude, 24000), 64);
    return ht::toneAmplitude(y, 220.0 * n, 4800) / std::max(ht::toneAmplitude(y, 220.0, 4800), 1e-12);
}

double harmonicRatio(int device, int stages, double drive, int n, int clip = PreampNode::kClipOff, float amplitude = 0.25f) {
    PreampNode p;
    initPreamp(p, device, stages, drive, clip);
    return harmonicRatio(p, n, amplitude);
}

} // namespace

TEST(PreampNode, DescriptorListsModelStagesDriveClip) {
    PreampNode p;
    const auto& d = p.descriptor();
    EXPECT_EQ(d.params[PreampNode::kDevice].id, "model");
    EXPECT_EQ(d.params[PreampNode::kDevice].enumLabels.size(), static_cast<std::size_t>(kDevices));
    EXPECT_EQ(d.params[PreampNode::kStages].id, "stages");
    EXPECT_EQ(d.params[PreampNode::kStages].enumLabels.size(), 3u);
    EXPECT_EQ(d.params[PreampNode::kDrive].id, "drive");
    EXPECT_EQ(d.params[PreampNode::kClip].id, "clip");
    EXPECT_EQ(d.params[PreampNode::kClip].enumLabels.size(), static_cast<std::size_t>(kClips));
    EXPECT_EQ(d.params.back().id, "blend");
    EXPECT_EQ(p.latencySamples(), dsp::Oversampler2x::kLatency);
}

TEST(PreampNode, IsRegisteredAsABuiltin) {
    EXPECT_TRUE(NodeRegistry::withBuiltins().contains(PreampNode::kTypeId));
}

TEST(PreampNode, EveryCombinationIsFiniteAndSettlesToSilence) {
    for (int dev = 0; dev < kDevices; ++dev) {
        for (int stages = 1; stages <= 3; ++stages) {
            for (int clip = 0; clip < kClips; ++clip) {
                PreampNode p;
                initPreamp(p, dev, stages, 10.0, clip);
                p.setParam(PreampNode::kBias, dev % 2 ? 100.0 : -100.0);
                p.setParam(PreampNode::kBass, 12.0);
                p.setParam(PreampNode::kTreble, 12.0);
                p.setParam(PreampNode::kBright, 1.0);
                const auto loud = ht::render(p, ht::sine(80.0, 1.0f, 9600), 64);
                ASSERT_TRUE(ht::allFinite(loud)) << dev << '/' << stages << '/' << clip;
                EXPECT_LT(ht::rms(loud), 8.0) << dev << '/' << stages << '/' << clip;
                const auto silent = ht::render(p, std::vector<float>(48000, 0.0f), 64);
                EXPECT_LT(std::fabs(silent.back()), 1e-4f) << dev << '/' << stages << '/' << clip;
            }
        }
    }
}

TEST(PreampNode, MoreTubeStagesDistortMore) {
    const double one = harmonicRatio(PreampNode::k12AX7, 1, 4.0, 3);
    const double two = harmonicRatio(PreampNode::k12AX7, 2, 4.0, 3);
    const double three = harmonicRatio(PreampNode::k12AX7, 3, 4.0, 3);
    EXPECT_GT(two, one);
    EXPECT_GT(three, two);
}

TEST(PreampNode, LowDriveSingleStageIsAlmostClean) {
    EXPECT_LT(harmonicRatio(PreampNode::k12AT7, 1, 0.0, 3, PreampNode::kClipOff, 0.1f), 0.01);
    EXPECT_LT(harmonicRatio(PreampNode::k12AT7, 1, 0.0, 2, PreampNode::kClipOff, 0.1f), 0.02);
}

TEST(PreampNode, GermaniumIsMoreAsymmetricThanSiliconAndTheOpAmpIsSymmetric) {
    const double ge = harmonicRatio(PreampNode::kGermanium, 1, 5.0, 2);
    const double si = harmonicRatio(PreampNode::kSilicon, 1, 5.0, 2);
    const double op = harmonicRatio(PreampNode::kOpAmp, 1, 5.0, 2);
    EXPECT_GT(ge, si);
    EXPECT_GT(si, op);
    EXPECT_LT(op, 0.01);
}

TEST(PreampNode, BiasAddsEvenHarmonicsToASymmetricStage) {
    PreampNode p;
    initPreamp(p, PreampNode::kOpAmp, 1, 5.0);
    const double centred = harmonicRatio(p, 2);
    p.setParam(PreampNode::kBias, 100.0);
    p.reset();
    EXPECT_GT(harmonicRatio(p, 2), centred + 0.02);
}

TEST(PreampNode, DiodesClipHarderAndLedsLeaveMoreHeadroom) {
    const auto peakOf = [](int clip) {
        PreampNode p;
        initPreamp(p, PreampNode::kJfet, 1, 3.0, clip);
        p.setParam(PreampNode::kLevel, 0.0);
        const auto y = ht::render(p, ht::sine(220.0, 0.25f, 24000), 64);
        return ht::toneAmplitude(y, 660.0, 4800) / std::max(ht::toneAmplitude(y, 220.0, 4800), 1e-12);
    };
    const double off = peakOf(PreampNode::kClipOff);
    const double si = peakOf(PreampNode::kClipSilicon);
    const double led = peakOf(PreampNode::kClipLed);
    EXPECT_GT(si, off);
    EXPECT_LT(led, si);
    // Asymmetric diodes (one silicon, two in series the other way) add even harmonics.
    EXPECT_GT(harmonicRatio(PreampNode::kOpAmp, 1, 5.0, 2, PreampNode::kClipAsymmetric),
              harmonicRatio(PreampNode::kOpAmp, 1, 5.0, 2, PreampNode::kClipSilicon) + 0.02);
}

TEST(PreampNode, DevicesHaveSimilarLoudnessNearTheBypassedGuitar) {
    const auto in = ht::pluck(0.25f, 48000);
    const double dry = ht::rmsDb(in, 0, 24000);
    for (int stages = 1; stages <= 3; ++stages) {
        std::vector<double> levels;
        for (int dev = 0; dev < kDevices; ++dev) {
            PreampNode p;
            initPreamp(p, dev, stages, 5.0);
            levels.push_back(ht::rmsDb(ht::render(p, in, 64), 0, 24000));
            EXPECT_NEAR(levels.back(), dry, 6.0) << dev << " stages " << stages;
        }
        const auto [lo, hi] = std::minmax_element(levels.begin(), levels.end());
        EXPECT_LT(*hi - *lo, 6.0) << "stages " << stages;
    }
}

TEST(PreampNode, FullBlendIsTheDryGuitarInPhase) {
    PreampNode p;
    initPreamp(p, PreampNode::k12AX7, 3, 10.0);
    p.setParam(PreampNode::kBlend, 100.0);
    p.reset();
    const auto in = ht::sine(440.0, 0.2f, 9600);
    const auto y = ht::render(p, in, 64);
    const std::uint32_t lat = p.latencySamples();
    double err = 0.0;
    for (std::size_t i = 4800; i < in.size(); ++i) err = std::max(err, static_cast<double>(std::fabs(y[i] - in[i - lat])));
    EXPECT_LT(err, 1e-4);
}

TEST(PreampNode, SwitchingDeviceDoesNotClick) {
    PreampNode p;
    initPreamp(p, PreampNode::k12AX7, 2, 5.0);
    const auto y = ht::render(p, ht::sine(220.0, 0.2f, 19200), 64, [&](std::uint32_t at) {
        if (at == 9600) p.setParam(PreampNode::kDevice, PreampNode::kGermanium);
    });
    EXPECT_TRUE(ht::allFinite(y));
    EXPECT_LT(ht::maxStep(y, 9000, 11000), 0.2f);
}
