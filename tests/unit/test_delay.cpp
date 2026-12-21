// hep.delay: models, tempo sync, ducking, width.
#include "hep/dsp/tempo.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/delay_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>
#include <vector>

using namespace hep;
using namespace hep::test;
using hep::nodes::DelayNode;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Stereo {
    std::vector<float> l, r;
};

std::unique_ptr<Node> makeDelay(std::uint32_t channels = 1) {
    static const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto node = registry.create("hep.delay", channels == 1 ? NodeConfig{} : NodeConfig{{"channels", channels}});
    initNode(*node);
    return node;
}

void set(Node& node, std::string_view id, double value) {
    const auto index = node.descriptor().findParam(id);
    ASSERT_TRUE(index.has_value()) << id;
    node.setParam(*index, value);
}

// Fully wet, no feedback, no character: the clean impulse response.
std::unique_ptr<Node> makeWet(double model, double timeMs = 100.0) {
    auto node = makeDelay();
    set(*node, "model", model);
    set(*node, "time_ms", timeMs);
    set(*node, "feedback", 0.0);
    set(*node, "mix", 100.0);
    set(*node, "wow", 0.0);
    set(*node, "flutter", 0.0);
    node->reset();
    return node;
}

// Runs the node (mono input) on `in` in blocks of `block` frames.
Stereo run(Node& node, const std::vector<float>& in, std::uint32_t block = kBlock, double bpm = 120.0) {
    Stereo out{std::vector<float>(in.size()), std::vector<float>(in.size())};
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(block, in.size() - pos));
        const float* ip[1] = {in.data() + pos};
        float* op[2] = {out.l.data() + pos, out.r.data() + pos};
        ProcessContext ctx;
        ctx.frames = n;
        ctx.tempoBpm = bpm;
        node.process(ctx, {ip, 1}, {op, 2});
    }
    return out;
}

std::vector<float> impulse(std::size_t frames, std::size_t at = 0) {
    std::vector<float> x(frames, 0.0f);
    x[at] = 1.0f;
    return x;
}

std::size_t peakIndex(const std::vector<float>& x, std::size_t from = 0, std::size_t to = SIZE_MAX) {
    std::size_t best = from;
    for (std::size_t i = from; i < std::min(to, x.size()); ++i)
        if (std::fabs(x[i]) > std::fabs(x[best])) best = i;
    return best;
}

double energy(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double e = 0.0;
    for (std::size_t i = from; i < std::min(to, x.size()); ++i) e += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    return e;
}

std::vector<float> sine(double hz, std::size_t frames, double amp = 0.5) {
    std::vector<float> x(frames);
    for (std::size_t i = 0; i < frames; ++i) x[i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * static_cast<double>(i) / kSr));
    return x;
}

} // namespace

TEST(DelayNode, DescriptorStartsWithModelAndKeepsIds) {
    const auto node = makeDelay();
    const auto& d = node->descriptor();
    EXPECT_EQ(d.params.front().id, "model");
    EXPECT_EQ(d.params.front().enumLabels.front(), "Digital");
    EXPECT_GE(d.version, 2u);
    for (const char* id : {"time_ms", "feedback", "tone", "mix", "ping_pong", "hpf", "wow", "flutter", "saturation",
                           "ducking", "width", "ratio", "sync", "division"})
        EXPECT_TRUE(d.findParam(id).has_value()) << id;
    EXPECT_EQ(d.params[*d.findParam("tone")].name, "LPF");
    EXPECT_EQ(d.params[*d.findParam("sync")].group, "Tempo");
}

TEST(DelayNode, DigitalImpulseAtTime) {
    const auto node = makeWet(DelayNode::kDigital, 100.0);
    const Stereo out = run(*node, impulse(9600));
    EXPECT_EQ(peakIndex(out.l), 4800u);
    EXPECT_EQ(peakIndex(out.r), 4800u);
    EXPECT_NEAR(out.l[4800], 1.0f, 1e-4f);
}

