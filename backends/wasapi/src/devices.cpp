// Endpoints as hep::audio::DeviceInfo.

#include "com_util.hpp"
#include "devices.hpp"

#include "hep/wasapi/wasapi.hpp"

#include <algorithm>
#include <stdexcept>

namespace hep::wasapi::detail {
namespace {

std::string defaultId(IMMDeviceEnumerator* e, EDataFlow flow) {
    ComPtr<IMMDevice> device;
    if (FAILED(e->GetDefaultAudioEndpoint(flow, eConsole, &device))) return {};
    LPWSTR id = nullptr;
    if (FAILED(device->GetId(&id))) return {};
    std::string out = utf8(id);
    CoTaskMemFree(id);
    return out;
}

std::string endpointId(IMMDevice* device) {
    LPWSTR id = nullptr;
    check(device->GetId(&id), "read device id");
    std::string out = utf8(id);
    CoTaskMemFree(id);
    return out;
}

EDataFlow dataFlow(IMMDevice* device) {
    ComPtr<IMMEndpoint> endpoint;
    EDataFlow flow = eRender;
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&endpoint)))) endpoint->GetDataFlow(&flow);
    return flow;
}

audio::DeviceInfo describe(IMMDevice* device, const std::string& defaultInput, const std::string& defaultOutput) {
    audio::DeviceInfo d;
    d.uid = endpointId(device);
    d.name = friendlyName(device);
    d.driver = kDriver;
    const bool capture = dataFlow(device) == eCapture;
    auto client = activateClient(device);
    const MixFormat mix = mixFormat(client.Get());
    (capture ? d.inputChannels : d.outputChannels) = mix.channels;
    d.currentSampleRate = mix.sampleRate;
    for (double rate : kCommonRates) {
        if (exclusiveFormat(client.Get(), mix, rate)) d.sampleRates.push_back({rate, rate});
    }
    if (d.sampleRates.empty()) d.sampleRates.push_back({mix.sampleRate, mix.sampleRate}); // refused at open, with the reason
    REFERENCE_TIME defaultPeriod = 0;
    REFERENCE_TIME minimumPeriod = 0;
    if (SUCCEEDED(client->GetDevicePeriod(&defaultPeriod, &minimumPeriod))) {
        d.minBufferFrames = std::max<std::uint32_t>(1, hnsToFrames(minimumPeriod, mix.sampleRate));
        d.currentBufferFrames = hnsToFrames(defaultPeriod, mix.sampleRate);
    }
    d.maxBufferFrames = std::max(kMaxBufferFrames, d.minBufferFrames);
    d.isDefaultInput = capture && d.uid == defaultInput;
    d.isDefaultOutput = !capture && d.uid == defaultOutput;
    return d;
}

} // namespace

std::vector<audio::DeviceInfo> enumerateDevices() {
    ComScope com;
    auto e = enumerator();
    ComPtr<IMMDeviceCollection> all;
    check(e->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE, &all), "list audio devices");
    UINT count = 0;
    check(all->GetCount(&count), "list audio devices");
    const std::string defaultInput = defaultId(e.Get(), eCapture);
    const std::string defaultOutput = defaultId(e.Get(), eRender);
    std::vector<audio::DeviceInfo> devices;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device;
        if (FAILED(all->Item(i, &device))) continue;
        try {
            devices.push_back(describe(device.Get(), defaultInput, defaultOutput));
        } catch (const std::exception&) {
            // an endpoint that vanished or refuses to open is simply not listed
        }
    }
    return devices;
}

audio::DeviceInfo findDevice(const std::string& uid) {
    for (auto& d : enumerateDevices()) {
        if (d.uid == uid) return d;
    }
    throw std::runtime_error("audio device not found: " + uid);
}

} // namespace hep::wasapi::detail
