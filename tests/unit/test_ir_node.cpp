// hep.ir — cabinet / room impulse response from the asset store (ADR-0003).
#include "alloc_guard.hpp"
#include "node_test_util.hpp"

#include "hep/engine/asset.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/ir_node.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <vector>

using namespace hep;
using hep::test::kBlock;
using hep::test::kSr;

namespace {

// Unit impulse delayed by `delay` samples, one entry per channel.
AssetRef delayIr(std::vector<std::size_t> delays, double rate = kSr) {
    auto a = std::make_shared<Asset>();
    a->id = "sha256:" + std::string(64, 'c');
    a->kind = AssetKind::ImpulseResponse;
    a->impulse.sampleRate = rate;
    for (const std::size_t d : delays) {
        std::vector<float> ch(256, 0.0f);
        ch[d] = 1.0f;
        a->impulse.channels.push_back(std::move(ch));
    }
    return a;
}

std::unique_ptr<Node> make(AssetRef ir, std::uint32_t channels = 1) {
    NodeConfig config;
    if (channels > 1) config["channels"] = static_cast<double>(channels);
    NodeAssets assets;
    if (ir) assets["ir"] = std::move(ir);
    auto node = NodeRegistry::withBuiltins().create(nodes::IrNode::kTypeId, config, assets);
    hep::test::initNode(*node);
    return node;
}

std::vector<float> ramp(std::size_t n) {
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = std::sin(0.05f * static_cast<float>(i)) * 0.5f;
    return x;
}

// Runs `node` on the given channels in blocks of kBlock; returns the outputs.
std::vector<std::vector<float>> run(Node& node, const std::vector<std::vector<float>>& in) {
    const std::uint32_t outs = node.descriptor().numOutputs;
    const std::size_t n = in[0].size();
    std::vector<std::vector<float>> out(outs, std::vector<float>(n));
    for (std::size_t pos = 0; pos < n; pos += kBlock) {
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - pos));
        std::vector<const float*> ip;
        std::vector<float*> op;
        for (const auto& c : in) ip.push_back(c.data() + pos);
        for (auto& c : out) op.push_back(c.data() + pos);
        ProcessContext ctx{};
        ctx.frames = frames;
        node.process(ctx, {ip.data(), static_cast<std::uint32_t>(ip.size())}, {op.data(), outs});
    }
    return out;
}

void expectDelayed(const std::vector<float>& x, const std::vector<float>& y, std::size_t delay, float gain = 1.0f) {
    for (std::size_t i = 0; i < y.size(); ++i) {
        const float want = i >= delay ? x[i - delay] * gain : 0.0f;
        ASSERT_NEAR(y[i], want, 1e-4f) << "sample " << i;
    }
}

std::uint32_t paramIndex(const Node& n, const char* id) {
    const auto& ps = n.descriptor().params;
    for (std::uint32_t i = 0; i < ps.size(); ++i) {
        if (ps[i].id == id) return i;
    }
    throw std::runtime_error(id);
}

} // namespace

TEST(IrNode, DeclaresAnIrSlot) {
    const auto node = make(nullptr);
    const auto& d = node->descriptor();
    EXPECT_EQ(d.category, "cab");
    ASSERT_EQ(d.assets.size(), 1u);
    EXPECT_EQ(d.assets[0].id, "ir");
    EXPECT_EQ(d.assets[0].kind, AssetKind::ImpulseResponse);
    EXPECT_EQ(d.maxChannels, 2u);
}

TEST(IrNode, WithoutAnIrTheSignalPassesThrough) {
    const auto node = make(nullptr);
    const auto x = ramp(1000);
    expectDelayed(x, run(*node, {x})[0], 0);
    EXPECT_EQ(node->latencySamples(), 0u);
}

TEST(IrNode, ConvolvesWithZeroLatency) {
    const auto node = make(delayIr({10}));
    const auto x = ramp(2000);
    expectDelayed(x, run(*node, {x})[0], 10);
    EXPECT_EQ(node->latencySamples(), 0u);
    EXPECT_GE(node->tailSamples(), 10u);
}

TEST(IrNode, MixBlendsDryAndWet) {
    const auto node = make(delayIr({10}));
    node->setParam(paramIndex(*node, "mix"), 0.0);
    node->reset();
    const auto x = ramp(1000);
    expectDelayed(x, run(*node, {x})[0], 0);
}

