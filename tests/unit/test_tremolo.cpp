#include "hep/engine/nodes/tremolo_node.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::TremoloNode;

namespace {

// DC input on both channels; returns {min, max} of each output over 1 s.
struct Range { float lo[2]; float hi[2]; };
Range run(TremoloNode& t) {
    std::vector<float> in(kBlock, 1.0f), l(kBlock), r(kBlock);
    Range out{{2.0f, 2.0f}, {-2.0f, -2.0f}};
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        t.process({kBlock}, {ip, 2}, {op, 2});
        if (pos < 4800) continue; // let the softening filter settle
        for (std::uint32_t i = 0; i < kBlock; ++i) {
            out.lo[0] = std::min(out.lo[0], l[i]); out.hi[0] = std::max(out.hi[0], l[i]);
            out.lo[1] = std::min(out.lo[1], r[i]); out.hi[1] = std::max(out.hi[1], r[i]);
        }
    }
    return out;
}

} // namespace

TEST(TremoloNode, GainSwingsByDepth) {
    TremoloNode t;
    initNode(t); // depth 65 %
    const auto r = run(t);
    EXPECT_NEAR(r.hi[0], 1.0f, 0.01f);
    EXPECT_NEAR(r.lo[0], 0.35f, 0.01f);
}

TEST(TremoloNode, AutoPanOpposesTheChannels) {
    TremoloNode t;
    initNode(t);
    t.setParam(TremoloNode::kStereo, 180.0);
    t.setParam(TremoloNode::kDepth, 100.0);
    t.reset();
    std::vector<float> in(kBlock, 1.0f), l(kBlock), r(kBlock);
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        const float* ip[2] = {in.data(), in.data()};
        float* op[2] = {l.data(), r.data()};
        t.process({kBlock}, {ip, 2}, {op, 2});
        if (pos < 4800) continue;
        for (std::uint32_t i = 0; i < kBlock; ++i) EXPECT_NEAR(l[i] + r[i], 1.0f, 0.03f); // complementary
    }
}

TEST(TremoloNode, ZeroDepthIsLevelOnly) {
    TremoloNode t;
    initNode(t);
    t.setParam(TremoloNode::kDepth, 0.0);
    t.setParam(TremoloNode::kLevel, -6.0206);
    t.reset();
    const auto r = run(t);
    EXPECT_NEAR(r.lo[0], 0.5f, 1e-4f);
    EXPECT_NEAR(r.hi[1], 0.5f, 1e-4f);
}
