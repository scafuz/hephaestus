// Assets in the graph (ADR-0003): nodes cite files by content hash, the
// compiler resolves them through an AssetResolver and hands them to factories.
#include "hep/engine/asset.hpp"
#include "hep/engine/compiled_graph.hpp"
#include "hep/engine/node_registry.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace hep;

namespace {

constexpr PrepareSpec kSpec{48000.0, 32};
const std::string kIrId = "sha256:" + std::string(64, 'a');
const std::string kNamId = "sha256:" + std::string(64, 'b');

// Outputs a constant: the first sample of its IR, or 0 without one.
class AssetProbe final : public Node {
public:
    explicit AssetProbe(AssetRef ir) : ir_(std::move(ir)) {
        d_.typeId = "test.probe";
        d_.name = "Probe";
        d_.category = "utility";
        d_.numInputs = 1;
        d_.numOutputs = 1;
        d_.assets = {{"ir", "IR", AssetKind::ImpulseResponse, "Impulse response"}};
    }
    const NodeDescriptor& descriptor() const noexcept override { return d_; }
    void prepare(const PrepareSpec&) override {}
    void reset() noexcept override {}
    void setParam(std::uint32_t, double) noexcept override {}
    void process(const ProcessContext& ctx, ConstAudioBus, AudioBus out) noexcept override {
        const float v = ir_ ? ir_->impulse.channels[0][0] : 0.0f;
        std::fill(out.channels[0], out.channels[0] + ctx.frames, v);
    }

private:
    AssetRef ir_;
    NodeDescriptor d_;
};

class MapResolver final : public AssetResolver {
public:
    std::map<std::string, AssetRef, std::less<>> assets;
    AssetRef find(std::string_view id) const override {
        const auto it = assets.find(id);
        return it == assets.end() ? nullptr : it->second;
    }
};

NodeRegistry probeRegistry() {
    NodeRegistry r;
    r.add("test.probe", [](const NodeConfig&, const NodeAssets& assets) -> std::unique_ptr<Node> {
        const auto it = assets.find("ir");
        return std::make_unique<AssetProbe>(it == assets.end() ? nullptr : it->second);
    });
    return r;
}

MapResolver resolver() {
    MapResolver r;
    auto ir = std::make_shared<Asset>();
    ir->id = kIrId;
    ir->kind = AssetKind::ImpulseResponse;
    ir->name = "cab.wav";
    ir->impulse.sampleRate = 48000.0;
    ir->impulse.channels = {{0.25f, 0.5f}};
    r.assets[kIrId] = ir;
    auto nam = std::make_shared<Asset>();
    nam->id = kNamId;
    nam->kind = AssetKind::NamModel;
    nam->name = "amp.nam";
    nam->nam.json = "{}";
    r.assets[kNamId] = nam;
    return r;
}

GraphDesc probeGraph(std::map<std::string, std::string, std::less<>> assets) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    NodeSpec spec{"p", "test.probe", {}, {}};
    spec.assets = std::move(assets);
    g.nodes = {spec};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("p", 0)}, {Endpoint::node("p", 0), Endpoint::graphOutput(0)}};
    return g;
}

float runOnce(CompiledGraph& graph) {
    std::vector<float> in(kSpec.maxBlockFrames, 0.0f), out(kSpec.maxBlockFrames, -1.0f);
    const float* ins[1] = {in.data()};
    float* outs[1] = {out.data()};
    graph.process({kSpec.maxBlockFrames}, {ins, 1}, {outs, 1});
    return out.back();
}

bool hasErrorAt(const CompileResult& r, const std::string& path) {
    return std::any_of(r.errors.begin(), r.errors.end(), [&](const Diagnostic& d) { return d.path == path; });
}

} // namespace

TEST(Assets, IdsAreSha256Hex) {
    EXPECT_TRUE(isValidAssetId(kIrId));
    EXPECT_FALSE(isValidAssetId("sha256:" + std::string(63, 'a')));
    EXPECT_FALSE(isValidAssetId("sha256:" + std::string(64, 'A'))); // lower case only: one spelling per file
    EXPECT_FALSE(isValidAssetId("md5:" + std::string(64, 'a')));
    EXPECT_FALSE(isValidAssetId("../../etc/passwd"));
    EXPECT_EQ(assetKindName(AssetKind::ImpulseResponse), "ir");
    EXPECT_EQ(parseAssetKind("nam"), AssetKind::NamModel);
    EXPECT_FALSE(parseAssetKind("wav").has_value());
}

