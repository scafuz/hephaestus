#include "hep/engine/nodes/limiter_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::LimiterNode;

namespace {

// Runs a stereo sine (L at `ampL`, R at `ampR`) and returns the peak of each output.
std::pair<float, float> runSine(LimiterNode& lim, float ampL, float ampR, std::uint32_t frames) {
    std::vector<float> l(kBlock), r(kBlock), ol(kBlock), orr(kBlock);
    float pl = 0.0f, pr = 0.0f;
    for (std::uint32_t pos = 0; pos < frames; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            const auto s = static_cast<float>(std::sin(0.07 * (pos + i)));
            l[i] = ampL * s;
            r[i] = ampR * s;
        }
        const float* ip[2] = {l.data(), r.data()};
        float* op[2] = {ol.data(), orr.data()};
        lim.process({kBlock}, {ip, 2}, {op, 2});
        if (pos + kBlock >= frames / 2) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                pl = std::max(pl, std::fabs(ol[i]));
                pr = std::max(pr, std::fabs(orr[i]));
            }
        }
    }
    return {pl, pr};
}

} // namespace

TEST(LimiterNode, NeverExceedsTheCeiling) {
    LimiterNode lim;
    initNode(lim);
    lim.setParam(LimiterNode::kInput, 18.0);
    lim.reset();
    const float ceiling = static_cast<float>(std::pow(10.0, -1.0 / 20.0));
    std::vector<float> l(kBlock), r(kBlock), ol(kBlock), orr(kBlock);
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i) l[i] = r[i] = static_cast<float>(0.9 * std::sin(0.05 * (pos + i)));
        const float* ip[2] = {l.data(), r.data()};
        float* op[2] = {ol.data(), orr.data()};
        lim.process({kBlock}, {ip, 2}, {op, 2});
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            ASSERT_LE(std::fabs(ol[i]), ceiling * 1.0001f);
            ASSERT_LE(std::fabs(orr[i]), ceiling * 1.0001f);
        }
    }
    EXPECT_LT(lim.meter(0), -10.0f);
}

TEST(LimiterNode, TransparentBelowTheCeiling) {
    LimiterNode lim;
    initNode(lim);
    const auto [pl, pr] = runSine(lim, 0.5f, 0.25f, 9600);
    EXPECT_NEAR(pl, 0.5f, 1e-3f);
    EXPECT_NEAR(pr, 0.25f, 1e-3f);
    EXPECT_NEAR(lim.meter(0), 0.0f, 1e-3f);
}

TEST(LimiterNode, LinkKeepsTheStereoBalance) {
    LimiterNode lim;
    initNode(lim);
    lim.setParam(LimiterNode::kInput, 12.0);
    lim.reset();
    const auto [pl, pr] = runSine(lim, 0.8f, 0.2f, 9600);
    EXPECT_NEAR(pr / pl, 0.25f, 0.01f); // same gain on both channels

    lim.setParam(LimiterNode::kLink, 0.0);
    lim.reset();
    const auto [ul, ur] = runSine(lim, 0.8f, 0.2f, 9600);
    EXPECT_GT(ur / ul, 0.5f); // unlinked: the quiet channel is limited less
}

TEST(LimiterNode, RecoversAfterRelease) {
    LimiterNode lim;
    initNode(lim);
    lim.setParam(LimiterNode::kInput, 12.0);
    lim.setParam(LimiterNode::kRelease, 20.0);
    lim.reset();
    runSine(lim, 0.9f, 0.9f, 4800);
    EXPECT_LT(lim.meter(0), -5.0f);
    runSine(lim, 0.0f, 0.0f, 9600); // 200 ms = 10 release constants
    EXPECT_GT(lim.meter(0), -0.01f);
}
