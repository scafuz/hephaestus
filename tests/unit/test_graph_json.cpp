#include "hep/control/graph_json.hpp"
#include "hep/engine/compiled_graph.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace hep;
using namespace hep::control;

namespace {

constexpr const char* kValid = R"({
  "version": 1,
  "io": { "inputs": 1, "outputs": 2 },
  "nodes": [
    { "id": "g", "type": "hep.gain", "params": { "gain_db": -6, "mute": false } },
    { "id": "p", "type": "hep.pan", "params": { "pan": 0.25 } }
  ],
  "connections": [
    { "from": "in:0", "to": "g:0" },
    { "from": "g:0", "to": "p:0", "gainDb": -1.5 },
    { "from": "p:0", "to": "out:0" },
    { "from": "p:1", "to": "out:1" }
  ]
})";

bool hasPath(const std::vector<Diagnostic>& errors, const std::string& path) {
    for (const auto& e : errors) {
        if (e.path == path) return true;
    }
    return false;
}

} // namespace

TEST(GraphJson, ParsesValidDocument) {
    const auto r = parseGraphJson(kValid);
    ASSERT_TRUE(r.graph.has_value()) << (r.errors.empty() ? "" : r.errors.front().message);
    const GraphDesc& g = *r.graph;
    EXPECT_EQ(g.numInputs, 1u);
    EXPECT_EQ(g.numOutputs, 2u);
    ASSERT_EQ(g.nodes.size(), 2u);
    EXPECT_EQ(g.nodes[0].params.at("gain_db"), -6.0);
    EXPECT_EQ(g.nodes[0].params.at("mute"), 0.0);
    ASSERT_EQ(g.connections.size(), 4u);
    EXPECT_EQ(g.connections[0].from.kind, Endpoint::Kind::GraphInput);
    EXPECT_EQ(g.connections[1].gainDb, -1.5);
    EXPECT_EQ(g.connections[3].from.nodeId, "p");
    EXPECT_EQ(g.connections[3].from.port, 1u);

    const auto compiled = compileGraph(g, NodeRegistry::withBuiltins(), {48000.0, 32});
    EXPECT_TRUE(compiled.ok());
}

TEST(GraphJson, RoundTripsThroughSerialisation) {
    const auto first = parseGraphJson(kValid);
    ASSERT_TRUE(first.graph);
    const auto second = parseGraphJson(graphToJson(*first.graph));
    ASSERT_TRUE(second.graph);
    EXPECT_EQ(graphToJson(*first.graph), graphToJson(*second.graph));
}

TEST(GraphJson, ReportsStructuredErrors) {
    const auto r = parseGraphJson(R"({
      "version": 2,
      "io": { "inputs": -1 },
      "nodes": [ { "type": 5 } ],
      "connections": [ { "from": "in", "to": "out:x" }, { "from": "in:0", "to": "out:0", "gainDb": "loud" } ]
    })");
    EXPECT_FALSE(r.graph.has_value());
    EXPECT_TRUE(hasPath(r.errors, "/version"));
    EXPECT_TRUE(hasPath(r.errors, "/io/inputs"));
    EXPECT_TRUE(hasPath(r.errors, "/io/outputs"));
    EXPECT_TRUE(hasPath(r.errors, "/nodes/0/id"));
    EXPECT_TRUE(hasPath(r.errors, "/nodes/0/type"));
    EXPECT_TRUE(hasPath(r.errors, "/connections/0/from"));
    EXPECT_TRUE(hasPath(r.errors, "/connections/0/to"));
    EXPECT_TRUE(hasPath(r.errors, "/connections/1/gainDb"));
}

TEST(GraphJson, RejectsIntegersThatWouldTruncate) {
    const auto r = parseGraphJson(R"({ "version": 4294967297, "io": { "inputs": 4294967297, "outputs": 2 } })");
    EXPECT_FALSE(r.graph);
    EXPECT_TRUE(hasPath(r.errors, "/version"));
    EXPECT_TRUE(hasPath(r.errors, "/io/inputs"));
}

