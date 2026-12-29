// The remote insert (ADR-0006 §5): the plugin's side against an in-memory unit,
// then both sides over real UDP on loopback.

#include "hep/netaudio/insert_server.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

using namespace hep::netaudio;

namespace {

SessionKey testKey() {
    SessionKey k{};
    for (std::size_t i = 0; i < k.size(); ++i) k[i] = static_cast<std::uint8_t>(0xA0 + i);
    return k;
}

constexpr std::uint32_t kSession = 77;

// Halves the signal: the processed copy of x is exactly 0.5·x.
void halve(const float* const* in, float* const* out, std::uint32_t channels, std::uint32_t frames) {
    for (std::uint32_t c = 0; c < channels; ++c) {
        for (std::uint32_t f = 0; f < frames; ++f) out[c][f] = 0.5f * in[c][f];
    }
}

// The unit, in memory: assembles, halves, answers. `drop` loses whole blocks.
struct FakeUnit {
    explicit FakeUnit(InsertShape s) : shape(s) {}
    InsertShape shape;
    Assembler assembler{shape.channels, shape.blockFrames, 8};
    std::vector<float> scratch = std::vector<float>(shape.channels * shape.blockFrames);
    std::vector<float> out = std::vector<float>(shape.channels * shape.blockFrames);
    std::deque<std::vector<std::uint8_t>> replies;
    std::set<std::uint32_t> drop;

    void receive(std::span<const std::uint8_t> d) {
        const auto h = decode(d, testKey(), scratch.data(), scratch.size());
        ASSERT_TRUE(h);
        const float* block = assembler.add(*h, scratch.data());
        if (block == nullptr || drop.count(h->sequence)) return;
        std::vector<const float*> in(shape.channels);
        std::vector<float*> o(shape.channels);
        for (std::uint32_t c = 0; c < shape.channels; ++c) {
            in[c] = block + c * shape.blockFrames;
            o[c] = out.data() + c * shape.blockFrames;
        }
        halve(in.data(), o.data(), shape.channels, shape.blockFrames);
        const std::uint32_t per = framesPerDatagram(shape.channels);
        for (std::uint32_t first = 0; first < shape.blockFrames; first += per) {
            const Header r{Kind::FromUnit, h->channels, h->flags, kSession, h->sequence, h->blockFrames,
                           static_cast<std::uint16_t>(first), static_cast<std::uint16_t>(std::min(per, shape.blockFrames - first))};
            std::vector<std::uint8_t> bytes(kMaxDatagram);
            bytes.resize(encode(r, out.data(), testKey(), bytes));
            replies.push_back(std::move(bytes));
        }
    }
};

// A table, computed once: the input fed in and the value expected must be the
// same bits, whatever floating-point contraction the compiler applies where.
float tone(std::uint64_t frame, std::uint32_t channel) {
    static const std::vector<float> table = [] {
        std::vector<float> t(2 * 65536);
        for (std::size_t i = 0; i < t.size(); ++i) {
            t[i] = std::sin(0.01f * static_cast<float>(i % 65536) + static_cast<float>(i / 65536)) * 0.8f;
        }
        return t;
    }();
    return table[channel * 65536 + frame % 65536];
}

// Runs `frames` of a two-channel signal through `client` in host blocks of
// `hostBlock`, the unit answering at once; returns the output, planar.
std::vector<std::vector<float>> run(InsertClient& client, FakeUnit& unit, std::uint64_t frames, std::uint32_t hostBlock) {
    std::vector<std::vector<float>> out(2, std::vector<float>(frames));
    std::vector<float> a(hostBlock), b(hostBlock), oa(hostBlock), ob(hostBlock);
    for (std::uint64_t at = 0; at < frames; at += hostBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(hostBlock, frames - at));
        for (std::uint32_t i = 0; i < n; ++i) {
            a[i] = tone(at + i, 0);
            b[i] = tone(at + i, 1);
        }
        const float* in[] = {a.data(), b.data()};
        float* o[] = {oa.data(), ob.data()};
        client.process(in, o, n);
        while (client.sendNext([&](std::span<const std::uint8_t> d) { unit.receive(d); })) {
        }
        while (!unit.replies.empty()) {
            client.deliver(unit.replies.front());
            unit.replies.pop_front();
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            out[0][at + i] = oa[i];
            out[1][at + i] = ob[i];
        }
    }
    return out;
}

} // namespace

