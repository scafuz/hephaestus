#include "hep/audio/loop_player.hpp"
#include "hep/dsp/resample.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;

TEST(LoopPlayer, WrapsAroundAcrossBlocks) {
    audio::LoopPlayer p;
    p.load({{1.0f, 2.0f, 3.0f}}, 8);
    p.render(5);
    const std::vector<float> first(p.channel(0), p.channel(0) + 5);
    EXPECT_EQ(first, (std::vector<float>{1, 2, 3, 1, 2}));
    p.render(2);
    EXPECT_EQ(p.channel(0)[0], 3.0f);
    EXPECT_EQ(p.channel(0)[1], 1.0f);
}

TEST(Resample, KeepsPitchAndLength) {
    constexpr double kFrom = 48000.0;
    constexpr double kTo = 44100.0;
    constexpr double kHz = 1000.0;
    std::vector<float> in(48000);
    for (std::size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(std::sin(2.0 * 3.14159265358979 * kHz * static_cast<double>(i) / kFrom));
    const auto out = dsp::resampleOffline(in, kFrom, kTo);
    EXPECT_EQ(out.size(), 44100u);
    // Away from the edges the result is the same sine at the new rate.
    double maxErr = 0.0;
    for (std::size_t n = 1000; n < out.size() - 1000; ++n) {
        const double expected = std::sin(2.0 * 3.14159265358979 * kHz * static_cast<double>(n) / kTo);
        maxErr = std::max(maxErr, std::fabs(static_cast<double>(out[n]) - expected));
    }
    EXPECT_LT(maxErr, 0.08); // passband trimmed to 95 % of Nyquist: small ripple
    EXPECT_EQ(dsp::resampleOffline(in, kFrom, kFrom), in);
}
