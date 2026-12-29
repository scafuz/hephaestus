// hep_netaudio datagrams: round trip, authentication, every malformed case refused.

#include "hep/netaudio/wire.hpp"

#include <gtest/gtest.h>

#include <numeric>
#include <vector>

using namespace hep::netaudio;

namespace {

SessionKey keyOf(std::uint8_t first) {
    SessionKey k{};
    std::iota(k.begin(), k.end(), first);
    return k;
}

std::vector<float> ramp(std::size_t n) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = static_cast<float>(i) * 0.001f - 0.5f;
    return v;
}

} // namespace

TEST(NetaudioWire, SipHashMatchesTheReferenceVectors) {
    const SessionKey key = keyOf(0);
    EXPECT_EQ(siphash24(key, {}), 0x726fdb47dd0e0e31ULL);
    std::vector<std::uint8_t> msg(15);
    std::iota(msg.begin(), msg.end(), std::uint8_t{0});
    EXPECT_EQ(siphash24(key, msg), 0xa129ca6149be45e5ULL);
    msg.resize(8);
    EXPECT_EQ(siphash24(key, msg), 0x93f5f5799a932462ULL);
}

TEST(NetaudioWire, AFragmentRoundTrips) {
    const auto key = keyOf(7);
    const std::uint32_t channels = 2, block = 256;
    const auto in = ramp(channels * block);
    const std::uint16_t frames = static_cast<std::uint16_t>(framesPerDatagram(channels));
    ASSERT_GT(frames, 100u);
    Header h{Kind::ToUnit, channels, kOffline, 42, 1234, block, 100, static_cast<std::uint16_t>(std::min<std::uint32_t>(frames, block - 100))};
    std::vector<std::uint8_t> datagram(kMaxDatagram);
    const auto size = encode(h, in.data(), key, datagram);
    ASSERT_GT(size, 0u);
    ASSERT_LE(size, kMaxDatagram);
    std::vector<float> out(channels * block, 0.0f);
    const auto got = decode({datagram.data(), size}, key, out.data(), out.size());
    ASSERT_TRUE(got);
    EXPECT_EQ(got->session, 42u);
    EXPECT_EQ(got->sequence, 1234u);
    EXPECT_EQ(got->flags, kOffline);
    for (std::uint32_t c = 0; c < channels; ++c) {
        for (std::uint32_t f = h.firstFrame; f < std::uint32_t{h.firstFrame} + h.frames; ++f) EXPECT_EQ(out[c * block + f], in[c * block + f]);
        EXPECT_EQ(out[c * block + 0], 0.0f); // outside the fragment: untouched
    }
}

TEST(NetaudioWire, AWrongKeyOrATamperedByteIsRefused) {
    const auto key = keyOf(1);
    const auto in = ramp(64);
    Header h{Kind::FromUnit, 1, 0, 9, 1, 64, 0, 64};
    std::vector<std::uint8_t> d(kMaxDatagram);
    const auto size = encode(h, in.data(), key, d);
    ASSERT_GT(size, 0u);
    std::vector<float> out(64);
    EXPECT_FALSE(decode({d.data(), size}, keyOf(2), out.data(), out.size()));
    d[kHeaderBytes + 5] ^= 1;
    EXPECT_FALSE(decode({d.data(), size}, key, out.data(), out.size()));
}

TEST(NetaudioWire, InconsistentHeadersAreRefused) {
    const auto key = keyOf(3);
    const auto in = ramp(4096);
    std::vector<std::uint8_t> d(kMaxDatagram);
    EXPECT_EQ(encode({Kind::ToUnit, 0, 0, 1, 1, 64, 0, 64}, in.data(), key, d), 0u);   // no channels
    EXPECT_EQ(encode({Kind::ToUnit, 1, 0, 1, 1, 64, 60, 8}, in.data(), key, d), 0u);   // past the block
    EXPECT_EQ(encode({Kind::ToUnit, 2, 0, 1, 1, 2048, 0, 2048}, in.data(), key, d), 0u); // over one datagram
    const auto size = encode({Kind::ToUnit, 1, 0, 1, 1, 64, 0, 64}, in.data(), key, d);
    ASSERT_GT(size, 0u);
    std::vector<float> small(32);
    EXPECT_FALSE(decode({d.data(), size}, key, small.data(), small.size())); // no room for the block
    std::vector<float> out(64);
    EXPECT_FALSE(decode({d.data(), size - 1}, key, out.data(), out.size())); // truncated
    EXPECT_FALSE(decode({d.data(), 10}, key, out.data(), out.size()));
}
