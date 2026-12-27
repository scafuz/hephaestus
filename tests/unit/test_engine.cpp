#include "alloc_guard.hpp"

#include "hep/engine/engine.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <random>
#include <vector>

using namespace hep;

namespace {

const NodeRegistry& registry() {
    static const NodeRegistry r = NodeRegistry::withBuiltins();
    return r;
}

// Planar test signal buffers with pointer arrays.
struct Buffers {
    std::vector<std::vector<float>> data;
    std::vector<float*> ptrs;

    Buffers(std::uint32_t channels, std::uint32_t frames) : data(channels, std::vector<float>(frames, 0.0f)) {
        for (auto& c : data) ptrs.push_back(c.data());
    }
    const float* const* in() const { return ptrs.data(); }
    float* const* out() { return ptrs.data(); }
    std::uint32_t channels() const { return static_cast<std::uint32_t>(data.size()); }
};

Buffers noise(std::uint32_t channels, std::uint32_t frames, unsigned seed = 1) {
    Buffers b(channels, frames);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (auto& c : b.data)
        for (float& v : c) v = dist(rng);
    return b;
}

GraphDesc passthrough(std::uint32_t channels) {
    GraphDesc g;
    g.numInputs = channels;
    g.numOutputs = channels;
    for (std::uint32_t c = 0; c < channels; ++c) {
        g.connections.push_back({Endpoint::graphInput(c), Endpoint::graphOutput(c)});
    }
    return g;
}

std::unique_ptr<CompiledGraph> compile(const GraphDesc& g, PrepareSpec spec = {48000.0, 32}) {
    auto r = compileGraph(g, registry(), spec);
    EXPECT_TRUE(r.ok());
    return std::move(r.graph);
}

// Renders `in` through the engine with the given repeating block pattern.
Buffers render(Engine& e, const Buffers& in, std::uint32_t outChannels, const std::vector<std::uint32_t>& pattern) {
    const std::uint32_t frames = static_cast<std::uint32_t>(in.data[0].size());
    Buffers out(outChannels, frames);
    std::vector<const float*> ip(in.channels());
    std::vector<float*> op(outChannels);
    std::size_t k = 0;
    for (std::uint32_t pos = 0; pos < frames;) {
        const std::uint32_t n = std::min(pattern[k++ % pattern.size()], frames - pos);
        for (std::uint32_t c = 0; c < in.channels(); ++c) ip[c] = in.data[c].data() + pos;
        for (std::uint32_t c = 0; c < outChannels; ++c) op[c] = out.data[c].data() + pos;
        e.process(ip.data(), in.channels(), op.data(), outChannels, n);
        e.collectGarbage();
        pos += n;
    }
    return out;
}

GraphDesc gainStereo(double gainDb) {
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 2;
    g.nodes = {{"g", "hep.gain", {{"channels", 2}}, {{"gain_db", gainDb}}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g", 0)},
                     {Endpoint::graphInput(1), Endpoint::node("g", 1)},
                     {Endpoint::node("g", 0), Endpoint::graphOutput(0)},
                     {Endpoint::node("g", 1), Endpoint::graphOutput(1)}};
    return g;
}

} // namespace

TEST(Engine, SilentUntilAGraphIsPublished) {
    Engine e;
    auto in = noise(2, 64);
    Buffers out(2, 64);
    out.data[0][0] = 7.0f;
    e.process(in.in(), 2, out.out(), 2, 64);
    for (const auto& c : out.data)
        for (float v : c) EXPECT_EQ(v, 0.0f);
}

TEST(Engine, Passthrough8x8IsBitExactAndOrdered) {
    Engine e;
    e.publish(compile(passthrough(8)));
    auto in = noise(8, 4800);
    const auto out = render(e, in, 8, {32});
    for (std::uint32_t c = 0; c < 8; ++c) {
        EXPECT_EQ(out.data[c], in.data[c]) << "channel " << c;
    }
}

TEST(Engine, ChannelSwapRouting) {
    GraphDesc g = passthrough(2);
    g.connections = {{Endpoint::graphInput(0), Endpoint::graphOutput(1)},
                     {Endpoint::graphInput(1), Endpoint::graphOutput(0)}};
    Engine e;
    e.publish(compile(g));
    auto in = noise(2, 256);
    const auto out = render(e, in, 2, {32});
    EXPECT_EQ(out.data[0], in.data[1]);
    EXPECT_EQ(out.data[1], in.data[0]);
}

TEST(Engine, InPlaceBuffersAreSafe) {
    GraphDesc g = passthrough(2);
    g.connections = {{Endpoint::graphInput(0), Endpoint::graphOutput(1)},
                     {Endpoint::graphInput(1), Endpoint::graphOutput(0)}};
    Engine e;
    e.publish(compile(g));
    auto io = noise(2, 32);
    const auto original = io.data;
    e.process(io.in(), 2, io.out(), 2, 32); // same buffers for in and out
    EXPECT_EQ(io.data[0], original[1]);
    EXPECT_EQ(io.data[1], original[0]);
}

TEST(Engine, SummingUsesExplicitGains) {
    GraphDesc g;
    g.numInputs = 2;
    g.numOutputs = 1;
    g.connections = {{Endpoint::graphInput(0), Endpoint::graphOutput(0), -6.0206},
                     {Endpoint::graphInput(1), Endpoint::graphOutput(0), -6.0206}};
    Engine e;
    e.publish(compile(g));
    Buffers in(2, 32);
    for (auto& c : in.data)
        for (float& v : c) v = 0.8f;
    const auto out = render(e, in, 1, {32});
    EXPECT_NEAR(out.data[0][10], 0.8f, 1e-5f); // two halves, not +6 dB
}

TEST(Engine, OutputIsIndependentOfBlockSize) {
    auto in = noise(2, 9600, 7);
    std::vector<Buffers> results;
    for (const auto& pattern : std::vector<std::vector<std::uint32_t>>{{32}, {1}, {7, 64, 13, 1, 500}, {4096}}) {
        Engine e;
        e.publish(compile(gainStereo(-3.0)));
        results.push_back(render(e, in, 2, pattern));
    }
    for (std::size_t i = 1; i < results.size(); ++i) {
        EXPECT_EQ(results[i].data, results[0].data) << "pattern " << i;
    }
}

TEST(Engine, ParamRampIsDeterministicAcrossBlockSizes) {
    auto in = noise(2, 4800, 3);
    std::vector<Buffers> results;
    for (const auto& pattern : std::vector<std::vector<std::uint32_t>>{{32}, {5, 128, 1}}) {
        Engine e;
        auto graph = compile(gainStereo(0.0));
        const auto addr = *graph->findParam("g", "gain_db");
        const auto gen = e.publish(std::move(graph));
        ASSERT_TRUE(e.setParam(gen, addr, -12.0)); // applied at the first block
        results.push_back(render(e, in, 2, pattern));
    }
    EXPECT_EQ(results[0].data, results[1].data);
    const float expected = in.data[0].back() * static_cast<float>(std::pow(10.0, -12.0 / 20.0));
    EXPECT_NEAR(results[0].data[0].back(), expected, 1e-6f);
}

TEST(Engine, StaleParamsAreDroppedAndFutureOnesKept) {
    Engine e;
    auto g1 = compile(gainStereo(0.0));
    const auto addr = *g1->findParam("g", "gain_db");
    const auto gen1 = e.publish(std::move(g1));
    auto in = noise(2, 32);
    render(e, in, 2, {32});

    const auto gen2 = e.publish(compile(gainStereo(0.0)));
    ASSERT_TRUE(e.setParam(gen1, addr, -6.0)); // old graph → dropped
    ASSERT_TRUE(e.setParam(gen2, addr, -120.0));
    Buffers ones(2, 2400);
    for (auto& c : ones.data)
        for (float& v : c) v = 1.0f;
    const auto out = render(e, ones, 2, {32});
    EXPECT_EQ(e.stats().staleParamsDropped, 1u);
    EXPECT_EQ(out.data[0].back(), 0.0f); // gen2 param applied after the ramp
}

TEST(Engine, GraphSwapRetiresOldGraphOnControlThread) {
    Engine e;
    e.publish(compile(gainStereo(0.0)));
    auto in = noise(2, 64);
    render(e, in, 2, {32});
    e.publish(compile(gainStereo(-6.0)));
    e.publish(compile(gainStereo(-12.0))); // supersedes the previous pending one
    render(e, in, 2, {32});
    EXPECT_EQ(e.stats().graphSwaps, 2u);
}

TEST(Engine, LargeHostBlocksAreSplit) {
    Engine e;
    e.publish(compile(passthrough(2), {48000.0, 32}));
    auto in = noise(2, 1000);
    const auto out = render(e, in, 2, {1000}); // 1000 > maxBlockFrames
    EXPECT_EQ(out.data, in.data);
}

TEST(Engine, ExtraOutputsAreClearedAndMissingInputsAreSilent) {
    Engine e;
    e.publish(compile(passthrough(2)));
    auto in = noise(1, 64); // host gives only 1 input
    Buffers out(4, 64);
    for (auto& c : out.data)
        for (float& v : c) v = 9.0f;
    e.process(in.in(), 1, out.out(), 4, 64);
    EXPECT_EQ(out.data[0], in.data[0]);
    for (std::uint32_t c = 1; c < 4; ++c)
        for (float v : out.data[c]) EXPECT_EQ(v, 0.0f) << c;
}

TEST(Engine, NonFiniteSamplesAreSilencedAndCounted) {
    Engine e;
    e.publish(compile(passthrough(1)));
    Buffers in(1, 32);
    in.data[0][3] = std::numeric_limits<float>::quiet_NaN();
    in.data[0][4] = std::numeric_limits<float>::infinity();
    const auto out = render(e, in, 1, {32});
    EXPECT_EQ(out.data[0][3], 0.0f);
    EXPECT_EQ(out.data[0][4], 0.0f);
    EXPECT_EQ(e.stats().nonFiniteSamples, 2u);
}

TEST(Engine, MetersReportPeaksAndResetOnRead) {
    Engine e;
    e.publish(compile(gainStereo(-6.0206)));
    Buffers in(2, 64);
    in.data[1][10] = -0.8f;
    render(e, in, 2, {64});
    const auto first = e.readTelemetry();
    EXPECT_NEAR(first.inputs[1].peak, 0.8f, 1e-6f);
    EXPECT_NEAR(first.outputs[1].peak, 0.4f, 1e-5f);
    EXPECT_EQ(e.readTelemetry().outputs[1].peak, 0.0f); // peaks are since the previous read
}

TEST(Engine, NonFiniteInputCountsAsClipWithoutPoisoningMeters) {
    Engine e;
    e.publish(compile(gainStereo(0.0)));
    Buffers in(2, 32);
    in.data[0][3] = std::numeric_limits<float>::quiet_NaN();
    render(e, in, 2, {32});
    in.data[0][3] = 0.5f;
    render(e, in, 2, {32});
    const auto t = e.readTelemetry();
    EXPECT_EQ(t.inputs[0].clips, 1u);
    EXPECT_TRUE(std::isfinite(t.inputs[0].sumSquares));
    EXPECT_NEAR(t.inputs[0].sumSquares, 0.25, 1e-6);
    EXPECT_TRUE(std::isfinite(t.nodes[0].input.sumSquares));
}

TEST(Engine, ProcessNeverAllocates) {
    Engine e;
    auto graph = compile(gainStereo(0.0));
    const auto addr = *graph->findParam("g", "gain_db");
    const auto gen = e.publish(std::move(graph));
    auto in = noise(2, 256);
    Buffers out(2, 256);
    e.process(in.in(), 2, out.out(), 2, 32); // adopt graph outside the guard
    e.setParam(gen, addr, -3.0);
    e.publish(compile(gainStereo(-6.0)));    // swap happens inside the guard
    {
        const test::AllocationGuard guard;
        for (int i = 0; i < 100; ++i) {
            e.process(in.in(), 2, out.out(), 2, 256);
        }
        EXPECT_EQ(guard.count(), 0u);
    }
    e.collectGarbage();
}

TEST(Engine, RejectsInvalidParamRequests) {
    Engine e;
    EXPECT_FALSE(e.setParam(0, {0, 0}, 1.0)); // generation 0 = never published
    EXPECT_FALSE(e.setParam(5, {0, 0}, 1.0)); // not published yet
    Buffers out(1, 32);
    e.process(nullptr, 0, out.out(), 1, 32); // no graph, nothing queued: must not crash

    auto graph = compile(gainStereo(0.0));
    const auto addr = *graph->findParam("g", "gain_db");
    const auto gen = e.publish(std::move(graph));
    EXPECT_FALSE(e.setParam(gen, addr, std::numeric_limits<double>::quiet_NaN()));
    EXPECT_FALSE(e.setParam(gen, addr, std::numeric_limits<double>::infinity()));
    EXPECT_TRUE(e.setParam(gen, addr, -6.0));
}

TEST(Engine, CompiledGraphIgnoresNonFiniteParams) {
    auto graph = compile(gainStereo(0.0));
    const auto addr = *graph->findParam("g", "gain_db");
    graph->setParam(addr, std::numeric_limits<double>::quiet_NaN());
    Engine e;
    e.publish(std::move(graph));
    Buffers ones(2, 2400);
    for (auto& c : ones.data)
        for (float& v : c) v = 1.0f;
    const auto out = render(e, ones, 2, {32});
    EXPECT_EQ(out.data[0].back(), 1.0f);
    EXPECT_EQ(e.stats().nonFiniteSamples, 0u);
}

TEST(Engine, ReportsLatencyOfPublishedGraph) {
    Engine e;
    EXPECT_EQ(e.latencySamples(), 0u);
    e.publish(compile(passthrough(2)));
    EXPECT_EQ(e.latencySamples(), 0u);
}

namespace {

// Writes the tempo it sees into its output, to check what reaches the nodes.
class TempoProbe final : public Node {
public:
    TempoProbe() {
        d_.typeId = "test.tempo";
        d_.name = "Tempo probe";
        d_.numInputs = 1;
        d_.numOutputs = 1;
    }
    const NodeDescriptor& descriptor() const noexcept override { return d_; }
    void prepare(const PrepareSpec&) override {}
    void reset() noexcept override {}
    void setParam(std::uint32_t, double) noexcept override {}
    void process(const ProcessContext& ctx, ConstAudioBus, AudioBus out) noexcept override {
        for (std::uint32_t i = 0; i < ctx.frames; ++i) out.channels[0][i] = static_cast<float>(ctx.tempoBpm);
    }

private:
    NodeDescriptor d_;
};

} // namespace

TEST(Engine, TempoComesFromTheGraphAndCanChangeLive) {
    NodeRegistry r;
    r.add("test.tempo", [](const NodeConfig&) { return std::make_unique<TempoProbe>(); });
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.tempoBpm = 90.0;
    g.nodes = {{"t", "test.tempo", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("t", 0)}, {Endpoint::node("t", 0), Endpoint::graphOutput(0)}};
    auto compiled = compileGraph(g, r, {48000.0, 32});
    ASSERT_TRUE(compiled.ok());
    Engine engine;
    engine.publish(std::move(compiled.graph));
    std::vector<float> in(32, 0.0f), out(32);
    const float* ip[1] = {in.data()};
    float* op[1] = {out.data()};
    engine.process(ip, 1, op, 1, 32);
    EXPECT_FLOAT_EQ(out[0], 90.0f);
    engine.setTempo(133.0);
    engine.process(ip, 1, op, 1, 32);
    EXPECT_FLOAT_EQ(out[31], 133.0f);
    engine.setTempo(5.0);
    EXPECT_DOUBLE_EQ(engine.tempo(), kMinTempoBpm);
}

// A plugin applies host automation on the audio thread, in the block it arrives in.
TEST(Engine, ParamsSetOnTheAudioThreadApplyToTheActiveGraphOnly) {
    Engine e;
    auto graph = compile(gainStereo(0.0));
    const auto addr = *graph->findParam("g", "gain_db");
    const auto gen = e.publish(std::move(graph));
    EXPECT_FALSE(e.setParamNow(gen, addr, -120.0)); // not adopted yet
    e.adoptChanges();
    EXPECT_TRUE(e.setParamNow(gen, addr, -120.0));
    EXPECT_FALSE(e.setParamNow(gen + 1, addr, 0.0)); // another graph
    EXPECT_FALSE(e.setParamNow(gen, ParamAddress{7, 0}, 0.0)); // no such node
    {
        test::AllocationGuard guard; // real-time: no allocation
        EXPECT_TRUE(e.setParamNow(gen, addr, -120.0));
        EXPECT_EQ(guard.count(), 0u);
    }
    Buffers ones(2, 2400);
    for (auto& c : ones.data)
        for (float& v : c) v = 1.0f;
    const auto out = render(e, ones, 2, {32});
    EXPECT_EQ(out.data[0].back(), 0.0f);
}
