#pragma once

// The plugin's side of a remote insert (ADR-0006 §5), without sockets: the
// audio thread hands in the DAW's audio and gets back what the unit processed
// k blocks earlier; a network thread moves blocks in and out.
//
// Timing: the audio is cut into fixed blocks of B frames. Block b is complete
// when its last frame arrives and goes out at once; its processed copy is
// played from frame b·B + L, with L = (k + 1)·B, the latency the plugin reports
// to the DAW. A block not back in time is lost: the output crossfades to the dry
// input (delayed by L too, so nothing jumps in time), counts the loss, and
// fades back when blocks return. The audio thread never waits, except in
// offline mode (a bounce), where it waits for each block so the render is exact.
//
// Threads: process() and setOffline() on the audio thread; sendNext() and
// deliver() on ONE network thread (they share its buffers). Each session must
// use a fresh session key: blocks of an earlier session would otherwise replay.

#include "hep/netaudio/assembler.hpp"
#include "hep/netaudio/wire.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace hep::netaudio {

struct InsertShape {
    std::uint32_t channels = 2;
    std::uint32_t blockFrames = 128;
    std::uint32_t latencyBlocks = 2; // k: blocks the round trip may take
};

struct InsertStats {
    std::uint64_t blocksSent = 0;
    std::uint64_t blocksReturned = 0;
    std::uint64_t blocksLost = 0;     // played dry
    std::uint64_t sendOverflows = 0;  // the network thread fell behind
};

inline constexpr auto kOfflineWait = std::chrono::seconds(2); // per block, then dry
inline constexpr std::uint32_t kMaxLatencyBlocks = 64;

class InsertClient {
public:
    // Throws std::invalid_argument for a shape the wire cannot carry.
    InsertClient(InsertShape shape, std::uint32_t session, const SessionKey& key);
    ~InsertClient();
    InsertClient(const InsertClient&) = delete;
    InsertClient& operator=(const InsertClient&) = delete;

    const InsertShape& shape() const noexcept { return shape_; }
    std::uint32_t latencyFrames() const noexcept { return (shape_.latencyBlocks + 1) * shape_.blockFrames; }

    // Audio thread. `in` and `out` have shape().channels channels; any frame count.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept;
    // Render thread, before process(): a bounce waits for every block.
    void setOffline(bool offline) noexcept { offline_.store(offline, std::memory_order_relaxed); }

    // Network thread: the datagrams of the next complete input block, written
    // one by one through `send`. False when no block is waiting. A block the
    // audio thread overwrote before it could leave (this thread fell a ring
    // behind) is skipped, never sent torn.
    template <typename Send> bool sendNext(Send&& send);
    // Network thread: a datagram from the unit. False if it was refused.
    bool deliver(std::span<const std::uint8_t> datagram) noexcept;

    InsertStats stats() const noexcept;

private:
    struct Received; // a block back from the unit, read by the audio thread
    static InsertShape checked(InsertShape shape);
    bool takeOutgoing(std::uint32_t& sequence) noexcept;
    bool takeOne(std::uint32_t& sequence) noexcept;
    bool fetch(std::uint64_t block) noexcept; // into current_, true if there
    bool ready(std::uint64_t block) const noexcept;
    void waitInOffline(std::uint64_t block) noexcept;
    void outputFrame(std::uint64_t p, float* const* out, std::uint32_t i) noexcept;

    InsertShape shape_;
    std::uint32_t session_;
    SessionKey key_;
    std::uint32_t ringBlocks_;
    std::uint32_t fadeFrames_;

    // audio thread → network thread
    std::unique_ptr<std::atomic<float>[]> input_; // channels × (ringBlocks × B), by absolute frame
    std::atomic<std::uint32_t> writing_{0};       // the block whose frames process() is storing
    std::vector<std::atomic<std::uint32_t>> queue_; // block numbers to send
    std::atomic<std::uint32_t> queueHead_{0};
    std::atomic<std::uint32_t> queueTail_{0};

    // network thread → audio thread
    std::unique_ptr<Received[]> received_;
    std::vector<float> outgoing_; // network thread: the block being sent
    std::vector<float> incoming_; // network thread: a decoded datagram
    Assembler assembler_;
    std::atomic<std::uint32_t> lastSent_{0};

    // audio thread only
    std::uint64_t position_ = 0;
    std::vector<float> current_; // the block being played
    bool currentWet_ = false;
    bool nextWet_ = false;
    float gain_ = 1.0f; // exact from the first block; a missing one drops it to 0
    bool unitSilent_ = false; // offline: a wait timed out, do not wait again until a block arrives
    std::atomic<bool> offline_{false};

    std::atomic<std::uint64_t> sent_{0}, returned_{0}, lost_{0}, overflows_{0};
};

template <typename Send> bool InsertClient::sendNext(Send&& send) {
    std::uint32_t sequence = 0;
    if (!takeOutgoing(sequence)) return false; // skips overwritten blocks itself
    const std::uint32_t per = framesPerDatagram(shape_.channels);
    std::uint8_t datagram[kMaxDatagram];
    const std::uint8_t flags = offline_.load(std::memory_order_relaxed) ? kOffline : 0;
    for (std::uint32_t first = 0; first < shape_.blockFrames; first += per) {
        const auto frames = static_cast<std::uint16_t>(std::min(per, shape_.blockFrames - first));
        const Header h{Kind::ToUnit, static_cast<std::uint8_t>(shape_.channels), flags, session_, sequence,
                       static_cast<std::uint16_t>(shape_.blockFrames), static_cast<std::uint16_t>(first), frames};
        const std::size_t size = encode(h, outgoing_.data(), key_, {datagram, sizeof(datagram)});
        if (size > 0) send(std::span<const std::uint8_t>(datagram, size));
    }
    sent_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

} // namespace hep::netaudio
