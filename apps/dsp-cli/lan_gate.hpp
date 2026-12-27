#pragma once

// What `dsp-cli serve --lan yes` adds to the loopback server (ADR-0006 §3): the UI
// files over HTTP on the same port, the device's own pages as an accepted
// Origin, paired clients' tokens, and the pairing exchange. Thread safe: the
// network threads ask it about every connection.
//
// Against pages elsewhere on the web (DNS rebinding, a phishing page asking
// the user for the code): the Host must be a name such a page cannot use, a
// pairing connection must come from the device's own page, and pairing works
// only while the owner opened it (at start, or from a connected page).

#include "hep/control/lan_access.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::cli {

inline constexpr auto kPairingAtStart = std::chrono::minutes(10);
inline constexpr auto kPairingOnRequest = std::chrono::minutes(2);

struct HttpReply {
    int status = 404;
    std::string contentType;
    std::string body;
    std::string location; // of a redirect
};

// Who is asking, for the device's announcement.
struct LanPeer {
    std::string ip;
    std::string origin;
};

struct DeviceReply {
    std::vector<std::string> reply;
    bool listChanged = false;
    std::string revoked; // a client whose open connections must close
};

class LanGate {
public:
    // hostNames: names of the device besides IP addresses, localhost and *.local.
    LanGate(std::filesystem::path uiRoot, std::filesystem::path clientsFile, std::vector<std::string> hostNames = {});

    // GET of a UI file; HEAD answers the same without a body.
    HttpReply serve(std::string_view method, std::string_view uri, std::string_view host) const;

    bool acceptsHost(std::string_view host) const;
    // Origin of a protocol connection: the loopback rules, or the device's own page.
    static bool acceptsOrigin(std::string_view origin, std::string_view host);
    // Origin of a pairing connection: the device's own page only.
    static bool acceptsPairingOrigin(std::string_view origin, std::string_view host);
    // The paired client named by ?client=<token>.
    std::optional<std::string> clientOf(std::string_view uri) const;
    // ?pair=1: a connection that may only pair.
    static bool isPairing(std::string_view uri);

    // pair.request / pair.confirm from a pairing connection: the reply to send.
    // What the device must show (the code, who asked) goes to the announcer.
    std::string pair(std::string_view text, const LanPeer& peer);
    void openPairing(control::LanClock::duration length);
    // The console by default; the device screen later. Set before the server starts.
    void setAnnouncer(std::function<void(const std::string&)> announce) { announce_ = std::move(announce); }

    // clients.list, clients.revoke and pair.open from an authenticated client.
    static bool isDeviceMessage(std::string_view text);
    DeviceReply device(std::string_view text);
    std::string clientsMessage() const;

private:
    std::string pairLocked(std::string_view text, const LanPeer& peer, std::string& announcement);
    void announce(const std::string& line) const;

    std::filesystem::path uiRoot_;
    std::vector<std::string> hostNames_;
    std::function<void(const std::string&)> announce_;
    mutable std::mutex mutex_;
    control::ClientRegistry registry_;
};

// The value of `key` in the query of `uri`, or nothing.
std::optional<std::string> queryValue(std::string_view uri, std::string_view key);
// For logs: control bytes dropped, at most `max` bytes.
std::string printable(std::string_view text, std::size_t max = 80);

} // namespace hep::cli
