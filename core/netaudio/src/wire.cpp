#include "hep/netaudio/wire.hpp"

#include <cstring>

namespace hep::netaudio {
namespace {

void put16(std::uint8_t* p, std::uint16_t v) noexcept {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(std::uint8_t* p, std::uint32_t v) noexcept {
    for (int i = 0; i < 4; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
void put64(std::uint8_t* p, std::uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (8 * i));
}
std::uint16_t get16(const std::uint8_t* p) noexcept { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t get32(const std::uint8_t* p) noexcept {
    std::uint32_t v = 0;
    for (int i = 3; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}
std::uint64_t get64(const std::uint8_t* p) noexcept {
    std::uint64_t v = 0;
    for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
    return v;
}

std::uint64_t rotl(std::uint64_t x, int b) noexcept { return (x << b) | (x >> (64 - b)); }

void sipround(std::uint64_t& v0, std::uint64_t& v1, std::uint64_t& v2, std::uint64_t& v3) noexcept {
    v0 += v1; v1 = rotl(v1, 13); v1 ^= v0; v0 = rotl(v0, 32);
    v2 += v3; v3 = rotl(v3, 16); v3 ^= v2;
    v0 += v3; v3 = rotl(v3, 21); v3 ^= v0;
    v2 += v1; v1 = rotl(v1, 17); v1 ^= v2; v2 = rotl(v2, 32);
}

bool consistent(const Header& h) noexcept {
    return h.channels > 0 && h.channels <= kMaxChannels && h.blockFrames > 0 && h.blockFrames <= kMaxBlockFrames &&
           h.frames > 0 && static_cast<std::uint32_t>(h.firstFrame) + h.frames <= h.blockFrames &&
           (h.kind == Kind::ToUnit || h.kind == Kind::FromUnit);
}

// Samples are float32 little-endian, as on every target.
static_assert(sizeof(float) == 4);

} // namespace

std::uint64_t siphash24(const SessionKey& key, std::span<const std::uint8_t> data) noexcept {
    const std::uint64_t k0 = get64(key.data());
    const std::uint64_t k1 = get64(key.data() + 8);
    std::uint64_t v0 = 0x736f6d6570736575ULL ^ k0;
    std::uint64_t v1 = 0x646f72616e646f6dULL ^ k1;
    std::uint64_t v2 = 0x6c7967656e657261ULL ^ k0;
    std::uint64_t v3 = 0x7465646279746573ULL ^ k1;
    const std::size_t whole = data.size() / 8 * 8;
    for (std::size_t i = 0; i < whole; i += 8) {
        const std::uint64_t m = get64(data.data() + i);
        v3 ^= m;
        sipround(v0, v1, v2, v3);
        sipround(v0, v1, v2, v3);
        v0 ^= m;
    }
    std::uint64_t last = static_cast<std::uint64_t>(data.size()) << 56;
    for (std::size_t i = whole; i < data.size(); ++i) last |= static_cast<std::uint64_t>(data[i]) << (8 * (i - whole));
    v3 ^= last;
    sipround(v0, v1, v2, v3);
    sipround(v0, v1, v2, v3);
    v0 ^= last;
    v2 ^= 0xff;
    for (int i = 0; i < 4; ++i) sipround(v0, v1, v2, v3);
    return v0 ^ v1 ^ v2 ^ v3;
}

std::uint32_t framesPerDatagram(std::uint32_t channels) noexcept {
    if (channels == 0) return 0;
    return static_cast<std::uint32_t>((kMaxDatagram - kHeaderBytes - kTagBytes) / (4 * channels));
}

std::size_t encode(const Header& h, const float* planar, const SessionKey& key, std::span<std::uint8_t> out) noexcept {
    if (!consistent(h) || h.frames > framesPerDatagram(h.channels)) return 0;
    const std::size_t samples = static_cast<std::size_t>(h.frames) * h.channels;
    const std::size_t size = kHeaderBytes + samples * 4 + kTagBytes;
    if (out.size() < size) return 0;
    std::uint8_t* p = out.data();
    put32(p, kMagic);
    p[4] = kVersion;
    p[5] = static_cast<std::uint8_t>(h.kind);
    p[6] = h.channels;
    p[7] = h.flags;
    put32(p + 8, h.session);
    put32(p + 12, h.sequence);
    put16(p + 16, h.blockFrames);
    put16(p + 18, h.firstFrame);
    put16(p + 20, h.frames);
    put16(p + 22, 0);
    std::uint8_t* s = p + kHeaderBytes;
    for (std::uint32_t c = 0; c < h.channels; ++c) {
        std::memcpy(s, planar + static_cast<std::size_t>(c) * h.blockFrames + h.firstFrame, h.frames * 4u);
        s += h.frames * 4u;
    }
    put64(s, siphash24(key, {p, size - kTagBytes}));
    return size;
}

std::optional<Header> decode(std::span<const std::uint8_t> d, const SessionKey& key, float* planar,
                             std::size_t planarCapacity) noexcept {
    if (d.size() < kHeaderBytes + kTagBytes || get32(d.data()) != kMagic || d[4] != kVersion) return std::nullopt;
    Header h;
    h.kind = static_cast<Kind>(d[5]);
    h.channels = d[6];
    h.flags = d[7];
    h.session = get32(d.data() + 8);
    h.sequence = get32(d.data() + 12);
    h.blockFrames = get16(d.data() + 16);
    h.firstFrame = get16(d.data() + 18);
    h.frames = get16(d.data() + 20);
    if (!consistent(h)) return std::nullopt;
    const std::size_t samples = static_cast<std::size_t>(h.frames) * h.channels;
    if (d.size() != kHeaderBytes + samples * 4 + kTagBytes) return std::nullopt;
    if (static_cast<std::size_t>(h.channels) * h.blockFrames > planarCapacity) return std::nullopt;
    // Constant time is not needed: the tag is checked once per datagram, and a
    // forger learns nothing usable from the timing of a 64-bit compare.
    if (siphash24(key, d.first(d.size() - kTagBytes)) != get64(d.data() + d.size() - kTagBytes)) return std::nullopt;
    const std::uint8_t* s = d.data() + kHeaderBytes;
    for (std::uint32_t c = 0; c < h.channels; ++c) {
        std::memcpy(planar + static_cast<std::size_t>(c) * h.blockFrames + h.firstFrame, s, h.frames * 4u);
        s += h.frames * 4u;
    }
    return h;
}

} // namespace hep::netaudio
