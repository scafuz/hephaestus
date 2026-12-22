#include "hep/dsp/pitch_tracker.hpp"
#include "hep/dsp/synth_parts.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/synth_node.hpp"
#include "alloc_guard.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::SynthNode;

namespace {

// Guitar-like note: fundamental + harmonics, plucked (fast attack, slow decay).
double pluck(double hz, double t, double amp = 0.3) {
    if (t < 0.0) return 0.0;
    const double ph = 2.0 * std::numbers::pi * hz * t;
    const double env = std::min(1.0, t / 0.002) * std::exp(-t / 1.5);
    return amp * env * (std::sin(ph) + 0.6 * std::sin(2.0 * ph) + 0.35 * std::sin(3.0 * ph) + 0.2 * std::sin(4.0 * ph));
}

double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

// Pitch of a rendered signal, measured by a fresh tracker on its last `seconds`.
double measuredHz(const std::vector<float>& y, double seconds = 0.25) {
    dsp::PitchTracker t;
    t.prepare(kSr);
    const auto from = y.size() - static_cast<std::size_t>(seconds * kSr);
    for (std::size_t i = from; i < y.size(); ++i) t.push(y[i]);
    return static_cast<double>(t.hz());
}

std::vector<float> renderMono(SynthNode& s, const std::function<double(double)>& in, double seconds,
                              const std::function<void(double)>& atBlock = [](double) {}) {
    const auto frames = static_cast<std::uint32_t>(seconds * kSr);
    std::vector<float> x(kBlock), y(kBlock), all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        atBlock(pos / kSr);
        for (std::uint32_t i = 0; i < kBlock; ++i) x[i] = static_cast<float>(in((pos + i) / kSr));
        const float* ip[1] = {x.data()};
        float* op[1] = {y.data()};
        s.process({kBlock}, {ip, 1}, {op, 1});
        all.insert(all.end(), y.begin(), y.end());
    }
    return all;
}

float peakBetween(const std::vector<float>& y, double from, double to) {
    float p = 0.0f;
    for (auto i = static_cast<std::size_t>(from * kSr); i < std::min(y.size(), static_cast<std::size_t>(to * kSr)); ++i) {
        p = std::max(p, std::fabs(y[i]));
    }
    return p;
}

} // namespace

// --- pitch tracker -----------------------------------------------------------------

TEST(PitchTracker, FindsGuitarAndBassNotesWithinFiveCents) {
    for (const double hz : {41.20, 55.0, 82.41, 110.0, 196.0, 329.63, 659.26, 987.77}) {
        dsp::PitchTracker t;
        t.prepare(kSr);
        for (std::uint32_t n = 0; n < kSr / 2; ++n) t.push(static_cast<float>(pluck(hz, n / kSr)));
        ASSERT_GT(t.hz(), 0.0f) << hz;
        EXPECT_NEAR(cents(static_cast<double>(t.hz()), hz), 0.0, 5.0) << hz;
        EXPECT_GT(t.confidence(), 0.7f) << hz;
    }
}

TEST(PitchTracker, AnswersFastOnGuitarNotes) {
    // Low E from silence: a usable estimate in < 30 ms; high E in < 20 ms.
    for (const auto [hz, limitMs] : {std::pair{82.41, 30.0}, std::pair{329.63, 20.0}}) {
        dsp::PitchTracker t;
        t.prepare(kSr);
        double at = -1.0;
        for (std::uint32_t n = 0; n < kSr / 4 && at < 0.0; ++n) {
            t.push(static_cast<float>(pluck(hz, n / kSr)));
            if (t.hz() > 0.0f && std::fabs(cents(static_cast<double>(t.hz()), hz)) < 20.0) at = n / kSr * 1000.0;
        }
        EXPECT_GE(at, 0.0) << hz;
        EXPECT_LT(at, limitMs) << hz;
    }
}

TEST(PitchTracker, SilenceAndNoiseHaveNoPitch) {
    dsp::PitchTracker t;
    t.prepare(kSr);
    for (std::uint32_t n = 0; n < kSr / 4; ++n) t.push(0.0f);
    EXPECT_EQ(t.hz(), 0.0f);
    std::uint32_t seed = 1;
    for (std::uint32_t n = 0; n < kSr / 4; ++n) {
        seed = seed * 1664525u + 1013904223u;
        t.push(static_cast<float>(seed >> 8) / 16777216.0f - 0.5f);
    }
    EXPECT_TRUE(t.hz() == 0.0f || t.confidence() < 0.7f);
}

