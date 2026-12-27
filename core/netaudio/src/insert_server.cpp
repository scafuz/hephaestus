#include "hep/netaudio/insert_server.hpp"

#include <algorithm>
#include <stdexcept>

namespace hep::netaudio {
namespace {

// Also the longest a block completed just after a send pass waits to leave:
// choose the latency blocks with it in the budget.
constexpr auto kPoll = std::chrono::milliseconds(1);
constexpr std::uint32_t kServerSlots = 8;
// Datagrams taken per pass before sending again: a flood (from a spoofed
// source address) can cost CPU, never starve the outgoing audio.
constexpr int kMaxDrain = 32;

void passThrough(const float* const* in, float* const* out, std::uint32_t channels, std::uint32_t frames) {
    for (std::uint32_t c = 0; c < channels; ++c) std::copy(in[c], in[c] + frames, out[c]);
}

} // namespace

InsertServer::InsertServer(InsertShape shape, std::uint32_t session, const SessionKey& key, BlockProcessor process,
                           const std::string& host, std::uint16_t port)
    : shape_(shape), session_(session), key_(key), process_(process ? std::move(process) : BlockProcessor(passThrough)),
      socket_(host, port),
      assembler_(shape.channels, shape.blockFrames, kServerSlots),
      scratch_(static_cast<std::size_t>(shape.channels) * shape.blockFrames, 0.0f), output_(scratch_.size(), 0.0f),
      inPtrs_(shape.channels), outPtrs_(shape.channels) {
    for (std::uint32_t c = 0; c < shape.channels; ++c) outPtrs_[c] = output_.data() + static_cast<std::size_t>(c) * shape.blockFrames;
}

InsertServer::~InsertServer() { stop(); }

void InsertServer::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] { run(); });
}

void InsertServer::stop() noexcept {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

ServerStats InsertServer::stats() const noexcept {
    return {processed_.load(std::memory_order_relaxed), refused_.load(std::memory_order_relaxed),
            failures_.load(std::memory_order_relaxed)};
}

void InsertServer::run() noexcept {
    std::uint8_t buffer[kMaxDatagram + 64];
    while (running_.load(std::memory_order_relaxed)) {
        Endpoint from;
        const auto size = socket_.receive({buffer, sizeof(buffer)}, from, kPoll);
        if (size) onDatagram({buffer, *size}, from);
    }
}

void InsertServer::onDatagram(std::span<const std::uint8_t> datagram, const Endpoint& from) noexcept {
    const auto h = decode(datagram, key_, scratch_.data(), scratch_.size());
    if (!h || h->kind != Kind::ToUnit || h->session != session_ || h->channels != shape_.channels ||
        h->blockFrames != shape_.blockFrames) {
        refused_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    // Blocks are processed once and in order: an old one (late or replayed) is
    // dropped, because stateful effects (delays, reverbs) must not run it again.
    if (anyProcessed_ && static_cast<std::int32_t>(h->sequence - lastProcessed_) <= 0) {
        refused_.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    const float* block = assembler_.add(*h, scratch_.data());
    if (block == nullptr) return;
    lastProcessed_ = h->sequence;
    anyProcessed_ = true;
    for (std::uint32_t c = 0; c < shape_.channels; ++c) inPtrs_[c] = block + static_cast<std::size_t>(c) * shape_.blockFrames;
    try {
        process_(inPtrs_.data(), outPtrs_.data(), shape_.channels, shape_.blockFrames);
    } catch (...) { // a failing graph must not take the unit down: the block goes back silent
        std::fill(output_.begin(), output_.end(), 0.0f);
        failures_.fetch_add(1, std::memory_order_relaxed);
    }
    processed_.fetch_add(1, std::memory_order_relaxed);
    const std::uint32_t per = framesPerDatagram(shape_.channels);
    std::uint8_t out[kMaxDatagram];
    for (std::uint32_t first = 0; first < shape_.blockFrames; first += per) {
        const auto frames = static_cast<std::uint16_t>(std::min(per, shape_.blockFrames - first));
        const Header reply{Kind::FromUnit, h->channels, h->flags, session_, h->sequence, h->blockFrames,
                           static_cast<std::uint16_t>(first), frames};
        const std::size_t n = encode(reply, output_.data(), key_, {out, sizeof(out)});
        if (n > 0) socket_.sendTo(from, {out, n});
    }
}

namespace {

Endpoint canonicalOrThrow(const Endpoint& e) {
    auto c = canonical(e);
    if (!c) throw std::runtime_error("not a numeric address: " + e.host);
    return *c;
}

std::string bindHostFor(const Endpoint& unit, const std::string& bindHost) {
    if (!bindHost.empty()) return bindHost;
    return unit.host.find(':') != std::string::npos ? "::" : "0.0.0.0";
}

} // namespace

ClientLink::ClientLink(InsertClient& client, const Endpoint& unit, const std::string& bindHost)
    : client_(client), unit_(canonicalOrThrow(unit)), socket_(bindHostFor(unit_, bindHost), 0) {}

ClientLink::~ClientLink() { stop(); }

void ClientLink::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] { run(); });
}

void ClientLink::stop() noexcept {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

void ClientLink::run() noexcept {
    std::uint8_t buffer[kMaxDatagram + 64];
    const auto send = [this](std::span<const std::uint8_t> d) {
        if (!socket_.sendTo(unit_, d)) sendFailures_.fetch_add(1, std::memory_order_relaxed);
    };
    while (running_.load(std::memory_order_relaxed)) {
        while (client_.sendNext(send)) {
        }
        // Wait for the first datagram up to kPoll, then take what is already queued, a bounded number.
        auto timeout = kPoll;
        for (int taken = 0; taken < kMaxDrain; ++taken, timeout = std::chrono::milliseconds(0)) {
            Endpoint from;
            const auto size = socket_.receive({buffer, sizeof(buffer)}, from, timeout);
            if (!size) break;
            if (from == unit_) client_.deliver({buffer, *size});
        }
    }
}

} // namespace hep::netaudio
