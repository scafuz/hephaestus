#include "hep/engine/nodes/geq_node.hpp"
#include "hep/engine/node_registry.hpp"
#include "node_test_util.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

using namespace hep;
using namespace hep::test;
using nodes::GraphicEqNode;
using Voicing = GraphicEqNode::Voicing;

namespace {

// Gain in dB at `hz` (RMS out / RMS in over the second half second).
double gainAt(GraphicEqNode& eq, double hz) {
    eq.reset();
    std::vector<float> in(kBlock), out(kBlock);
    double ein = 0.0, eout = 0.0;
    for (std::uint32_t pos = 0; pos < 48000; pos += kBlock) {
        for (std::uint32_t i = 0; i < kBlock; ++i)
            in[i] = static_cast<float>(0.25 * std::sin(2.0 * std::numbers::pi * hz * (pos + i) / kSr));
        const float* ip[1] = {in.data()};
        float* op[1] = {out.data()};
        eq.process({kBlock}, {ip, 1}, {op, 1});
        if (pos >= 24000) {
            for (std::uint32_t i = 0; i < kBlock; ++i) {
                ein += static_cast<double>(in[i] * in[i]);
                eout += static_cast<double>(out[i] * out[i]);
            }
        }
    }
    return 10.0 * std::log10(eout / ein);
}

constexpr std::uint32_t kLayouts[] = {5, 7, 11};
double layoutIndex(std::uint32_t bands) { return bands == 5 ? 0.0 : bands == 7 ? 1.0 : 2.0; }

} // namespace

TEST(GraphicEq, TwoVoicingsAreRegistered) {
    const NodeRegistry r = NodeRegistry::withBuiltins();
    ASSERT_TRUE(r.contains(GraphicEqNode::kGuitarTypeId));
    ASSERT_TRUE(r.contains(GraphicEqNode::kBassTypeId));
    const auto node = r.create(GraphicEqNode::kBassTypeId, {});
    const NodeDescriptor& d = node->descriptor();
    const auto problems = checkDescriptor(d);
    EXPECT_TRUE(problems.empty()) << (problems.empty() ? "" : problems.front());
    EXPECT_EQ(d.params[GraphicEqNode::kBands].enumLabels, (std::vector<std::string>{"5", "7", "11"}));
    EXPECT_EQ(d.params[GraphicEqNode::kBands].defaultValue, 1.0) << "7 bands by default";
    EXPECT_EQ(d.params[GraphicEqNode::kBand1 + 10].id, "band_11");
    EXPECT_EQ(d.params[GraphicEqNode::kLevel].id, "level");
    EXPECT_EQ(d.maxChannels, 2u);
}

TEST(GraphicEq, BassReachesLowerThanGuitar) {
    for (std::uint32_t n : kLayouts) {
        const auto guitar = GraphicEqNode::centres(Voicing::Guitar, n);
        const auto bass = GraphicEqNode::centres(Voicing::Bass, n);
        ASSERT_EQ(guitar.size(), n);
        ASSERT_EQ(bass.size(), n);
        EXPECT_LT(bass.front(), guitar.front()) << n;
        EXPECT_LE(bass.front(), 50.0) << n;
        for (std::size_t i = 1; i < n; ++i) EXPECT_GT(guitar[i], guitar[i - 1]);
        for (std::size_t i = 1; i < n; ++i) EXPECT_GT(bass[i], bass[i - 1]);
    }
}

TEST(GraphicEq, FlatByDefault) {
    GraphicEqNode eq(Voicing::Guitar);
    initNode(eq);
    for (double hz : {60.0, 400.0, 2500.0, 8000.0}) EXPECT_NEAR(gainAt(eq, hz), 0.0, 0.05) << hz;
}

TEST(GraphicEq, EachBandBoostsItsCentreInEveryLayout) {
    for (Voicing v : {Voicing::Guitar, Voicing::Bass}) {
        for (std::uint32_t n : kLayouts) {
            GraphicEqNode eq(v);
            initNode(eq);
            eq.setParam(GraphicEqNode::kBands, layoutIndex(n));
            const auto centres = GraphicEqNode::centres(v, n);
            for (std::uint32_t k : {0u, n / 2, n - 1}) {
                eq.setParam(GraphicEqNode::kBand1 + k, 9.0);
                EXPECT_NEAR(gainAt(eq, centres[k]), 9.0, 0.3) << n << " bands, band " << k + 1;
                eq.setParam(GraphicEqNode::kBand1 + k, 0.0);
            }
        }
    }
}

TEST(GraphicEq, NeighbourBandsStayApart) {
    GraphicEqNode eq(Voicing::Guitar);
    initNode(eq);
    eq.setParam(GraphicEqNode::kBands, layoutIndex(7));
    const auto c = GraphicEqNode::centres(Voicing::Guitar, 7);
    eq.setParam(GraphicEqNode::kBand1 + 3, -12.0);
    EXPECT_GT(gainAt(eq, c[1]), -2.0) << "two bands away is barely touched";
}

TEST(GraphicEq, BandsOutsideTheLayoutAreIgnored) {
    GraphicEqNode eq(Voicing::Guitar);
    initNode(eq);
    eq.setParam(GraphicEqNode::kBands, layoutIndex(5));
    for (std::uint32_t k = 5; k < GraphicEqNode::kMaxBands; ++k) eq.setParam(GraphicEqNode::kBand1 + k, 12.0);
    for (double hz : {63.0, 1000.0, 6300.0}) EXPECT_NEAR(gainAt(eq, hz), 0.0, 0.05) << hz;
}

TEST(GraphicEq, LevelScalesTheOutput) {
    GraphicEqNode eq(Voicing::Bass);
    initNode(eq);
    eq.setParam(GraphicEqNode::kLevel, -6.0);
    EXPECT_NEAR(gainAt(eq, 500.0), -6.0, 0.05);
}
