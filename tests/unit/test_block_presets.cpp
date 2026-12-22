// User block presets: the store on disk and the preset.* protocol messages.
#include "hep/control/block_presets.hpp"
#include "hep/control/protocol.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

using namespace hep;
using namespace hep::control;
using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

fs::path freshDir(const char* name) {
    const auto d = fs::path(HEP_TEST_TMP_DIR) / name;
    fs::remove_all(d);
    return d;
}

BlockPreset preset(std::string name, std::map<std::string, double> params, std::map<std::string, std::string> assets = {}) {
    return {std::move(name), std::move(params), std::move(assets)};
}

} // namespace

TEST(BlockPresetStore, SavesListsAndReloadsFromDisk) {
    const auto dir = freshDir("block-presets-roundtrip");
    {
        BlockPresetStore store(dir);
        EXPECT_TRUE(store.all().empty());
        ASSERT_TRUE(store.save("hep.delay", preset("My Slap", {{"time_ms", 110.0}, {"mix", 30.0}})).ok);
        ASSERT_TRUE(store.save("hep.delay", preset("Lead", {{"time_ms", 450.0}})).ok);
        ASSERT_TRUE(store.save("hep.ir", preset("Hall 30", {{"mix", 30.0}}, {{"ir", "sha256:" + std::string(64, 'a')}})).ok);
    }
    BlockPresetStore again(dir);
    ASSERT_EQ(again.all().size(), 2u);
    const auto& delays = again.all().at("hep.delay");
    ASSERT_EQ(delays.size(), 2u);
    EXPECT_EQ(delays[0].name, "Lead"); // sorted by name
    EXPECT_EQ(delays[1].params.at("time_ms"), 110.0);
    EXPECT_EQ(again.all().at("hep.ir")[0].assets.at("ir"), "sha256:" + std::string(64, 'a'));
}

TEST(BlockPresetStore, SavingTheSameNameReplacesItAndRemoveDeletes) {
    const auto dir = freshDir("block-presets-replace");
    BlockPresetStore store(dir);
    ASSERT_TRUE(store.save("hep.comp", preset("Squash", {{"ratio", 4.0}})).ok);
    ASSERT_TRUE(store.save("hep.comp", preset("Squash", {{"ratio", 8.0}})).ok);
    ASSERT_EQ(store.all().at("hep.comp").size(), 1u);
    EXPECT_EQ(store.all().at("hep.comp")[0].params.at("ratio"), 8.0);
    EXPECT_EQ(store.remove("hep.comp", "Nope").code, "not_found");
    EXPECT_TRUE(store.remove("hep.comp", "Squash").ok);
    EXPECT_EQ(store.all().count("hep.comp"), 0u);
    EXPECT_TRUE(BlockPresetStore(dir).all().empty()); // the removal reached the disk
}

TEST(BlockPresetStore, RefusesBadNamesTypesAndValues) {
    BlockPresetStore store(freshDir("block-presets-invalid"));
    EXPECT_EQ(store.save("hep.delay", preset("", {})).code, "invalid_name");
    EXPECT_EQ(store.save("hep.delay", preset("   ", {})).code, "invalid_name");
    EXPECT_EQ(store.save("hep.delay", preset(std::string(65, 'x'), {})).code, "invalid_name");
    EXPECT_EQ(store.save("hep.delay", preset("tab\there", {})).code, "invalid_name");
    EXPECT_EQ(store.save("../evil", preset("x", {})).code, "invalid_type");
    EXPECT_EQ(store.save("hep.delay", preset("x", {{"mix", std::nan("")}})).code, "invalid_value");
    EXPECT_TRUE(store.all().empty());
    EXPECT_TRUE(store.save("hep.delay", preset("  Trimmed  ", {})).ok);
    EXPECT_EQ(store.all().at("hep.delay")[0].name, "Trimmed");
}

TEST(BlockPresetStore, SkipsUnreadableFiles) {
    const auto dir = freshDir("block-presets-corrupt");
    fs::create_directories(dir);
    std::ofstream(dir / "hep.delay.json") << "{ not json";
    std::ofstream(dir / "hep.comp.json") << R"({"version":1,"type":"hep.comp","presets":[{"name":"Ok","params":{"ratio":4}}]})";
    BlockPresetStore store(dir);
    EXPECT_EQ(store.all().count("hep.delay"), 0u);
    EXPECT_EQ(store.all().at("hep.comp").size(), 1u);
}

