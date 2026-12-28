#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/bus_node.hpp"
#include "hep/engine/nodes/matrix_node.hpp"
#include "hep/engine/nodes/strip_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <stdexcept>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::BusNode;
using nodes::MatrixNode;
using nodes::StripNode;

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kCentre = 0.70710678; // −3 dB pan law

// Runs `seconds` of the given inputs (sample index → value, one per input
// port) through a node; returns every output port.
template <typename... Signals>
std::vector<std::vector<float>> run(Node& node, double seconds, Signals... signals) {
    const auto& d = node.descriptor();
    const auto frames = static_cast<std::uint32_t>(seconds * kSr);
    std::vector<std::vector<float>> in(d.numInputs, std::vector<float>(kBlock, 0.0f));
    std::vector<std::vector<float>> out(d.numOutputs, std::vector<float>(kBlock, 0.0f));
    std::vector<std::vector<float>> all(d.numOutputs);
    std::vector<std::function<float(std::uint64_t)>> gen = {signals...};
    std::vector<const float*> ip(d.numInputs);
    std::vector<float*> op(d.numOutputs);
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t p = 0; p < d.numInputs; ++p) {
            for (std::uint32_t i = 0; i < kBlock; ++i) in[p][i] = p < gen.size() ? gen[p](pos + i) : 0.0f;
            ip[p] = in[p].data();
        }
        for (std::uint32_t p = 0; p < d.numOutputs; ++p) op[p] = out[p].data();
        node.process({kBlock}, {ip.data(), d.numInputs}, {op.data(), d.numOutputs});
        for (std::uint32_t p = 0; p < d.numOutputs; ++p) all[p].insert(all[p].end(), out[p].begin(), out[p].end());
    }
    return all;
}

std::function<float(std::uint64_t)> sine(double hz, double amp) {
    return [=](std::uint64_t n) { return static_cast<float>(amp * std::sin(kTwoPi * hz * static_cast<double>(n) / kSr)); };
}
std::function<float(std::uint64_t)> silence() {
    return [](std::uint64_t) { return 0.0f; };
}

// RMS over the second half of a rendered port.
double tailRms(const std::vector<float>& x) {
    double e = 0.0;
    for (std::size_t i = x.size() / 2; i < x.size(); ++i) e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return std::sqrt(e / static_cast<double>(x.size() - x.size() / 2));
}
double db(double ratio) { return 20.0 * std::log10(std::max(ratio, 1e-12)); }

constexpr double kSineRms = 0.25 / std::numbers::sqrt2; // a 0.25-peak sine

class StripTest : public ::testing::Test {
protected:
    void SetUp() override { initNode(strip); }
    StripNode strip;
    std::vector<std::vector<float>> play(double amp = 0.25, double hz = 1000.0) {
        return run(strip, 0.3, sine(hz, amp), silence());
    }
};

} // namespace

TEST(Console, NodesAreRegisteredInTheConsoleCategory) {
    const auto registry = NodeRegistry::withBuiltins();
    for (const char* type : {StripNode::kTypeId, BusNode::kTypeId, MatrixNode::kTypeId}) {
        auto node = registry.create(type, {});
        ASSERT_NE(node, nullptr) << type;
        EXPECT_EQ(node->descriptor().category, "console") << type;
        EXPECT_EQ(node->latencySamples(), 0u) << type;
    }
    auto strip = registry.create(StripNode::kTypeId, {});
    EXPECT_EQ(strip->descriptor().numInputs, 2u);
    EXPECT_EQ(strip->descriptor().numOutputs, 19u); // main, 4 subs, 4 sends (stereo), direct
}

TEST(Console, AStripHasTheSubsAndSendsOfItsConsole) {
    const auto registry = NodeRegistry::withBuiltins();
    auto node = registry.create(StripNode::kTypeId, {{"subs", 8.0}, {"sends", 2.0}});
    auto& strip = static_cast<StripNode&>(*node);
    EXPECT_EQ(strip.descriptor().numOutputs, 2u + 16u + 4u + 1u);
    EXPECT_EQ(strip.subLeft(7), 16u);
    EXPECT_EQ(strip.sendLeft(1), 20u);
    EXPECT_EQ(strip.directPort(), 22u);
    // The parameters do not depend on the size: a snapshot fits any console.
    const auto small = registry.create(StripNode::kTypeId, {{"subs", 0.0}, {"sends", 0.0}});
    EXPECT_EQ(small->descriptor().params.size(), strip.descriptor().params.size());
    EXPECT_EQ(small->descriptor().numOutputs, 3u);
    EXPECT_TRUE(strip.descriptor().findParam("sub8").has_value());
    EXPECT_TRUE(strip.descriptor().findParam("send8_pre").has_value());
    EXPECT_THROW(registry.create(StripNode::kTypeId, {{"subs", 9.0}}), std::invalid_argument);
    EXPECT_THROW(registry.create(StripNode::kTypeId, {{"sends", 9.0}}), std::invalid_argument);
}

