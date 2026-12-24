#include "asio_logic.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

namespace hep::asio {
namespace {

constexpr std::string_view kUidPrefix = "asio:";

// ASIOSampleType values (asio.h).
constexpr std::int32_t kInt16LSB = 16;
constexpr std::int32_t kInt24LSB = 17;
constexpr std::int32_t kInt32LSB = 18;
constexpr std::int32_t kFloat32LSB = 19;
constexpr std::int32_t kInt32LSB24 = 27;

} // namespace

std::uint32_t chooseBufferSize(const BufferSizes& s, std::uint32_t requested) {
    const std::int64_t lo = std::max(1, s.minimum);
    const std::int64_t hi = std::max<std::int64_t>(lo, s.maximum);
    const std::int64_t preferred = std::clamp<std::int64_t>(s.preferred, lo, hi);
    if (requested == 0 || s.granularity == 0 || lo == hi) {
        return static_cast<std::uint32_t>(s.granularity == 0 || requested == 0 ? preferred : lo);
    }
    const std::int64_t want = std::clamp<std::int64_t>(requested, lo, hi);
    if (s.granularity < 0) { // powers of two within [lo, hi]
        std::int64_t best = 0;
        for (std::int64_t p = 1; p <= hi; p *= 2) {
            if (p >= lo && (best == 0 || std::llabs(p - want) < std::llabs(best - want))) best = p;
        }
        return static_cast<std::uint32_t>(best != 0 ? best : preferred);
    }
    const std::int64_t step = s.granularity;
    const std::int64_t steps = (want - lo + step / 2) / step;
    return static_cast<std::uint32_t>(std::min(hi, lo + steps * step));
}

std::optional<audio::SampleFormat> sampleFormat(std::int32_t asioType) {
    switch (asioType) {
    case kInt16LSB: return audio::SampleFormat::Int16;
    case kInt24LSB: return audio::SampleFormat::Int24;
    case kInt32LSB: return audio::SampleFormat::Int32;
    case kFloat32LSB: return audio::SampleFormat::Float32;
    case kInt32LSB24: return audio::SampleFormat::Int24In32;
    default: return std::nullopt;
    }
}

std::string deviceUid(const std::string& driverName) { return std::string(kUidPrefix) + driverName; }

std::optional<std::string> driverNameOf(const std::string& uid) {
    if (uid.size() <= kUidPrefix.size() || uid.compare(0, kUidPrefix.size(), kUidPrefix) != 0) return std::nullopt;
    return uid.substr(kUidPrefix.size());
}

} // namespace hep::asio
