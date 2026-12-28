#include "hep/control/rig_store.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

using namespace hep;
using namespace hep::control;
namespace fs = std::filesystem;

namespace {

fs::path freshDir(const char* name) {
    const auto d = fs::path(HEP_TEST_TMP_DIR) / name;
    fs::remove_all(d);
    return d;
}

GraphDesc oneGain(double db) {
    GraphDesc g;
    g.numInputs = 1;
    g.numOutputs = 1;
    g.nodes = {{"g", "hep.gain", {}, {{"gain_db", db}}}};
    g.connections = {{Endpoint::graphInput(0), Endpoint::node("g", 0)}, {Endpoint::node("g", 0), Endpoint::graphOutput(0)}};
    return g;
}

} // namespace

TEST(RigStore, SavesFindsAndReloads) {
    const auto dir = freshDir("rigs-basic");
    {
        RigStore store(dir);
        ASSERT_TRUE(store.save("  Clean — Città ", oneGain(-3.0)).ok);
        ASSERT_TRUE(store.save("Lead", oneGain(6.0)).ok);
    }
    RigStore again(dir);
    EXPECT_EQ(again.names(), (std::vector<std::string>{"Clean — Città", "Lead"}));
    const GraphDesc* clean = again.find("Clean — Città");
    ASSERT_NE(clean, nullptr);
    EXPECT_EQ(clean->name, "Clean — Città");
    EXPECT_DOUBLE_EQ(clean->nodes[0].params.at("gain_db"), -3.0);
}

TEST(RigStore, SameNameReplacesAndRemoveDeletes) {
    const auto dir = freshDir("rigs-replace");
    RigStore store(dir);
    ASSERT_TRUE(store.save("Lead", oneGain(1.0)).ok);
    ASSERT_TRUE(store.save("Lead", oneGain(2.0)).ok);
    EXPECT_EQ(store.names().size(), 1u);
    EXPECT_DOUBLE_EQ(store.find("Lead")->nodes[0].params.at("gain_db"), 2.0);
    ASSERT_TRUE(store.remove("Lead").ok);
    EXPECT_EQ(store.remove("Lead").code, "not_found");
    EXPECT_TRUE(RigStore(dir).names().empty());
}

TEST(RigStore, RefusesBadNamesAndSkipsForeignFiles) {
    const auto dir = freshDir("rigs-bad");
    RigStore store(dir);
    EXPECT_EQ(store.save("", oneGain(0)).code, "invalid_name");
    EXPECT_EQ(store.save(std::string(65, 'x'), oneGain(0)).code, "invalid_name");
    EXPECT_EQ(store.save("tab\there", oneGain(0)).code, "invalid_name");
    std::ofstream(dir / "rig-zz.json") << "{ not json";
    std::ofstream(dir / "notes.txt") << "hello";
    EXPECT_TRUE(RigStore(dir).names().empty());
}

TEST(RigStore, ListMessage) {
    const auto dir = freshDir("rigs-msg");
    RigStore store(dir);
    store.save("B", oneGain(0));
    store.save("A", oneGain(0));
    const auto doc = nlohmann::json::parse(rigsMessage(store));
    EXPECT_EQ(doc["type"], "rigs");
    EXPECT_EQ(doc["rigs"], (nlohmann::json{"A", "B"}));
}

TEST(RigStore, KeepsFarMoreRigsThanTheOldLimit) {
    const auto dir = freshDir("rigs-many");
    constexpr int kMany = 600; // the library used to stop at 512
    {
        RigStore store(dir);
        for (int i = 0; i < kMany; ++i) ASSERT_TRUE(store.save("Rig " + std::to_string(i), oneGain(0.0)).ok) << i;
    }
    EXPECT_EQ(RigStore(dir).names().size(), static_cast<std::size_t>(kMany));
    EXPECT_GE(RigStore::kMaxRigs, 10000u);
}