namespace {

struct PresetFixture : ::testing::Test {
    BlockPresetStore presets{freshDir("protocol-presets")};
    NodeRegistry registry = NodeRegistry::withBuiltins();
    std::unique_ptr<Engine> engine = std::make_unique<Engine>();
    ControlPlane plane{*engine, registry, {48000.0, 32}};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null", &presets};

    json send(const json& msg) {
        const auto out = handler.handle(msg.dump());
        EXPECT_EQ(out.reply.size(), 1u);
        last = out;
        return json::parse(out.reply.at(0));
    }
    ProtocolHandler::Outgoing last;
};

} // namespace

TEST_F(PresetFixture, WelcomeListsPresets) {
    const auto w = handler.welcome();
    ASSERT_EQ(w.size(), 6u);
    const json p = json::parse(w[5]);
    EXPECT_EQ(p["type"], "presets");
    EXPECT_TRUE(p["presets"].is_object());
}

TEST_F(PresetFixture, SaveAcksAndBroadcastsTheList) {
    const json ack = send({{"type", "preset.save"}, {"id", 3}, {"nodeType", "hep.delay"}, {"name", "Slap"},
                           {"params", {{"time_ms", 110}, {"model", 1}}}});
    EXPECT_EQ(ack["type"], "ack");
    ASSERT_EQ(last.broadcast.size(), 1u);
    const json list = json::parse(last.broadcast[0]);
    EXPECT_EQ(list["type"], "presets");
    EXPECT_EQ(list["presets"]["hep.delay"][0]["name"], "Slap");
    EXPECT_EQ(list["presets"]["hep.delay"][0]["params"]["time_ms"], 110.0);
    EXPECT_EQ(send({{"type", "get"}, {"what", "presets"}})["presets"]["hep.delay"].size(), 1u);
}

TEST_F(PresetFixture, SaveChecksTypeParamsAndAssetSlots) {
    EXPECT_EQ(send({{"type", "preset.save"}, {"nodeType", "hep.nope"}, {"name", "x"}, {"params", json::object()}})["code"], "unknown_type");
    EXPECT_EQ(send({{"type", "preset.save"}, {"nodeType", "hep.delay"}, {"name", "x"}, {"params", {{"bogus", 1}}}})["code"],
              "unknown_param");
    EXPECT_EQ(send({{"type", "preset.save"}, {"nodeType", "hep.delay"}, {"name", "x"}, {"params", {{"mix", "a"}}}})["code"],
              "bad_request");
    EXPECT_EQ(send({{"type", "preset.save"}, {"nodeType", "hep.delay"}, {"name", "x"}, {"params", json::object()},
                    {"assets", {{"ir", "sha256:" + std::string(64, 'a')}}}})["code"],
              "invalid_value"); // the delay has no asset slot
    EXPECT_EQ(send({{"type", "preset.save"}, {"nodeType", "hep.delay"}, {"name", ""}, {"params", json::object()}})["code"],
              "invalid_name");
    EXPECT_TRUE(presets.all().empty());
}

TEST_F(PresetFixture, RemoveDeletesOrReportsNotFound) {
    send({{"type", "preset.save"}, {"nodeType", "hep.comp"}, {"name", "Squash"}, {"params", {{"ratio", 8}}}});
    EXPECT_EQ(send({{"type", "preset.remove"}, {"nodeType", "hep.comp"}, {"name", "Nope"}})["code"], "not_found");
    EXPECT_EQ(send({{"type", "preset.remove"}, {"nodeType", "hep.comp"}, {"name", "Squash"}})["type"], "ack");
    ASSERT_EQ(last.broadcast.size(), 1u);
    EXPECT_TRUE(json::parse(last.broadcast[0])["presets"].empty());
}

TEST(PresetProtocol, WithoutAStoreSavingIsUnsupported) {
    NodeRegistry registry = NodeRegistry::withBuiltins();
    Engine engine;
    ControlPlane plane{engine, registry, {48000.0, 32}};
    TelemetryAggregator telemetry;
    ProtocolHandler handler{plane, registry, telemetry, {"sim", "", 48000.0, 32}, "null"};
    const auto out = handler.handle(json{{"type", "preset.save"}, {"nodeType", "hep.comp"}, {"name", "x"}, {"params", json::object()}}.dump());
    EXPECT_EQ(json::parse(out.reply.at(0))["code"], "unsupported");
    EXPECT_TRUE(json::parse(handler.welcome().back())["presets"].empty());
}
