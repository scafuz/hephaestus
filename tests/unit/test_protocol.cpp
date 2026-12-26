#include <algorithm>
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
    g.numOutputs = 2;
    g.nodes = {{"g1", "hep.gain", {}, {}}, {"p1", "hep.pan", {}, {}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g1", 0)},
                     {Endpoint::node("g1", 0), Endpoint::node("p1", 0)},
                     {Endpoint::node("p1", 0), Endpoint::graphOutput(0)},
                     {Endpoint::node("p1", 1), Endpoint::graphOutput(1)}};
    return g;
}

struct Fixture : ::testing::Test {
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};

    void SetUp() override {
        const auto r = plane.load(gainGraph());
        ASSERT_TRUE(r.ok) << r.errors.front().path << ": " << r.errors.front().message;
    }
    json only(const ProtocolHandler::Outgoing& o) {
        EXPECT_EQ(o.reply.size(), 1u);
        return json::parse(o.reply.at(0));
    }
};

} // namespace

TEST_F(Fixture, WelcomeSendsHelloCatalogSetupGraph) {
    const auto w = handler.welcome();
    ASSERT_EQ(w.size(), 6u); // hello, catalog, setup, graph, assets, presets
    const json hello = json::parse(w[0]);
    EXPECT_EQ(hello["protocol"], 1);
    EXPECT_EQ(hello["mode"], "sim");
    const json catalog = json::parse(w[1]);
    EXPECT_EQ(catalog["type"], "catalog");
    const auto& types = catalog["nodeTypes"];
    const auto it = std::find_if(types.begin(), types.end(), [](const json& t) { return t["type"] == "hep.gain"; });
    ASSERT_NE(it, types.end());
    const json& gain = *it;
    EXPECT_EQ(gain["params"][0]["taper"], "linear");
    EXPECT_EQ(gain["params"][2]["group"], "Advanced");
    EXPECT_TRUE(json::parse(w[2])["setup"].is_null());
    const json graph = json::parse(w[3]);
    EXPECT_EQ(graph["generation"], 1);
    EXPECT_EQ(graph["graph"]["nodes"].size(), 2u);
}

TEST_F(Fixture, ParamSetClampsAcksAndBroadcasts) {
    const auto out = handler.handle(R"({"type":"param.set","id":7,"node":"g1","param":"gain_db","value":99})");
    const json a = only(out);
    EXPECT_EQ(a["type"], "ack");
    EXPECT_EQ(a["id"], 7);
    EXPECT_DOUBLE_EQ(a["value"].get<double>(), 24.0);
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(out.broadcast[0])["type"], "param");
    EXPECT_DOUBLE_EQ(plane.graph().nodes[0].params.at("gain_db"), 24.0); // document follows live value
}

TEST_F(Fixture, ParamSetQuantisesBoolAndStep) {
    EXPECT_DOUBLE_EQ(only(handler.handle(R"({"type":"param.set","node":"g1","param":"mute","value":0.7})"))["value"].get<double>(), 1.0);
    EXPECT_DOUBLE_EQ(only(handler.handle(R"({"type":"param.set","node":"g1","param":"gain_db","value":-3.04})"))["value"].get<double>(), -3.0);
}

TEST_F(Fixture, NodeBypassAcksBroadcastsAndIsSaved) {
    const auto out = handler.handle(R"({"type":"node.bypass","id":3,"node":"p1","bypass":true})");
    EXPECT_EQ(only(out)["type"], "ack");
    ASSERT_EQ(out.broadcast.size(), 1u);
    const json changed = json::parse(out.broadcast[0]);
    EXPECT_EQ(changed["type"], "bypass");
    EXPECT_EQ(changed["node"], "p1");
    EXPECT_EQ(changed["bypass"], true);
    EXPECT_TRUE(plane.graph().nodes[1].bypass);
    EXPECT_EQ(only(handler.handle(R"({"type":"node.bypass","node":"zz","bypass":true})"))["code"], "unknown_node");
    EXPECT_EQ(only(handler.handle(R"({"type":"node.bypass","node":"p1","bypass":1})"))["code"], "bad_request");
}

