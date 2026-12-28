#include "hep/engine/nodes/feedback_node.hpp"
#include "hep/engine/node_registry.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::FeedbackNode;

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;

struct Rendered {
    std::vector<float> out;
    double rms(std::size_t from, std::size_t to) const {
        double e = 0.0;
        for (std::size_t i = from; i < to; ++i) e += static_cast<double>(out[i]) * static_cast<double>(out[i]);
        return std::sqrt(e / static_cast<double>(to - from));
    }
};

// Feeds `seconds` of a generated signal (sample index → value) through the node.
template <typename Signal> Rendered feed(Node& node, double seconds, Signal&& signal, std::uint64_t start = 0) {
    const auto frames = static_cast<std::uint32_t>(seconds * kSr);
    std::vector<float> in(kBlock), out(kBlock);
    Rendered run;
    run.out.reserve(frames + kBlock);
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) in[i] = signal(start + pos + i);
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        node.process({kBlock}, {ip, 1}, {op, 1});
        run.out.insert(run.out.end(), out.begin(), out.end());
    }
    return run;
}

auto sine(double hz, double amp) {
    return [=](std::uint64_t n) { return static_cast<float>(amp * std::sin(kTwoPi * hz * static_cast<double>(n) / kSr)); };
}

// Gain in dB the node applies now at `hz` (mode switched to Fixed so it stops learning).
double gainAt(FeedbackNode& node, double hz) {
    setById(node, "mode", 1.0); // Fixed
    const Rendered r = feed(node, 0.5, sine(hz, 0.1));
    const std::size_t half = r.out.size() / 2;
    return 20.0 * std::log10(r.rms(half, r.out.size()) / (0.1 / std::sqrt(2.0)));
}

float meter(const FeedbackNode& node, FeedbackNode::Meter m) { return node.meter(m); }

// A strummed open E chord: six strings, eight partials each (1/n), decaying
// (higher partials faster), restrummed every two seconds, a little noise.
float strum(std::uint64_t n) {
    static const double kStrings[] = {82.41, 123.47, 164.81, 207.65, 246.94, 329.63};
    const double t = std::fmod(static_cast<double>(n) / kSr, 2.0);
    double s = 0.0;
    for (const double f0 : kStrings) {
        for (int h = 1; h <= 8; ++h) {
            const double tau = 1.6 / h;
            s += std::exp(-t / tau) * std::sin(kTwoPi * f0 * h * static_cast<double>(n) / kSr) / h;
        }
    }
    static std::minstd_rand rng(7);
    static std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    return static_cast<float>(0.06 * s) + 0.0005f * noise(rng);
}

// A closed loop: speaker → guitar → back into the block. The path is a delay
// and a resonance (bandpass at `hz`) with `loopGain` > 1, so without help it
// howls; a soft clip stands for the amplifier running out.
struct Loop {
    double loopGain;
    double hz;
    bool playing = false; // the guitar is strummed while the loop runs
    // Whole periods of `hz`, at least a block: the loop closes across blocks and
    // is in phase at `hz`, so it howls there.
    std::uint32_t delay() const {
        const double period = kSr / hz;
        return static_cast<std::uint32_t>(std::lround(period * std::ceil(kBlock / period + 1.0)));
    }
    double rmsAfter(Node* node, double seconds, double tailSeconds) const {
        const double w = kTwoPi * hz / kSr, alpha = std::sin(w) / (2.0 * 8.0), a0 = 1.0 + alpha;
        const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos(w) / a0, a2 = (1.0 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        const auto frames = static_cast<std::uint32_t>(seconds * kSr);
        const std::uint32_t delay = this->delay();
        std::vector<float> line(frames + delay, 0.0f), in(kBlock), out(kBlock);
        std::minstd_rand rng(3);
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        double e = 0.0;
        std::uint32_t counted = 0;
        for (std::uint32_t pos = 0; pos + kBlock <= frames; pos += kBlock) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                const auto back = static_cast<double>(line[pos + i]); // output of `delay` samples ago
                const double bp = b0 * back + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1, x1 = back, y2 = y1, y1 = bp;
                const float played = playing ? strum(pos + i) : 0.003f * noise(rng);
                in[i] = static_cast<float>(static_cast<double>(played) + loopGain * bp);
            }
            if (node != nullptr) {
                const float* ip[1] = {in.data()};
                float* op[1] = {out.data()};
                node->process({kBlock}, {ip, 1}, {op, 1});
            } else {
                out = in;
            }
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                const float y = std::tanh(out[i]);
                line[pos + i + delay] = y;
                if (pos + i >= frames - static_cast<std::uint32_t>(tailSeconds * kSr)) {
                    e += static_cast<double>(y) * static_cast<double>(y);
                    ++counted;
                }
            }
        }
        return std::sqrt(e / counted);
    }
};