TEST(DelayNode, SyncFollowsTempo) {
    const auto node = makeWet(DelayNode::kDigital, 100.0);
    set(*node, "sync", 1.0);
    set(*node, "division", static_cast<double>(dsp::kDivisionQuarter));
    node->reset();
    Stereo out = run(*node, impulse(30000), kBlock, 120.0); // 1/4 at 120 BPM = 0.5 s
    EXPECT_EQ(peakIndex(out.l), 24000u);
    // Tempo change: the time glides to 1/4 at 100 BPM = 0.6 s = 28800 samples.
    run(*node, std::vector<float>(48000, 0.0f), kBlock, 100.0);
    out = run(*node, impulse(34000), kBlock, 100.0);
    EXPECT_EQ(peakIndex(out.l), 28800u);
}

TEST(DelayNode, MultitapHasFourTaps) {
    const auto node = makeWet(DelayNode::kMultitap, 200.0); // T = 9600 samples
    const Stereo out = run(*node, impulse(20000));
    // Taps at 1/4 (L), 3/4 (R), 1 (L), 1.5 (R) of the time, decreasing levels.
    EXPECT_EQ(peakIndex(out.l, 0, 6000), 2400u);
    EXPECT_EQ(peakIndex(out.r, 0, 9000), 7200u);
    EXPECT_EQ(peakIndex(out.l, 6000, 12000), 9600u);
    EXPECT_EQ(peakIndex(out.r, 9000, 20000), 14400u);
    EXPECT_GT(out.l[2400], out.r[7200]);
    EXPECT_GT(out.r[7200], out.l[9600]);
    EXPECT_GT(out.l[9600], out.r[14400]);
    EXPECT_GT(out.r[14400], 0.1f);
    EXPECT_NEAR(out.r[2400], 0.0f, 1e-6f); // alternating sides
}

TEST(DelayNode, ReversePlaysWindowsBackwards) {
    const auto node = makeWet(DelayNode::kReverse, 200.0);
    std::vector<float> ramp(48000);
    for (std::size_t i = 0; i < ramp.size(); ++i) ramp[i] = static_cast<float>(i) / 48000.0f; // rising
    const Stereo out = run(*node, ramp);
    // After the first window, the wet goes down except in the short crossfades.
    std::size_t down = 0, total = 0;
    for (std::size_t i = 9600; i + 1 < out.l.size(); ++i, ++total)
        if (out.l[i + 1] < out.l[i]) ++down;
    EXPECT_GT(static_cast<double>(down) / static_cast<double>(total), 0.9);
    // No clicks: the step between samples stays small (ramp slope is 1/48000).
    float maxStep = 0.0f;
    for (std::size_t i = 9600; i + 1 < out.l.size(); ++i) maxStep = std::max(maxStep, std::fabs(out.l[i + 1] - out.l[i]));
    EXPECT_LT(maxStep, 0.002f);
}

TEST(DelayNode, TapeLosesMoreHighsPerRepeatThanDigital) {
    // Ratio of the 8 kHz content in the second repeat to the first one.
    auto repeatLoss = [](double model) {
        auto node = makeWet(model, 100.0);
        set(*node, "feedback", 80.0);
        set(*node, "tone", 12000.0);
        node->reset();
        std::vector<float> in = sine(8000.0, 19200, 0.1);
        std::fill(in.begin() + 960, in.end(), 0.0f); // 20 ms burst
        const Stereo out = run(*node, in);
        const double first = energy(out.l, 4800, 4800 + 1500);
        const double second = energy(out.l, 9600, 9600 + 1500);
        return second / first;
    };
    const double digital = repeatLoss(DelayNode::kDigital);
    const double tape = repeatLoss(DelayNode::kTape);
    EXPECT_LT(tape, 0.7 * digital);
}

TEST(DelayNode, AnalogRepeatsAreDarker) {
    auto hfRatio = [](double model) {
        auto node = makeWet(model, 100.0);
        const Stereo hi = run(*node, sine(6000.0, 9600, 0.1));
        node->reset();
        const Stereo lo = run(*node, sine(300.0, 9600, 0.1));
        return energy(hi.l, 6000, 9600) / energy(lo.l, 6000, 9600);
    };
    EXPECT_LT(hfRatio(DelayNode::kAnalog), 0.2 * hfRatio(DelayNode::kDigital));
}

TEST(DelayNode, DualRightLineAtTimeTimesRatio) {
    const auto node = makeWet(DelayNode::kDual, 200.0);
    set(*node, "ratio", 75.0);
    node->reset();
    const Stereo out = run(*node, impulse(12000));
    EXPECT_EQ(peakIndex(out.l), 9600u);
    EXPECT_EQ(peakIndex(out.r), 7200u);
}

