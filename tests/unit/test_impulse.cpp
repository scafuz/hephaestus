#include "hep/dsp/impulse.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <complex>
#include <vector>

using namespace hep::dsp;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::vector<float> sine(double hz, double rate, std::size_t n, float amplitude) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i)
        v[i] = amplitude * static_cast<float>(std::sin(2.0 * kPi * hz * static_cast<double>(i) / rate));
    return v;
}

// Amplitude of the `hz` component over [begin, begin + length).
double toneAmplitude(const std::vector<float>& x, double hz, double rate, std::size_t begin, std::size_t length) {
    std::complex<double> acc{0.0, 0.0};
    for (std::size_t i = begin; i < begin + length; ++i)
        acc += static_cast<double>(x[i]) * std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / rate);
    return 2.0 * std::abs(acc) / static_cast<double>(length);
}

} // namespace

TEST(PrepareImpulse, ResamplingKeepsLengthRatioAndToneLevel) {
    const std::size_t n = 22050; // 0.5 s at 44.1 kHz
    const std::vector<std::vector<float>> in{sine(1000.0, 44100.0, n, 0.5f)};
    const PreparedImpulse out = prepareImpulse(in, 44100.0, 48000.0);
    ASSERT_EQ(out.channels.size(), 1u);
    EXPECT_EQ(out.sampleRate, 48000.0);
    const double expected = static_cast<double>(n) * 48000.0 / 44100.0;
    EXPECT_NEAR(static_cast<double>(out.channels[0].size()), expected, 2.0);
    // 400 whole cycles of 1 kHz at 48 kHz from the middle of the file.
    const double level = toneAmplitude(out.channels[0], 1000.0, 48000.0, 2000, 48 * 400);
    EXPECT_NEAR(20.0 * std::log10(level / 0.5), 0.0, 0.1);
    EXPECT_FALSE(out.truncated);
}

TEST(PrepareImpulse, TrimsTrailingSilence) {
    std::vector<float> ir = sine(500.0, 48000.0, 4800, 0.8f);
    ir.resize(48000, 0.0f);
    ir[30000] = 1e-6f; // below -90 dB of the peak: still silence
    const PreparedImpulse out = prepareImpulse({ir, ir}, 48000.0, 48000.0);
    ASSERT_EQ(out.channels.size(), 2u);
    EXPECT_LE(out.channels[0].size(), 4800u);
    EXPECT_GE(out.channels[0].size(), 4790u);
    EXPECT_EQ(out.channels[0].size(), out.channels[1].size());
}

TEST(PrepareImpulse, TrimKeepsTheLongestChannel) {
    std::vector<float> left(1000, 0.0f), right(1000, 0.0f);
    left[0] = 1.0f;
    right[700] = 0.5f;
    EXPECT_EQ(trimmedLength({left, right}, -90.0), 701u);
    EXPECT_EQ(trimmedLength({std::vector<float>(10, 0.0f)}, -90.0), 0u);
}

TEST(PrepareImpulse, CapsTheLengthWithAFade) {
    const std::vector<float> ir = sine(300.0, 48000.0, 48000 * 3, 0.5f);
    const PreparedImpulse out = prepareImpulse({ir}, 48000.0, 48000.0);
    EXPECT_TRUE(out.truncated);
    ASSERT_EQ(out.channels[0].size(), 96000u);
    EXPECT_LT(std::fabs(out.channels[0].back()), 1e-3f);
}

TEST(PrepareImpulse, RejectsInvalidInput) {
    EXPECT_THROW(prepareImpulse({}, 48000.0, 48000.0), std::invalid_argument);
    EXPECT_THROW(prepareImpulse({{1.0f}, {1.0f, 0.0f}}, 48000.0, 48000.0), std::invalid_argument);
    EXPECT_THROW(prepareImpulse({{1.0f}}, 0.0, 48000.0), std::invalid_argument);
    EXPECT_THROW(prepareImpulse({{0.0f, 0.0f}}, 48000.0, 48000.0), std::invalid_argument);
}

TEST(PrepareImpulse, NormalisationGainFollowsTheGuitarBandLevel) {
    EXPECT_NEAR(loudnessNormalisationGain({{1.0f}}, 48000.0), 1.0f, 1e-4f);
    EXPECT_NEAR(loudnessNormalisationGain({{0.25f}}, 48000.0), 4.0f, 1e-3f);
    // Two channels at different levels share one gain (power mean).
    EXPECT_NEAR(loudnessNormalisationGain({{1.0f}, {0.0f}}, 48000.0), std::sqrt(2.0f), 1e-3f);
    const PreparedImpulse out = prepareImpulse({{0.5f, 0.0f, 0.0f}}, 48000.0, 48000.0);
    EXPECT_NEAR(out.normalisationGain, 2.0f, 1e-3f);
}

TEST(ImpulseMagnitude, UnitImpulseIsFlat) {
    const float ir = 1.0f;
    const MagnitudeResponse r = impulseMagnitudeResponse(&ir, 1, 48000.0);
    ASSERT_EQ(r.frequencies.size(), 128u);
    ASSERT_EQ(r.magnitudeDb.size(), 128u);
    EXPECT_NEAR(r.frequencies.front(), 20.0f, 1e-3f);
    EXPECT_NEAR(r.frequencies.back(), 20000.0f, 1e-1f);
    for (const float db : r.magnitudeDb) EXPECT_NEAR(db, 0.0f, 1e-3f);
}

TEST(ImpulseMagnitude, OnePoleLowPassMatchesTheAnalyticSlope) {
    constexpr double kRate = 48000.0;
    const double a = std::exp(-2.0 * kPi * 500.0 / kRate); // ~500 Hz corner
    std::vector<float> ir(4000);
    for (std::size_t n = 0; n < ir.size(); ++n) ir[n] = static_cast<float>((1.0 - a) * std::pow(a, static_cast<double>(n)));
    const MagnitudeResponse r = impulseMagnitudeResponse(ir.data(), ir.size(), kRate);
    for (std::size_t i = 0; i < r.frequencies.size(); ++i) {
        const double w = 2.0 * kPi * static_cast<double>(r.frequencies[i]) / kRate;
        const double analytic = 20.0 * std::log10((1.0 - a) / std::abs(1.0 - a * std::polar(1.0, -w)));
        EXPECT_NEAR(r.magnitudeDb[i], analytic, 0.25) << r.frequencies[i] << " Hz";
    }
    // About -6 dB per octave well above the corner.
    const auto at = [&](double hz) {
        std::size_t best = 0;
        for (std::size_t i = 0; i < r.frequencies.size(); ++i)
            if (std::fabs(static_cast<double>(r.frequencies[i]) - hz) < std::fabs(static_cast<double>(r.frequencies[best]) - hz))
                best = i;
        return r.magnitudeDb[best];
    };
    EXPECT_NEAR(at(2500.0) - at(5000.0), 6.0, 0.6);
}

TEST(ImpulseMagnitude, RejectsInvalidArguments) {
    const float ir = 1.0f;
    EXPECT_THROW(impulseMagnitudeResponse(&ir, 1, 48000.0, 1), std::invalid_argument);
    EXPECT_THROW(impulseMagnitudeResponse(&ir, 1, 0.0), std::invalid_argument);
    EXPECT_THROW(impulseMagnitudeResponse(&ir, 1, 48000.0, 128, 100.0, 50.0), std::invalid_argument);
    EXPECT_THROW(impulseMagnitudeResponse(nullptr, 4, 48000.0), std::invalid_argument);
}
