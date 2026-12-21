// hep.nam — a NAM model from the asset store (ADR-0003).
#include "alloc_guard.hpp"
#include "node_test_util.hpp"

#include "hep/dsp/nam_processor.hpp"
#include "hep/engine/asset.hpp"
#include "hep/engine/node_registry.hpp"
#include "hep/engine/nodes/nam_node.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

using namespace hep;
using hep::test::kBlock;
using hep::test::kSr;

namespace {

std::string fixture(const char* name) {
    std::ifstream f(std::string(HEP_SOURCE_DIR) + "/tests/fixtures/nam/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

AssetRef namAsset(std::string json) {
    auto a = std::make_shared<Asset>();
    a->id = "sha256:" + std::string(64, 'd');
    a->kind = AssetKind::NamModel;
    a->nam.json = std::move(json);
    return a;
}

std::unique_ptr<Node> make(AssetRef model, double rate = kSr, std::uint32_t channels = 1) {
    NodeConfig config;
    if (channels > 1) config["channels"] = static_cast<double>(channels);
    NodeAssets assets;
    if (model) assets["model"] = std::move(model);
    auto node = NodeRegistry::withBuiltins().create(nodes::NamNode::kTypeId, config, assets);
    node->prepare({rate, kBlock});
    const auto& d = node->descriptor();
    for (std::uint32_t p = 0; p < d.params.size(); ++p) node->setParam(p, d.params[p].defaultValue);
    node->reset();
    return node;
}

std::uint32_t paramIndex(const Node& n, const char* id) {
    const auto& ps = n.descriptor().params;
    for (std::uint32_t i = 0; i < ps.size(); ++i) {
        if (ps[i].id == id) return i;
    }
    throw std::runtime_error(id);
}

std::vector<float> tone(std::size_t n, float amp = 0.1f) {
    std::vector<float> x(n);
    for (std::size_t i = 0; i < n; ++i) x[i] = amp * std::sin(2.0f * 3.14159265f * 220.0f * static_cast<float>(i) / 48000.0f);
    return x;
}

std::vector<float> run(Node& node, const std::vector<float>& x) {
    std::vector<float> y(x.size());
    for (std::size_t pos = 0; pos < x.size(); pos += kBlock) {
        const float* ip[1] = {x.data() + pos};
        float* op[1] = {y.data() + pos};
        ProcessContext ctx{};
        ctx.frames = kBlock;
        node.process(ctx, {ip, 1}, {op, 1});
    }
    return y;
}

// What NAM core itself gives for the same model, through our wrapper alone.
std::vector<float> reference(const std::string& json, const std::vector<float>& x) {
    auto created = dsp::NamProcessor::create(json, kSr, kBlock);
    EXPECT_TRUE(created.processor) << created.error;
    std::vector<float> y(x.size());
    for (std::size_t pos = 0; pos < x.size(); pos += kBlock) created.processor->process(x.data() + pos, y.data() + pos, kBlock);
    return y;
}

double rms(const std::vector<float>& v) {
    double s = 0;
    for (const float x : v) s += static_cast<double>(x) * static_cast<double>(x);
    return std::sqrt(s / static_cast<double>(v.size()));
}

} // namespace

TEST(NamNode, DeclaresAModelSlot) {
    const auto node = make(nullptr);
    const auto& d = node->descriptor();
    EXPECT_EQ(d.category, "amp");
    ASSERT_EQ(d.assets.size(), 1u);
    EXPECT_EQ(d.assets[0].id, "model");
    EXPECT_EQ(d.assets[0].kind, AssetKind::NamModel);
}

TEST(NamNode, WithoutAModelTheSignalPassesThrough) {
    const auto node = make(nullptr);
    const auto x = tone(2048);
    const auto y = run(*node, x);
    for (std::size_t i = 0; i < x.size(); ++i) ASSERT_FLOAT_EQ(y[i], x[i]) << i;
}

TEST(NamNode, PlaysTheModelLikeNamCore) {
    // Normalisation off, gains at 0 dB: exactly the model.
    const std::string json = fixture("wavenet.nam");
    auto node = make(namAsset(json));
    node->setParam(paramIndex(*node, "normalize"), 0.0);
    node->reset();
    const auto x = tone(4096);
    const auto y = run(*node, x);
    const auto ref = reference(json, x);
    for (std::size_t i = 0; i < y.size(); ++i) ASSERT_NEAR(y[i], ref[i], 1e-5f) << i;
}

TEST(NamNode, NormalisesToTheModelsLoudness) {
    // wavenet.nam: loudness −20.02 dB → +1.98 dB towards the −18 dB reference.
    const std::string json = fixture("wavenet.nam");
    auto on = make(namAsset(json));
    auto off = make(namAsset(json));
    off->setParam(paramIndex(*off, "normalize"), 0.0);
    off->reset();
    const auto x = tone(9600);
    const double gainDb = 20.0 * std::log10(rms(run(*on, x)) / rms(run(*off, x)));
    EXPECT_NEAR(gainDb, -18.0 - (-20.020729064941406), 0.05);
}

TEST(NamNode, InputAndOutputAreInDecibels) {
    const std::string json = fixture("wavenet.nam");
    auto node = make(namAsset(json));
    auto plain = make(namAsset(json));
    node->setParam(paramIndex(*node, "output"), -6.0);
    node->reset();
    const auto x = tone(9600);
    EXPECT_NEAR(20.0 * std::log10(rms(run(*node, x)) / rms(run(*plain, x))), -6.0, 0.05);
    auto hot = make(namAsset(json));
    hot->setParam(paramIndex(*hot, "input"), 12.0);
    hot->reset();
    EXPECT_GT(rms(run(*hot, x)), rms(run(*plain, x)));
}

TEST(NamNode, ReportsTheResamplerLatency) {
    EXPECT_EQ(make(namAsset(fixture("wavenet.nam")), 48000.0)->latencySamples(), 0u);
    EXPECT_GT(make(namAsset(fixture("wavenet.nam")), 44100.0)->latencySamples(), 0u);
}

TEST(NamNode, ABrokenModelFailsInPrepare) {
    auto node = NodeRegistry::withBuiltins().create(nodes::NamNode::kTypeId, {}, {{"model", namAsset("{\"architecture\":\"LSTM\"}")}});
    EXPECT_THROW(node->prepare({kSr, kBlock}), std::runtime_error);
}

TEST(NamNode, ProcessDoesNotAllocate) {
    auto node = make(namAsset(fixture("wavenet.nam")), 44100.0, 2);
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
