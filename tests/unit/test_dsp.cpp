#include "hep/dsp/denormals.hpp"
#include "hep/dsp/gain.hpp"
#include "hep/dsp/smoother.hpp"

#include <gtest/gtest.h>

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