TEST(Console, TheLastSubAndSendOfALargeConsoleCarrySignal) {
    const auto registry = NodeRegistry::withBuiltins();
    auto node = registry.create(StripNode::kTypeId, {{"subs", 8.0}, {"sends", 8.0}});
    auto& strip = static_cast<StripNode&>(*node);
    initNode(strip);
    setById(strip, "sub8", 1.0);
    setById(strip, "send8", 0.0);
    const auto out = run(strip, 0.3, sine(1000.0, 0.25), silence());
    EXPECT_NEAR(tailRms(out[strip.subLeft(7)]), kSineRms * kCentre, 1e-3);
    EXPECT_NEAR(tailRms(out[strip.sendLeft(7)]), kSineRms * kCentre, 1e-3);
    EXPECT_NEAR(tailRms(out[strip.directPort()]), kSineRms, 1e-3);
}

TEST_F(StripTest, CentredChannelReachesMainAtMinusThreeDb) {
    const auto out = play();
    EXPECT_NEAR(tailRms(out[StripNode::kOutMainL]), kSineRms * kCentre, 1e-3);
    EXPECT_NEAR(tailRms(out[StripNode::kOutMainR]), kSineRms * kCentre, 1e-3);
    EXPECT_NEAR(tailRms(out[strip.directPort()]), kSineRms, 1e-3);
    for (std::uint32_t k = 0; k < 4; ++k) {
        EXPECT_LT(tailRms(out[strip.subLeft(k)]), 1e-6) << "sub " << k << " not assigned";
        EXPECT_LT(tailRms(out[strip.sendLeft(k)]), 1e-6) << "send " << k << " off";
    }
    EXPECT_NEAR(strip.meter(StripNode::kMeterPost), db(0.25), 0.2);
}

TEST_F(StripTest, FaderMuteAndPan) {
    setById(strip, "fader", -6.0);
    EXPECT_NEAR(db(tailRms(play()[StripNode::kOutMainL]) / (kSineRms * kCentre)), -6.0, 0.1);
    setById(strip, "fader", -90.0);
    EXPECT_LT(tailRms(play()[StripNode::kOutMainL]), 1e-6) << "the bottom of the fader is off";
    setById(strip, "fader", 0.0);
    setById(strip, "mute", 1.0);
    auto muted = play();
    EXPECT_LT(tailRms(muted[StripNode::kOutMainL]), 1e-6);
    EXPECT_NEAR(tailRms(muted[strip.directPort()]), kSineRms, 1e-3) << "keys still hear a muted channel";
    setById(strip, "mute", 0.0);
    setById(strip, "cut", 1.0);
    EXPECT_LT(tailRms(play()[StripNode::kOutMainL]), 1e-6) << "solo cut silences like a mute";
    setById(strip, "cut", 0.0);
    setById(strip, "pan", -100.0);
    auto left = play();
    EXPECT_NEAR(tailRms(left[StripNode::kOutMainL]), kSineRms, 1e-3);
    EXPECT_LT(tailRms(left[StripNode::kOutMainR]), 1e-4);
}

TEST_F(StripTest, AssignsRouteToSubgroupsAndMain) {
    setById(strip, "sub2", 1.0);
    setById(strip, "main", 0.0);
    const auto out = play();
    EXPECT_LT(tailRms(out[StripNode::kOutMainL]), 1e-6);
    EXPECT_NEAR(tailRms(out[strip.subLeft(1)]), kSineRms * kCentre, 1e-3);
    EXPECT_NEAR(tailRms(out[strip.subLeft(1) + 1]), kSineRms * kCentre, 1e-3);
    EXPECT_LT(tailRms(out[strip.subLeft(0)]), 1e-6);
}

TEST_F(StripTest, PostSendsFollowTheFaderPreSendsDoNot) {
    setById(strip, "send1", 0.0);
    setById(strip, "send3", -6.0);
    setById(strip, "send3_pre", 1.0);
    setById(strip, "fader", -90.0);
    const auto out = play();
    EXPECT_LT(tailRms(out[strip.sendLeft(0)]), 1e-6) << "post-fader send, fader down";
    EXPECT_NEAR(db(tailRms(out[strip.sendLeft(2)]) / (kSineRms * kCentre)), -6.0, 0.1) << "pre-fader send";
    setById(strip, "fader", 0.0);
    EXPECT_NEAR(tailRms(play()[strip.sendLeft(0)]), kSineRms * kCentre, 1e-3);
}

