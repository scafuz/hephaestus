#pragma once

// The unit's side of a remote insert (ADR-0006 §5): a UDP port per session,
// blocks processed as they complete and sent back with the same sequence, to
// whoever sent them (authenticated by the session key). One thread per session.

#include "hep/netaudio/insert_client.hpp"
#include "hep/netaudio/udp_socket.hpp"

#include <atomic>
#include <functional>
#include <string>
#include <thread>

namespace hep::netaudio {

// Runs on the session's thread: `in` and `out` have `channels` planar buffers
// of `frames`. Empty: the audio goes back as it came.
using BlockProcessor =
    std::function<void(const float* const* in, float* const* out, std::uint32_t channels, std::uint32_t frames)>;

struct ServerStats {
    std::uint64_t blocksProcessed = 0;
    std::uint64_t datagramsRefused = 0; // wrong key, session or shape; old or replayed blocks
    std::uint64_t processorFailures = 0; // the processor threw: the block went back silent
};

class InsertServer {
public:
    // Binds at once (throws std::runtime_error); start() runs the thread.
    InsertServer(InsertShape shape, std::uint32_t session, const SessionKey& key, BlockProcessor process,
                 const std::string& host = "0.0.0.0", std::uint16_t port = 0);
    ~InsertServer();
    InsertServer(const InsertServer&) = delete;
    InsertServer& operator=(const InsertServer&) = delete;

    std::uint16_t port() const noexcept { return socket_.port(); }
    void start();
    void stop() noexcept;
    ServerStats stats() const noexcept;

private:
    void run() noexcept;
    void onDatagram(std::span<const std::uint8_t> datagram, const Endpoint& from) noexcept;

    InsertShape shape_;
    std::uint32_t session_;
    SessionKey key_;
    BlockProcessor process_;
    UdpSocket socket_;
    Assembler assembler_;
    std::vector<float> scratch_;
    std::vector<float> output_;
    std::vector<const float*> inPtrs_;
    std::vector<float*> outPtrs_;
    std::uint32_t lastProcessed_ = 0;
    bool anyProcessed_ = false;
    std::atomic<bool> running_{false};
    std::thread thread_;
    std::atomic<std::uint64_t> processed_{0}, refused_{0}, failures_{0};
};

// The plugin's network thread: sends each block the client completes to the
// unit, and hands back what returns (only from the unit's address).
class ClientLink {
public:
    // `unit` is a numeric address (IPv6 without a %scope); bindHost empty:
    // any address of the unit's family. Throws std::runtime_error.
    ClientLink(InsertClient& client, const Endpoint& unit, const std::string& bindHost = "");
    ~ClientLink();
    ClientLink(const ClientLink&) = delete;
    ClientLink& operator=(const ClientLink&) = delete;

    void start();
    void stop() noexcept;
    std::uint64_t sendFailures() const noexcept { return sendFailures_.load(std::memory_order_relaxed); }

private:
    void run() noexcept;

    InsertClient& client_;
    Endpoint unit_;
    UdpSocket socket_;
    std::atomic<bool> running_{false};
    std::atomic<std::uint64_t> sendFailures_{0};
    std::thread thread_;
};

} // namespace hep::netaudio