TEST(DelayNode, DuckingLowersWetWhileInputIsLoud) {
    auto wetWhilePlaying = [](double duckDb) {
        auto node = makeWet(DelayNode::kDigital, 50.0);
        set(*node, "feedback", 50.0);
        set(*node, "mix", 50.0);
        set(*node, "ducking", duckDb);
        node->reset();
        const Stereo out = run(*node, sine(220.0, 48000, 0.5));
        std::vector<float> wet(out.l.size());
        const std::vector<float> in = sine(220.0, 48000, 0.5);
        for (std::size_t i = 0; i < wet.size(); ++i) wet[i] = out.l[i] - 0.5f * in[i];
        return energy(wet, 24000, 48000);
    };
    const double off = wetWhilePlaying(0.0);
    const double ducked = wetWhilePlaying(-18.0);
    EXPECT_LT(ducked, 0.05 * off); // −18 dB ≈ 0.016 in energy
}

TEST(DelayNode, WidthZeroMakesWetMono) {
    const auto node = makeDelay();
    set(*node, "ping_pong", 1.0);
    set(*node, "width", 0.0);
    set(*node, "mix", 100.0);
    node->reset();
    const Stereo out = run(*node, impulse(48000));
    for (std::size_t i = 0; i < out.l.size(); ++i) ASSERT_FLOAT_EQ(out.l[i], out.r[i]) << i;
    EXPECT_GT(energy(out.l, 0, out.l.size()), 0.1);
}

TEST(DelayNode, EveryModelFiniteWithHighFeedback) {
    for (double model = 0; model <= 5; ++model) {
        auto node = makeDelay();
        set(*node, "model", model);
        set(*node, "feedback", 95.0);
        set(*node, "time_ms", 30.0);
        set(*node, "saturation", 100.0);
        set(*node, "mix", 100.0);
        node->reset();
        std::vector<float> in = sine(440.0, 96000, 0.9);
        std::fill(in.begin() + 4800, in.end(), 0.0f);
        const Stereo out = run(*node, in);
        for (std::size_t i = 0; i < out.l.size(); ++i) {
            ASSERT_TRUE(std::isfinite(out.l[i]) && std::isfinite(out.r[i])) << model;
            ASSERT_LT(std::fabs(out.l[i]), 4.0f) << model;
        }
    }
}

TEST(DelayNode, ModelSwitchDoesNotClick) {
    const auto node = makeDelay();
    set(*node, "mix", 50.0);
    set(*node, "feedback", 70.0);
    node->reset();
    const std::vector<float> in = sine(110.0, 24000, 0.5);
    Stereo out = run(*node, in);
    set(*node, "model", DelayNode::kReverse);
    const Stereo after = run(*node, in);
    auto maxStep = [](const std::vector<float>& x, std::size_t from, float prev) {
        float m = 0.0f;
        for (std::size_t i = from; i < x.size(); ++i) {
            m = std::max(m, std::fabs(x[i] - prev));
            prev = x[i];
        }
        return m;
    };
    const float steady = maxStep(out.l, 12001, out.l[12000]);
    const float acrossSwitch = maxStep(after.l, 0, out.l.back());
    EXPECT_LT(acrossSwitch, 1.5f * steady);
}

TEST(DelayNode, OutputIndependentOfBlockSize) {
    for (double model = 0; model <= 5; ++model) {
        auto a = makeDelay();
        auto b = makeDelay();
        for (auto* n : {a.get(), b.get()}) {
            set(*n, "model", model);
            set(*n, "time_ms", 40.0);
            set(*n, "feedback", 60.0);
            set(*n, "ducking", -12.0);
            n->reset();
        }
        std::vector<float> in = sine(330.0, 9600, 0.5);
        std::fill(in.begin() + 3000, in.end(), 0.0f);
        const Stereo x = run(*a, in, 64);
        const Stereo y = run(*b, in, 7);
        for (std::size_t i = 0; i < x.l.size(); ++i) {
            ASSERT_EQ(x.l[i], y.l[i]) << model << " @" << i;
            ASSERT_EQ(x.r[i], y.r[i]) << model << " @" << i;
        }
    }
}