TEST_F(Fixture, ReportsStructuredErrors) {
    auto code = [&](const char* m) { return only(handler.handle(m))["code"].get<std::string>(); };
    EXPECT_EQ(code("{nope"), "bad_request");
    EXPECT_EQ(code(R"([1,2])"), "bad_request");
    EXPECT_EQ(code(R"({"type":"warp"})"), "unknown_type");
    EXPECT_EQ(code(R"({"type":"param.set","node":"zz","param":"gain_db","value":1})"), "unknown_node");
    EXPECT_EQ(code(R"({"type":"param.set","node":"g1","param":"zz","value":1})"), "unknown_param");
    EXPECT_EQ(code(R"({"type":"param.set","node":"g1","param":"gain_db","value":"loud"})"), "bad_request");
    EXPECT_EQ(code(R"({"type":"get","what":"secrets"})"), "bad_request");
    EXPECT_EQ(only(handler.handle(R"({"type":"warp","id":"abc"})"))["id"], "abc");
}

TEST_F(Fixture, GraphLoadValidatesThenBroadcasts) {
    const auto bad = handler.handle(R"({"type":"graph.load","id":1,"graph":{"version":1,"io":{"inputs":1,"outputs":1},
        "nodes":[{"id":"x","type":"hep.nope"}],"connections":[]}})");
    const json err = only(bad);
    EXPECT_EQ(err["code"], "invalid_graph");
    EXPECT_FALSE(err["diagnostics"].empty());
    EXPECT_EQ(plane.generation(), 1u); // unchanged

    const auto good = handler.handle(R"({"type":"graph.load","id":2,"graph":{"version":1,"io":{"inputs":1,"outputs":1},
        "nodes":[],"connections":[{"from":"in:0","to":"out:0"}]}})");
    EXPECT_EQ(only(good)["generation"], 2);
    ASSERT_EQ(good.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(good.broadcast[0])["type"], "graph");
}

TEST_F(Fixture, GraphNameTravelsWithTheGraph) {
    const auto named = handler.handle(R"({"type":"graph.load","id":5,"graph":{"version":1,"name":"Clean Sparkle",
        "io":{"inputs":1,"outputs":1},"nodes":[],"connections":[{"from":"in:0","to":"out:0"}]}})");
    ASSERT_EQ(named.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(named.broadcast[0])["graph"]["name"], "Clean Sparkle");
}

TEST_F(Fixture, PingAndGet) {
    EXPECT_EQ(only(handler.handle(R"({"type":"ping","id":3})"))["type"], "pong");
    EXPECT_EQ(only(handler.handle(R"({"type":"get","what":"catalog"})"))["type"], "catalog");
    EXPECT_EQ(only(handler.handle(R"({"type":"telemetry.reset","id":4})"))["type"], "ack");
}

TEST(Origin, OnlyLocalPagesAreAllowed) {
    for (const char* ok : {"", "null", "file://", "http://localhost", "http://localhost:5173", "http://127.0.0.1:8787",
                           "https://localhost", "http://[::1]:3000"}) {
        EXPECT_TRUE(isAllowedOrigin(ok)) << ok;
    }
    for (const char* bad : {"http://evil.com", "http://localhost.evil.com", "http://127.0.0.1.evil.com",
                            "http://evil.com:80@localhost", "http://localhost/path", "http://localhost:", "ftp://localhost",
                            "http://localhost:99999x", "chrome-extension://abc"}) {
        EXPECT_FALSE(isAllowedOrigin(bad)) << bad;
    }
}