TEST(GraphJson, RejectsMalformedJson) {
    const auto r = parseGraphJson("{ not json");
    EXPECT_FALSE(r.graph);
    ASSERT_EQ(r.errors.size(), 1u);
    EXPECT_EQ(r.errors[0].path, "/");
}

TEST(GraphJson, CatalogListsEveryBuiltinWithParams) {
    const auto catalog = nlohmann::json::parse(catalogToJson(NodeRegistry::withBuiltins()));
    ASSERT_TRUE(catalog["nodeTypes"].is_array());
    bool foundGain = false;
    for (const auto& t : catalog["nodeTypes"]) {
        EXPECT_TRUE(t.contains("params"));
        if (t["type"] == "hep.gain") {
            foundGain = true;
            EXPECT_EQ(t["params"][0]["id"], "gain_db");
            EXPECT_EQ(t["params"][0]["unit"], "dB");
        }
    }
    EXPECT_TRUE(foundGain);
}

TEST(GraphJson, DiagnosticsSerialise) {
    const auto j = nlohmann::json::parse(diagnosticsToJson({{Diagnostic::Severity::Warning, "/x", "msg"}}));
    EXPECT_EQ(j[0]["severity"], "warning");
    EXPECT_EQ(j[0]["path"], "/x");
}

TEST(GraphJson, TempoIsOptionalAndRoundTrips) {
    auto plain = parseGraphJson(kValid);
    ASSERT_TRUE(plain.graph);
    EXPECT_DOUBLE_EQ(plain.graph->tempoBpm, kDefaultTempoBpm);
    EXPECT_EQ(graphToJson(*plain.graph).find("tempo"), std::string::npos); // default not written

    auto doc = nlohmann::json::parse(kValid);
    doc["tempo"] = 96.5;
    auto withTempo = parseGraphJson(doc.dump());
    ASSERT_TRUE(withTempo.graph);
    EXPECT_DOUBLE_EQ(withTempo.graph->tempoBpm, 96.5);
    EXPECT_DOUBLE_EQ(parseGraphJson(graphToJson(*withTempo.graph)).graph->tempoBpm, 96.5);

    doc["tempo"] = 500;
    const auto bad = parseGraphJson(doc.dump());
    EXPECT_FALSE(bad.graph);
    EXPECT_TRUE(hasPath(bad.errors, "/tempo"));
}

TEST(GraphJson, AssetsAreOptionalStringsAndRoundTrip) {
    const std::string ir = "sha256:" + std::string(64, 'a');
    auto doc = nlohmann::json::parse(kValid);
    EXPECT_EQ(graphToJson(*parseGraphJson(kValid).graph).find("assets"), std::string::npos); // none: not written

    doc["nodes"][0]["assets"] = {{"ir", ir}};
    const auto r = parseGraphJson(doc.dump());
    ASSERT_TRUE(r.graph);
    ASSERT_EQ(r.graph->nodes[0].assets.size(), 1u);
    EXPECT_EQ(r.graph->nodes[0].assets.at("ir"), ir);
    EXPECT_EQ(parseGraphJson(graphToJson(*r.graph)).graph->nodes[0].assets.at("ir"), ir);

    doc["nodes"][0]["assets"] = {{"ir", 5}};
    EXPECT_TRUE(hasPath(parseGraphJson(doc.dump()).errors, "/nodes/0/assets/ir"));
    doc["nodes"][0]["assets"] = "cab.wav";
    EXPECT_TRUE(hasPath(parseGraphJson(doc.dump()).errors, "/nodes/0/assets"));
}

