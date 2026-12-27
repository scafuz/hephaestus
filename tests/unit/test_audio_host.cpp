// Runtime audio setup over the protocol: device.list / device.select, and the
// control plane recompiling the current graph for a new rate or block size.

#include "hep/control/protocol.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace hep;
using namespace hep::control;
using json = nlohmann::json;

namespace {

GraphDesc gainGraph() {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"g1", "hep.gain", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g1", 0)},
                     {Endpoint::node("g1", 0), Endpoint::graphOutput(0)}};
    return g;
}

// Stands in for the real device layer: records requests, "reopens" the stream
// by preparing the plane like the server does.
class FakeHost final : public AudioHost {
public:
    explicit FakeHost(ControlPlane*& plane) : plane_(plane) {}
    ServerInfo info() const override { return {"live", name_, rate_, frames_}; }
    std::string setupJson() const override { return json{{"device", {{"name", name_}}}, {"sampleRate", rate_}}.dump(); }
    std::string devicesJson() override {
        return json{{"devices", json::array({{{"uid", "a"}, {"name", "A"}}, {{"uid", "b"}, {"name", "B"}}})},
                    {"current", uid_}}
            .dump();
    }
    AudioSwitch select(const AudioRequest& r) override {
        requests.push_back(r);
        if (r.device == "missing") return {false, "device_unavailable", "no device 'missing'", {}, false};
        if (r.device == "gone") { // failed, and fell back to another stream
            name_ = "Sim";
            return {false, "device_unavailable", "device 'gone' vanished", {}, true};
        }
        uid_ = r.device;
        name_ = r.device == "a" ? "A" : "B";
        rate_ = r.sampleRate > 0.0 ? r.sampleRate : 44100.0;
        frames_ = r.bufferFrames > 0 ? r.bufferFrames : frames_;
        const auto prepared = plane_->prepare({rate_, frames_});
        if (!prepared.ok) return {false, "prepare_failed", "graph does not compile", prepared.errors, true};
        return {true, {}, {}, {{Diagnostic::Severity::Warning, "/sampleRate", "running at 44100 Hz"}}, true};
    }
    std::vector<AudioRequest> requests;

private:
    ControlPlane*& plane_;
    std::string uid_ = "a";
    std::string name_ = "A";
    double rate_ = 48000.0;
    std::uint32_t frames_ = 32;
};

struct HostFixture : ::testing::Test {
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    ControlPlane* planePtr = &plane;
    FakeHost host{planePtr};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, host};

    void SetUp() override { const auto r = plane.load(gainGraph());
        ASSERT_TRUE(r.ok) << r.errors.front().message; }
    static std::vector<std::string> types(const std::vector<std::string>& messages) {
        std::vector<std::string> out;
        for (const auto& m : messages) out.push_back(json::parse(m)["type"]);
        return out;
    }
};

} // namespace

TEST_F(HostFixture, PrepareRecompilesTheCurrentGraphForTheNewRate) {
    const auto before = plane.generation();
    plane.setParam("g1", "gain_db", -6.0); // live edits survive the new stream
    const auto r = plane.prepare({96000.0, 128});
    ASSERT_TRUE(r.ok);
    EXPECT_GT(plane.generation(), before);
    EXPECT_EQ(plane.spec().sampleRate, 96000.0);
    EXPECT_EQ(plane.spec().maxBlockFrames, 128u);
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), -6.0);
}

TEST_F(HostFixture, PrepareRejectsAnInvalidSpecAndKeepsTheOldOne) {
    const auto before = plane.generation();
    EXPECT_FALSE(plane.prepare({0.0, 32}).ok);
    EXPECT_EQ(plane.generation(), before);
    EXPECT_EQ(plane.spec().sampleRate, 48000.0);
}

TEST_F(HostFixture, HelloAndSetupComeFromTheHost) {
    const auto w = handler.welcome();
    EXPECT_EQ(json::parse(w[0])["device"], "A");
    EXPECT_EQ(json::parse(w[2])["setup"]["sampleRate"], 48000.0);
}

