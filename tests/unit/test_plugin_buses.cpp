// The plugin's virtual inputs and outputs: four stereo buses each way, which
// the DAW routes to its tracks (e.g. record the rig's OUT 3-4 on its own track).
#include "hep/plugin/buses.hpp"

#include <gtest/gtest.h>

#include <array>
#include <string>

using hep::plugin::BusRef;
using hep::plugin::busName;
using hep::plugin::flattenBuses;
using hep::plugin::kBusCount;
using hep::plugin::kMaxPluginChannels;

TEST(PluginBuses, FourStereoBusesCoverTheEightGraphPorts) {
    EXPECT_EQ(kBusCount * hep::plugin::kBusChannels, kMaxPluginChannels);
    EXPECT_EQ(busName(true, 0), "In 1-2");
    EXPECT_EQ(busName(false, 1), "Out 3-4");
    EXPECT_EQ(busName(false, 3), "Out 7-8");
}

TEST(PluginBuses, BusChannelsBecomeGraphPortsInOrderFromTheOffset) {
    std::array<float, 16> a{}, b{}, c{}, d{};
    float* main[2] = {a.data(), b.data()};
    float* second[2] = {c.data(), d.data()};
    const std::array<BusRef<float>, 2> buses{{{main, 2}, {second, 2}}};
    std::array<float*, kMaxPluginChannels> out{};
    EXPECT_EQ(flattenBuses(buses.data(), 2, 4, out), 4u);
    EXPECT_EQ(out[0], a.data() + 4);
    EXPECT_EQ(out[1], b.data() + 4);
    EXPECT_EQ(out[2], c.data() + 4);
    EXPECT_EQ(out[3], d.data() + 4);
    EXPECT_EQ(out[4], nullptr);
}

TEST(PluginBuses, AMissingOrMonoBusLeavesItsPortsEmpty) {
    std::array<float, 8> a{}, c{};
    float* mono[1] = {a.data()};
    float* right[2] = {nullptr, c.data()};
    const std::array<BusRef<float>, 3> buses{{{mono, 1}, {nullptr, 2}, {right, 2}}};
    std::array<float*, kMaxPluginChannels> out{};
    out.fill(a.data()); // stale pointers from a previous block are cleared
    EXPECT_EQ(flattenBuses(buses.data(), 3, 0, out), 6u);
    EXPECT_EQ(out[0], a.data());
    EXPECT_EQ(out[1], nullptr);
    EXPECT_EQ(out[2], nullptr);
    EXPECT_EQ(out[3], nullptr);
    EXPECT_EQ(out[4], nullptr);
    EXPECT_EQ(out[5], c.data());
    EXPECT_EQ(out[6], nullptr);
}

TEST(PluginBuses, ExtraBusesBeyondTheEightPortsAreIgnored) {
    std::array<float, 4> x{};
    float* ch[2] = {x.data(), x.data()};
    const std::array<BusRef<float>, 5> buses{{{ch, 2}, {ch, 2}, {ch, 2}, {ch, 2}, {ch, 2}}};
    std::array<float*, kMaxPluginChannels> out{};
    EXPECT_EQ(flattenBuses(buses.data(), 5, 0, out), kMaxPluginChannels);
}
