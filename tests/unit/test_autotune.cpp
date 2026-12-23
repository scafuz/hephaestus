#include "hep/dsp/musical_scale.hpp"
#include "hep/dsp/sync_shifter.hpp"
#include "hep/engine/nodes/autotune_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using dsp::Scale;
using nodes::AutotuneNode;

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

// Frequency from the upward zero crossings of the second half of y (interpolated).
double measureHz(const std::vector<float>& y) {
    double first = -1.0, last = -1.0;
    int crossings = 0;
    for (std::size_t i = y.size() / 2; i + 1 < y.size(); ++i) {
        if (y[i] <= 0.0f && y[i + 1] > 0.0f) {
            const double t = static_cast<double>(i) + static_cast<double>(y[i]) / static_cast<double>(y[i] - y[i + 1]);
            if (first < 0.0) first = t;
            last = t;
            ++crossings;
        }
    }
    return crossings > 1 ? (crossings - 1) * kSr / (last - first) : 0.0;
}

// Largest sample-to-sample step of y after `from`: a click shows up as a jump.
double largestStep(const std::vector<float>& y, std::size_t from) {
    double worst = 0.0;
    for (std::size_t i = from + 1; i < y.size(); ++i) worst = std::max(worst, static_cast<double>(std::fabs(y[i] - y[i - 1])));
    return worst;
}

std::vector<float> sine(double hz, double seconds, double amplitude = 0.5) {
    std::vector<float> x(static_cast<std::size_t>(seconds * kSr));
    for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(amplitude * std::sin(kTwoPi * hz * i / kSr));
    return x;
}

std::vector<float> runNode(Node& node, const std::vector<float>& x) {
    std::vector<float> y(x.size());
    for (std::size_t pos = 0; pos < x.size(); pos += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x.size() - pos));
        const float* ip[1] = {x.data() + pos};
        float* op[1] = {y.data() + pos};
        node.process({n}, {ip, 1}, {op, 1});
    }
    return y;
}

std::vector<float> tune(double inHz, int key, Scale scale, double speedMs = 0.0, double amount = 100.0) {
    AutotuneNode node;
    initNode(node);
    node.setParam(AutotuneNode::kKey, key);
    node.setParam(AutotuneNode::kScale, static_cast<double>(scale));
    node.setParam(AutotuneNode::kSpeed, speedMs);
    node.setParam(AutotuneNode::kAmount, amount);
    node.reset();
    return runNode(node, sine(inHz, 1.0));
}

} // namespace

// --- scale ------------------------------------------------------------------

TEST(MusicalScale, Membership) {
    EXPECT_TRUE(dsp::inScale(60, 0, Scale::Major));  // C in C major
    EXPECT_FALSE(dsp::inScale(61, 0, Scale::Major)); // C#
    EXPECT_TRUE(dsp::inScale(70, 0, Scale::Minor));  // Bb in C minor
    EXPECT_FALSE(dsp::inScale(71, 0, Scale::Minor)); // B is not
    EXPECT_TRUE(dsp::inScale(69, 10, Scale::Major));  // A in A# major (A# C D D# F G A)
}

TEST(MusicalScale, NearestNoteInTheScale) {
    EXPECT_EQ(dsp::nearestInScale(69.62, 0, Scale::Chromatic), 70);
    EXPECT_EQ(dsp::nearestInScale(69.62, 0, Scale::Major), 69); // A# is not in C major: A is closer than B
    EXPECT_EQ(dsp::nearestInScale(61.4, 2, Scale::MajorPentatonic), 62); // D pentatonic: D E F# A B
}

TEST(MusicalScale, HysteresisKeepsTheCurrentNoteNearTheMiddle) {
    // Halfway between A (69) and A# (70): the current note stays until clearly past the middle.
    EXPECT_EQ(dsp::snapNote(69.55, 69, 0, Scale::Chromatic, 0.1), 69);
    EXPECT_EQ(dsp::snapNote(69.7, 69, 0, Scale::Chromatic, 0.1), 70);
    EXPECT_EQ(dsp::snapNote(69.55, -1, 0, Scale::Chromatic, 0.1), 70); // no current note: plain nearest
}