TEST_F(HostFixture, HelloCarriesTheUnitWhenKnown) {
    EXPECT_FALSE(json::parse(handler.welcome()[0]).contains("unit"));
    handler.setUnit(R"({"unit":{"edition":"free"},"capabilities":{"localAudio":false,"maxSessions":2}})");
    const json hello = json::parse(handler.welcome()[0]);
    EXPECT_EQ(hello["unit"]["edition"], "free");
    EXPECT_EQ(hello["capabilities"]["maxSessions"], 2);
    EXPECT_EQ(hello["device"], "A"); // the audio device stays where it was
}

TEST_F(HostFixture, DeviceListRepliesWithTheHostDevices) {
    const auto out = handler.handle(R"({"type":"device.list","id":3})");
    ASSERT_EQ(out.reply.size(), 1u);
    const json a = json::parse(out.reply[0]);
    EXPECT_EQ(a["type"], "ack");
    EXPECT_EQ(a["id"], 3);
    EXPECT_EQ(a["devices"].size(), 2u);
    EXPECT_EQ(a["current"], "a");
    EXPECT_TRUE(out.broadcast.empty());
}

TEST_F(HostFixture, DeviceSelectSwitchesAndBroadcastsTheNewSetup) {
    const auto out = handler.handle(R"({"type":"device.select","id":4,"device":"b","inputDevice":"a","sampleRate":null,"bufferFrames":64})");
    ASSERT_EQ(host.requests.size(), 1u);
    EXPECT_EQ(host.requests[0].device, "b");
    EXPECT_EQ(host.requests[0].sampleRate, 0.0); // null = automatic
    EXPECT_EQ(host.requests[0].bufferFrames, 64u);
    EXPECT_EQ(host.requests[0].inputDevice, "a");
    const json a = json::parse(out.reply.at(0));
    EXPECT_EQ(a["type"], "ack");
    EXPECT_EQ(a["notes"][0]["path"], "/sampleRate");
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"hello", "setup", "graph"}));
    const json hello = json::parse(out.broadcast[0]);
    EXPECT_EQ(hello["device"], "B");
    EXPECT_EQ(hello["sampleRate"], 44100.0);
    EXPECT_EQ(plane.spec().sampleRate, 44100.0);
}

TEST_F(HostFixture, DeviceSelectReportsHostFailures) {
    const auto out = handler.handle(R"({"type":"device.select","id":5,"device":"missing"})");
    const json e = json::parse(out.reply.at(0));
    EXPECT_EQ(e["type"], "error");
    EXPECT_EQ(e["code"], "device_unavailable");
    EXPECT_TRUE(out.broadcast.empty());
}

TEST_F(HostFixture, AFailedSelectThatChangedTheStreamStillTellsEveryone) {
    const auto out = handler.handle(R"({"type":"device.select","id":6,"device":"gone"})");
    EXPECT_EQ(json::parse(out.reply.at(0))["type"], "error");
    EXPECT_EQ(types(out.broadcast), (std::vector<std::string>{"hello", "setup", "graph"}));
    EXPECT_EQ(json::parse(out.broadcast[0])["device"], "Sim");
}

TEST_F(HostFixture, DeviceSelectValidatesItsFields) {
    for (const char* bad : {R"({"type":"device.select"})", R"({"type":"device.select","device":""})",
                            R"({"type":"device.select","device":"a","sampleRate":-1})",
                            R"({"type":"device.select","device":"a","sampleRate":"fast"})",
                            R"({"type":"device.select","device":"a","bufferFrames":0.5})",
                            R"({"type":"device.select","device":"a","bufferFrames":100000})",
                            R"({"type":"device.select","device":"a","inputDevice":5})"}) {
        const json e = json::parse(handler.handle(bad).reply.at(0));
        EXPECT_EQ(e["code"], "bad_request") << bad;
    }
    EXPECT_TRUE(host.requests.empty());
}

TEST(FixedHost, ListsOnlyItselfAndRefusesToSwitch) {
    const NodeRegistry registry = NodeRegistry::withBuiltins();
    auto engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};
    const json list = json::parse(handler.handle(R"({"type":"device.list"})").reply.at(0));
    EXPECT_TRUE(list["devices"].empty());
    const json e = json::parse(handler.handle(R"({"type":"device.select","device":"x"})").reply.at(0));
    EXPECT_EQ(e["code"], "unsupported");
}
