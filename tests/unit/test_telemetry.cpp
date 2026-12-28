#include "hep/control/telemetry_json.hpp"
#include "hep/engine/engine.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <vector>

using namespace hep;
using json = nlohmann::json;

namespace {

GraphDesc gainGraph(double gainDb) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"g1", "hep.gain", {}, {{"gain_db", gainDb}}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g1", 0)}, {Endpoint::node("g1", 0), Endpoint::graphOutput(0)}};
    return g;
}

void run(Engine& e, float level, int blocks, std::uint32_t frames = 32) {
    std::vector<float> in(frames, level), out(frames);
    const float* ip = in.data();
    float* op = out.data();
    for (int b = 0; b < blocks; ++b) e.process(&ip, 1, &op, 1, frames);
}

} // namespace

TEST(LevelMeter, CumulatesAndCountsClips) {
    LevelMeter m;
    std::vector<float> a(10, 0.5f), b(10, 1.0f);
    const float* pa = a.data();
    const float* pb = b.data();
    m.add(&pa, 1, 10);
    auto r = m.read();
    EXPECT_FLOAT_EQ(r.peak, 0.5f);
    EXPECT_DOUBLE_EQ(r.sumSquares, 2.5);
    EXPECT_EQ(r.samples, 10u);
    EXPECT_EQ(r.clips, 0u);
    EXPECT_FLOAT_EQ(m.read().peak, 0.0f); // peak is since-last-read
    m.add(&pb, 1, 10);
    r = m.read();
    EXPECT_EQ(r.samples, 20u); // cumulative
    EXPECT_EQ(r.clips, 1u);
}

TEST(EngineTelemetry, ReportsPortsAndNodes) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    EXPECT_EQ(engine->readTelemetry().generation, 0u);
    engine->publish(compileGraph(gainGraph(-6.0206), registry, {48000.0, 32}).graph);
    run(*engine, 0.5f, 4);
    const TelemetrySnapshot s = engine->readTelemetry();
    EXPECT_EQ(s.generation, 1u);
    ASSERT_EQ(s.inputs.size(), 1u);
    ASSERT_EQ(s.nodes.size(), 1u);
    EXPECT_FLOAT_EQ(s.inputs[0].peak, 0.5f);
    EXPECT_NEAR(s.outputs[0].peak, 0.25f, 1e-3f);
    EXPECT_EQ(s.nodes[0].id, "g1");
    EXPECT_EQ(s.nodes[0].type, "hep.gain");
    EXPECT_EQ(s.nodes[0].timing.calls, 4u);
    EXPECT_NEAR(s.nodes[0].output.peak, 0.25f, 1e-3f);
    EXPECT_EQ(s.nodes[0].input.samples, 128u);
}

TEST(TelemetryAggregator, ComputesDbRmsHoldClipsAndCpu) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    engine->publish(compileGraph(gainGraph(0.0), registry, {48000.0, 32}).graph);
    control::TelemetryAggregator agg;
    const control::HostStatus host{true, 48000.0, 32, 100, 0, 12.5};

    run(*engine, 0.5f, 10);
    json t = json::parse(agg.update(engine->readTelemetry(), host, 0.0));
    EXPECT_EQ(t["type"], "telemetry");
    EXPECT_NEAR(t["inputs"][0]["peak"].get<double>(), -6.0, 0.1);
    EXPECT_NEAR(t["inputs"][0]["rms"].get<double>(), -6.0, 0.1);
    EXPECT_EQ(t["nodes"]["g1"]["cpu"]["maxUs"].is_number(), true);
    EXPECT_NEAR(t["host"]["budgetUs"].get<double>(), 666.7, 0.1);

    run(*engine, 1.0f, 2); // clip
    t = json::parse(agg.update(engine->readTelemetry(), host, 100.0));
    EXPECT_EQ(t["outputs"][0]["clips"], 2);
    EXPECT_NEAR(t["outputs"][0]["peak"].get<double>(), 0.0, 0.1);

    run(*engine, 0.1f, 2); // quiet: hold keeps the clip peak for 2 s
    t = json::parse(agg.update(engine->readTelemetry(), host, 500.0));
    EXPECT_NEAR(t["outputs"][0]["peak"].get<double>(), -20.0, 0.1);
    EXPECT_NEAR(t["outputs"][0]["hold"].get<double>(), 0.0, 0.1);
    run(*engine, 0.1f, 2);
    t = json::parse(agg.update(engine->readTelemetry(), host, 3000.0)); // hold expired, RMS window only quiet
    EXPECT_NEAR(t["outputs"][0]["hold"].get<double>(), -20.0, 0.1);
    EXPECT_NEAR(t["outputs"][0]["rms"].get<double>(), -20.0, 0.1);

    agg.resetHolds();
    t = json::parse(agg.update(engine->readTelemetry(), host, 3100.0));
    EXPECT_EQ(t["outputs"][0]["clips"], 0);
}