TEST(SessionToken, IsRandomHexAndCheckedExactly) {
    const std::string a = generateSessionToken();
    EXPECT_EQ(a.size(), 32u);
    EXPECT_NE(a, generateSessionToken());
    EXPECT_TRUE(uriHasToken("/?token=" + a, a));
    EXPECT_TRUE(uriHasToken("/ws?x=1&token=" + a + "&y=2", a));
    EXPECT_FALSE(uriHasToken("/", a));
    EXPECT_FALSE(uriHasToken("/?token=", a));
    EXPECT_FALSE(uriHasToken("/?token=" + a.substr(1), a));
    EXPECT_FALSE(uriHasToken("/?token=" + a + "x", a));
    EXPECT_FALSE(uriHasToken("/?xtoken=" + a, a));
    EXPECT_FALSE(uriHasToken("/?token=abc", ""));
}

TEST_F(Fixture, OversizedGraphsAreRejected) {
    std::string nodes;
    for (int i = 0; i < 321; ++i) nodes += std::string(i ? "," : "") + R"({"id":"g)" + std::to_string(i) + R"(","type":"hep.gain"})";
    const auto out = handler.handle(R"({"type":"graph.load","id":1,"graph":{"version":1,"io":{"inputs":1,"outputs":1},"nodes":[)" +
                                    nodes + R"(],"connections":[]}})");
    EXPECT_EQ(only(out)["code"], "invalid_graph");
}

TEST_F(Fixture, TempoSetClampsBroadcastsAndIsSavedWithTheGraph) {
    const auto out = handler.handle(R"({"type":"tempo.set","id":7,"bpm":140.5})");
    const json ack = only(out);
    EXPECT_EQ(ack["id"], 7);
    EXPECT_DOUBLE_EQ(ack["bpm"].get<double>(), 140.5);
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(out.broadcast[0])["type"], "tempo");
    EXPECT_DOUBLE_EQ(engine->tempo(), 140.5);
    EXPECT_DOUBLE_EQ(json::parse(handler.graphMessage())["graph"]["tempo"].get<double>(), 140.5);

    handler.handle(R"({"type":"tempo.set","bpm":1000})");
    EXPECT_DOUBLE_EQ(engine->tempo(), kMaxTempoBpm);
    const json bad = only(handler.handle(R"({"type":"tempo.set","id":8,"bpm":"fast"})"));
    EXPECT_EQ(bad["type"], "error");
}

// ---- assets (ADR-0003) -------------------------------------------------------

#include "hep/control/asset_store.hpp"
#include "hep/control/encoding.hpp"
#include "hep/offline/wav_io.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace {

std::string irBase64() {
    offline::AudioFile a;
    a.sampleRate = 48000;
    a.channels = {std::vector<float>(480, 0.0f)};
    a.channels[0][0] = 1.0f;
    const auto path = std::filesystem::path(HEP_TEST_TMP_DIR) / "protocol-ir.wav";
    offline::writeWav(path.string(), a, offline::SampleFormat::Float32);
    std::ifstream f(path, std::ios::binary);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    return base64Encode(bytes);
}

struct AssetFixture : ::testing::Test {
    std::filesystem::path dir = [] {
        const auto d = std::filesystem::path(HEP_TEST_TMP_DIR) / "protocol-assets";
        std::filesystem::remove_all(d);
        return d;
    }();
    AssetStore store{dir};
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}, &store};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};

    json only(const ProtocolHandler::Outgoing& o) {
        EXPECT_EQ(o.reply.size(), 1u);
        return json::parse(o.reply.at(0));
    }
    json import(const std::string& name, const std::string& data) {
        return only(handler.handle(json{{"type", "asset.import"}, {"id", 7}, {"name", name}, {"data", data}}.dump()));
    }
};

} // namespace

TEST(Encoding, Base64RoundTrips) {
    const std::vector<std::uint8_t> bytes = {0, 1, 2, 250, 251, 252, 253, 254, 255, 'x'};
    for (std::size_t n = 0; n <= bytes.size(); ++n) {
        const std::vector<std::uint8_t> part(bytes.begin(), bytes.begin() + static_cast<long>(n));
        EXPECT_EQ(base64Decode(base64Encode(part)), part) << n;
    }
}