TEST_F(StripTest, TrimPolarityAndHighPass) {
    setById(strip, "trim", 6.0);
    EXPECT_NEAR(db(tailRms(play()[strip.directPort()]) / kSineRms), 6.0, 0.1);
    setById(strip, "trim", 0.0);
    setById(strip, "phase", 1.0);
    auto out = run(strip, 0.2, sine(1000.0, 0.25), silence());
    const auto& d = out[strip.directPort()];
    EXPECT_NEAR(d.back(), -sine(1000.0, 0.25)(d.size() - 1), 1e-4);
    setById(strip, "phase", 0.0);
    setById(strip, "hpf", 120.0);
    EXPECT_LT(db(tailRms(play(0.25, 30.0)[strip.directPort()]) / kSineRms), -18.0);
    EXPECT_NEAR(db(tailRms(play(0.25, 2000.0)[strip.directPort()]) / kSineRms), 0.0, 0.2);
}

TEST_F(StripTest, GateClosesBelowItsThreshold) {
    setById(strip, "gate", 1.0);
    setById(strip, "gate_thr", -30.0);
    setById(strip, "gate_range", 40.0);
    EXPECT_NEAR(db(tailRms(play(0.01)[strip.directPort()]) / (0.01 / std::numbers::sqrt2)), -40.0, 1.0); // −40 dBFS
    EXPECT_NEAR(strip.meter(StripNode::kMeterGate), -40.0f, 1.0f);
    EXPECT_NEAR(db(tailRms(play(0.25)[strip.directPort()]) / kSineRms), 0.0, 0.2);
    EXPECT_NEAR(strip.meter(StripNode::kMeterGate), 0.0f, 0.1f);
}

TEST_F(StripTest, CompressorFollowsItsCurve) {
    setById(strip, "comp", 1.0);
    setById(strip, "comp_thr", -24.0);
    setById(strip, "comp_ratio", 4.0);
    // Peak −12 dBFS: 12 dB over, 9 dB of reduction at 4:1.
    EXPECT_NEAR(db(tailRms(play(0.25)[strip.directPort()]) / kSineRms), -9.0, 1.0);
    EXPECT_NEAR(strip.meter(StripNode::kMeterGr), -9.0f, 1.0f);
    setById(strip, "comp_makeup", 9.0);
    EXPECT_NEAR(db(tailRms(play(0.25)[strip.directPort()]) / kSineRms), 0.0, 1.0);
}

TEST_F(StripTest, ExternalKeyDrivesTheCompressor) {
    setById(strip, "comp", 1.0);
    setById(strip, "comp_thr", -30.0);
    setById(strip, "comp_ratio", 10.0);
    setById(strip, "comp_key", 1.0);
    auto quietKey = run(strip, 0.3, sine(200.0, 0.02), silence());
    EXPECT_NEAR(db(tailRms(quietKey[strip.directPort()]) / (0.02 / std::numbers::sqrt2)), 0.0, 0.5) << "no key, no ducking";
    auto loudKey = run(strip, 0.3, sine(200.0, 0.02), sine(60.0, 0.5));
    EXPECT_LT(db(tailRms(loudKey[strip.directPort()]) / (0.02 / std::numbers::sqrt2)), -15.0) << "the kick ducks the bass";
}

TEST_F(StripTest, EqShelvesAndSwitchesOff) {
    setById(strip, "eq_low_gain", 9.0);
    setById(strip, "eq_low_freq", 200.0);
    EXPECT_NEAR(db(tailRms(play(0.1, 40.0)[strip.directPort()]) / (0.1 / std::numbers::sqrt2)), 9.0, 0.6);
    setById(strip, "eq", 0.0);
    EXPECT_NEAR(db(tailRms(play(0.1, 40.0)[strip.directPort()]) / (0.1 / std::numbers::sqrt2)), 0.0, 0.2);
}

