// MIDI parser (spec §7.3): running status, real-time interleaving, SysEx,
// incomplete messages, all 16 channels, PC 0/127, CC 0/64/127.

#include "hep/midi/parser.hpp"

#include <gtest/gtest.h>

#include <vector>

using namespace hep::midi;

namespace {

std::vector<Message> parse(const std::vector<std::uint8_t>& bytes, Parser& p) {
    std::vector<Message> out;
    p.feed(bytes.data(), bytes.size(), [&](const Message& m) { out.push_back(m); });
    return out;
}

std::vector<Message> parse(const std::vector<std::uint8_t>& bytes) {
    Parser p;
    return parse(bytes, p);
}

} // namespace

TEST(MidiParser, ControlAndProgramChangesOnEveryChannel) {
    for (std::uint8_t ch = 0; ch < kChannels; ++ch) {
        const auto out = parse({static_cast<std::uint8_t>(0xB0 | ch), 7, 0, static_cast<std::uint8_t>(0xB0 | ch), 7, 64,
                                static_cast<std::uint8_t>(0xB0 | ch), 7, 127, static_cast<std::uint8_t>(0xC0 | ch), 0,
                                static_cast<std::uint8_t>(0xC0 | ch), 127});
        ASSERT_EQ(out.size(), 5u);
        EXPECT_EQ(out[0].kind, Kind::ControlChange);
        EXPECT_EQ(out[0].channel, ch);
        EXPECT_EQ(out[1].value(), 64);
        EXPECT_EQ(out[2].value(), 127);
        EXPECT_EQ(out[3].kind, Kind::ProgramChange);
        EXPECT_EQ(out[3].data1, 0);
        EXPECT_EQ(out[4].data1, 127);
    }
}

TEST(MidiParser, RunningStatusRepeatsTheLastStatus) {
    const auto out = parse({0xB2, 11, 10, 11, 20, 11, 30, 0xC2, 5, 6});
    ASSERT_EQ(out.size(), 5u);
    EXPECT_EQ(out[2].value(), 30);
    EXPECT_EQ(out[2].channel, 2);
    EXPECT_EQ(out[4].kind, Kind::ProgramChange);
    EXPECT_EQ(out[4].data1, 6);
}

TEST(MidiParser, RealTimeBytesInsideAMessage) {
    const auto out = parse({0xB0, 0xF8, 11, 0xFE, 99});
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].kind, Kind::Clock);
    EXPECT_EQ(out[1].kind, Kind::ActiveSensing);
    EXPECT_EQ(out[2].kind, Kind::ControlChange);
    EXPECT_EQ(out[2].value(), 99);
}

TEST(MidiParser, SysExIsSkippedWhateverItsLength) {
    std::vector<std::uint8_t> bytes{0xF0};
    bytes.insert(bytes.end(), 100000, 0x55);
    bytes.push_back(0xF7);
    bytes.insert(bytes.end(), {0xC0, 3});
    const auto out = parse(bytes);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].kind, Kind::ProgramChange);
}

TEST(MidiParser, SysExCutShortByAStatusStillEnds) {
    const auto out = parse({0xF0, 1, 2, 3, 0xB0, 1, 2});
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].kind, Kind::ControlChange);
}

TEST(MidiParser, IncompleteMessagesAreDroppedAndStrayDataIgnored) {
    const auto out = parse({5, 6, 0xB0, 7, 0x90, 60, 100});
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].kind, Kind::NoteOn);
}

TEST(MidiParser, NoteOnAtVelocityZeroIsANoteOff) {
    const auto out = parse({0x93, 60, 0, 0x83, 61, 64});
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].kind, Kind::NoteOff);
    EXPECT_EQ(out[0].channel, 3);
    EXPECT_EQ(out[1].kind, Kind::NoteOff);
}

TEST(MidiParser, PitchBendAndMessagesSplitAcrossReads) {
    Parser p;
    EXPECT_TRUE(parse({0xE0, 0x00}, p).empty());
    const auto out = parse({0x40}, p);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].value(), 8192);
}

TEST(MidiParser, SystemCommonCancelsRunningStatus) {
    // Song select (F3 nn) is not used but must not leave running status behind.
    const auto out = parse({0xB0, 1, 2, 0xF3, 4, 5, 6});
    ASSERT_EQ(out.size(), 1u);
}

TEST(MidiParser, AFloodAtDinCapacityKeepsEveryMessage) {
    // One second of DIN: 31250 baud / 10 bits = 3125 bytes.
    std::vector<std::uint8_t> bytes{0xB0};
    for (int i = 0; i < 1562; ++i) bytes.insert(bytes.end(), {static_cast<std::uint8_t>(i % 120), static_cast<std::uint8_t>(i % 128)});
    EXPECT_EQ(parse(bytes).size(), 1562u);
}