TEST(TelemetryAggregator, SilenceIsFloorNotInfinity) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    engine->publish(compileGraph(gainGraph(0.0), registry, {48000.0, 32}).graph);
    run(*engine, 0.0f, 3);
    control::TelemetryAggregator agg;
    const json t = json::parse(agg.update(engine->readTelemetry(), {}, 0.0));
    EXPECT_DOUBLE_EQ(t["inputs"][0]["peak"].get<double>(), -120.0);
    EXPECT_DOUBLE_EQ(t["inputs"][0]["rms"].get<double>(), -120.0);
}

TEST(TelemetryAggregator, ReportsSidechainDrivenValues) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    GraphDesc g = gainGraph(0.0);
    g.nodes[0].sidechains["gain_db"] = SidechainSpec{"g1", {0, 127, 0, 127}};
    engine->publish(compileGraph(g, registry, {48000.0, 32}).graph);
    run(*engine, 1.0f, 200);
    control::TelemetryAggregator agg;
    const json t = json::parse(agg.update(engine->readTelemetry(), {}, 0.0));
    ASSERT_TRUE(t["nodes"]["g1"].contains("mods"));
    EXPECT_NEAR(t["nodes"]["g1"]["mods"]["gain_db"].get<double>(), 24.0, 0.1);

    engine->publish(compileGraph(gainGraph(0.0), registry, {48000.0, 32}).graph);
    run(*engine, 1.0f, 2);
    const json plain = json::parse(agg.update(engine->readTelemetry(), {}, 100.0));
    EXPECT_FALSE(plain["nodes"]["g1"].contains("mods"));
}

TEST(TelemetryAggregator, ReportsTheAntiFeedbackSpectrumAndNotches) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"fb", "hep.feedback", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("fb", 0)}, {Endpoint::node("fb", 0), Endpoint::graphOutput(0)}};
    engine->publish(compileGraph(g, registry, {48000.0, 64}).graph);
    std::vector<float> in(64), out(64);
    const float* ip = in.data();
    float* op = out.data();
    for (int b = 0; b < 750; ++b) { // 1 s of a 1 kHz sine
        for (int i = 0; i < 64; ++i) in[i] = 0.25f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(b * 64 + i) / 48000.0f);
        engine->process(&ip, 1, &op, 1, 64);
    }
    control::TelemetryAggregator agg;
    const json t = json::parse(agg.update(engine->readTelemetry(), {}, 0.0));
    ASSERT_TRUE(t["nodes"]["fb"].contains("analysis"));
    const json& a = t["nodes"]["fb"]["analysis"];
    const auto bands = a["bands"].get<std::vector<double>>();
    ASSERT_EQ(bands.size(), static_cast<std::size_t>(Analysis::kBands));
    const double lo = a["lo"].get<double>(), hi = a["hi"].get<double>();
    const auto loudest = static_cast<std::size_t>(std::max_element(bands.begin(), bands.end()) - bands.begin());
    const double hz = lo * std::pow(hi / lo, static_cast<double>(loudest) / (bands.size() - 1));
    EXPECT_NEAR(std::log2(hz / 1000.0), 0.0, 0.2) << "the loudest band is the sine's";
    EXPECT_GT(bands[loudest], -50.0);
    EXPECT_TRUE(a["notches"].is_array());

    EXPECT_FALSE(json::parse(control::TelemetryAggregator{}.update([&] {
        auto e2 = std::make_unique<Engine>();
        e2->publish(compileGraph(gainGraph(0.0), registry, {48000.0, 32}).graph);
        return e2->readTelemetry();
    }(), {}, 0.0))["nodes"]["g1"].contains("analysis")) << "a node without analysis sends none";
}
