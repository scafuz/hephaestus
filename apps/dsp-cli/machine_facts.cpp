#include "machine_facts.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace hep::cli {
namespace {

std::string platformName() {
#if defined(__APPLE__)
    return "macos";
#elif defined(_WIN32)
    return "windows";
#else
    return "linux";
#endif
}

// The device tree's model ("Raspberry Pi 5 Model B Rev 1.0"); empty elsewhere.
std::string boardModel() {
    std::ifstream in("/proc/device-tree/model", std::ios::binary);
    std::array<char, 128> buf{};
    in.read(buf.data(), static_cast<std::streamsize>(buf.size())); // a proc file: no size to ask for
    std::string model(buf.data(), static_cast<std::size_t>(in.gcount()));
    model.erase(std::find(model.begin(), model.end(), '\0'), model.end());
    return model;
}

std::string hostName() {
    std::array<char, 256> buf{};
#ifdef _WIN32
    DWORD size = static_cast<DWORD>(buf.size());
    if (!GetComputerNameA(buf.data(), &size)) return {};
#else
    if (gethostname(buf.data(), buf.size() - 1) != 0) return {};
#endif
    return buf.data();
}

} // namespace

std::string cardIdOf(const audio::DeviceInfo& device) {
    const std::string prefix = "hw:CARD=";
    if (device.uid.rfind(prefix, 0) != 0) return device.name;
    const auto comma = device.uid.find(',', prefix.size());
    return device.uid.substr(prefix.size(), comma == std::string::npos ? std::string::npos : comma - prefix.size());
}

control::MachineFacts machineFacts(const std::vector<audio::DeviceInfo>& devices, bool canPair) {
    control::MachineFacts facts{platformName(), boardModel(), {}, hostName()};
    bool inputs = false;
    bool outputs = false;
    for (const auto& d : devices) {
        if (d.isFullDuplex()) facts.duplexCards.push_back(cardIdOf(d));
        inputs = inputs || d.inputChannels > 0;
        outputs = outputs || d.outputChannels > 0;
    }
    if (facts.duplexCards.empty() && canPair && inputs && outputs) facts.duplexCards.push_back("paired");
    return facts;
}

} // namespace hep::cli
