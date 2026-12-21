#include "hep/dsp/model_switch.hpp"
#include "hep/dsp/tempo.hpp"
#include "hep/dsp/svf.hpp"
#include "hep/dsp/lfo.hpp"
#include "hep/dsp/biquad.hpp"
#include "hep/dsp/denormals.hpp"
#include "hep/dsp/gain.hpp"
#include "hep/dsp/smoother.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include <cmath>
#include <limits>

using namespace hep::dsp;

TEST(Gain, DbConversionRoundTrips) {
    EXPECT_DOUBLE_EQ(dbToGain(0.0), 1.0);
    EXPECT_NEAR(dbToGain(-6.0206), 0.5, 1e-5);
    EXPECT_NEAR(dbToGain(20.0), 10.0, 1e-12);
    EXPECT_NEAR(gainToDb(dbToGain(-37.5)), -37.5, 1e-9);
}

TEST(Gain, SilenceFloor) {
    EXPECT_EQ(dbToGain(kSilenceDb), 0.0);
    EXPECT_EQ(dbToGain(-500.0), 0.0);
    EXPECT_EQ(gainToDb(0.0), kSilenceDb);
    EXPECT_NEAR(gainToDb(-0.5), gainToDb(0.5), 1e-12);
}

TEST(LinearSmoother, ReachesTargetExactlyAfterRamp) {
    LinearSmoother s;
    s.prepare(1000.0, 10.0); // 10 samples
    s.snapTo(0.0);
    s.setTarget(1.0);
    for (int i = 0; i < 9; ++i) {
        const double v = s.next();
        EXPECT_GT(v, 0.0);
        EXPECT_LT(v, 1.0);
    }
    EXPECT_EQ(s.next(), 1.0);
    EXPECT_FALSE(s.isSmoothing());
    EXPECT_EQ(s.next(), 1.0);
}

TEST(LinearSmoother, IsMonotonicAndRetargetsMidRamp) {
    LinearSmoother s;
    s.prepare(48000.0, 20.0);
    s.snapTo(1.0);
    s.setTarget(0.0);
    double prev = 1.0;
    for (int i = 0; i < 100; ++i) {
        const double v = s.next();
        EXPECT_LE(v, prev);
        prev = v;
    }
    s.setTarget(2.0);
    EXPECT_GT(s.next(), prev);
}

TEST(LinearSmoother, ZeroRampSnaps) {
    LinearSmoother s;
    s.prepare(48000.0, 0.0);
    s.setTarget(0.25);
    EXPECT_FALSE(s.isSmoothing());
    EXPECT_EQ(s.next(), 0.25);
}

TEST(Denormals, GuardEnablesAndRestoresFlushToZero) {
    const bool before = ScopedFlushDenormals::isFlushEnabled();
    {
        const ScopedFlushDenormals guard;
        EXPECT_TRUE(ScopedFlushDenormals::isFlushEnabled());
        volatile float tiny = std::numeric_limits<float>::min();
        volatile float result = tiny * 0.5f; // subnormal without FTZ
        EXPECT_EQ(result, 0.0f);
    }
    EXPECT_EQ(ScopedFlushDenormals::isFlushEnabled(), before);
}

namespace {

// Magnitude response of a biquad at hz, measured with a sine.
double biquadGainDb(const hep::dsp::BiquadCoeffs& c, double sr, double hz) {
    hep::dsp::Biquad f;
    f.setCoeffs(c);
    double peak = 0.0;
    const int n = static_cast<int>(sr);
    for (int i = 0; i < n; ++i) {
        const float y = f.process(static_cast<float>(std::sin(2.0 * 3.141592653589793 * hz * i / sr)));
        if (i > n / 2) peak = std::max(peak, static_cast<double>(std::fabs(y)));
    }
    return 20.0 * std::log10(peak);
}

} // namespace