TEST(GraphJson, CatalogDescribesAssetSlots) {
    NodeDescriptor d;
    d.typeId = "test.ir";
    d.assets = {{"ir", "IR", AssetKind::ImpulseResponse, "Cabinet impulse response"}};
    const auto j = nlohmann::json::parse(descriptorJson(d));
    ASSERT_EQ(j["assets"].size(), 1u);
    EXPECT_EQ(j["assets"][0]["id"], "ir");
    EXPECT_EQ(j["assets"][0]["kind"], "ir");
    EXPECT_EQ(j["assets"][0]["name"], "IR");
    EXPECT_EQ(j["assets"][0]["description"], "Cabinet impulse response");
}

TEST(GraphJson, CatalogTellsMainFromAuxiliaryInputs) {
    NodeDescriptor plain;
    plain.typeId = "test.fx";
    plain.numInputs = 2;
    const auto p = nlohmann::json::parse(descriptorJson(plain));
    EXPECT_EQ(p["inputRoles"], nlohmann::json::array({"main", "main"})); // unset: every input is main

    NodeDescriptor voc;
    voc.typeId = "test.voc";
    voc.numInputs = 2;
    voc.inputRoles = {PortRole::Main, PortRole::Aux};
    const auto v = nlohmann::json::parse(descriptorJson(voc));
    EXPECT_EQ(v["inputRoles"], nlohmann::json::array({"main", "aux"}));
}

TEST(GraphJson, NameIsOptionalTrimmedAndRoundTrips) {
    auto plain = parseGraphJson(kValid);
    ASSERT_TRUE(plain.graph);
    EXPECT_TRUE(plain.graph->name.empty());
    EXPECT_EQ(graphToJson(*plain.graph).find("\"name\""), std::string::npos);

    auto doc = nlohmann::json::parse(kValid);
    doc["name"] = "  Clean Sparkle  ";
    auto named = parseGraphJson(doc.dump());
    ASSERT_TRUE(named.graph);
    EXPECT_EQ(named.graph->name, "Clean Sparkle");
    EXPECT_EQ(nlohmann::json::parse(graphToJson(*named.graph))["name"], "Clean Sparkle");
}

TEST(GraphJson, RejectsABadName) {
    for (const nlohmann::json& bad : {nlohmann::json(42), nlohmann::json(std::string(kMaxGraphNameBytes + 1, 'x')),
                                      nlohmann::json("tab\there")}) {
        auto doc = nlohmann::json::parse(kValid);
        doc["name"] = bad;
        const auto r = parseGraphJson(doc.dump());
        EXPECT_FALSE(r.graph);
        EXPECT_TRUE(hasPath(r.errors, "/name"));
    }
}

TEST(GraphJson, UiObjectIsKeptUntouched) {
    auto plain = parseGraphJson(kValid);
    ASSERT_TRUE(plain.graph);
    EXPECT_TRUE(plain.graph->uiJson.empty());
    EXPECT_EQ(graphToJson(*plain.graph).find("\"ui\""), std::string::npos);

    auto doc = nlohmann::json::parse(kValid);
    doc["ui"] = {{"kind", "live"}, {"channels", {{{"name", "Kick"}, {"color", "#ff4d4d"}}}}, {"snapshots", nlohmann::json::array()}};
    auto withUi = parseGraphJson(doc.dump());
    ASSERT_TRUE(withUi.graph);
    EXPECT_EQ(nlohmann::json::parse(graphToJson(*withUi.graph))["ui"], doc["ui"]);
}

TEST(GraphJson, RejectsABadUiObject) {
    for (const nlohmann::json& bad : {nlohmann::json(42), nlohmann::json::array(),
                                      nlohmann::json{{"blob", std::string(kMaxGraphUiBytes, 'x')}}}) {
        auto doc = nlohmann::json::parse(kValid);
        doc["ui"] = bad;
        const auto r = parseGraphJson(doc.dump());
        EXPECT_FALSE(r.graph);
        EXPECT_TRUE(hasPath(r.errors, "/ui"));
    }
}
