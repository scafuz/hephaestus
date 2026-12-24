#pragma once

// COM and WASAPI helpers shared by the backend's sources.

#include "hep/audio/device.hpp"
#include "hep/audio/sample_format.hpp"

#include <objbase.h>
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <wrl/client.h>

#include <cstdint>
#include <optional>
#include <string>

namespace hep::wasapi::detail {

using Microsoft::WRL::ComPtr;

inline constexpr std::uint32_t kMaxBufferFrames = 4096;
inline constexpr double kCommonRates[] = {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0};

std::string utf8(const wchar_t* text);
std::wstring wide(const std::string& text);

// "what: description (0x8889000A)"; known WASAPI errors get a sentence a player understands.
std::string errorText(const char* what, HRESULT hr);
[[noreturn]] void fail(const char* what, HRESULT hr);
inline void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) fail(what, hr);
}

// COM for the current thread (multithreaded apartment) for this object's life.
// A thread already in another apartment keeps it.
class ComScope {
public:
    ComScope();
    ~ComScope();
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;

private:
    bool initialized_ = false;
};

ComPtr<IMMDeviceEnumerator> enumerator();
ComPtr<IAudioClient> activateClient(IMMDevice* device);
std::string friendlyName(IMMDevice* device);

// The mix format's channel count, rate and channel mask.
struct MixFormat {
    std::uint32_t channels = 0;
    double sampleRate = 0.0;
    DWORD channelMask = 0;
};
MixFormat mixFormat(IAudioClient* client);

// The best exclusive-mode format the endpoint accepts at `rate` (float, then
// 32, 24-in-32, 24 and 16-bit integers), or nothing.
struct ExclusiveFormat {
    audio::SampleFormat format = audio::SampleFormat::Float32;
    WAVEFORMATEXTENSIBLE wave{};
};
std::optional<ExclusiveFormat> exclusiveFormat(IAudioClient* client, const MixFormat& mix, double rate);

// 100-ns units ↔ frames.
REFERENCE_TIME framesToHns(std::uint32_t frames, double rate);
std::uint32_t hnsToFrames(REFERENCE_TIME hns, double rate);

} // namespace hep::wasapi::detail
