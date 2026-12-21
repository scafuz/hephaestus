#pragma once

// Internal CoreAudio helpers shared by device enumeration and streaming.

#include "hep/audio/device.hpp"

#include <CoreAudio/CoreAudio.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace hep::coreaudio::detail {

inline AudioObjectPropertyAddress address(AudioObjectPropertySelector selector,
                                          AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    return {selector, scope, kAudioObjectPropertyElementMain};
}

// Reads a fixed-size property. Returns false if absent or on error.
template <typename T>
bool getProperty(AudioObjectID object, AudioObjectPropertySelector selector, AudioObjectPropertyScope scope, T& out) {
    const AudioObjectPropertyAddress addr = address(selector, scope);
    if (!AudioObjectHasProperty(object, &addr)) return false;
    UInt32 size = sizeof(T);
    return AudioObjectGetPropertyData(object, &addr, 0, nullptr, &size, &out) == noErr && size == sizeof(T);
}

template <typename T>
bool setProperty(AudioObjectID object, AudioObjectPropertySelector selector, const T& value) {
    const AudioObjectPropertyAddress addr = address(selector);
    return AudioObjectSetPropertyData(object, &addr, 0, nullptr, sizeof(T), &value) == noErr;
}

// Reads a variable-length array property.
template <typename T>
std::vector<T> getArray(AudioObjectID object, AudioObjectPropertySelector selector,
                        AudioObjectPropertyScope scope = kAudioObjectPropertyScopeGlobal) {
    const AudioObjectPropertyAddress addr = address(selector, scope);
    UInt32 size = 0;
    if (!AudioObjectHasProperty(object, &addr) ||
        AudioObjectGetPropertyDataSize(object, &addr, 0, nullptr, &size) != noErr || size < sizeof(T)) {
        return {};
    }
    std::vector<T> items(size / sizeof(T));
    if (AudioObjectGetPropertyData(object, &addr, 0, nullptr, &size, items.data()) != noErr) return {};
    items.resize(size / sizeof(T));
    return items;
}

std::string stringProperty(AudioObjectID object, AudioObjectPropertySelector selector);
std::uint32_t channelCount(AudioDeviceID device, AudioObjectPropertyScope scope);
std::optional<AudioDeviceID> findDevice(const std::string& uid);
audio::DeviceInfo describeDevice(AudioDeviceID device);
double nominalSampleRate(AudioDeviceID device);

} // namespace hep::coreaudio::detail