TEST(IrNode, LevelIsInDecibels) {
    const auto node = make(delayIr({0}));
    node->setParam(paramIndex(*node, "level"), -6.0);
    node->reset();
    const auto x = ramp(1000);
    expectDelayed(x, run(*node, {x})[0], 0, static_cast<float>(std::pow(10.0, -6.0 / 20.0)));
}

TEST(IrNode, StereoIrOnAStereoLineKeepsTheSides) {
    const auto node = make(delayIr({3, 17}), 2);
    ASSERT_EQ(node->descriptor().numInputs, 2u);
    const auto l = ramp(1000);
    std::vector<float> r(1000);
    for (std::size_t i = 0; i < r.size(); ++i) r[i] = 0.3f * std::cos(0.02f * static_cast<float>(i));
    const auto out = run(*node, {l, r});
    expectDelayed(l, out[0], 3);
    expectDelayed(r, out[1], 17);
}

TEST(IrNode, StereoIrOnAMonoLineIsSummed) {
    const auto node = make(delayIr({0, 0}));
    const auto x = ramp(1000);
    expectDelayed(x, run(*node, {x})[0], 0);
}

TEST(IrNode, MonoIrOnAStereoLineFeedsBothSides) {
    const auto node = make(delayIr({5}), 2);
    const auto x = ramp(1000);
    const auto out = run(*node, {x, x});
    expectDelayed(x, out[0], 5);
    expectDelayed(x, out[1], 5);
}

TEST(IrNode, ResamplesTheIrToTheEngineRate) {
    // 44.1 kHz IR with the impulse at 441 samples = 10 ms → 480 samples at 48 kHz.
    auto a = std::make_shared<Asset>();
    a->kind = AssetKind::ImpulseResponse;
    a->impulse.sampleRate = 44100.0;
    a->impulse.channels = {std::vector<float>(1000, 0.0f)};
    a->impulse.channels[0][441] = 1.0f;
    const auto node = make(a);
    std::vector<float> x(2048, 0.0f);
    x[0] = 1.0f;
    const auto y = run(*node, {x})[0];
    const auto peak = std::max_element(y.begin(), y.end(), [](float p, float q) { return std::abs(p) < std::abs(q); });
    EXPECT_NEAR(static_cast<double>(peak - y.begin()), 480.0, 1.0);
}

TEST(IrNode, CutsShapeTheWetSignal) {
    const auto node = make(delayIr({0}));
    node->setParam(paramIndex(*node, "low_cut"), 400.0);
    node->setParam(paramIndex(*node, "high_cut"), 2000.0);
    node->reset();
    std::vector<float> lo(9600), hi(9600);
    for (std::size_t i = 0; i < lo.size(); ++i) {
        lo[i] = 0.5f * std::sin(2.0f * 3.14159265f * 60.0f * static_cast<float>(i) / 48000.0f);
        hi[i] = 0.5f * std::sin(2.0f * 3.14159265f * 9000.0f * static_cast<float>(i) / 48000.0f);
    }
    auto rms = [](const std::vector<float>& v) {
        double s = 0;
        for (std::size_t i = v.size() / 2; i < v.size(); ++i) s += static_cast<double>(v[i]) * static_cast<double>(v[i]);
        return std::sqrt(s / static_cast<double>(v.size() / 2));
    };
    EXPECT_LT(rms(run(*node, {lo})[0]), 0.1 * rms(lo));
    node->reset();
    EXPECT_LT(rms(run(*node, {hi})[0]), 0.1 * rms(hi));
}

TEST(IrNode, ProcessDoesNotAllocate) {
    const auto node = make(delayIr({3, 9}), 2);
    std::vector<float> l(kBlock, 0.1f), r(kBlock, -0.1f), ol(kBlock), orr(kBlock);
    const float* ip[2] = {l.data(), r.data()};
    float* op[2] = {ol.data(), orr.data()};
    ProcessContext ctx{};
    ctx.frames = kBlock;
    hep::test::AllocationGuard guard;
    for (int i = 0; i < 50; ++i) node->process(ctx, {ip, 2}, {op, 2});
    node->reset();
    EXPECT_EQ(guard.count(), 0u);
}
