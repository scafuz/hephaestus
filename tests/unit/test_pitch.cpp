#include "hep/engine/nodes/pitch_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::PitchNode;

namespace {

// Energy of y at one frequency (Goertzel).
double energyAt(const std::vector<float>& y, double hz) {
    const double w = 2.0 * std::numbers::pi * hz / kSr;
    double s1 = 0.0, s2 = 0.0;
    for (float v : y) {
        const double s = static_cast<double>(v) + 2.0 * std::cos(w) * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    return s1 * s1 + s2 * s2 - 2.0 * std::cos(w) * s1 * s2;
}

std::vector<float> shift(double semitones, double inHz) {
    PitchNode p;
    initNode(p);
    p.setParam(PitchNode::kInterval, semitones);
    p.setParam(PitchNode::kMix, 100.0);
    p.reset();
    std::vector<float> in(kBlock), out(kBlock), tail;
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * inHz * (pos + i) / kSr));
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        p.process({kBlock}, {ip, 1}, {op, 1});
        if (pos >= 24000) tail.insert(tail.end(), out.begin(), out.end());
    }
    return tail;
}

// Energy within ±40 Hz: the two-head shifter spreads the shifted tone into
// sidebands at the head-swap rate (20 Hz with a 50 ms window), and for some
// input frequencies the heads cancel at the exact carrier.
double bandEnergy(const std::vector<float>& y, double hz) {
    double e = 0.0;
    for (double f = hz - 40.0; f <= hz + 40.0; f += 2.0) e += energyAt(y, f);
    return e;
}

} // namespace

TEST(PitchNode, OctaveDownMovesEnergyToHalfFrequency) {
    const auto y = shift(-12.0, 440.0);
    EXPECT_GT(bandEnergy(y, 220.0), 20.0 * bandEnergy(y, 440.0));
}

TEST(PitchNode, OctaveUpMovesEnergyToDoubleFrequency) {
    const auto y = shift(12.0, 220.0);
    EXPECT_GT(bandEnergy(y, 440.0), 20.0 * bandEnergy(y, 220.0));
}

TEST(PitchNode, FifthUp) {
    const auto y = shift(7.0, 300.0);
    const double fifth = 300.0 * std::exp2(7.0 / 12.0);
    EXPECT_GT(bandEnergy(y, fifth), 20.0 * bandEnergy(y, 300.0));
}

TEST(PitchNode, ZeroMixIsDry) {
    PitchNode p;
    initNode(p);
    p.setParam(PitchNode::kMix, 0.0);
    p.reset();
    const auto y = runMono(p, 0.3f, 4800);
    EXPECT_NEAR(y.back(), 0.3f, 1e-6f);
}