TEST_F(AssetFixture, WelcomeListsAssets) {
    const auto w = handler.welcome();
    ASSERT_EQ(w.size(), 6u); // … assets, presets
    const json assets = json::parse(w[4]);
    EXPECT_EQ(assets["type"], "assets");
    EXPECT_TRUE(assets["assets"].empty());
    EXPECT_EQ(only(handler.handle(R"({"type":"get","what":"assets"})"))["type"], "assets");
    EXPECT_EQ(only(handler.handle(R"({"type":"asset.list","id":1})"))["type"], "assets");
}

TEST_F(AssetFixture, ImportStoresAcksAndBroadcastsTheList) {
    const auto out = handler.handle(json{{"type", "asset.import"}, {"id", 7}, {"name", "cab.wav"}, {"data", irBase64()}}.dump());
    const json ack = only(out);
    EXPECT_EQ(ack["type"], "ack");
    EXPECT_EQ(ack["asset"]["kind"], "ir");
    EXPECT_EQ(ack["asset"]["name"], "cab.wav");
    EXPECT_TRUE(isValidAssetId(ack["asset"]["id"].get<std::string>()));
    EXPECT_FALSE(ack["existed"].get<bool>());
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_EQ(json::parse(out.broadcast[0])["assets"].size(), 1u);
    EXPECT_TRUE(import("again.wav", irBase64())["existed"].get<bool>());
}

TEST_F(AssetFixture, ImportErrorsHaveCodes) {
    EXPECT_EQ(import("cab.wav", "%%%")["code"], "bad_request");
    EXPECT_EQ(import("cab.wav", base64Encode(std::vector<std::uint8_t>{1, 2, 3}))["code"], "invalid_asset");
    EXPECT_EQ(only(handler.handle(R"({"type":"asset.import","id":1,"data":"AAAA"})"))["code"], "bad_request"); // no name
}

TEST_F(AssetFixture, GraphsCiteAssetsThroughTheStore) {
    const std::string id = import("cab.wav", irBase64())["asset"]["id"];
    const json load = {{"type", "graph.load"}, {"id", 3},
                       {"graph", {{"version", 1}, {"io", {{"inputs", 1}, {"outputs", 1}}},
                                  {"nodes", {{{"id", "g"}, {"type", "hep.gain"}, {"assets", {{"ir", id}}}}}},
                                  {"connections", {{{"from", "in:0"}, {"to", "g:0"}}, {{"from", "g:0"}, {"to", "out:0"}}}}}}};
    const json err = only(handler.handle(load.dump()));
    EXPECT_EQ(err["code"], "invalid_graph");
    EXPECT_EQ(err["diagnostics"][0]["path"], "/nodes/0/assets/ir"); // the gain has no IR slot
}

TEST_F(Fixture, ImportWithoutAStoreIsUnsupported) {
    EXPECT_EQ(only(handler.handle(R"({"type":"asset.import","id":1,"name":"a.wav","data":"AAAA"})"))["code"], "unsupported");
    EXPECT_TRUE(json::parse(handler.welcome().at(4))["assets"].empty());
}

TEST_F(Fixture, DeepOrHugeMessagesAreRefusedWithoutParsing) {
    const std::string deep = R"({"type":"ping","x":)" + std::string(5000, '[') + std::string(5000, ']') + "}";
    EXPECT_EQ(only(handler.handle(deep))["code"], "bad_request");
    std::string many = R"({"type":"ping","x":[0)";
    for (int i = 0; i < 1100000; ++i) many += ",0"; // over the 1 000 000 values a message may hold
    many += "]}";
    EXPECT_EQ(only(handler.handle(many))["code"], "bad_request");
    const std::string big = R"({"type":"ping","pad":")" + std::string(2 << 20, 'a') + R"("})";
    EXPECT_EQ(only(handler.handle(big))["code"], "too_large");
}

