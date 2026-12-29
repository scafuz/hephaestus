#include "hep/dsp/biquad.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/vocoder_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

using namespace hep;
using namespace hep::test;
using hep::nodes::VocoderNode;

namespace {

using Signal = std::function<float(std::uint32_t)>;

// Renders carrier on input 0 and modulator on input 1.
StereoOut renderPair(Node& node, const Signal& carrier, const Signal& modulator, std::uint32_t frames) {
    std::vector<float> c(kBlock), m(kBlock), l(kBlock), r(kBlock);
    StereoOut all;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            c[i] = carrier(pos + i);
            m[i] = modulator(pos + i);
        }
        const float* ip[2] = {c.data(), m.data()};
        float* op[2] = {l.data(), r.data()};
        ProcessContext ctx;
        ctx.frames = kBlock;
        node.process(ctx, {ip, 2}, {op, 2});
        all[0].insert(all[0].end(), l.begin(), l.end());
        all[1].insert(all[1].end(), r.begin(), r.end());
    }
    return all;
}

// A bright carrier: a 110 Hz sawtooth, harmonics all the way up.
float saw(std::uint32_t n) {
    const double phase = std::fmod(110.0 * n / kSr, 1.0);
    return static_cast<float>(0.5 * (2.0 * phase - 1.0));
}

// RMS of x through a narrow band-pass at hz (after the first `from` samples).
double bandRms(const std::vector<float>& x, double hz, std::size_t from) {
    dsp::Biquad a, b;
    a.setCoeffs(dsp::rbj::bandpass(kSr, hz, 8.0));
    b.setCoeffs(dsp::rbj::bandpass(kSr, hz, 8.0));
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) y[i] = b.process(a.process(x[i]));
    return rms(y, from);
}

constexpr std::uint32_t kFrames = 48000;
constexpr std::size_t kSettled = 9600;

} // namespace

TEST(VocoderNode, TakesACarrierAndAModulator) {
    VocoderNode v;
    const auto& d = v.descriptor();
    EXPECT_EQ(d.numInputs, 2u);
    EXPECT_EQ(d.numOutputs, 2u);
    ASSERT_EQ(d.inputNames.size(), 2u);
    for (const char* id : {"bands", "formant", "attack", "release", "noise", "sibilance", "width", "mix", "level"}) {
        EXPECT_TRUE(d.findParam(id)) << id;
    }
    EXPECT_TRUE(NodeRegistry::withBuiltins().contains(VocoderNode::kTypeId));
}

TEST(VocoderNode, IsSilentWhileTheModulatorIs) {
    VocoderNode v;
    initNode(v);
    setById(v, "noise", 0.0);
    const auto out = renderPair(v, saw, [](std::uint32_t) { return 0.0f; }, kFrames);
    EXPECT_LT(rms(out[0], kSettled), 1e-4);
    EXPECT_LT(rms(out[1], kSettled), 1e-4);
}

TEST(VocoderNode, TheCarrierSpeaksWithTheModulatorsSpectrum) {
    VocoderNode v;
    initNode(v);
    setById(v, "width", 0.0);
    const auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(1000.0, n); }, kFrames);
    const double near = bandRms(out[0], 990.0, kSettled); // the saw's 9th harmonic, inside the voiced band
    const double far = bandRms(out[0], 220.0, kSettled);  // its 2nd, where the modulator is silent
    EXPECT_GT(rms(out[0], kSettled), 0.01);
    EXPECT_GT(near, 8.0 * far);
}

TEST(VocoderNode, FormantShiftMovesTheVoiceUp) {
    VocoderNode v;
    initNode(v);
    setById(v, "width", 0.0);
    setById(v, "formant", 12.0);
    const auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(1000.0, n); }, kFrames);
    EXPECT_GT(bandRms(out[0], 1980.0, kSettled), 3.0 * bandRms(out[0], 990.0, kSettled));
}

TEST(VocoderNode, DryMixPassesTheCarrier) {
    VocoderNode v;
    initNode(v);
    setById(v, "mix", 0.0);
    const auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(1000.0, n); }, kFrames);
    double diff = 0.0;
    for (std::size_t i = kSettled; i < out[0].size(); ++i) diff = std::max(diff, double(std::fabs(out[0][i] - saw(static_cast<std::uint32_t>(i)))));
    EXPECT_LT(diff, 1e-3);
}

TEST(VocoderNode, NoWidthIsMono) {
    VocoderNode v;
    initNode(v);
    setById(v, "width", 0.0);
    const auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(700.0, n); }, kFrames);
    for (std::size_t i = 4800; i < out[0].size(); ++i) ASSERT_FLOAT_EQ(out[0][i], out[1][i]); // once width has glided to 0
}

TEST(VocoderNode, WidthSpreadsTheBands) {
    VocoderNode v;
    initNode(v);
    setById(v, "width", 100.0);
    const auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(700.0, n) + sineAt(2500.0, n); }, kFrames);
    double diff = 0.0;
    for (std::size_t i = kSettled; i < out[0].size(); ++i) diff += double(std::fabs(out[0][i] - out[1][i]));
    EXPECT_GT(diff / double(out[0].size() - kSettled), 1e-3);
}

TEST(VocoderNode, NoiseLetsConsonantsThroughASilentCarrier) {
    VocoderNode v;
    initNode(v);
    setById(v, "noise", 100.0);
    const auto out = renderPair(v, [](std::uint32_t) { return 0.0f; }, [](std::uint32_t n) { return sineAt(3000.0, n); }, kFrames);
    EXPECT_GT(rms(out[0], kSettled), 1e-3);
}

TEST(VocoderNode, EveryBandCountSpeaksAndStaysFinite) {
    for (double bands : {0.0, 1.0, 2.0, 3.0}) {
        VocoderNode v;
        initNode(v);
        setById(v, "bands", bands);
        setById(v, "noise", 0.0);
        auto out = renderPair(v, saw, [](std::uint32_t n) { return sineAt(500.0, n); }, kFrames / 4);
        for (float x : out[0]) ASSERT_TRUE(std::isfinite(x));
        EXPECT_GT(rms(out[0], 4800), 0.005) << bands;
    }
}