class FeedbackTest : public ::testing::Test {
protected:
    void SetUp() override { initNode(node); }
    FeedbackNode node;
};

} // namespace

TEST_F(FeedbackTest, RegisteredWithMetersAndNoLatency) {
    auto made = NodeRegistry::withBuiltins().create(FeedbackNode::kTypeId, {});
    ASSERT_NE(made, nullptr);
    const auto& d = made->descriptor();
    EXPECT_EQ(d.category, "filter");
    ASSERT_EQ(d.meters.size(), 3u);
    EXPECT_EQ(d.meters[FeedbackNode::kMeterNotches].id, "notches");
    EXPECT_EQ(d.meters[FeedbackNode::kMeterFreq].id, "freq");
    EXPECT_EQ(d.meters[FeedbackNode::kMeterCut].id, "cut");
    EXPECT_EQ(made->latencySamples(), 0u);
}

TEST_F(FeedbackTest, TransparentByDefault) {
    const Rendered r = feed(node, 0.3, sine(440.0, 0.1));
    const std::size_t from = r.out.size() / 2;
    EXPECT_NEAR(r.rms(from, r.out.size()), 0.1 / std::sqrt(2.0), 0.002);
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
}

TEST_F(FeedbackTest, HowlingToneGetsANotchAtItsFrequency) {
    feed(node, 1.0, sine(1250.0, 0.3));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 1.0f);
    EXPECT_NEAR(meter(node, FeedbackNode::kMeterFreq), 1250.0, 1250.0 * 0.01);
    EXPECT_LE(meter(node, FeedbackNode::kMeterCut), -6.0f);
    EXPECT_LT(gainAt(node, 1250.0), -6.0);
    EXPECT_NEAR(gainAt(node, 1250.0 * 1.5), 0.0, 0.5) << "a notch, not a filter";
}

TEST_F(FeedbackTest, PersistentHowlDeepensTheNotchUpToTheMaximum) {
    setById(node, "depth", 15.0);
    feed(node, 4.0, sine(800.0, 0.3)); // the tone does not go away: keep cutting
    EXPECT_NEAR(meter(node, FeedbackNode::kMeterCut), -15.0f, 0.2f);
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 1.0f) << "the same notch, deeper";
    EXPECT_LT(gainAt(node, 800.0), -13.0);
}

TEST_F(FeedbackTest, SeveralFrequenciesGetTheirOwnNotches) {
    feed(node, 1.5, [](std::uint64_t n) { return sine(630.0, 0.2)(n) + sine(2200.0, 0.2)(n); });
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 2.0f);
    EXPECT_LT(gainAt(node, 630.0), -5.0);
    EXPECT_LT(gainAt(node, 2200.0), -5.0);
}

TEST_F(FeedbackTest, StrummedGuitarIsLeftAlone) {
    const Rendered r = feed(node, 10.0, strum);
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
    EXPECT_EQ(meter(node, FeedbackNode::kMeterCut), 0.0f);
    (void)r;
}

