#include "hep/audio/device.hpp"

#include <gtest/gtest.h>

using namespace hep;
using namespace hep::audio;

namespace {

DeviceInfo device(std::string name, std::uint32_t in, std::uint32_t out, std::vector<SampleRateRange> rates,
                  std::string transport = "USB") {
    DeviceInfo d;
    d.uid = name + "-uid";
    d.name = std::move(name);
    d.transport = std::move(transport);
    d.inputChannels = in;
    d.outputChannels = out;
    d.sampleRates = std::move(rates);
    d.minBufferFrames = 16;
    d.maxBufferFrames = 4096;
    return d;
}

const std::vector<SampleRateRange> kPro{{44100, 44100}, {48000, 48000}, {96000, 96000}};

// What this Mac reports today, plus the 4x4 interface when it is connected.
std::vector<DeviceInfo> macLikeSetup(bool interfaceConnected) {
    std::vector<DeviceInfo> v = {
        device("MacBook Pro Microphone", 1, 0, {{48000, 48000}}, "Built-in"),
        device("MacBook Pro Speakers", 0, 2, kPro, "Built-in"),
        device("Bluetooth Headset", 1, 0, {{16000, 16000}}, "Bluetooth"),
        device("HD Webcam", 2, 0, {{16000, 16000}}),
    };
    v[1].isDefaultOutput = true;
    if (interfaceConnected) v.push_back(device("USB Audio 4x4", 4, 4, kPro));
    return v;
}

} // namespace

TEST(DeviceSelection, PicksTheFullDuplexInterfaceAndUsesItsRealChannels) {
    const auto sel = selectDevice(macLikeSetup(true), {});
    ASSERT_TRUE(sel.config) << sel.errors.front().message;
    EXPECT_EQ(sel.config->device.name, "USB Audio 4x4");
    EXPECT_EQ(sel.config->inputChannels, 4u);
    EXPECT_EQ(sel.config->outputChannels, 4u);
    EXPECT_EQ(sel.config->sampleRate, 48000.0);
    EXPECT_EQ(sel.config->bufferFrames, 32u);
}

TEST(DeviceSelection, PrefersMostChannels8x8OverSmallerDevices) {
    auto devices = macLikeSetup(true);
    devices.push_back(device("Hephaestus 8x8", 8, 8, {{48000, 48000}}, "I2S"));
    const auto sel = selectDevice(devices, {});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->inputChannels, 8u);
    EXPECT_EQ(sel.config->outputChannels, 8u);
}

TEST(DeviceSelection, FailsClearlyWhenNoFullDuplexDeviceExists) {
    const auto sel = selectDevice(macLikeSetup(false), {});
    EXPECT_FALSE(sel.config);
    ASSERT_FALSE(sel.errors.empty());
    EXPECT_NE(sel.errors.front().message.find("no full-duplex device"), std::string::npos);
}

TEST(DeviceSelection, AggregateDevicesAreLastResortAndFlagged) {
    auto devices = macLikeSetup(true);
    devices.push_back(device("Big Aggregate", 16, 16, kPro, "Aggregate"));
    auto sel = selectDevice(devices, {});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->device.name, "USB Audio 4x4");

    sel = selectDevice(devices, {"Big Aggregate", 48000.0, 32});
    ASSERT_TRUE(sel.config);
    bool warned = false;
    for (const auto& n : sel.notes) warned |= n.message.find("aggregate") != std::string::npos;
    EXPECT_TRUE(warned);
}

TEST(DeviceSelection, ExplicitDeviceByUidOrNameFragment) {
    const auto devices = macLikeSetup(true);
    EXPECT_EQ(selectDevice(devices, {"USB Audio 4x4-uid", 48000.0, 32}).config->device.name, "USB Audio 4x4");
    EXPECT_EQ(selectDevice(devices, {"4x4", 48000.0, 32}).config->device.name, "USB Audio 4x4");
    EXPECT_FALSE(selectDevice(devices, {"nothing-like-this", 48000.0, 32}).config);
    EXPECT_FALSE(selectDevice(devices, {"MacBook", 48000.0, 32}).config); // ambiguous
}

TEST(DeviceSelection, RejectsHalfDuplexDeviceEvenIfRequested) {
    const auto sel = selectDevice(macLikeSetup(true), {"Speakers", 48000.0, 32});
    EXPECT_FALSE(sel.config);
    EXPECT_NE(sel.errors.front().message.find("not full duplex"), std::string::npos);
}

