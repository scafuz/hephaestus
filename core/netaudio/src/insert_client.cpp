#include "hep/netaudio/insert_client.hpp"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <thread>

namespace hep::netaudio {

// A seqlock: `state` is 2·(block + 1) when the samples hold that block, odd
// while the network thread writes them. Samples are relaxed atomics, so the
// audio thread reading a block being replaced is a retry, never a data race.
struct InsertClient::Received {
    std::atomic<std::uint64_t> state{0};
    std::unique_ptr<std::atomic<float>[]> samples;
};

namespace {

constexpr std::uint32_t kMaxFadeFrames = 64;

std::uint32_t ringFor(std::uint32_t latencyBlocks) {
    return std::bit_ceil(2 * (latencyBlocks + 2) + 4); // room for the round trip, twice, and late arrivals
}

} // namespace

InsertShape InsertClient::checked(InsertShape shape) {
    if (shape.channels == 0 || shape.channels > kMaxChannels || shape.blockFrames == 0 ||
        shape.blockFrames > kMaxBlockFrames || shape.latencyBlocks == 0 || shape.latencyBlocks > kMaxLatencyBlocks) {
        throw std::invalid_argument("netaudio: invalid insert shape");
    }
    return shape;
}

InsertClient::InsertClient(InsertShape shape, std::uint32_t session, const SessionKey& key)
    : shape_(checked(shape)), session_(session), key_(key), ringBlocks_(ringFor(shape_.latencyBlocks)),
      fadeFrames_(std::max<std::uint32_t>(1, std::min(kMaxFadeFrames, shape_.blockFrames / 2))),
      input_(std::make_unique<std::atomic<float>[]>(static_cast<std::size_t>(shape_.channels) * ringBlocks_ * shape_.blockFrames)),
      queue_(ringBlocks_), received_(std::make_unique<Received[]>(ringBlocks_)),
      outgoing_(static_cast<std::size_t>(shape_.channels) * shape_.blockFrames, 0.0f), incoming_(outgoing_.size(), 0.0f),
      assembler_(shape_.channels, shape_.blockFrames, ringBlocks_), current_(outgoing_.size(), 0.0f) {
    for (std::uint32_t i = 0; i < ringBlocks_; ++i) received_[i].samples = std::make_unique<std::atomic<float>[]>(current_.size());
}

InsertClient::~InsertClient() = default;

namespace {
// The state a slot has when it holds `block`: sequences travel as 32 bits.
std::uint64_t stateOf(std::uint64_t block) noexcept { return 2 * ((block & 0xffffffffULL) + 1); }
} // namespace

bool InsertClient::ready(std::uint64_t block) const noexcept {
    return received_[block % ringBlocks_].state.load(std::memory_order_acquire) == stateOf(block);
}

void InsertClient::waitInOffline(std::uint64_t block) noexcept {
    if (!offline_.load(std::memory_order_relaxed) || unitSilent_) return;
    const auto deadline = std::chrono::steady_clock::now() + kOfflineWait;
    while (!ready(block)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            unitSilent_ = true; // the rest of the bounce goes on dry until a block comes back
            return;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
}

bool InsertClient::fetch(std::uint64_t block) noexcept {
    const Received& r = received_[block % ringBlocks_];
    const std::uint64_t expected = stateOf(block);
    if (r.state.load(std::memory_order_acquire) != expected) return false;
    for (std::size_t i = 0; i < current_.size(); ++i) current_[i] = r.samples[i].load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    return r.state.load(std::memory_order_relaxed) == expected; // not replaced while copying
}

void InsertClient::outputFrame(std::uint64_t p, float* const* out, std::uint32_t i) noexcept {
    const std::uint32_t B = shape_.blockFrames;
    const std::uint64_t L = latencyFrames();
    const std::size_t R = static_cast<std::size_t>(ringBlocks_) * B;
    if (p < L) { // before the first block can be back: the delayed input is silence
        for (std::uint32_t c = 0; c < shape_.channels; ++c) out[c][i] = 0.0f;
        return;
    }
    const std::uint64_t q = p - L;
    const std::uint64_t block = q / B;
    const std::uint32_t offset = static_cast<std::uint32_t>(q % B);
    if (offset == 0) {
        waitInOffline(block);
        currentWet_ = fetch(block);
        if (currentWet_) unitSilent_ = false;
        if (!currentWet_) {
            lost_.fetch_add(1, std::memory_order_relaxed);
            // Nothing to fade from: the wet samples are not there. Normally the
            // tail of the previous block has already faded to dry; only a slot
            // replaced between the check and here (rare) snaps.
            gain_ = 0.0f;
        }
        nextWet_ = true;
    }
    if (offset == B - fadeFrames_) {
        waitInOffline(block + 1); // already sent: L ≥ 2 blocks
        nextWet_ = ready(block + 1);
    } // fade out over this block's end if the next is missing
    const float target = currentWet_ && (offset < B - fadeFrames_ || nextWet_) ? 1.0f : 0.0f;
    const float step = 1.0f / static_cast<float>(fadeFrames_);
    gain_ = target > gain_ ? std::min(target, gain_ + step) : std::max(target, gain_ - step);
    const std::size_t dryAt = q % R;
    for (std::uint32_t c = 0; c < shape_.channels; ++c) {
        const float dry = input_[c * R + dryAt].load(std::memory_order_relaxed);
        const float wet = currentWet_ ? current_[static_cast<std::size_t>(c) * B + offset] : 0.0f;
        out[c][i] = gain_ * wet + (1.0f - gain_) * dry;
    }
}

void InsertClient::process(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
    const std::uint32_t B = shape_.blockFrames;
    const std::size_t R = static_cast<std::size_t>(ringBlocks_) * B;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const std::uint64_t p = position_;
        if (p % B == 0) { // a seqlock writer: announce the block, then overwrite its ring slot
            writing_.store(static_cast<std::uint32_t>(p / B), std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_release);
        }
        for (std::uint32_t c = 0; c < shape_.channels; ++c) {
            input_[c * R + p % R].store(in[c][i], std::memory_order_relaxed); // before out: in place is fine
        }
        outputFrame(p, out, i);
        position_ = p + 1;
        if (position_ % B != 0) continue;
        const std::uint32_t tail = queueTail_.load(std::memory_order_relaxed);
        if (tail - queueHead_.load(std::memory_order_acquire) >= ringBlocks_ - 2) { // older entries are being overwritten
            overflows_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        queue_[tail % ringBlocks_].store(static_cast<std::uint32_t>(position_ / B - 1), std::memory_order_relaxed);
        queueTail_.store(tail + 1, std::memory_order_release);
    }
}

bool InsertClient::takeOutgoing(std::uint32_t& sequence) noexcept {
    while (!takeOne(sequence)) {
        if (queueHead_.load(std::memory_order_relaxed) == queueTail_.load(std::memory_order_acquire)) return false;
    }
    return true;
}

bool InsertClient::takeOne(std::uint32_t& sequence) noexcept {
    const std::uint32_t head = queueHead_.load(std::memory_order_relaxed);
    if (head == queueTail_.load(std::memory_order_acquire)) return false;
    sequence = queue_[head % ringBlocks_].load(std::memory_order_relaxed);
    queueHead_.store(head + 1, std::memory_order_release);
    const std::uint32_t B = shape_.blockFrames;
    const std::size_t R = static_cast<std::size_t>(ringBlocks_) * B;
    const std::uint64_t start = static_cast<std::uint64_t>(sequence) * B;
    for (std::uint32_t c = 0; c < shape_.channels; ++c) {
        for (std::uint32_t f = 0; f < B; ++f) {
            outgoing_[static_cast<std::size_t>(c) * B + f] = input_[c * R + (start + f) % R].load(std::memory_order_relaxed);
        }
    }
    lastSent_.store(sequence, std::memory_order_relaxed);
    // A seqlock reader: if the audio thread has started a block that shares
    // these slots, the copy may be torn and is not sent. 32-bit block units.
    std::atomic_thread_fence(std::memory_order_acquire);
    return writing_.load(std::memory_order_relaxed) - sequence < ringBlocks_;
}

bool InsertClient::deliver(std::span<const std::uint8_t> datagram) noexcept {
    const auto h = decode(datagram, key_, incoming_.data(), incoming_.size());
    if (!h || h->kind != Kind::FromUnit || h->session != session_) return false;
    // Too old (its slot belongs to a newer block) or never sent: refused.
    if (lastSent_.load(std::memory_order_relaxed) - h->sequence >= ringBlocks_ / 2) return false;
    const float* block = assembler_.add(*h, incoming_.data());
    if (block == nullptr) return true;
    Received& r = received_[h->sequence % ringBlocks_];
    r.state.store(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    for (std::size_t i = 0; i < current_.size(); ++i) r.samples[i].store(block[i], std::memory_order_relaxed);
    r.state.store(stateOf(h->sequence), std::memory_order_release);
    returned_.fetch_add(1, std::memory_order_relaxed);
    return true;
}

InsertStats InsertClient::stats() const noexcept {
    return {sent_.load(std::memory_order_relaxed), returned_.load(std::memory_order_relaxed),
            lost_.load(std::memory_order_relaxed), overflows_.load(std::memory_order_relaxed)};
}

} // namespace hep::netaudio