TEST_F(AssetFixture, ImportFilesIntoACategoryAndListsTheTree) {
    const auto ack = only(handler.handle(json{{"type", "asset.import"}, {"id", 1}, {"name", "cab.wav"}, {"data", irBase64()},
                                              {"category", "cabinets/guitar/4x12"}, {"collection", "Pack"}}.dump()));
    ASSERT_EQ(ack["type"], "ack") << ack.dump();
    EXPECT_EQ(ack["asset"]["category"], "cabinets/guitar/4x12");
    const json assets = json::parse(handler.welcome().at(4));
    EXPECT_EQ(assets["categories"]["ir"][0], "cabinets");
    EXPECT_EQ(assets["assets"][0]["collection"], "Pack");
    EXPECT_EQ(only(handler.handle(json{{"type", "asset.import"}, {"id", 2}, {"name", "cab.wav"}, {"data", irBase64()},
                                       {"category", 5}}.dump()))["code"], "bad_request");
}

TEST_F(AssetFixture, UpdateRenamesAndMovesThenBroadcasts) {
    const std::string id = import("cab.wav", irBase64())["asset"]["id"];
    const auto out = handler.handle(json{{"type", "asset.update"}, {"id", 4}, {"asset", id}, {"name", "Greenback"},
                                         {"category", "cabinets/guitar/2x12"}}.dump());
    const json ack = only(out);
    ASSERT_EQ(ack["type"], "ack") << ack.dump();
    EXPECT_EQ(ack["asset"]["name"], "Greenback");
    EXPECT_EQ(ack["asset"]["category"], "cabinets/guitar/2x12");
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_EQ(only(handler.handle(json{{"type", "asset.update"}, {"id", 5}, {"asset", id}, {"category", "x"}}.dump()))["code"],
              "invalid_category");
    EXPECT_EQ(only(handler.handle(json{{"type", "asset.update"}, {"id", 6}, {"asset", "nope"}}.dump()))["code"], "not_found");
}

TEST_F(AssetFixture, RemoveRefusesAFileTheGraphUses) {
    const std::string id = import("cab.wav", irBase64())["asset"]["id"];
    const json load = {{"type", "graph.load"}, {"id", 3},
                       {"graph", {{"version", 1}, {"io", {{"inputs", 1}, {"outputs", 1}}},
                                  {"nodes", {{{"id", "cab"}, {"type", "hep.ir"}, {"assets", {{"ir", id}}}}}},
                                  {"connections", {{{"from", "in:0"}, {"to", "cab:0"}}, {{"from", "cab:0"}, {"to", "out:0"}}}}}}};
    ASSERT_EQ(only(handler.handle(load.dump()))["type"], "ack");
    const json refused = only(handler.handle(json{{"type", "asset.remove"}, {"id", 7}, {"asset", id}}.dump()));
    EXPECT_EQ(refused["code"], "in_use");
    const json empty = {{"type", "graph.load"}, {"id", 8},
                        {"graph", {{"version", 1}, {"io", {{"inputs", 1}, {"outputs", 1}}}, {"nodes", json::array()},
                                   {"connections", {{{"from", "in:0"}, {"to", "out:0"}}}}}}};
    ASSERT_EQ(only(handler.handle(empty.dump()))["type"], "ack");
    const auto out = handler.handle(json{{"type", "asset.remove"}, {"id", 9}, {"asset", id}}.dump());
    EXPECT_EQ(only(out)["type"], "ack");
    ASSERT_EQ(out.broadcast.size(), 1u);
    EXPECT_TRUE(json::parse(out.broadcast[0])["assets"].empty());
}