TEST(DeviceSelection, RunsAtTheDeviceRateWhenTheRequestedOneIsMissing) {
    auto devices = macLikeSetup(false);
    devices.push_back(device("Old Interface", 2, 2, {{44100, 44100}}));
    const auto sel = selectDevice(devices, {"Old Interface", 48000.0, 32});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->sampleRate, 44100.0);
    bool noted = false;
    for (const auto& n : sel.notes) noted |= n.path == "/sampleRate" && n.message.find("44100") != std::string::npos;
    EXPECT_TRUE(noted);
}

TEST(DeviceSelection, StrictRateNeverFallsBack) {
    auto devices = macLikeSetup(false);
    devices.push_back(device("Old Interface", 2, 2, {{44100, 44100}}));
    StreamRequest req{"Old Interface", 48000.0, 32};
    req.strictRate = true;
    const auto sel = selectDevice(devices, req);
    EXPECT_FALSE(sel.config);
    EXPECT_NE(sel.errors.front().message.find("No resampling"), std::string::npos);
}

TEST(DeviceSelection, AutomaticChoiceAcceptsInterfacesWithout48k) {
    auto devices = macLikeSetup(false);
    devices.push_back(device("Old Interface", 2, 2, {{44100, 44100}, {88200, 88200}}));
    const auto sel = selectDevice(devices, {});
    ASSERT_TRUE(sel.config) << sel.errors.front().message;
    EXPECT_EQ(sel.config->device.name, "Old Interface");
    EXPECT_EQ(sel.config->sampleRate, 44100.0);
}

TEST(DeviceSelection, AutomaticChoicePrefersInterfacesWithTheRequestedRate) {
    auto devices = macLikeSetup(true); // the 4x4 has 48 kHz
    devices.push_back(device("Old 4x4", 4, 4, {{44100, 44100}}));
    const auto sel = selectDevice(devices, {});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->device.name, "USB Audio 4x4");
}

TEST(SampleRateChoice, PrefersRequestThen48kThenCurrentThenClosest) {
    auto d = device("X", 2, 2, kPro);
    EXPECT_EQ(chooseSampleRate(d, 96000.0), 96000.0);
    EXPECT_EQ(chooseSampleRate(d, 0.0), 48000.0); // automatic
    d.sampleRates = {{44100, 44100}, {88200, 88200}};
    d.currentSampleRate = 88200.0;
    EXPECT_EQ(chooseSampleRate(d, 0.0), 88200.0);   // no 48 kHz: keep the device clock
    EXPECT_EQ(chooseSampleRate(d, 96000.0), 88200.0); // closest
    EXPECT_EQ(chooseSampleRate(d, 32000.0), 44100.0);
    d.currentSampleRate = 0.0;
    EXPECT_EQ(chooseSampleRate(d, 0.0), 44100.0); // closest to 48 kHz
}

TEST(SampleRateChoice, ContinuousRangesAndSilentDrivers) {
    auto d = device("Range", 2, 2, {{8000, 192000}});
    EXPECT_EQ(chooseSampleRate(d, 0.0), 48000.0);
    EXPECT_EQ(chooseSampleRate(d, 50000.0), 50000.0); // inside the range: taken as is
    d.sampleRates = {{100000, 200000}};
    EXPECT_EQ(chooseSampleRate(d, 0.0), 176400.0); // closest common rate inside the range
    d.sampleRates.clear();
    d.currentSampleRate = 32000.0;
    EXPECT_EQ(chooseSampleRate(d, 0.0), 32000.0); // the only rate known
    d.currentSampleRate = 0.0;
    EXPECT_EQ(chooseSampleRate(d, 0.0), 0.0); // nothing usable
}

TEST(SampleRateChoice, CommonRatesListWhatTheDeviceOffers) {
    EXPECT_EQ(commonSampleRates(device("X", 2, 2, kPro)), (std::vector<double>{44100, 48000, 96000}));
    const auto all = commonSampleRates(device("Range", 2, 2, {{8000, 192000}}));
    EXPECT_EQ(all.front(), 8000.0);
    EXPECT_EQ(all.back(), 192000.0);
    auto odd = device("Odd", 2, 2, {});
    odd.currentSampleRate = 47952.0;
    EXPECT_EQ(commonSampleRates(odd), (std::vector<double>{47952.0}));
}

TEST(DeviceSelection, AdaptsBufferToDeviceRangeWithANote) {
    auto devices = macLikeSetup(true);
    devices.back().minBufferFrames = 64;
    const auto sel = selectDevice(devices, {"4x4", 48000.0, 32});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->bufferFrames, 64u);
    EXPECT_FALSE(sel.notes.empty());
}

