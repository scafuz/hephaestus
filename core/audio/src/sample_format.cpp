#include "hep/audio/sample_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hep::audio {
namespace {

constexpr double k16 = 32768.0;
constexpr double k24 = 8388608.0;
constexpr double k32 = 2147483648.0;

std::int32_t load24(const std::uint8_t* p) noexcept {
    const std::uint32_t u = std::uint32_t{p[0]} | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16);
    return static_cast<std::int32_t>(u << 8) >> 8; // sign-extend
}

void store24(std::uint8_t* p, std::int32_t v) noexcept {
    const auto u = static_cast<std::uint32_t>(v);
    p[0] = static_cast<std::uint8_t>(u & 0xFF);
    p[1] = static_cast<std::uint8_t>((u >> 8) & 0xFF);
    p[2] = static_cast<std::uint8_t>((u >> 16) & 0xFF);
}

template <typename T> T load(const std::uint8_t* p) noexcept {
    T v;
    std::memcpy(&v, p, sizeof(T));
    return v;
}

template <typename T> void store(std::uint8_t* p, T v) noexcept { std::memcpy(p, &v, sizeof(T)); }

// Rounded and clipped to [-scale, scale - 1].
std::int64_t quantize(float x, double scale) noexcept {
    const double v = std::nearbyint(static_cast<double>(x) * scale);
    return static_cast<std::int64_t>(std::clamp(v, -scale, scale - 1.0));
}

float fromInt(std::int64_t v, double scale) noexcept { return static_cast<float>(static_cast<double>(v) / scale); }

} // namespace

std::uint32_t bytesPerSample(SampleFormat format) noexcept {
    switch (format) {
    case SampleFormat::Int16: return 2;
    case SampleFormat::Int24: return 3;
    case SampleFormat::Int32:
    case SampleFormat::Int24In32:
    case SampleFormat::Float32: return 4;
    }
    return 4;
}

void toFloat(SampleFormat format, const void* data, std::uint32_t stride, float* out, std::uint32_t frames) noexcept {
    const auto* p = static_cast<const std::uint8_t*>(data);
    const std::size_t step = std::size_t{bytesPerSample(format)} * stride;
    for (std::uint32_t i = 0; i < frames; ++i, p += step) {
        switch (format) {
        case SampleFormat::Int16: out[i] = fromInt(load<std::int16_t>(p), k16); break;
        case SampleFormat::Int24: out[i] = fromInt(load24(p), k24); break;
        case SampleFormat::Int32: out[i] = fromInt(load<std::int32_t>(p), k32); break;
        case SampleFormat::Int24In32: out[i] = fromInt(load<std::int32_t>(p), k24); break;
        case SampleFormat::Float32: out[i] = load<float>(p); break;
        }
    }
}

void fromFloat(const float* in, std::uint32_t frames, SampleFormat format, void* data, std::uint32_t stride) noexcept {
    auto* p = static_cast<std::uint8_t*>(data);
    const std::size_t step = std::size_t{bytesPerSample(format)} * stride;
    for (std::uint32_t i = 0; i < frames; ++i, p += step) {
        switch (format) {
        case SampleFormat::Int16: store(p, static_cast<std::int16_t>(quantize(in[i], k16))); break;
        case SampleFormat::Int24: store24(p, static_cast<std::int32_t>(quantize(in[i], k24))); break;
        case SampleFormat::Int32: store(p, static_cast<std::int32_t>(quantize(in[i], k32))); break;
        case SampleFormat::Int24In32: store(p, static_cast<std::int32_t>(quantize(in[i], k24))); break;
        case SampleFormat::Float32: store(p, std::clamp(in[i], -1.0f, 1.0f)); break;
        }
    }
}

} // namespace hep::audio
