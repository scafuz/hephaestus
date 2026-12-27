#pragma once

// A UDP socket for hep_netaudio, IPv4 or IPv6, POSIX or Winsock. Not used on
// the audio thread: the network threads of each side own one.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace hep::netaudio {

struct Endpoint {
    std::string host; // numeric address
    std::uint16_t port = 0;
    bool operator==(const Endpoint&) const = default;
};

// The address in its canonical text (as received datagrams report it), or
// nothing if it is not a numeric IPv4 or IPv6 address.
std::optional<Endpoint> canonical(const Endpoint& e);

class UdpSocket {
public:
    // Bound to `host` ("0.0.0.0", "127.0.0.1", "::") and `port` (0: any). Throws std::runtime_error.
    UdpSocket(const std::string& host, std::uint16_t port);
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    std::uint16_t port() const noexcept { return port_; }
    bool sendTo(const Endpoint& to, std::span<const std::uint8_t> datagram) noexcept;
    // A datagram within `timeout`, its size and sender; nothing on timeout or error.
    std::optional<std::size_t> receive(std::span<std::uint8_t> buffer, Endpoint& from, std::chrono::milliseconds timeout) noexcept;
    // Once no thread uses the socket any more (receive() returns at its timeout,
    // so a network loop polls a stop flag between calls).
    void close() noexcept;

private:
    std::intptr_t fd_ = -1;
    std::uint16_t port_ = 0;
    int family_ = 0;
};

} // namespace hep::netaudio