// --- oscillators and envelope ------------------------------------------------------

TEST(SynthParts, OscillatorsHaveTheirFrequencyAndStayBounded) {
    for (const auto wave : {dsp::Wave::Saw, dsp::Wave::Square, dsp::Wave::Triangle, dsp::Wave::Sine}) {
        dsp::BlepOscillator o;
        std::vector<float> y;
        for (int n = 0; n < 24000; ++n) y.push_back(o.next(wave, static_cast<float>(220.0 / kSr)));
        float peak = 0.0f;
        for (float v : y) peak = std::max(peak, std::fabs(v));
        EXPECT_LE(peak, 1.2f);
        EXPECT_GT(peak, 0.5f);
        EXPECT_NEAR(cents(measuredHz(y), 220.0), 0.0, 5.0) << static_cast<int>(wave);
    }
}

TEST(SynthParts, AdsrRisesHoldsAndReleases) {
    dsp::Adsr e;
    e.prepare(kSr);
    e.set(10.0, 100.0, 0.5, 200.0);
    e.gate(true);
    float maxLevel = 0.0f;
    for (int n = 0; n < 480; ++n) maxLevel = std::max(maxLevel, e.next()); // 10 ms
    EXPECT_NEAR(maxLevel, 1.0f, 0.01f);
    for (int n = 0; n < 24000; ++n) e.next();
    EXPECT_NEAR(e.level(), 0.5f, 0.01f);
    e.gate(false);
    for (int n = 0; n < 9600; ++n) e.next(); // 200 ms
    EXPECT_LT(e.level(), 0.5f * 0.002f); // −60 dB in the release time
    for (int n = 0; n < 19200; ++n) e.next();
    EXPECT_FALSE(e.active());
}

// --- node --------------------------------------------------------------------------

TEST(SynthNode, IsRegisteredWithItsParameters) {
    const auto registry = NodeRegistry::withBuiltins();
    auto node = registry.create(SynthNode::kTypeId, {});
    ASSERT_NE(node, nullptr);
    const auto& d = node->descriptor();
    EXPECT_EQ(d.category, "synth");
    for (const char* id : {"cutoff", "resonance", "filter_env", "glide", "level", "dry", "wave1", "wave2", "interval",
                           "detune", "osc_mix", "sub", "noise", "octave", "filter", "filter_decay", "keytrack",
                           "attack", "decay", "sustain", "release", "velocity", "sensitivity"}) {
        EXPECT_TRUE(d.findParam(id).has_value()) << id;
    }
    auto stereo = registry.create(SynthNode::kTypeId, {{"channels", 2.0}});
    EXPECT_EQ(stereo->descriptor().numInputs, 2u);
    EXPECT_EQ(stereo->descriptor().numOutputs, 2u);
}

TEST(SynthNode, PlaysThePitchYouPlay) {
    for (const double hz : {82.41, 196.0, 440.0}) {
        SynthNode s(1);
        initNode(s);
        const auto y = renderMono(s, [hz](double t) { return pluck(hz, t - 0.05); }, 0.6);
        EXPECT_NEAR(cents(measuredHz(y), hz), 0.0, 10.0) << hz;
        EXPECT_GE(s.meter(SynthNode::kMeterMidi), 0.0f);
    }
}

TEST(SynthNode, SoundsSoonAfterThePick) {
    // From the pick to the synth at −40 dBFS: < 35 ms on a low E, < 25 ms on a high E.
    for (const auto [hz, limitMs] : {std::pair{82.41, 35.0}, std::pair{329.63, 25.0}}) {
        SynthNode s(1);
        initNode(s);
        const auto y = renderMono(s, [hz](double t) { return pluck(hz, t - 0.1); }, 0.3);
        std::size_t first = y.size();
        for (std::size_t i = 0; i < y.size() && first == y.size(); ++i) if (std::fabs(y[i]) > 0.01f) first = i;
        const double ms = (static_cast<double>(first) / kSr - 0.1) * 1000.0;
        EXPECT_LT(ms, limitMs) << hz;
    }
}

TEST(SynthNode, OctaveAndIntervalMoveThePitch) {
    SynthNode s(1);
    initNode(s);
    setById(s, "octave", -1.0);
    setById(s, "osc_mix", 0.0); // osc 1 only
    const auto y = renderMono(s, [](double t) { return pluck(220.0, t - 0.05); }, 0.6);
    EXPECT_NEAR(cents(measuredHz(y), 110.0), 0.0, 10.0);
}