TEST(DeviceSelection, RangeRatesAreSupported) {
    std::vector<DeviceInfo> devices = {device("Range", 2, 2, {{8000, 192000}})};
    EXPECT_TRUE(selectDevice(devices, {"", 96000.0, 64}).config);
    EXPECT_FALSE(selectDevice({}, {}).config);
    EXPECT_EQ(selectDevice(devices, {"", 0.0, 64}).config->sampleRate, 48000.0); // 0 = automatic
    EXPECT_FALSE(selectDevice(devices, {"", -1.0, 64}).config);
}

TEST(DeviceSelection, IdenticalInterfacesAreReportedAsAmbiguous) {
    auto devices = macLikeSetup(true);
    auto twin = devices.back();
    twin.uid = "second-uid";
    devices.push_back(twin);
    const auto sel = selectDevice(devices, {});
    ASSERT_TRUE(sel.config);
    bool warned = false;
    for (const auto& n : sel.notes) warned |= n.message.find("equivalent device") != std::string::npos;
    EXPECT_TRUE(warned);
}

TEST(SelectDevice, OutputOnlyPrefersTheSystemOutputAndIgnoresInputs) {
    auto speakers = device("Speakers", 0, 2, {{48000, 48000}}, "Built-in");
    auto headset = device("Headset", 1, 2, {{48000, 48000}}, "Bluetooth");
    headset.isDefaultOutput = true;
    const auto monitor = device("Monitor", 0, 8, {{48000, 48000}}, "DisplayPort");
    StreamRequest req;
    req.outputOnly = true;
    const auto sel = selectDevice({speakers, monitor, headset}, req);
    ASSERT_TRUE(sel.config.has_value());
    EXPECT_EQ(sel.config->device.name, "Headset");
    EXPECT_EQ(sel.config->inputChannels, 0u);
    EXPECT_EQ(sel.config->outputChannels, 2u);
}

TEST(SelectDevice, FullDuplexStillRequiredUnlessOutputOnly) {
    const auto speakers = device("Speakers", 0, 2, {{48000, 48000}}, "Built-in");
    EXPECT_FALSE(selectDevice({speakers}, StreamRequest{}).config.has_value());
    StreamRequest req;
    req.outputOnly = true;
    EXPECT_TRUE(selectDevice({speakers}, req).config.has_value());
}

TEST(PairDevices, DescribesInputAndOutputAsOneDeviceWithSharedRates) {
    auto mic = device("Mic", 1, 0, {{44100, 44100}, {48000, 48000}, {96000, 96000}}, "Built-in");
    auto speakers = device("Speakers", 0, 2, {{44100, 44100}, {48000, 48000}}, "Built-in");
    mic.minBufferFrames = 15;
    speakers.maxBufferFrames = 1024;
    speakers.currentSampleRate = 44100.0;
    const DeviceInfo pair = pairDevices(mic, speakers);
    EXPECT_EQ(pair.inputChannels, 1u);
    EXPECT_EQ(pair.outputChannels, 2u);
    EXPECT_TRUE(pair.isFullDuplex());
    EXPECT_EQ(pair.transport, "Aggregate");
    EXPECT_NE(pair.name.find("Mic"), std::string::npos);
    EXPECT_NE(pair.name.find("Speakers"), std::string::npos);
    EXPECT_EQ(commonSampleRates(pair), (std::vector<double>{44100, 48000}));
    EXPECT_EQ(pair.currentSampleRate, 44100.0); // the output device is the clock
    EXPECT_EQ(pair.minBufferFrames, 16u);
    EXPECT_EQ(pair.maxBufferFrames, 1024u);
    const auto sel = selectDevice({pair}, {pair.uid, 0.0, 32});
    ASSERT_TRUE(sel.config);
    EXPECT_EQ(sel.config->sampleRate, 48000.0);
}

TEST(PairDevices, NoSharedRateMeansNoUsableRate) {
    const auto headset = device("Headset mic", 1, 0, {{16000, 16000}}, "Bluetooth");
    const auto speakers = device("Speakers", 0, 2, {{44100, 44100}, {48000, 48000}}, "Built-in");
    const DeviceInfo pair = pairDevices(headset, speakers);
    EXPECT_TRUE(commonSampleRates(pair).empty());
    const auto sel = selectDevice({pair}, {pair.uid, 0.0, 32});
    EXPECT_FALSE(sel.config);
}
