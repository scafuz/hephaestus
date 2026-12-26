// MIDI mappings (spec §7.2/§7.3): absolute and inverted ranges, toggles,
// bypass, macros, bank select + program change, pickup, port/channel filters,
// tap tempo.

#include "hep/midi/mapper.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <string>

using namespace hep;
using namespace hep::midi;

namespace {

// A tiny fake graph: wah.position 0..1, delay.mix 0..1, drive on/off,
// amp.channel enum of 3, delay.time 10..2000 ms (log).
struct FakeGraph {
    std::map<std::string, ParamDescriptor> params{
        {"wah.position", continuousParam("position", "Position", "", 0.0, 1.0, 0.5, 5.0)},
        {"delay.mix", continuousParam("mix", "Mix", "", 0.0, 1.0, 0.3, 5.0)},
        {"delay.time", continuousParam("time", "Time", "ms", 10.0, 2000.0, 400.0, 0.0).withTaper(ParamTaper::Logarithmic)},
        {"amp.channel", enumParam("channel", "Channel", {"Clean", "Crunch", "Lead"}, 0)},
    };
    std::map<std::string, double> values{{"wah.position", 0.5}, {"delay.mix", 0.3}, {"delay.time", 400.0}, {"amp.channel", 0.0}};
    std::map<std::string, bool> bypassed{{"drive", false}};

    GraphLookup lookup() {
        return {[this](const std::string& n, const std::string& p) -> const ParamDescriptor* {
                    const auto it = params.find(n + "." + p);
                    return it != params.end() ? &it->second : nullptr;
                },
                [this](const std::string& n, const std::string& p) { return values[n + "." + p]; },
                [this](const std::string& n) { return bypassed[n]; }};
    }
    // Applies the commands like the control plane would.
    void apply(const std::vector<Command>& commands) {
        for (const auto& c : commands) {
            if (c.action == Action::Param) values[c.node + "." + c.param] = c.value;
            if (c.action == Action::Bypass) bypassed[c.node] = c.bypass;
        }
    }
};

Mapping ccParam(int cc, std::string node, std::string param, double lo = 0.0, double hi = 127.0) {
    Mapping m;
    m.source = {"", kOmni, SourceType::ControlChange, cc, kAnyBank};
    m.action = Action::Param;
    m.node = std::move(node);
    m.param = std::move(param);
    m.rangeLo = lo;
    m.rangeHi = hi;
    return m;
}

Mapping ccBypass(int cc, std::string node, Mode mode) {
    Mapping m;
    m.source = {"", 1, SourceType::ControlChange, cc, kAnyBank};
    m.action = Action::Bypass;
    m.node = std::move(node);
    m.mode = mode;
    return m;
}

struct Rig {
    FakeGraph graph;
    Mapper mapper;
    std::vector<Command> send(const Message& m, const std::string& port = "FCB1010", double t = 0.0) {
        auto out = mapper.handle(port, m, t, graph.lookup());
        graph.apply(out);
        return out;
    }
};

} // namespace

TEST(MidiMapper, AbsoluteCcCoversTheRangeAndCanBeInverted) {
    Rig r{{}, Mapper({{}, {ccParam(27, "wah", "position"), ccParam(28, "delay", "mix", 127.0, 0.0)}})};
    r.send(Message::cc(0, 27, 0));
    EXPECT_DOUBLE_EQ(r.graph.values["wah.position"], 0.0);
    r.send(Message::cc(0, 27, 127));
    EXPECT_DOUBLE_EQ(r.graph.values["wah.position"], 1.0);
    r.send(Message::cc(0, 28, 0));
    EXPECT_DOUBLE_EQ(r.graph.values["delay.mix"], 1.0) << "inverted";
}

TEST(MidiMapper, PartialRangeFollowsTheKnobTaper) {
    // Delay time on a log knob: CC 64 lands near the geometric middle, not the arithmetic one.
    Rig r{{}, Mapper({{}, {ccParam(30, "delay", "time")}})};
    r.send(Message::cc(0, 30, 64));
    EXPECT_NEAR(r.graph.values["delay.time"], std::sqrt(10.0 * 2000.0), 15.0);
}

TEST(MidiMapper, OneControllerDrivesSeveralTargets) {
    Rig r{{}, Mapper({{}, {ccParam(11, "wah", "position"), ccParam(11, "delay", "mix", 0.0, 76.2)}})};
    const auto out = r.send(Message::cc(0, 11, 127));
    EXPECT_EQ(out.size(), 2u);
    EXPECT_NEAR(r.graph.values["delay.mix"], 0.6, 1e-9);
}

