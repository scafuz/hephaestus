#include "asio_driver.hpp"

#include "asio_logic.hpp"
#include "asio_sdk.hpp"

#include "hep/asio/asio.hpp"

#include <array>
#include <map>
#include <stdexcept>

namespace hep::asio::detail {
namespace {

constexpr int kMaxDrivers = 32;

struct State {
    std::string loaded;                         // name of the initialised driver, empty if none
    bool streamActive = false;
    std::map<std::string, audio::DeviceInfo> seen; // last description of each driver
};

State& state() {
    static State s;
    return s;
}

AsioDrivers& drivers() {
    if (asioDrivers == nullptr) asioDrivers = new AsioDrivers(); // the SDK owns this global
    return *asioDrivers;
}

std::vector<std::string> driverNames() {
    std::array<std::array<char, 128>, kMaxDrivers> storage{};
    std::array<char*, kMaxDrivers> names{};
    for (int i = 0; i < kMaxDrivers; ++i) names[static_cast<std::size_t>(i)] = storage[static_cast<std::size_t>(i)].data();
    const auto count = drivers().getDriverNames(names.data(), kMaxDrivers);
    std::vector<std::string> out;
    for (std::int32_t i = 0; i < count && i < kMaxDrivers; ++i) out.emplace_back(names[static_cast<std::size_t>(i)]);
    return out;
}

} // namespace

void loadDriver(const std::string& name) {
    State& s = state();
    if (s.loaded == name) return;
    unloadDriver();
    std::string mutableName = name; // the SDK takes char*
    if (!loadAsioDriver(mutableName.data())) throw std::runtime_error("ASIO driver not found: " + name);
    ASIODriverInfo info{};
    info.asioVersion = 2;
    info.sysRef = GetDesktopWindow();
    if (ASIOInit(&info) != ASE_OK) {
        drivers().removeCurrentDriver();
        const std::string reason = info.errorMessage[0] != '\0' ? info.errorMessage : "it refused to start";
        throw std::runtime_error("ASIO driver " + name + ": " + reason + " (is the interface connected?)");
    }
    s.loaded = name;
}

void unloadDriver() noexcept {
    State& s = state();
    if (s.loaded.empty()) return;
    ASIOExit();
    s.loaded.clear();
}

void setStreamActive(bool active) noexcept { state().streamActive = active; }

audio::DeviceInfo describeLoaded(const std::string& name) {
    audio::DeviceInfo d;
    d.uid = deviceUid(name);
    d.name = name;
    d.driver = kDriver;
    d.transport = "ASIO";
    ASIOInt32 ins = 0;
    ASIOInt32 outs = 0;
    if (ASIOGetChannels(&ins, &outs) != ASE_OK) throw std::runtime_error("ASIO driver " + name + ": no channels");
    d.inputChannels = static_cast<std::uint32_t>(ins);
    d.outputChannels = static_cast<std::uint32_t>(outs);
    for (double rate : kCommonRates) {
        if (ASIOCanSampleRate(rate) == ASE_OK) d.sampleRates.push_back({rate, rate});
    }
    ASIOSampleRate current = 0.0;
    if (ASIOGetSampleRate(&current) == ASE_OK) d.currentSampleRate = current;
    if (d.sampleRates.empty() && d.currentSampleRate > 0.0) d.sampleRates.push_back({d.currentSampleRate, d.currentSampleRate});
    BufferSizes sizes;
    if (ASIOGetBufferSize(&sizes.minimum, &sizes.maximum, &sizes.preferred, &sizes.granularity) == ASE_OK) {
        d.minBufferFrames = static_cast<std::uint32_t>(sizes.minimum);
        d.maxBufferFrames = static_cast<std::uint32_t>(sizes.maximum);
        d.currentBufferFrames = static_cast<std::uint32_t>(sizes.preferred);
    }
    ASIOInt32 inLatency = 0;
    ASIOInt32 outLatency = 0;
    if (ASIOGetLatencies(&inLatency, &outLatency) == ASE_OK) {
        d.inputLatencyFrames = static_cast<std::uint32_t>(inLatency);
        d.outputLatencyFrames = static_cast<std::uint32_t>(outLatency);
    }
    return d;
}

std::vector<audio::DeviceInfo> enumerateDevices() {
    State& s = state();
    std::vector<audio::DeviceInfo> out;
    for (const std::string& name : driverNames()) {
        if (s.streamActive) {
            if (auto it = s.seen.find(name); it != s.seen.end()) out.push_back(it->second);
            continue;
        }
        try {
            loadDriver(name);
            s.seen[name] = describeLoaded(name);
            out.push_back(s.seen[name]);
        } catch (const std::exception&) {
            // a driver whose interface is unplugged is not listed
        }
        unloadDriver();
    }
    return out;
}

} // namespace hep::asio::detail
