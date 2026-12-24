#include "ca_util.hpp"
#include "hep/coreaudio/coreaudio.hpp"

#include <stdexcept>

namespace hep::coreaudio {
namespace detail {
namespace {

std::string transportName(UInt32 t) {
    switch (t) {
    case kAudioDeviceTransportTypeBuiltIn: return "Built-in";
    case kAudioDeviceTransportTypeUSB: return "USB";
    case kAudioDeviceTransportTypeBluetooth:
    case kAudioDeviceTransportTypeBluetoothLE: return "Bluetooth";
    case kAudioDeviceTransportTypeAggregate:
    case kAudioDeviceTransportTypeAutoAggregate: return "Aggregate";
    case kAudioDeviceTransportTypeVirtual: return "Virtual";
    case kAudioDeviceTransportTypeThunderbolt: return "Thunderbolt";
    case kAudioDeviceTransportTypePCI: return "PCI";
    case kAudioDeviceTransportTypeFireWire: return "FireWire";
    case kAudioDeviceTransportTypeDisplayPort: return "DisplayPort";
    case kAudioDeviceTransportTypeHDMI: return "HDMI";
    case kAudioDeviceTransportTypeAirPlay: return "AirPlay";
    case kAudioDeviceTransportTypeAVB: return "AVB";
    default: return "Unknown";
    }
}

AudioDeviceID defaultDevice(AudioObjectPropertySelector selector) {
    AudioDeviceID id = kAudioObjectUnknown;
    getProperty(kAudioObjectSystemObject, selector, kAudioObjectPropertyScopeGlobal, id);
    return id;
}

std::uint32_t uintProperty(AudioDeviceID device, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope) {
    UInt32 v = 0;
    getProperty(device, selector, scope, v);
    return v;
}

} // namespace

std::string stringProperty(AudioObjectID object, AudioObjectPropertySelector selector) {
    CFStringRef ref = nullptr;
    if (!getProperty(object, selector, kAudioObjectPropertyScopeGlobal, ref) || ref == nullptr) return {};
    std::string out;
    const CFIndex length = CFStringGetMaximumSizeForEncoding(CFStringGetLength(ref), kCFStringEncodingUTF8) + 1;
    std::vector<char> buf(static_cast<std::size_t>(length), '\0');
    if (CFStringGetCString(ref, buf.data(), length, kCFStringEncodingUTF8)) out = buf.data();
    CFRelease(ref);
    return out;
}

std::uint32_t channelCount(AudioDeviceID device, AudioObjectPropertyScope scope) {
    const AudioObjectPropertyAddress addr = address(kAudioDevicePropertyStreamConfiguration, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(device, &addr, 0, nullptr, &size) != noErr || size == 0) return 0;
    // AudioBufferList is variable length: back it with suitably aligned storage.
    std::vector<AudioBufferList> storage(size / sizeof(AudioBufferList) + 1);
    if (AudioObjectGetPropertyData(device, &addr, 0, nullptr, &size, storage.data()) != noErr) return 0;
    const AudioBufferList& list = storage.front();
    std::uint32_t channels = 0;
    for (UInt32 i = 0; i < list.mNumberBuffers; ++i) channels += list.mBuffers[i].mNumberChannels;
    return channels;
}

double nominalSampleRate(AudioDeviceID device) {
    Float64 sr = 0.0;
    getProperty(device, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, sr);
    return sr;
}

std::optional<AudioDeviceID> findDevice(const std::string& uid) {
    for (AudioDeviceID id : getArray<AudioDeviceID>(kAudioObjectSystemObject, kAudioHardwarePropertyDevices)) {
        if (stringProperty(id, kAudioDevicePropertyDeviceUID) == uid) return id;
    }
    return std::nullopt;
}

audio::DeviceInfo describeDevice(AudioDeviceID device) {
    audio::DeviceInfo d;
    d.uid = stringProperty(device, kAudioDevicePropertyDeviceUID);
    d.name = stringProperty(device, kAudioObjectPropertyName);
    d.manufacturer = stringProperty(device, kAudioObjectPropertyManufacturer);
    d.transport = transportName(uintProperty(device, kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal));
    d.driver = kDriver;
    d.inputChannels = channelCount(device, kAudioObjectPropertyScopeInput);
    d.outputChannels = channelCount(device, kAudioObjectPropertyScopeOutput);
    for (const AudioValueRange& r : getArray<AudioValueRange>(device, kAudioDevicePropertyAvailableNominalSampleRates)) {
        d.sampleRates.push_back({r.mMinimum, r.mMaximum});
    }
    d.currentSampleRate = nominalSampleRate(device);
    AudioValueRange bufferRange{};
    if (getProperty(device, kAudioDevicePropertyBufferFrameSizeRange, kAudioObjectPropertyScopeGlobal, bufferRange)) {
        d.minBufferFrames = static_cast<std::uint32_t>(bufferRange.mMinimum);
        d.maxBufferFrames = static_cast<std::uint32_t>(bufferRange.mMaximum);
    }
    d.currentBufferFrames = uintProperty(device, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal);
    if (d.inputChannels > 0) {
        d.inputLatencyFrames = uintProperty(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeInput);
        d.inputSafetyOffsetFrames = uintProperty(device, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeInput);
    }
    if (d.outputChannels > 0) {
        d.outputLatencyFrames = uintProperty(device, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput);
        d.outputSafetyOffsetFrames =
            uintProperty(device, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput);
    }
    d.isDefaultInput = device == defaultDevice(kAudioHardwarePropertyDefaultInputDevice);
    d.isDefaultOutput = device == defaultDevice(kAudioHardwarePropertyDefaultOutputDevice);
    return d;
}

} // namespace detail

std::vector<audio::DeviceInfo> enumerateDevices() {
    const auto ids = detail::getArray<AudioDeviceID>(kAudioObjectSystemObject, kAudioHardwarePropertyDevices);
    std::vector<audio::DeviceInfo> devices;
    devices.reserve(ids.size());
    for (AudioDeviceID id : ids) {
        audio::DeviceInfo d = detail::describeDevice(id);
        if (d.inputChannels == 0 && d.outputChannels == 0) continue; // e.g. disconnected placeholders
        devices.push_back(std::move(d));
    }
    return devices;
}

} // namespace hep::coreaudio