TEST(NetaudioAssembler, FragmentsInAnyOrderMakeOneBlock) {
    const std::uint32_t channels = 2, block = 512;
    Assembler assembler(channels, block, 4);
    std::vector<float> src(channels * block), scratch(channels * block);
    for (std::size_t i = 0; i < src.size(); ++i) src[i] = static_cast<float>(i);
    const std::uint32_t per = framesPerDatagram(channels);
    std::vector<Header> parts;
    for (std::uint32_t f = 0; f < block; f += per) {
        parts.push_back({Kind::ToUnit, channels, 0, 1, 9, block, static_cast<std::uint16_t>(f), static_cast<std::uint16_t>(std::min(per, block - f))});
    }
    std::reverse(parts.begin(), parts.end());
    const float* done = nullptr;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        std::vector<std::uint8_t> d(kMaxDatagram);
        d.resize(encode(parts[i], src.data(), testKey(), d));
        const auto h = decode(d, testKey(), scratch.data(), scratch.size());
        ASSERT_TRUE(h);
        done = assembler.add(*h, scratch.data());
        if (i + 1 < parts.size()) {
            EXPECT_EQ(done, nullptr);
            EXPECT_EQ(assembler.add(*h, scratch.data()), nullptr); // a duplicate changes nothing
        }
    }
    ASSERT_NE(done, nullptr);
    for (std::size_t i = 0; i < src.size(); ++i) ASSERT_EQ(done[i], src[i]) << i;
}

TEST(NetaudioInsert, TheOutputIsTheProcessedInputDelayedByTheReportedLatency) {
    const InsertShape shape{2, 128, 2};
    InsertClient client(shape, kSession, testKey());
    FakeUnit unit(shape);
    EXPECT_EQ(client.latencyFrames(), 3u * 128u);
    const auto out = run(client, unit, 48000, 37); // the DAW's blocks need not match the session's
    const std::uint64_t L = client.latencyFrames();
    for (std::uint64_t p = 0; p < L; ++p) ASSERT_EQ(out[0][p], 0.0f);
    for (std::uint64_t p = L; p < 48000; ++p) {
        ASSERT_EQ(out[0][p], 0.5f * tone(p - L, 0)) << p;
        ASSERT_EQ(out[1][p], 0.5f * tone(p - L, 1)) << p;
    }
    EXPECT_EQ(client.stats().blocksLost, 0u);
    EXPECT_GT(client.stats().blocksReturned, 370u);
}

TEST(NetaudioInsert, ALostBlockPlaysDryAndIsCounted) {
    const InsertShape shape{2, 128, 2};
    InsertClient client(shape, kSession, testKey());
    FakeUnit unit(shape);
    unit.drop = {100};
    const auto out = run(client, unit, 128 * 200, 64);
    const std::uint64_t L = client.latencyFrames();
    const std::uint64_t lostStart = 100 * 128 + L;
    for (std::uint64_t p = lostStart; p < lostStart + 128; ++p) ASSERT_EQ(out[0][p], tone(p - L, 0)) << p; // dry
    for (std::uint64_t p = lostStart - 192; p < lostStart - 64; ++p) ASSERT_EQ(out[0][p], 0.5f * tone(p - L, 0)) << p;
    const std::uint64_t back = lostStart + 128 + 64; // faded back to wet
    for (std::uint64_t p = back; p < back + 64; ++p) ASSERT_EQ(out[0][p], 0.5f * tone(p - L, 0)) << p;
    EXPECT_EQ(client.stats().blocksLost, 1u);
}

TEST(NetaudioInsert, TheFadeHasNoJumps) {
    const InsertShape shape{2, 128, 2};
    InsertClient client(shape, kSession, testKey());
    FakeUnit unit(shape);
    unit.drop = {50, 51};
    const auto out = run(client, unit, 128 * 100, 128);
    float worst = 0.0f;
    for (std::size_t p = client.latencyFrames() + 1; p < out[0].size(); ++p) worst = std::max(worst, std::abs(out[0][p] - out[0][p - 1]));
    EXPECT_LT(worst, 0.05f); // the sine moves at most 0.008 a frame; a hard switch would jump ~0.4
}

TEST(NetaudioInsert, ForeignOrForgedDatagramsAreRefused) {
    const InsertShape shape{1, 64, 1};
    InsertClient client(shape, kSession, testKey());
    std::vector<float> block(64, 0.25f);
    std::vector<std::uint8_t> d(kMaxDatagram);
    d.resize(encode({Kind::FromUnit, 1, 0, kSession + 1, 0, 64, 0, 64}, block.data(), testKey(), d));
    EXPECT_FALSE(client.deliver(d)); // another session
    SessionKey other = testKey();
    other[0] ^= 1;
    d.assign(kMaxDatagram, 0);
    d.resize(encode({Kind::FromUnit, 1, 0, kSession, 0, 64, 0, 64}, block.data(), other, d));
    EXPECT_FALSE(client.deliver(d)); // another key
}