TEST(Assets, CompilerHandsResolvedAssetsToTheFactory) {
    const auto res = resolver();
    auto r = compileGraph(probeGraph({{"ir", kIrId}}), probeRegistry(), kSpec, &res);
    ASSERT_TRUE(r.ok()) << r.errors.front().path << " " << r.errors.front().message;
    EXPECT_FLOAT_EQ(runOnce(*r.graph), 0.25f);
}

TEST(Assets, NodeWithoutAssetsNeedsNoResolver) {
    auto r = compileGraph(probeGraph({}), probeRegistry(), kSpec);
    ASSERT_TRUE(r.ok());
    EXPECT_FLOAT_EQ(runOnce(*r.graph), 0.0f);
}

TEST(Assets, ProblemsAreReportedPerSlot) {
    const auto res = resolver();
    const auto reg = probeRegistry();
    EXPECT_TRUE(hasErrorAt(compileGraph(probeGraph({{"cab", kIrId}}), reg, kSpec, &res), "/nodes/0/assets/cab"));
    EXPECT_TRUE(hasErrorAt(compileGraph(probeGraph({{"ir", "cab.wav"}}), reg, kSpec, &res), "/nodes/0/assets/ir"));
    const std::string missing = "sha256:" + std::string(64, 'c');
    EXPECT_TRUE(hasErrorAt(compileGraph(probeGraph({{"ir", missing}}), reg, kSpec, &res), "/nodes/0/assets/ir"));
    EXPECT_TRUE(hasErrorAt(compileGraph(probeGraph({{"ir", kNamId}}), reg, kSpec, &res), "/nodes/0/assets/ir"));
    EXPECT_TRUE(hasErrorAt(compileGraph(probeGraph({{"ir", kIrId}}), reg, kSpec), "/nodes/0/assets/ir")); // no store
}

TEST(Assets, FactoryRejectingAnAssetIsReportedOnItsSlot) {
    NodeRegistry reg;
    reg.add("test.probe", [](const NodeConfig&, const NodeAssets& assets) -> std::unique_ptr<Node> {
        if (!assets.empty()) throw std::invalid_argument("unsupported model architecture");
        return std::make_unique<AssetProbe>(nullptr);
    });
    const auto res = resolver();
    const auto r = compileGraph(probeGraph({{"ir", kIrId}}), reg, kSpec, &res);
    EXPECT_TRUE(hasErrorAt(r, "/nodes/0/assets"));
}

TEST(Assets, PlainFactoriesStillWork) {
    const NodeRegistry reg = NodeRegistry::withBuiltins();
    EXPECT_NO_THROW(reg.create("hep.gain", {}));
    EXPECT_NO_THROW(reg.create("hep.gain", {}, {}));
}

namespace {
// prepare() throws: a model that cannot run at the engine's rate.
class FailsToPrepare final : public Node {
public:
    FailsToPrepare() {
        d_.typeId = "test.fails";
        d_.name = "Fails";
        d_.category = "utility";
        d_.numInputs = 1;
        d_.numOutputs = 1;
    }
    const NodeDescriptor& descriptor() const noexcept override { return d_; }
    void prepare(const PrepareSpec&) override { throw std::runtime_error("the model cannot run at this sample rate"); }
    void reset() noexcept override {}
    void setParam(std::uint32_t, double) noexcept override {}
    void process(const ProcessContext&, ConstAudioBus, AudioBus) noexcept override {}

private:
    NodeDescriptor d_;
};
} // namespace

TEST(Assets, AFailingPrepareIsADiagnosticOnTheNode) {
    NodeRegistry r;
    r.add("test.fails", [](const NodeConfig&) -> std::unique_ptr<Node> { return std::make_unique<FailsToPrepare>(); });
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"f", "test.fails", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("f", 0)}, {Endpoint::node("f", 0), Endpoint::graphOutput(0)}};
    CompileResult result;
    ASSERT_NO_THROW(result = compileGraph(g, r, kSpec));
    EXPECT_FALSE(result.ok());
    ASSERT_EQ(result.errors.size(), 1u);
    EXPECT_EQ(result.errors[0].path, "/nodes/0");
    EXPECT_NE(result.errors[0].message.find("sample rate"), std::string::npos);
}