TEST_F(FeedbackTest, SustainedNoteWithHarmonicsIsLeftAlone) {
    // An e-bowed or held note: steady, but with its harmonics, unlike feedback.
    feed(node, 3.0, [](std::uint64_t n) {
        float s = 0.0f;
        for (int h = 1; h <= 6; ++h) s += sine(196.0 * h, 0.2 / h)(n);
        return s;
    });
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
}

TEST_F(FeedbackTest, QuietTonesAreNotFeedback) {
    feed(node, 2.0, sine(1000.0, 0.001)); // −60 dBFS
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
}

TEST_F(FeedbackTest, StopsAHowlingLoop) {
    const Loop loop{1.6, 720.0};
    const double howl = loop.rmsAfter(nullptr, 4.0, 1.0);
    const double tamed = loop.rmsAfter(&node, 4.0, 1.0);
    EXPECT_GT(howl, 0.3) << "the loop must howl without the block";
    EXPECT_LT(tamed, 0.02) << "howl " << howl;
    EXPECT_GE(meter(node, FeedbackNode::kMeterNotches), 1.0f);
}

TEST_F(FeedbackTest, StopsALowBodyHowlJustOverTheEdge) {
    const Loop loop{1.12, 250.0};
    EXPECT_GT(loop.rmsAfter(nullptr, 6.0, 1.0), 0.3);
    EXPECT_LT(loop.rmsAfter(&node, 6.0, 1.0), 0.02);
    EXPECT_NEAR(meter(node, FeedbackNode::kMeterFreq), 250.0, 5.0);
}

TEST_F(FeedbackTest, StopsAHowlWhileTheGuitarIsPlayed) {
    Loop loop{1.3, 1500.0};
    loop.playing = true;
    const double howl = loop.rmsAfter(nullptr, 8.0, 2.0);
    node.reset();
    Loop dry = loop;
    dry.loopGain = 0.0;
    const double guitar = dry.rmsAfter(&node, 8.0, 2.0);
    node.reset();
    const double tamed = loop.rmsAfter(&node, 8.0, 2.0);
    EXPECT_GT(howl, 0.3);
    EXPECT_LT(tamed, guitar * 1.6) << "howl " << howl << ", guitar alone " << guitar;
}

TEST_F(FeedbackTest, StopsAHowlingLoopAt96k) {
    node.prepare({96000.0, kBlock});
    node.reset();
    // 1 kHz on a 96 kHz stream is the same as 500 Hz at kSr: the loop works in samples.
    const Loop loop{1.6, 500.0};
    EXPECT_LT(loop.rmsAfter(&node, 4.0, 1.0), 0.02);
    EXPECT_NEAR(meter(node, FeedbackNode::kMeterFreq), 1000.0, 15.0);
}

TEST_F(FeedbackTest, FixedModeKeepsNotchesAndFindsNoNewOnes) {
    feed(node, 1.0, sine(1000.0, 0.3));
    setById(node, "mode", 1.0);
    feed(node, 2.0, sine(3000.0, 0.3));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 1.0f);
    EXPECT_NEAR(meter(node, FeedbackNode::kMeterFreq), 1000.0, 10.0);
    EXPECT_NEAR(gainAt(node, 3000.0), 0.0, 0.5);
    EXPECT_LT(gainAt(node, 1000.0), -6.0);
}

TEST_F(FeedbackTest, OffBypassesTheNotchesButRemembersThem) {
    feed(node, 1.0, sine(1000.0, 0.3));
    setById(node, "mode", 2.0); // Off
    feed(node, 0.2, sine(200.0, 0.0));
    const Rendered off = feed(node, 0.5, sine(1000.0, 0.1));
    EXPECT_NEAR(off.rms(off.out.size() / 2, off.out.size()), 0.1 / std::sqrt(2.0), 0.003);
    EXPECT_LT(gainAt(node, 1000.0), -6.0) << "back to Fixed: the notch is still there";
}