TEST(MidiMapper, ToggleFlipsTheBypassOnEveryPressOnly) {
    Rig r{{}, Mapper({{}, {ccBypass(20, "drive", Mode::Toggle)}})};
    r.send(Message::cc(0, 20, 127));
    EXPECT_TRUE(r.graph.bypassed["drive"]);
    EXPECT_TRUE(r.send(Message::cc(0, 20, 127)).empty()) << "still held: no new press";
    r.send(Message::cc(0, 20, 0));
    r.send(Message::cc(0, 20, 127));
    EXPECT_FALSE(r.graph.bypassed["drive"]);
}

TEST(MidiMapper, AbsoluteSwitchRunsTheBlockWhilePressed) {
    Rig r{{}, Mapper({{}, {ccBypass(21, "drive", Mode::Absolute)}})};
    r.send(Message::cc(0, 21, 0));
    EXPECT_TRUE(r.graph.bypassed["drive"]);
    r.send(Message::cc(0, 21, 100));
    EXPECT_FALSE(r.graph.bypassed["drive"]);
    EXPECT_TRUE(r.send(Message::cc(0, 21, 120)).empty()) << "no command when nothing changes";
}

TEST(MidiMapper, ToggleOnAnEnumGoesBetweenTheRangeEnds) {
    Mapping m = ccParam(22, "amp", "channel", 0.0, 127.0);
    m.mode = Mode::Toggle;
    Rig r{{}, Mapper({{}, {m}})};
    r.send(Message::cc(0, 22, 127));
    EXPECT_DOUBLE_EQ(r.graph.values["amp.channel"], 2.0);
    r.send(Message::cc(0, 22, 0));
    r.send(Message::cc(0, 22, 127));
    EXPECT_DOUBLE_EQ(r.graph.values["amp.channel"], 0.0);
}

TEST(MidiMapper, ProgramChangeLoadsARigWithItsBank) {
    Mapping any;
    any.source = {"", kOmni, SourceType::ProgramChange, 11, kAnyBank};
    any.action = Action::Rig;
    any.rig = "Clean";
    Mapping bank2 = any;
    bank2.source.number = 12;
    bank2.source.bank = 2;
    bank2.rig = "Lead";
    Rig r{{}, Mapper({{}, {any, bank2}})};
    auto out = r.send(Message::program(0, 11));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].rig, "Clean");
    EXPECT_TRUE(r.send(Message::program(0, 12)).empty()) << "bank 0 selected";
    r.send(Message::cc(0, 0, 0));
    r.send(Message::cc(0, 32, 2));
    out = r.send(Message::program(0, 12));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].rig, "Lead");
    EXPECT_TRUE(r.send(Message::program(1, 12)).empty()) << "banks are per channel";
}

TEST(MidiMapper, PickupWaitsUntilTheControllerMeetsTheValue) {
    Mapping m = ccParam(7, "delay", "mix");
    m.pickup = true;
    Rig r{{}, Mapper({{}, {m}})}; // mix is 0.3 → controller ≈ 38
    EXPECT_TRUE(r.send(Message::cc(0, 7, 120)).empty()) << "a jump from 0.3 to 0.94 is ignored";
    EXPECT_TRUE(r.send(Message::cc(0, 7, 90)).empty());
    EXPECT_FALSE(r.send(Message::cc(0, 7, 30)).empty()) << "crossed the value: caught";
    EXPECT_FALSE(r.send(Message::cc(0, 7, 100)).empty()) << "then it follows";
    r.mapper.graphChanged();
    r.graph.values["delay.mix"] = 0.0;
    EXPECT_TRUE(r.send(Message::cc(0, 7, 101)).empty()) << "a new rig: catch it again";
}

TEST(MidiMapper, PortAndChannelFiltersComeFirst) {
    MidiSettings s{{{"Keys", false, kOmni}, {"FCB1010", true, 1}}, {ccParam(27, "wah", "position")}};
    Rig r{{}, Mapper(s)};
    EXPECT_TRUE(r.send(Message::cc(0, 27, 0), "Keys").empty()) << "disabled port";
    EXPECT_TRUE(r.send(Message::cc(3, 27, 0), "FCB1010").empty()) << "the port listens to channel 1 only";
    EXPECT_FALSE(r.send(Message::cc(0, 27, 0), "FCB1010").empty());
    EXPECT_FALSE(r.send(Message::cc(5, 27, 9), "Other").empty()) << "unlisted port: on, omni";
}