TEST(SynthNode, FollowsANewPickedNote) {
    SynthNode s(1);
    initNode(s);
    setById(s, "glide", 0.0);
    const auto y = renderMono(s, [](double t) { return t < 0.5 ? pluck(110.0, t - 0.02) : pluck(164.81, t - 0.5); }, 1.0);
    EXPECT_NEAR(cents(measuredHz(y), 164.81), 0.0, 10.0);
}

TEST(SynthNode, IsSilentWithoutInputAndReleasesWhenYouStop) {
    SynthNode s(1);
    initNode(s);
    setById(s, "release", 100.0);
    const auto silent = renderMono(s, [](double) { return 0.0; }, 0.3);
    EXPECT_EQ(peakBetween(silent, 0.0, 0.3), 0.0f);
    // Half a second of note, then the string is muted.
    const auto y = renderMono(s, [](double t) { return t < 0.5 ? pluck(196.0, t) : 0.0; }, 1.2);
    EXPECT_GT(peakBetween(y, 0.2, 0.5), 0.05f);
    EXPECT_LT(peakBetween(y, 0.9, 1.2), 0.001f);
}

TEST(SynthNode, DryAndLevelMixTheGuitarAndTheSynth) {
    SynthNode s(1);
    initNode(s);
    setById(s, "level", -60.0); // synth off
    setById(s, "dry", 0.0);     // guitar at unity
    s.reset();
    const auto y = renderMono(s, [](double t) { return pluck(196.0, t); }, 0.3);
    for (std::size_t i = 0; i < y.size(); i += 97) EXPECT_NEAR(y[i], pluck(196.0, i / kSr), 1e-5) << i;
}

TEST(SynthNode, ExtremeSettingsStayFiniteAndBounded) {
    SynthNode s(1);
    initNode(s);
    setById(s, "resonance", 100.0);
    setById(s, "cutoff", 12000.0);
    setById(s, "filter_env", 100.0);
    setById(s, "noise", 100.0);
    setById(s, "sub", 100.0);
    setById(s, "level", 12.0);
    for (const double type : {0.0, 1.0, 2.0, 3.0}) {
        setById(s, "filter", type);
        const auto y = renderMono(s, [](double t) { return pluck(82.41, t, 0.9); }, 0.4);
        for (float v : y) {
            ASSERT_TRUE(std::isfinite(v));
            ASSERT_LE(std::fabs(v), 4.5f);
        }
    }
}

TEST(SynthNode, StereoKeepsTheDryImageAndCentresTheSynth) {
    SynthNode s(2);
    initNode(s);
    setById(s, "dry", 0.0);
    s.reset();
    std::vector<float> l(kBlock), r(kBlock), ol(kBlock), or_(kBlock);
    float maxDiff = 0.0f;
    for (std::uint32_t pos = 0; pos < 24000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            const auto v = static_cast<float>(pluck(196.0, (pos + i) / kSr));
            l[i] = v;
            r[i] = 0.5f * v; // a different dry on the right
        }
        const float* ip[2] = {l.data(), r.data()};
        float* op[2] = {ol.data(), or_.data()};
        s.process({kBlock}, {ip, 2}, {op, 2});
        for (std::uint32_t i = 0; i < kBlock; ++i) maxDiff = std::max(maxDiff, std::fabs((ol[i] - l[i]) - (or_[i] - r[i])));
    }
    EXPECT_LT(maxDiff, 1e-5f); // the synth part is the same on both sides
}

TEST(SynthNode, PlayingAndTurningEveryKnobNeverAllocates) {
    SynthNode s(1);
    initNode(s);
    const auto& d = s.descriptor();
    std::vector<float> x(kBlock), y(kBlock);
    std::size_t allocations = 0;
    std::uint32_t n = 0;
    {
        const test::AllocationGuard guard;
        for (std::uint32_t p = 0; p < d.params.size(); ++p) {
            for (const double v : {d.params[p].minValue, d.params[p].maxValue, d.params[p].defaultValue}) {
                s.setParam(p, v);
                for (int b = 0; b < 40; ++b, n += kBlock) {
                    for (std::uint32_t i = 0; i < kBlock; ++i) x[i] = static_cast<float>(pluck(146.83, (n + i) % 24000 / kSr));
                    const float* ip[1] = {x.data()};
                    float* op[1] = {y.data()};
                    s.process({kBlock}, {ip, 1}, {op, 1});
                }
            }
        }
        allocations = guard.count();
    }
    EXPECT_EQ(allocations, 0u);
}
