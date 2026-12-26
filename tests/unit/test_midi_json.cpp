#include "hep/control/midi_json.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace hep;
using namespace hep::control;

namespace {

constexpr const char* kDoc = R"({
  "version": 1,
  "ports": [ { "port": "FCB1010", "enabled": true, "channel": 1 }, { "port": "Keys", "enabled": false } ],
  "mappings": [
    { "channel": 1, "message": "pc", "number": 11, "bank": 2, "action": "rig", "rig": "Clean" },
    { "port": "FCB1010", "channel": 1, "message": "cc", "number": 20, "action": "bypass", "node": "drive1", "mode": "toggle", "threshold": 100 },
    { "message": "cc", "number": 27, "action": "param", "node": "wah1", "param": "position", "range": [127, 0], "pickup": true },
    { "message": "note", "number": 60, "action": "tap" }
  ]
})";

} // namespace

TEST(MidiJson, ParsesEveryField) {
    const auto r = parseMidiSettings(kDoc);
    ASSERT_TRUE(r.errors.empty()) << r.errors.front().path << ": " << r.errors.front().message;
    const auto& s = *r.settings;
    ASSERT_EQ(s.ports.size(), 2u);
    EXPECT_EQ(s.ports[0].channel, 1);
    EXPECT_FALSE(s.ports[1].enabled);
    EXPECT_EQ(s.ports[1].channel, midi::kOmni);
    ASSERT_EQ(s.mappings.size(), 4u);
    EXPECT_EQ(s.mappings[0].source.type, midi::SourceType::ProgramChange);
    EXPECT_EQ(s.mappings[0].source.bank, 2);
    EXPECT_EQ(s.mappings[0].rig, "Clean");
    EXPECT_EQ(s.mappings[1].mode, midi::Mode::Toggle);
    EXPECT_EQ(s.mappings[1].threshold, 100);
    EXPECT_EQ(s.mappings[1].source.port, "FCB1010");
    EXPECT_DOUBLE_EQ(s.mappings[2].rangeLo, 127.0);
    EXPECT_TRUE(s.mappings[2].pickup);
    EXPECT_EQ(s.mappings[2].source.channel, midi::kOmni);
    EXPECT_EQ(s.mappings[3].action, midi::Action::Tap);
}

TEST(MidiJson, RoundTrips) {
    const auto first = parseMidiSettings(kDoc);
    const auto text = midiSettingsToJson(*first.settings);
    const auto second = parseMidiSettings(text);
    ASSERT_TRUE(second.errors.empty());
    EXPECT_EQ(midiSettingsToJson(*second.settings), text);
    EXPECT_EQ(text.find("\"pickup\":false"), std::string::npos) << "defaults are left out";
}

TEST(MidiJson, ReportsWhereEachErrorIs) {
    const auto r = parseMidiSettings(R"({"version":1,"mappings":[
      {"message":"cc","number":300,"action":"param","node":"a","param":"b"},
      {"message":"sysex","number":1,"action":"tap"},
      {"message":"cc","number":1,"action":"fly"},
      {"message":"cc","number":1,"action":"param","node":"a"}],
      "ports":[{"enabled":true}]})");
    EXPECT_FALSE(r.settings.has_value());
    std::vector<std::string> paths;
    for (const auto& e : r.errors) paths.push_back(e.path);
    for (const char* p : {"/mappings/0", "/mappings/1/message", "/mappings/2/action", "/mappings/3", "/ports/0/port"}) {
        EXPECT_NE(std::find(paths.begin(), paths.end(), p), paths.end()) << p;
    }
}

TEST(MidiJson, RejectsNewerFilesAndGarbage) {
    EXPECT_FALSE(parseMidiSettings(R"({"version":2})").errors.empty());
    EXPECT_FALSE(parseMidiSettings("not json").errors.empty());
    EXPECT_TRUE(parseMidiSettings("{}").errors.empty()) << "an empty document is no settings yet";
}