TEST(MidiMapper, MappingsCanNameAPortAndAChannel) {
    Mapping m = ccParam(27, "wah", "position");
    m.source.port = "FCB1010";
    m.source.channel = 2;
    Rig r{{}, Mapper({{}, {m}})};
    EXPECT_TRUE(r.send(Message::cc(1, 27, 0), "Other").empty());
    EXPECT_TRUE(r.send(Message::cc(0, 27, 0), "FCB1010").empty());
    EXPECT_FALSE(r.send(Message::cc(1, 27, 0), "FCB1010").empty());
}

TEST(MidiMapper, TargetsMissingFromTheRigAreSkipped) {
    Rig r{{}, Mapper({{}, {ccParam(1, "chorus", "rate")}})};
    EXPECT_TRUE(r.send(Message::cc(0, 1, 64)).empty());
}

TEST(MidiMapper, TapTempoFromAFootswitch) {
    Mapping tap;
    tap.source = {"", kOmni, SourceType::ControlChange, 64, kAnyBank};
    tap.action = Action::Tap;
    Rig r{{}, Mapper({{}, {tap}})};
    EXPECT_TRUE(r.send(Message::cc(0, 64, 127), "p", 10.0).empty()) << "one tap is no tempo";
    r.send(Message::cc(0, 64, 0), "p", 10.1);
    const auto out = r.send(Message::cc(0, 64, 127), "p", 10.5);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_NEAR(out[0].value, 120.0, 1e-9);
}

TEST(MidiMapper, NotesPressAndRelease) {
    Mapping m;
    m.source = {"", kOmni, SourceType::Note, 60, kAnyBank};
    m.action = Action::Bypass;
    m.node = "drive";
    Rig r{{}, Mapper({{}, {m}})};
    r.send(Message::noteOn(0, 60, 90));
    EXPECT_FALSE(r.graph.bypassed["drive"]);
    r.send(Message::noteOff(0, 60));
    EXPECT_TRUE(r.graph.bypassed["drive"]);
}

TEST(MidiMapper, ChecksAndLearn) {
    Mapping bad = ccParam(200, "wah", "position");
    EXPECT_FALSE(checkMapping(bad).empty());
    EXPECT_FALSE(checkMapping(ccParam(1, "wah", "")).empty());
    Mapping banked = ccParam(1, "wah", "position");
    banked.source.bank = 3;
    EXPECT_FALSE(checkMapping(banked).empty()) << "bank only on program changes";
    EXPECT_TRUE(checkMapping(ccParam(1, "wah", "position")).empty());

    Source s;
    ASSERT_TRUE(learnSource("FCB1010", Message::cc(2, 27, 99), s));
    EXPECT_EQ(s.channel, 3);
    EXPECT_EQ(s.number, 27);
    EXPECT_EQ(s.type, SourceType::ControlChange);
    EXPECT_FALSE(learnSource("x", Message::noteOff(0, 1), s));
}

TEST(MidiMapper, ControllerForInvertsValueFor) {
    const auto p = continuousParam("time", "Time", "ms", 10.0, 2000.0, 400.0, 0.0).withTaper(ParamTaper::Logarithmic);
    const Mapping m = ccParam(1, "d", "time");
    for (int c : {0, 1, 63, 64, 126, 127}) EXPECT_EQ(controllerFor(p, m, valueFor(p, m, c)), c);
}

TEST(MidiMapper, SnapshotActionsFireOnPressOnly) {
    Mapping pc;
    pc.source = {"", kOmni, SourceType::ProgramChange, 3, kAnyBank};
    pc.action = Action::Snapshot;
    pc.snapshot = 4;
    Mapping go;
    go.source = {"", kOmni, SourceType::ControlChange, 80, kAnyBank};
    go.action = Action::SnapshotNext;
    Mapping back = go;
    back.source.number = 81;
    back.action = Action::SnapshotPrev;
    Rig r{{}, Mapper({{}, {pc, go, back}})};
    auto out = r.send(Message::program(0, 3));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].action, Action::Snapshot);
    EXPECT_EQ(out[0].snapshot, 4);
    ASSERT_EQ(r.send(Message::cc(0, 80, 127)).size(), 1u);
    EXPECT_TRUE(r.send(Message::cc(0, 80, 127)).empty()) << "held, not pressed again";
    EXPECT_TRUE(r.send(Message::cc(0, 80, 0)).empty());
    out = r.send(Message::cc(0, 81, 127));
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].action, Action::SnapshotPrev);
    Mapping bad = pc;
    bad.snapshot = 0;
    EXPECT_FALSE(checkMapping(bad).empty());
}