// --- pitch-synchronous shifter --------------------------------------------------

TEST(SyncShifter, ShiftsBySemitonesWithoutClicks) {
    dsp::SyncShifter s;
    s.prepare(kSr);
    const double inHz = 220.0;
    const double ratio = std::exp2(1.0 / 12.0);
    const auto x = sine(inHz, 1.0);
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) y[i] = s.process(x[i], ratio, kSr / inHz);
    EXPECT_NEAR(measureHz(y), inHz * ratio, inHz * ratio * 0.003);
    // A clean sine at the output frequency moves at most 2π f A per sample; head swaps add no jumps.
    EXPECT_LT(largestStep(y, 4800), 1.3 * kTwoPi * inHz * ratio * 0.5 / kSr);
}

TEST(SyncShifter, DownwardsToo) {
    dsp::SyncShifter s;
    s.prepare(kSr);
    const double inHz = 330.0;
    const double ratio = std::exp2(-2.0 / 12.0);
    const auto x = sine(inHz, 1.0);
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) y[i] = s.process(x[i], ratio, kSr / inHz);
    EXPECT_NEAR(measureHz(y), inHz * ratio, inHz * ratio * 0.003);
    EXPECT_LT(largestStep(y, 4800), 1.3 * kTwoPi * inHz * 0.5 / kSr);
}

TEST(SyncShifter, UnityRatioIsTheInputDelayed) {
    dsp::SyncShifter s;
    s.prepare(kSr);
    const auto x = sine(200.0, 0.2);
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) y[i] = s.process(x[i], 1.0, kSr / 200.0);
    EXPECT_NEAR(measureHz(y), 200.0, 0.5);
    EXPECT_GT(s.latencySamples(), 0u);
}

// --- node ---------------------------------------------------------------------

TEST(AutotuneNode, PullsASharpNoteToTheNearestChromaticNote) {
    const auto y = tune(450.0, 0, Scale::Chromatic); // A4 + 39 cents
    EXPECT_NEAR(measureHz(y), 440.0, 1.5);
}

TEST(AutotuneNode, KeepsToTheScale) {
    const auto y = tune(456.0, 0, Scale::Major); // nearest is A#, not in C major: A
    EXPECT_NEAR(measureHz(y), 440.0, 1.5);
    const auto z = tune(456.0, 10, Scale::Major); // A# major has A#
    EXPECT_NEAR(measureHz(z), 466.16, 1.5);
}

TEST(AutotuneNode, FlatNotesGoUp) {
    const auto y = tune(216.0, 0, Scale::Chromatic); // A3 (220) − 32 cents
    EXPECT_NEAR(measureHz(y), 220.0, 1.0);
}

TEST(AutotuneNode, AmountZeroLeavesThePitchAlone) {
    const auto y = tune(450.0, 0, Scale::Chromatic, 0.0, 0.0);
    EXPECT_NEAR(measureHz(y), 450.0, 1.0);
}

TEST(AutotuneNode, SlowSpeedStillArrives) {
    const auto y = tune(450.0, 0, Scale::Chromatic, 60.0);
    EXPECT_NEAR(measureHz(y), 440.0, 1.5);
}

TEST(AutotuneNode, ReportsTheTargetNote) {
    AutotuneNode node;
    initNode(node);
    runNode(node, sine(450.0, 0.5));
    EXPECT_FLOAT_EQ(node.meter(AutotuneNode::kMeterNote), 69.0f);
    EXPECT_NEAR(node.meter(AutotuneNode::kMeterCorrection), -39.0, 3.0);
}