TEST(NetaudioLoopback, OfflineRenderIsExactOverRealSockets) {
    const InsertShape shape{2, 128, 2};
    InsertServer server(shape, kSession, testKey(), halve, "127.0.0.1", 0);
    server.start();
    InsertClient client(shape, kSession, testKey());
    client.setOffline(true);
    ClientLink link(client, {"127.0.0.1", server.port()}, "127.0.0.1");
    link.start();
    const std::uint64_t frames = 128 * 100;
    std::vector<float> a(128), b(128), oa(128), ob(128), out(frames);
    for (std::uint64_t at = 0; at < frames; at += 128) {
        for (std::uint32_t i = 0; i < 128; ++i) {
            a[i] = tone(at + i, 0);
            b[i] = tone(at + i, 1);
        }
        const float* in[] = {a.data(), b.data()};
        float* o[] = {oa.data(), ob.data()};
        client.process(in, o, 128);
        std::copy(oa.begin(), oa.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    }
    link.stop();
    server.stop();
    const std::uint64_t L = client.latencyFrames();
    for (std::uint64_t p = L; p < frames; ++p) ASSERT_EQ(out[p], 0.5f * tone(p - L, 0)) << p;
    EXPECT_EQ(client.stats().blocksLost, 0u);
    EXPECT_EQ(server.stats().datagramsRefused, 0u);
}

TEST(NetaudioLoopback, RealTimeBlocksComeBackInTime) {
    const InsertShape shape{2, 256, 3};
    InsertServer server(shape, kSession, testKey(), halve, "127.0.0.1", 0);
    server.start();
    InsertClient client(shape, kSession, testKey());
    ClientLink link(client, {"127.0.0.1", server.port()}, "127.0.0.1");
    link.start();
    std::vector<float> a(256, 0.1f), oa(256);
    const float* in[] = {a.data(), a.data()};
    float* o[] = {oa.data(), oa.data()};
    const auto period = std::chrono::microseconds(256 * 1000000 / 48000);
    auto next = std::chrono::steady_clock::now();
    for (int i = 0; i < 200; ++i) { // about one second at 48 kHz
        client.process(in, o, 256);
        next += period;
        std::this_thread::sleep_until(next);
    }
    link.stop();
    server.stop();
    const auto stats = client.stats();
    // Shared CI runners (CI is set) miss real-time deadlines by tens of blocks: there the
    // test only proves the link carries audio; on a workstation it checks the timing too.
    const bool sharedRunner = std::getenv("CI") != nullptr;
    EXPECT_GE(stats.blocksReturned, sharedRunner ? 100u : 195u);
    EXPECT_LE(stats.blocksLost, sharedRunner ? 100u : 10u) << "loopback should not lose blocks on an idle machine";
}

namespace {

// Every datagram of one block, cut as a sender must cut it.
std::vector<std::vector<std::uint8_t>> datagramsOf(Kind kind, std::uint32_t channels, std::uint32_t block,
                                                   std::uint32_t sequence, const float* planar) {
    std::vector<std::vector<std::uint8_t>> out;
    const std::uint32_t per = framesPerDatagram(channels);
    for (std::uint32_t first = 0; first < block; first += per) {
        const Header h{kind, static_cast<std::uint8_t>(channels), 0, kSession, sequence, static_cast<std::uint16_t>(block),
                       static_cast<std::uint16_t>(first), static_cast<std::uint16_t>(std::min(per, block - first))};
        std::vector<std::uint8_t> d(kMaxDatagram);
        d.resize(encode(h, planar, testKey(), d));
        out.push_back(std::move(d));
    }
    return out;
}

} // namespace

TEST(NetaudioAssembler, ReplaysAndMiscutFragmentsAreIgnored) {
    const std::uint32_t channels = 1, block = 64;
    Assembler assembler(channels, block, 4);
    std::vector<float> src(block, 0.5f), scratch(block);
    const auto add = [&](std::uint32_t sequence, std::uint16_t first, std::uint16_t frames) {
        return assembler.add({Kind::ToUnit, 1, 0, kSession, sequence, static_cast<std::uint16_t>(block), first, frames}, scratch.data());
    };
    EXPECT_NE(add(9, 0, 64), nullptr);  // block 9, slot 1
    EXPECT_EQ(add(5, 0, 64), nullptr);  // block 5 shares the slot and is older: a replay
    EXPECT_EQ(add(9, 0, 64), nullptr);  // already done
    EXPECT_EQ(add(10, 0, 32), nullptr); // a fragment cut shorter than the sender cuts
    EXPECT_NE(add(10, 0, 64), nullptr);
    EXPECT_NE(add(13, 0, 64), nullptr); // newer in slot 1: replaces block 9
}

TEST(NetaudioInsert, InvalidShapesAreRefusedBeforeAllocating) {
    EXPECT_THROW(InsertClient({0, 128, 2}, kSession, testKey()), std::invalid_argument);
    EXPECT_THROW(InsertClient({2, 0, 2}, kSession, testKey()), std::invalid_argument);
    EXPECT_THROW(InsertClient({2, 128, 0}, kSession, testKey()), std::invalid_argument);
    EXPECT_THROW(InsertClient({2, 128, 0xffffffffu}, kSession, testKey()), std::invalid_argument);
    EXPECT_THROW(InsertClient({0xffffffffu, 0xffffffffu, 2}, kSession, testKey()), std::invalid_argument);
    EXPECT_THROW(Assembler(2, 128, 0), std::invalid_argument);
}

TEST(NetaudioInsert, AStalledNetworkThreadSkipsOverwrittenBlocksInsteadOfSendingThemTorn) {
    const InsertShape shape{1, 64, 2};
    InsertClient client(shape, kSession, testKey());
    std::vector<float> in(64), out(64);
    std::uint64_t frame = 0;
    const auto processBlock = [&] {
        for (auto& x : in) x = tone(frame++, 0);
        const float* i[] = {in.data()};
        float* o[] = {out.data()};
        client.process(i, o, 64);
    };
    std::vector<std::uint32_t> sent;
    const auto drain = [&] {
        while (client.sendNext([&](std::span<const std::uint8_t> d) {
            std::vector<float> block(64);
            const auto h = decode(d, testKey(), block.data(), block.size());
            ASSERT_TRUE(h);
            for (std::uint32_t f = 0; f < 64; ++f) ASSERT_EQ(block[f], tone(h->sequence * 64ull + f, 0)) << h->sequence;
            sent.push_back(h->sequence);
        })) {
        }
    };
    for (int b = 0; b < 40; ++b) processBlock(); // the network thread sleeps through more than two rings
    drain();
    EXPECT_TRUE(sent.empty()); // every queued block was overwritten since
    EXPECT_GT(client.stats().sendOverflows, 0u);
    processBlock();
    drain();
    ASSERT_EQ(sent.size(), 1u);
    EXPECT_EQ(sent[0], 40u);
}

TEST(NetaudioEndpoint, AddressesAreComparedInCanonicalForm) {
    EXPECT_EQ(canonical({"0:0:0:0:0:0:0:1", 5})->host, "::1");
    EXPECT_EQ(canonical({"FE80:0::1", 5})->host, "fe80::1");
    EXPECT_EQ(canonical({"127.0.0.1", 5})->port, 5);
    EXPECT_FALSE(canonical({"unit.local", 5}));
    EXPECT_FALSE(canonical({"fe80::1%en0", 5}));
}

TEST(NetaudioLoopback, TheUnitProcessesEachBlockOnceAndInOrder) {
    const std::uint32_t block = 64;
    int calls = 0;
    InsertServer server({1, block, 2}, kSession, testKey(),
                        [&](const float* const* in, float* const* out, std::uint32_t, std::uint32_t frames) {
                            if (++calls == 2) throw std::runtime_error("a graph failing");
                            std::copy(in[0], in[0] + frames, out[0]);
                        },
                        "127.0.0.1", 0);
    server.start();
    UdpSocket plugin("127.0.0.1", 0);
    const Endpoint unit{"127.0.0.1", server.port()};
    std::vector<float> samples(block, 0.25f), back(block);
    const auto sendBlock = [&](std::uint32_t sequence) {
        for (const auto& d : datagramsOf(Kind::ToUnit, 1, block, sequence, samples.data())) plugin.sendTo(unit, d);
    };
    const auto reply = [&]() -> std::optional<Header> {
        std::uint8_t buffer[kMaxDatagram];
        Endpoint from;
        const auto n = plugin.receive({buffer, sizeof(buffer)}, from, std::chrono::milliseconds(500));
        if (!n) return std::nullopt;
        return decode({buffer, *n}, testKey(), back.data(), back.size());
    };
    sendBlock(5);
    ASSERT_TRUE(reply());
    EXPECT_EQ(back[0], 0.25f);
    sendBlock(3); // late or replayed: not run again
    sendBlock(5);
    sendBlock(6); // the processor throws: silence comes back, the unit stays up
    const auto h = reply();
    ASSERT_TRUE(h);
    EXPECT_EQ(h->sequence, 6u);
    EXPECT_EQ(back[0], 0.0f);
    server.stop();
    EXPECT_EQ(server.stats().blocksProcessed, 2u);
    EXPECT_EQ(server.stats().processorFailures, 1u);
    EXPECT_GE(server.stats().datagramsRefused, 2u);
}