TEST(Bus, StereoPassesToMainAndDirect) {
    BusNode bus;
    initNode(bus);
    auto out = run(bus, 0.3, sine(500.0, 0.25), sine(700.0, 0.1), silence());
    EXPECT_NEAR(tailRms(out[BusNode::kOutMainL]), kSineRms, 1e-3);
    EXPECT_NEAR(tailRms(out[BusNode::kOutMainR]), 0.1 / std::numbers::sqrt2, 1e-3);
    EXPECT_NEAR(tailRms(out[BusNode::kOutDirectL]), kSineRms, 1e-3);
    setById(bus, "main", 0.0);
    setById(bus, "balance", 100.0);
    setById(bus, "fader", -6.0);
    out = run(bus, 0.3, sine(500.0, 0.25), sine(700.0, 0.1), silence());
    EXPECT_LT(tailRms(out[BusNode::kOutMainL]), 1e-6) << "not assigned to main";
    EXPECT_LT(tailRms(out[BusNode::kOutDirectL]), 1e-6) << "balance hard right";
    EXPECT_NEAR(db(tailRms(out[BusNode::kOutDirectR]) / (0.1 / std::numbers::sqrt2)), -6.0, 0.1);
    setById(bus, "mute", 1.0);
    out = run(bus, 0.3, sine(500.0, 0.25), sine(700.0, 0.1), silence());
    EXPECT_LT(tailRms(out[BusNode::kOutDirectR]), 1e-6);
}

TEST(Bus, LinkedCompressorTreatsBothSidesAlike) {
    BusNode bus;
    initNode(bus);
    setById(bus, "comp", 1.0);
    setById(bus, "comp_thr", -24.0);
    setById(bus, "comp_ratio", 4.0);
    const auto out = run(bus, 0.3, sine(500.0, 0.25), sine(700.0, 0.01), silence());
    EXPECT_NEAR(db(tailRms(out[BusNode::kOutDirectL]) / kSineRms), -9.0, 1.0);
    EXPECT_NEAR(db(tailRms(out[BusNode::kOutDirectR]) / (0.01 / std::numbers::sqrt2)), -9.0, 1.0) << "linked: the image holds";
}

TEST(Matrix, CrosspointsLevelsDelayAndMute) {
    auto node = NodeRegistry::withBuiltins().create(MatrixNode::kTypeId, {{"rows", 3.0}, {"outputs", 2.0}});
    ASSERT_NE(node, nullptr);
    initNode(*node);
    EXPECT_EQ(node->descriptor().numInputs, 3u);
    EXPECT_EQ(node->descriptor().numOutputs, 2u);
    auto out = run(*node, 0.3, sine(500.0, 0.25), sine(500.0, 0.25), silence());
    EXPECT_LT(tailRms(out[0]), 1e-6) << "every crosspoint starts off";
    setById(*node, "x_1_1", 0.0);
    setById(*node, "x_2_1", -6.0206);
    setById(*node, "x_2_2", 0.0);
    setById(*node, "out_2_level", -6.0);
    out = run(*node, 0.3, sine(500.0, 0.25), sine(500.0, 0.25), silence());
    EXPECT_NEAR(tailRms(out[0]), kSineRms * 1.5, 2e-3);
    EXPECT_NEAR(db(tailRms(out[1]) / kSineRms), -6.0, 0.1);
    setById(*node, "out_1_delay", 10.0);
    setById(*node, "out_2_mute", 1.0);
    out = run(*node, 0.1, [](std::uint64_t n) { return n == 0 ? 1.0f : 0.0f; }, silence(), silence());
    EXPECT_EQ(std::distance(out[0].begin(), std::max_element(out[0].begin(), out[0].end())), 480) << "10 ms at 48 kHz";
    EXPECT_LT(tailRms(out[1]), 1e-6);
}

TEST(Matrix, DeclaresEveryCrosspointWhateverItsSize) {
    const auto registry = NodeRegistry::withBuiltins();
    const auto small = registry.create(MatrixNode::kTypeId, {{"rows", 2.0}, {"outputs", 2.0}});
    const auto large = registry.create(MatrixNode::kTypeId, {{"rows", 18.0}, {"outputs", 16.0}});
    EXPECT_EQ(small->descriptor().params.size(), large->descriptor().params.size());
    EXPECT_TRUE(large->descriptor().findParam("x_18_16").has_value()); // main L/R, 8 subs, 8 FX or aux
    EXPECT_THROW(registry.create(MatrixNode::kTypeId, {{"rows", 19.0}}), std::invalid_argument);
}

TEST_F(StripTest, HighPassEngagesAgainWithoutABurst) {
    setById(strip, "hpf", 100.0);
    play(0.9, 40.0);
    setById(strip, "hpf", 20.0);
    play(0.9, 40.0); // bypassed after the ramp, low notes keep coming
    setById(strip, "hpf", 100.0);
    const auto out = run(strip, 0.05, sine(40.0, 0.9), silence());
    const float peak = *std::max_element(out[strip.directPort()].begin(), out[strip.directPort()].end(),
                                         [](float a, float b) { return std::fabs(a) < std::fabs(b); });
    EXPECT_LT(std::fabs(peak), 1.0f) << "no burst from a stale filter state";
}