TEST(AutotuneNode, SilenceAndNoiseStayFiniteAndQuiet) {
    AutotuneNode node;
    initNode(node);
    std::vector<float> x(48000, 0.0f);
    std::uint32_t seed = 1;
    for (std::size_t i = 24000; i < x.size(); ++i) {
        seed = seed * 1664525u + 1013904223u;
        x[i] = static_cast<float>(seed >> 8) / 16777216.0f - 0.5f;
    }
    const auto y = runNode(node, x);
    for (std::size_t i = 0; i < 24000; ++i) EXPECT_EQ(y[i], 0.0f);
    for (float v : y) EXPECT_TRUE(std::isfinite(v) && std::fabs(v) < 1.5f);
    EXPECT_FLOAT_EQ(node.meter(AutotuneNode::kMeterNote), -1.0f);
}

TEST(AutotuneNode, DryMixIsTheInput) {
    AutotuneNode node;
    initNode(node);
    node.setParam(AutotuneNode::kMix, 0.0);
    node.reset();
    const auto x = sine(450.0, 0.2);
    const auto y = runNode(node, x);
    for (std::size_t i = 0; i < x.size(); ++i) EXPECT_NEAR(y[i], x[i], 1e-6f);
}

// A voice-like source: ten harmonics, 5 Hz vibrato of ±20 cents, and a slow
// drift from 25 cents flat to 25 cents sharp of A3. Hard tuning must hold A3
// (the vibrato is corrected away) with no octave or neighbour-note errors.
TEST(AutotuneNode, HoldsAVoiceLikeSourceOnTheNote) {
    AutotuneNode node;
    initNode(node);
    node.setParam(AutotuneNode::kSpeed, 0.0);
    node.reset();
    const std::size_t n = static_cast<std::size_t>(2.0 * kSr);
    std::vector<float> x(n);
    double phase = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        const double cents = -25.0 + 50.0 * t / 2.0 + 20.0 * std::sin(kTwoPi * 5.0 * t);
        phase += kTwoPi * 220.0 * std::exp2(cents / 1200.0) / kSr;
        double v = 0.0;
        for (int h = 1; h <= 10; ++h) v += std::sin(h * phase) / h;
        x[i] = static_cast<float>(0.3 * v);
    }
    const auto y = runNode(node, x);
    dsp::PitchTracker probe;
    probe.prepare(kSr);
    double worst = 0.0;
    int estimates = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!probe.push(y[i]) || i < static_cast<std::size_t>(0.3 * kSr) || probe.hz() <= 0.0f) continue;
        worst = std::max(worst, std::fabs(1200.0 * std::log2(static_cast<double>(probe.hz()) / 220.0)));
        ++estimates;
    }
    EXPECT_GT(estimates, 300);
    EXPECT_LT(worst, 8.0) << "cents off A3 at worst";
}

// A note sung 45 cents sharp with ±20 cents of vibrato crosses the middle
// between two notes on every cycle; the target follows the centre of the
// vibrato, so the output stays on one note instead of flipping.
TEST(AutotuneNode, VibratoAcrossTheMiddleDoesNotFlipNotes) {
    AutotuneNode node;
    initNode(node);
    node.setParam(AutotuneNode::kSpeed, 0.0);
    node.reset();
    const std::size_t n = static_cast<std::size_t>(1.5 * kSr);
    std::vector<float> x(n);
    double phase = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / kSr;
        phase += kTwoPi * 220.0 * std::exp2((45.0 + 20.0 * std::sin(kTwoPi * 5.5 * t)) / 1200.0) / kSr;
        x[i] = static_cast<float>(0.4 * (std::sin(phase) + 0.5 * std::sin(2.0 * phase) + 0.3 * std::sin(3.0 * phase)));
    }
    const auto y = runNode(node, x);
    dsp::PitchTracker probe;
    probe.prepare(kSr);
    double worst = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!probe.push(y[i]) || i < static_cast<std::size_t>(0.4 * kSr) || probe.hz() <= 0.0f) continue;
        worst = std::max(worst, std::fabs(1200.0 * std::log2(static_cast<double>(probe.hz()) / 220.0)));
    }
    EXPECT_LT(worst, 10.0) << "cents off A3 at worst (a flip to A#3 would be ~100)";
}