TEST(Biquad, ShelvesBoostTheirSideOnly) {
    using namespace hep::dsp::rbj;
    const double sr = 48000.0;
    EXPECT_NEAR(biquadGainDb(lowShelf(sr, 200.0, 6.0), sr, 30.0), 6.0, 0.2);
    EXPECT_NEAR(biquadGainDb(lowShelf(sr, 200.0, 6.0), sr, 5000.0), 0.0, 0.2);
    EXPECT_NEAR(biquadGainDb(highShelf(sr, 4000.0, -6.0), sr, 15000.0), -6.0, 0.3);
    EXPECT_NEAR(biquadGainDb(highShelf(sr, 4000.0, -6.0), sr, 100.0), 0.0, 0.2);
}

TEST(Lfo, ShapesAndPhase) {
    using hep::dsp::Lfo;
    using hep::dsp::LfoShape;
    EXPECT_NEAR(Lfo::at(LfoShape::Sine, 0.25), 1.0f, 1e-6f);
    EXPECT_NEAR(Lfo::at(LfoShape::Triangle, 0.0), -1.0f, 1e-6f);
    EXPECT_NEAR(Lfo::at(LfoShape::Triangle, 0.5), 1.0f, 1e-6f);
    EXPECT_EQ(Lfo::at(LfoShape::Square, 0.75), -1.0f);
    Lfo lfo;
    lfo.setRate(48000.0, 1.0);
    for (int i = 0; i < 12000; ++i) lfo.advance();
    EXPECT_NEAR(lfo.phase(), 0.25, 1e-9);
}

TEST(Svf, LowAndHighPassAtDc) {
    hep::dsp::Svf f;
    f.setCoeffs(48000.0, 1000.0, 0.707);
    hep::dsp::SvfOut o{};
    for (int i = 0; i < 4800; ++i) o = f.process(1.0f);
    EXPECT_NEAR(o.low, 1.0f, 1e-4f);
    EXPECT_NEAR(o.high, 0.0f, 1e-4f);
    EXPECT_NEAR(o.band, 0.0f, 1e-4f);
}

TEST(Allpass1, KeepsMagnitude) {
    hep::dsp::Allpass1 ap;
    const float a = hep::dsp::Allpass1::coeff(48000.0, 1000.0);
    double inEnergy = 0.0, outEnergy = 0.0; // sample peaks miss the crest after a phase shift: compare energy
    for (int i = 0; i < 48000; ++i) {
        const auto x = static_cast<float>(std::sin(2.0 * 3.141592653589793 * 3000.0 * i / 48000.0));
        const float y = ap.process(x, a);
        if (i >= 24000) {
            inEnergy += static_cast<double>(x * x);
            outEnergy += static_cast<double>(y * y);
        }
    }
    EXPECT_NEAR(outEnergy / inEnergy, 1.0, 1e-3);
}

TEST(Tempo, DivisionsFollowTheTempo) {
    EXPECT_DOUBLE_EQ(hep::dsp::divisionSeconds(hep::dsp::kDivisionQuarter, 120.0), 0.5);
    EXPECT_DOUBLE_EQ(hep::dsp::divisionSeconds(4, 120.0), 0.75);  // dotted quarter
    EXPECT_NEAR(hep::dsp::divisionSeconds(8, 120.0), 1.0 / 6.0, 1e-12); // eighth triplet
    EXPECT_DOUBLE_EQ(hep::dsp::divisionHz(6, 120.0), 4.0);          // eighths at 120 BPM
    EXPECT_EQ(hep::dsp::divisionLabels().size(), hep::dsp::kDivisionCount);
}

TEST(ModelSwitch, FadesOutSwapsOnSilenceAndFadesIn) {
    hep::dsp::ModelSwitch s;
    s.prepare(48000.0, 1.0); // 48-sample fades
    s.snap(0);
    s.request(2);
    bool swapped = false;
    int swaps = 0;
    float prev = 1.0f;
    float maxStep = 0.0f;
    for (int i = 0; i < 200; ++i) {
        const float g = s.next(swapped);
        if (swapped) {
            ++swaps;
            EXPECT_EQ(g, 0.0f);
            EXPECT_EQ(s.current(), 2u);
        }
        maxStep = std::max(maxStep, std::abs(g - prev));
        prev = g;
    }
    EXPECT_EQ(swaps, 1);
    EXPECT_FLOAT_EQ(prev, 1.0f);
    EXPECT_FALSE(s.switching());
    EXPECT_LT(maxStep, 0.03f);
}