TEST_F(AssetFixture, ImportKeepsTheOriginAndListsTheNamTree) {
    const json origin = {{"source", "tone3000"}, {"creator", "Someone"}, {"license", "cc-by"}, {"url", "https://www.tone3000.com/tones/x-1"}};
    const auto ack = only(handler.handle(json{{"type", "asset.import"}, {"id", 1}, {"name", "cab.wav"}, {"data", irBase64()},
                                              {"origin", origin}}.dump()));
    ASSERT_EQ(ack["type"], "ack") << ack.dump();
    EXPECT_EQ(ack["asset"]["origin"]["creator"], "Someone");
    EXPECT_EQ(json::parse(handler.welcome().at(4))["categories"]["nam"][0], "amps");
    EXPECT_EQ(only(handler.handle(json{{"type", "asset.import"}, {"id", 2}, {"name", "cab.wav"}, {"data", irBase64()},
                                       {"origin", {{"creator", 5}}}}.dump()))["code"], "bad_request");
}

TEST(Origin, TheDesktopAppPageIsAllowedExactly) {
    EXPECT_TRUE(isAllowedOrigin(kAppOriginMac));
    EXPECT_TRUE(isAllowedOrigin(kAppOriginWindows));
    for (const char* bad : {"hephaestus://evil", "hephaestus://app.evil", "https://hephaestus.localhost.evil.com",
                            "https://evil.localhost", "choc://choc.choc"}) {
        EXPECT_FALSE(isAllowedOrigin(bad)) << bad;
    }
}

TEST_F(Fixture, ParamBatchAppliesEveryValueAndBroadcastsOnce) {
    const auto out = handler.handle(R"({"type":"param.batch","id":3,"params":[
        {"node":"g1","param":"gain_db","value":-6.04},
        {"node":"p1","param":"pan","value":-0.4},
        {"node":"nope","param":"gain_db","value":1}]})");
    const json a = only(out);
    EXPECT_EQ(a["type"], "ack");
    EXPECT_EQ(a["applied"], 2);
    ASSERT_EQ(a["errors"].size(), 1u);
    EXPECT_EQ(a["errors"][0]["code"], "unknown_node");
    EXPECT_EQ(a["errors"][0]["index"], 2);
    ASSERT_EQ(out.broadcast.size(), 1u);
    const json b = json::parse(out.broadcast[0]);
    EXPECT_EQ(b["type"], "params");
    ASSERT_EQ(b["params"].size(), 2u);
    EXPECT_DOUBLE_EQ(b["params"][0]["value"].get<double>(), -6.0);
    EXPECT_DOUBLE_EQ(plane.graph().nodes[1].params.at("pan"), -0.4);
}

TEST_F(Fixture, ParamBatchRejectsABadShape) {
    for (const char* bad : {R"({"type":"param.batch"})", R"({"type":"param.batch","params":{}})",
                            R"({"type":"param.batch","params":[{"node":"g1","param":"gain_db"}]})"}) {
        const json e = only(handler.handle(bad));
        EXPECT_EQ(e["type"], "error") << bad;
        EXPECT_EQ(e["code"], "bad_request") << bad;
    }
    json big = {{"type", "param.batch"}, {"params", json::array()}};
    for (std::size_t i = 0; i <= kMaxParamBatch; ++i) big["params"].push_back({{"node", "g1"}, {"param", "gain_db"}, {"value", 0}});
    EXPECT_EQ(only(handler.handle(big.dump()))["code"], "bad_request");
}

TEST_F(Fixture, GraphUiIsStoredWithoutRecompiling) {
    const auto generation = plane.generation();
    const auto out = handler.handle(R"({"type":"graph.ui","id":1,"ui":{"kind":"live","snapshots":[{"name":"Intro"}]}})");
    EXPECT_EQ(only(out)["type"], "ack");
    EXPECT_EQ(plane.generation(), generation);
    ASSERT_EQ(out.broadcast.size(), 1u);
    const json b = json::parse(out.broadcast[0]);
    EXPECT_EQ(b["type"], "ui");
    EXPECT_EQ(b["ui"]["snapshots"][0]["name"], "Intro");
    EXPECT_EQ(json::parse(plane.graph().uiJson)["kind"], "live");
    EXPECT_EQ(only(handler.handle(R"({"type":"graph.ui","ui":3})"))["code"], "bad_request");
}
