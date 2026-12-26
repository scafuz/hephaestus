// Platform MIDI data → bytes, and the input queue.

#include "hep/midi_io/midi_inputs.hpp"
#include "hep/midi_io/wire.hpp"

#include <gtest/gtest.h>

#include <thread>

using namespace hep::midi_io;

TEST(MidiIo, UmpChannelVoiceAndRealTime) {
    std::uint8_t b[3];
    ASSERT_EQ(umpToBytes(0x20B11440u, b), 3u); // group 0, CC ch2, #20, 64
    EXPECT_EQ(b[0], 0xB1);
    EXPECT_EQ(b[1], 20);
    EXPECT_EQ(b[2], 64);
    ASSERT_EQ(umpToBytes(0x23C50700u, b), 2u); // program change ch6, 7 (group 3)
    EXPECT_EQ(b[0], 0xC5);
    EXPECT_EQ(b[1], 7);
    ASSERT_EQ(umpToBytes(0x10F80000u, b), 1u);
    EXPECT_EQ(b[0], 0xF8);
    EXPECT_EQ(umpToBytes(0x30160102u, b), 0u) << "SysEx7 is skipped";
    EXPECT_EQ(umpToBytes(0x40B01400u, b), 0u) << "MIDI 2.0 voice is not MIDI 1.0";
    EXPECT_EQ(umpWords(0x30000000u), 2u);
    EXPECT_EQ(umpWords(0x50000000u), 4u);
    EXPECT_EQ(umpWords(0x20000000u), 1u);
}

TEST(MidiIo, WinmmShortMessages) {
    std::uint8_t b[3];
    ASSERT_EQ(shortMessageToBytes(0x007F14B0u, b), 3u);
    EXPECT_EQ(b[0], 0xB0);
    EXPECT_EQ(b[1], 0x14);
    EXPECT_EQ(b[2], 0x7F);
    EXPECT_EQ(shortMessageToBytes(0x000005C3u, b), 2u);
    EXPECT_EQ(shortMessageToBytes(0x000000F8u, b), 1u);
    EXPECT_EQ(shortMessageToBytes(0x00000012u, b), 0u);
}

TEST(MidiIo, QueueWakesTheReaderAndIsBounded) {
    InputQueue q;
    std::thread writer([&] {
        const std::uint8_t cc[3] = {0xB0, 1, 2};
        q.push("FCB1010", cc, 3);
    });
    q.waitFor(std::chrono::milliseconds(2000));
    writer.join();
    auto events = q.drain();
    ASSERT_EQ(events.size(), 1u);
    EXPECT_EQ(events[0].port, "FCB1010");
    EXPECT_EQ(events[0].bytes.size(), 3u);
    const std::uint8_t clock = 0xF8;
    for (std::size_t i = 0; i < InputQueue::kMaxEvents + 10; ++i) q.push("p", &clock, 1);
    EXPECT_EQ(q.drain().size(), InputQueue::kMaxEvents);
    EXPECT_EQ(q.dropped(), 10u);
}

TEST(MidiIo, RepeatedNamesBecomeUnique) {
    EXPECT_EQ(uniqueNames({"USB MIDI", "FCB1010", "USB MIDI"}), (std::vector<std::string>{"USB MIDI", "FCB1010", "USB MIDI 2"}));
}