TEST_F(FeedbackTest, LiveNotchesFadeAfterTheRelease) {
    setById(node, "release", 5.0);
    feed(node, 1.0, sine(1000.0, 0.3));
    ASSERT_EQ(meter(node, FeedbackNode::kMeterNotches), 1.0f);
    feed(node, 3.0, sine(1000.0, 0.0));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 1.0f) << "held during the release time";
    feed(node, 12.0, sine(1000.0, 0.0));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
    EXPECT_EQ(meter(node, FeedbackNode::kMeterCut), 0.0f);
}

TEST_F(FeedbackTest, ClearForgetsEveryNotch) {
    feed(node, 1.0, sine(1000.0, 0.3));
    setById(node, "clear", 1.0);
    feed(node, 0.3, sine(1000.0, 0.0));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), 0.0f);
    EXPECT_NEAR(gainAt(node, 1000.0), 0.0, 0.5);
}

TEST_F(FeedbackTest, MoreThanEightFrequenciesReuseTheOldestNotch) {
    const double freqs[] = {300, 450, 700, 950, 1300, 1800, 2400, 3100, 4000};
    for (const double f : freqs) feed(node, 1.0, sine(f, 0.3));
    EXPECT_EQ(meter(node, FeedbackNode::kMeterNotches), static_cast<float>(FeedbackNode::kNotches));
    EXPECT_LT(gainAt(node, 4000.0), -6.0);
    EXPECT_NEAR(gainAt(node, 300.0), 0.0, 0.7) << "the oldest one was given up";
}

TEST_F(FeedbackTest, ManualNotchLowCutAndPhase) {
    setById(node, "notch_depth", 12.0);
    setById(node, "notch_freq", 110.0);
    EXPECT_NEAR(gainAt(node, 110.0), -12.0, 0.5);
    setById(node, "notch_depth", 0.0);
    setById(node, "low_cut", 150.0);
    EXPECT_LT(gainAt(node, 50.0), -12.0);
    EXPECT_NEAR(gainAt(node, 2000.0), 0.0, 0.3);
    setById(node, "low_cut", 20.0);
    setById(node, "phase", 1.0);
    setById(node, "mode", 1.0);
    feed(node, 0.1, sine(1000.0, 0.0));
    const Rendered r = feed(node, 0.1, sine(1000.0, 0.1), 4800);
    for (std::size_t i = r.out.size() / 2; i < r.out.size(); ++i)
        ASSERT_NEAR(r.out[i], -sine(1000.0, 0.1)(4800 + i), 1e-4) << "polarity inverted at " << i;
}

TEST(FeedbackNode, PublishesItsSpectrumAndNotchesForDisplay) {
    FeedbackNode node;
    initNode(node);
    const Analysis* a = node.analysis();
    ASSERT_NE(a, nullptr);
    feed(node, 0.25, sine(250.0, 0.2));
    std::uint32_t loudest = 0;
    for (std::uint32_t k = 1; k < Analysis::kBands; ++k)
        if (a->bandsDb[k].load() > a->bandsDb[loudest].load()) loudest = k;
    EXPECT_NEAR(std::log2(a->bandHz(loudest) / 250.0), 0.0, 0.2);
    EXPECT_LT(a->bandsDb[0].load(), a->bandsDb[loudest].load() - 40.0f) << "the other bands are far below";

    FeedbackNode howl;
    initNode(howl);
    feed(howl, 1.0, sine(1800.0, 0.3));
    bool found = false;
    for (std::uint32_t m = 0; m < Analysis::kMarks; ++m) {
        if (std::abs(howl.analysis()->markHz[m].load() - 1800.0f) < 30.0f) {
            found = true;
            EXPECT_LT(howl.analysis()->markDb[m].load(), 0.0f) << "a notch shows its cut";
        }
    }
    EXPECT_TRUE(found) << "a held sine is taken for feedback and notched";
}

TEST(FeedbackNode, StereoOnABusShowsTheSameAnalysis) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto node = registry.create("hep.feedback", {{"channels", 2.0}});
    ASSERT_NE(node, nullptr);
    initNode(*node);
    EXPECT_NE(node->analysis(), nullptr);
}
