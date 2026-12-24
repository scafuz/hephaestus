#include "com_util.hpp"

#include "hep/wasapi/wasapi.hpp"

#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>

#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace hep::wasapi::detail {

std::string utf8(const wchar_t* text) {
    if (text == nullptr || *text == L'\0') return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string out(static_cast<std::size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<std::size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), n);
    return out;
}

std::string errorText(const char* what, HRESULT hr) {
    const char* reason = nullptr;
    switch (hr) {
    case AUDCLNT_E_DEVICE_IN_USE: reason = "another program is using the device in exclusive mode"; break;
    case AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED:
        reason = "exclusive mode is off for this device (Sound settings, device properties, Advanced: "
                 "allow applications to take exclusive control)";
        break;
    case AUDCLNT_E_UNSUPPORTED_FORMAT: reason = "the device does not accept this rate or format"; break;
    case AUDCLNT_E_DEVICE_INVALIDATED: reason = audio::kDeviceLost; break;
    case AUDCLNT_E_BUFFER_SIZE_ERROR: reason = "the device does not accept this buffer size"; break;
    case E_ACCESSDENIED: reason = "access denied (microphone permission in Windows privacy settings?)"; break;
    default: break;
    }
    char code[16];
    std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(hr));
    return std::string(what) + ": " + (reason != nullptr ? reason : "WASAPI error") + " (" + code + ")";
}

void fail(const char* what, HRESULT hr) { throw std::runtime_error(errorText(what, hr)); }

ComScope::ComScope() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    initialized_ = SUCCEEDED(hr); // RPC_E_CHANGED_MODE: the thread already has COM, keep it
}

ComScope::~ComScope() {
    if (initialized_) CoUninitialize();
}

ComPtr<IMMDeviceEnumerator> enumerator() {
    ComPtr<IMMDeviceEnumerator> e;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&e)), "audio devices");
    return e;
}

ComPtr<IAudioClient> activateClient(IMMDevice* device) {
    ComPtr<IAudioClient> client;
    check(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())),
          "open audio device");
    return client;
}

std::string friendlyName(IMMDevice* device) {
    ComPtr<IPropertyStore> props;
    if (FAILED(device->OpenPropertyStore(STGM_READ, &props))) return {};
    PROPVARIANT value;
    PropVariantInit(&value);
    std::string name;
    if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) name = utf8(value.pwszVal);
    PropVariantClear(&value);
    return name;
}

MixFormat mixFormat(IAudioClient* client) {
    WAVEFORMATEX* mix = nullptr;
    check(client->GetMixFormat(&mix), "read device format");
    MixFormat out{mix->nChannels, static_cast<double>(mix->nSamplesPerSec), 0};
    if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
        out.channelMask = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask;
    }
    CoTaskMemFree(mix);
    return out;
}

namespace {

WAVEFORMATEXTENSIBLE waveFormat(audio::SampleFormat format, const MixFormat& mix, double rate) {
    WORD container = 32;
    WORD valid = 32;
    bool isFloat = false;
    switch (format) {
    case audio::SampleFormat::Float32: isFloat = true; break;
    case audio::SampleFormat::Int32: break;
    case audio::SampleFormat::Int24In32: valid = 24; break;
    case audio::SampleFormat::Int24: container = valid = 24; break;
    case audio::SampleFormat::Int16: container = valid = 16; break;
    }
    WAVEFORMATEXTENSIBLE w{};
    w.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    w.Format.nChannels = static_cast<WORD>(mix.channels);
    w.Format.nSamplesPerSec = static_cast<DWORD>(std::lround(rate));
    w.Format.wBitsPerSample = container;
    w.Format.nBlockAlign = static_cast<WORD>(mix.channels * container / 8);
    w.Format.nAvgBytesPerSec = w.Format.nSamplesPerSec * w.Format.nBlockAlign;
    w.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
    w.Samples.wValidBitsPerSample = valid;
    w.dwChannelMask = mix.channelMask;
    w.SubFormat = isFloat ? KSDATAFORMAT_SUBTYPE_IEEE_FLOAT : KSDATAFORMAT_SUBTYPE_PCM;
    return w;
}

} // namespace

std::optional<ExclusiveFormat> exclusiveFormat(IAudioClient* client, const MixFormat& mix, double rate) {
    using audio::SampleFormat;
    for (SampleFormat f : {SampleFormat::Float32, SampleFormat::Int32, SampleFormat::Int24In32, SampleFormat::Int24,
                           SampleFormat::Int16}) {
        ExclusiveFormat candidate{f, waveFormat(f, mix, rate)};
        if (client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE,
                                      reinterpret_cast<const WAVEFORMATEX*>(&candidate.wave), nullptr) == S_OK) {
            return candidate;
        }
    }
    return std::nullopt;
}

REFERENCE_TIME framesToHns(std::uint32_t frames, double rate) {
    return static_cast<REFERENCE_TIME>(std::llround(10'000'000.0 * static_cast<double>(frames) / rate));
}

std::uint32_t hnsToFrames(REFERENCE_TIME hns, double rate) {
    return static_cast<std::uint32_t>(std::llround(static_cast<double>(hns) * rate / 10'000'000.0));
}

} // namespace hep::wasapi::detail
