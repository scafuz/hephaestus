#include "hep/netaudio/udp_socket.hpp"

#include <cstring>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen_t = int;
using NativeSocket = SOCKET;
using IoSize = int;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using NativeSocket = int;
using IoSize = std::size_t;
#endif

namespace hep::netaudio {
namespace {

#ifdef _WIN32
struct WinsockInit {
    bool ok = false;
    WinsockInit() {
        WSADATA data;
        ok = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WinsockInit() {
        if (ok) WSACleanup();
    }
};
void ensureWinsock() {
    static WinsockInit init;
    if (!init.ok) throw std::runtime_error("cannot start Winsock");
}
void setNonBlocking(std::intptr_t fd) {
    u_long on = 1;
    ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &on);
}
void closeFd(std::intptr_t fd) { closesocket(static_cast<SOCKET>(fd)); }
int pollOne(std::intptr_t fd, int ms) {
    WSAPOLLFD p{static_cast<SOCKET>(fd), POLLRDNORM, 0};
    return WSAPoll(&p, 1, ms);
}
#else
void ensureWinsock() {}
void setNonBlocking(std::intptr_t fd) {
    const int flags = fcntl(static_cast<int>(fd), F_GETFL, 0);
    fcntl(static_cast<int>(fd), F_SETFL, flags | O_NONBLOCK);
}
void closeFd(std::intptr_t fd) { ::close(static_cast<int>(fd)); }
int pollOne(std::intptr_t fd, int ms) {
    pollfd p{static_cast<int>(fd), POLLIN, 0};
    return ::poll(&p, 1, ms);
}
#endif

constexpr int kSocketBuffer = 1 << 20; // a burst of blocks must not overflow the kernel queue

bool toSockaddr(const Endpoint& e, sockaddr_storage& out, socklen_t& len) {
    std::memset(&out, 0, sizeof(out));
    if (e.host.find('%') != std::string::npos) return false; // some systems parse a scope and drop it
    auto* v4 = reinterpret_cast<sockaddr_in*>(&out);
    if (inet_pton(AF_INET, e.host.c_str(), &v4->sin_addr) == 1) {
        v4->sin_family = AF_INET;
        v4->sin_port = htons(e.port);
        len = sizeof(sockaddr_in);
        return true;
    }
    auto* v6 = reinterpret_cast<sockaddr_in6*>(&out);
    if (inet_pton(AF_INET6, e.host.c_str(), &v6->sin6_addr) == 1) {
        v6->sin6_family = AF_INET6;
        v6->sin6_port = htons(e.port);
        len = sizeof(sockaddr_in6);
        return true;
    }
    return false;
}

Endpoint fromSockaddr(const sockaddr_storage& in) {
    char text[INET6_ADDRSTRLEN] = {};
    Endpoint e;
    if (in.ss_family == AF_INET) {
        const auto* v4 = reinterpret_cast<const sockaddr_in*>(&in);
        inet_ntop(AF_INET, &v4->sin_addr, text, sizeof(text));
        e.port = ntohs(v4->sin_port);
    } else if (in.ss_family == AF_INET6) {
        const auto* v6 = reinterpret_cast<const sockaddr_in6*>(&in);
        inet_ntop(AF_INET6, &v6->sin6_addr, text, sizeof(text));
        e.port = ntohs(v6->sin6_port);
    }
    e.host = text;
    return e;
}

} // namespace

std::optional<Endpoint> canonical(const Endpoint& e) {
    ensureWinsock();
    sockaddr_storage addr{};
    socklen_t len = 0;
    if (!toSockaddr(e, addr, len)) return std::nullopt;
    return fromSockaddr(addr);
}

UdpSocket::UdpSocket(const std::string& host, std::uint16_t port) {
    ensureWinsock();
    sockaddr_storage addr{};
    socklen_t len = 0;
    if (!toSockaddr({host, port}, addr, len)) throw std::runtime_error("not a numeric address: " + host);
    family_ = addr.ss_family;
    const auto fd = ::socket(family_, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    if (fd == INVALID_SOCKET) throw std::runtime_error("cannot create a UDP socket");
#else
    if (fd < 0) throw std::runtime_error("cannot create a UDP socket");
#endif
    fd_ = static_cast<std::intptr_t>(fd);
    setNonBlocking(fd_); // after poll, recvfrom must never block (stop() joins this thread)
    const int size = kSocketBuffer;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&size), sizeof(size));
    setsockopt(fd, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&size), sizeof(size));
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), len) != 0) {
        closeFd(fd_);
        throw std::runtime_error("cannot bind UDP " + host + ":" + std::to_string(port));
    }
    sockaddr_storage bound{};
    socklen_t boundLen = sizeof(bound);
    getsockname(fd, reinterpret_cast<sockaddr*>(&bound), &boundLen);
    port_ = fromSockaddr(bound).port;
}

UdpSocket::~UdpSocket() { close(); }

void UdpSocket::close() noexcept {
    if (fd_ != -1) {
        closeFd(fd_);
        fd_ = -1;
    }
}

bool UdpSocket::sendTo(const Endpoint& to, std::span<const std::uint8_t> datagram) noexcept {
    sockaddr_storage addr{};
    socklen_t len = 0;
    if (fd_ == -1 || !toSockaddr(to, addr, len)) return false;
    const auto sent = ::sendto(static_cast<NativeSocket>(fd_), reinterpret_cast<const char*>(datagram.data()),
                               static_cast<IoSize>(datagram.size()), 0, reinterpret_cast<sockaddr*>(&addr), len);
    return sent >= 0 && static_cast<std::size_t>(sent) == datagram.size();
}

std::optional<std::size_t> UdpSocket::receive(std::span<std::uint8_t> buffer, Endpoint& from,
                                              std::chrono::milliseconds timeout) noexcept {
    if (fd_ == -1) return std::nullopt;
    if (pollOne(fd_, static_cast<int>(timeout.count())) <= 0) return std::nullopt;
    sockaddr_storage addr{};
    socklen_t len = sizeof(addr);
    const auto got = ::recvfrom(static_cast<NativeSocket>(fd_), reinterpret_cast<char*>(buffer.data()),
                                static_cast<IoSize>(buffer.size()), 0, reinterpret_cast<sockaddr*>(&addr), &len);
    if (got < 0) { // an error the poll reported (an ICMP error, a closed socket): do not spin on it
        if (timeout.count() > 0) std::this_thread::sleep_for(timeout);
        return std::nullopt;
    }
    from = fromSockaddr(addr);
    return static_cast<std::size_t>(got);
}

} // namespace hep::netaudio