TEST_F(StripTest, PrePostSwitchGlides) {
    setById(strip, "send1", 0.0);
    setById(strip, "pan", -100.0);
    play();
    setById(strip, "send1_pre", 1.0);
    const auto out = run(strip, 0.05, sine(200.0, 0.25), silence());
    EXPECT_LT(maxStep(out[strip.sendLeft(0) + 1]), 0.02f) << "the right send fades in, no step";
}

// --- the stereo strip: a keyboard, a stereo outboard return --------------------------
namespace {
std::unique_ptr<Node> stereoStrip() {
    auto node = NodeRegistry::withBuiltins().create(StripNode::kTypeId, {{"stereo", 1.0}});
    initNode(*node);
    return node;
}
} // namespace

TEST(StereoStrip, TakesALeftAndARightInputWithTheSameParameters) {
    auto node = stereoStrip();
    const auto mono = NodeRegistry::withBuiltins().create(StripNode::kTypeId, {});
    EXPECT_EQ(node->descriptor().numInputs, 3u); // left, key, right: the key keeps its port
    EXPECT_EQ(node->descriptor().numOutputs, mono->descriptor().numOutputs);
    EXPECT_EQ(node->descriptor().params.size(), mono->descriptor().params.size());
    EXPECT_EQ(StripNode::kInRight, 2u);
}

TEST(StereoStrip, EachSideReachesItsOwnSideAtUnity) {
    auto node = stereoStrip();
    auto& strip = static_cast<StripNode&>(*node);
    setById(strip, "send1", 0.0);
    setById(strip, "send1_pre", 1.0);
    const auto out = run(strip, 0.3, sine(1000.0, 0.25), silence(), sine(500.0, 0.125));
    EXPECT_NEAR(tailRms(out[StripNode::kOutMainL]), kSineRms, 1e-3) << "centred balance: no pan law";
    EXPECT_NEAR(tailRms(out[StripNode::kOutMainR]), kSineRms / 2.0, 1e-3);
    EXPECT_NEAR(tailRms(out[strip.sendLeft(0)]), kSineRms, 1e-3) << "a pre-fader send keeps the image";
    EXPECT_NEAR(tailRms(out[strip.sendLeft(0) + 1]), kSineRms / 2.0, 1e-3);
    // The direct out (keys, the matrix) is the mono sum.
    const double sum = std::sqrt(kSineRms * kSineRms + kSineRms * kSineRms / 4.0) / 2.0;
    EXPECT_NEAR(tailRms(out[strip.directPort()]), sum, 2e-3);
}

TEST(StereoStrip, PanIsABalance) {
    auto node = stereoStrip();
    setById(*node, "pan", -100.0);
    const auto left = run(*node, 0.3, sine(1000.0, 0.25), silence(), sine(1000.0, 0.25));
    EXPECT_NEAR(tailRms(left[StripNode::kOutMainL]), kSineRms, 1e-3);
    EXPECT_LT(tailRms(left[StripNode::kOutMainR]), 1e-6);
    setById(*node, "pan", 50.0);
    const auto right = run(*node, 0.3, sine(1000.0, 0.25), silence(), sine(1000.0, 0.25));
    EXPECT_NEAR(tailRms(right[StripNode::kOutMainL]), kSineRms * 0.5, 1e-3);
    EXPECT_NEAR(tailRms(right[StripNode::kOutMainR]), kSineRms, 1e-3);
}

TEST(StereoStrip, DynamicsAreLinkedSoTheImageHolds) {
    auto node = stereoStrip();
    setById(*node, "comp", 1.0);
    setById(*node, "comp_thr", -24.0);
    setById(*node, "comp_ratio", 4.0);
    // Loud on the left only: the quiet right side is turned down as much.
    const auto out = run(*node, 0.3, sine(1000.0, 0.25), silence(), sine(1000.0, 0.01));
    EXPECT_NEAR(db(tailRms(out[StripNode::kOutMainL]) / kSineRms), -9.0, 1.0);
    EXPECT_NEAR(db(tailRms(out[StripNode::kOutMainR]) / (0.01 / std::numbers::sqrt2)), -9.0, 1.0);
}

TEST(StereoStrip, AStereoFlagOnlyTakesZeroOrOne) {
    EXPECT_THROW(NodeRegistry::withBuiltins().create(StripNode::kTypeId, {{"stereo", 2.0}}), std::invalid_argument);
}
