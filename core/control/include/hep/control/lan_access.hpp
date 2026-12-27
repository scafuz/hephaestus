#pragma once

// Access to a device from the local network (ADR-0006 §3). Control thread only.
//  - Pairing: a client asks, the device shows a 6-digit code (screen or log),
//    the client sends it back and receives a long-lived token. The file keeps
//    only SHA-256 hashes of the tokens; a client can be revoked.
//  - Origin: pages the device serves itself are accepted (same origin).
//  - Static files: URL paths mapped into the UI folder, never outside it.

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hep::control {

using LanClock = std::chrono::steady_clock;

inline constexpr auto kPairingCodeLifetime = std::chrono::seconds(120);
inline constexpr int kMaxPairingAttempts = 5;                 // per code
inline constexpr int kMaxPairingFailures = 20;                // wrong codes in kPairingLockout...
inline constexpr auto kPairingLockout = std::chrono::minutes(15); // ...lock pairing for that long
inline constexpr std::size_t kMaxClients = 32;
inline constexpr std::size_t kMaxClientNameBytes = 64;

struct LanClient {
    std::string id;   // random, for revoking; not a secret
    std::string name; // what the client called itself
    std::string pairedAt; // ISO-8601 UTC
};

struct PairingRequest {
    std::optional<std::string> code;
    std::string error; // "closed" (the owner has not opened pairing), "busy" (a code is pending), "locked"
};

struct PairingResult {
    std::optional<std::string> token;
    std::string error; // "no_pairing", "expired", "wrong_code", "locked", "too_many_clients", "io_error"
};

class ClientRegistry {
public:
    // Loads `file`; a missing or damaged file means no paired clients.
    explicit ClientRegistry(std::filesystem::path file);

    // Pairing is possible only while the owner opened it on the device (at start,
    // from the screen or a connected page): a web page elsewhere cannot start it.
    void openPairing(LanClock::time_point now, LanClock::duration length);
    bool pairingOpen(LanClock::time_point now) const { return now <= openUntil_; }

    // A code to show on the device for `clientName`, while pairing is open, no
    // other code is pending, and pairing is not locked (too many wrong codes).
    PairingRequest requestPairing(std::string clientName, LanClock::time_point now);
    std::optional<std::string> pendingCode(LanClock::time_point now) const;
    // Who asked for the pending code (cleaned), empty when none.
    std::string pendingName() const { return pending_ ? pending_->name : std::string{}; }
    // The code once, within its lifetime and kMaxPairingAttempts tries.
    PairingResult confirm(std::string_view code, LanClock::time_point now);

    bool isValid(std::string_view token) const { return clientOf(token).has_value(); }
    // The id of the client `token` belongs to.
    std::optional<std::string> clientOf(std::string_view token) const;
    const std::vector<LanClient>& clients() const noexcept { return clients_; }
    bool revoke(std::string_view id);

private:
    struct Pending {
        std::string code;
        std::string name;
        LanClock::time_point expires;
        int attempts = 0;
    };
    bool locked(LanClock::time_point now);
    struct Stored {
        LanClient client;
        std::string tokenHash;
    };
    void load();
    bool save() const;

    std::filesystem::path file_;
    std::vector<Stored> stored_;
    std::vector<LanClient> clients_; // the public part of stored_, same order
    std::optional<Pending> pending_;
    LanClock::time_point openUntil_{};
    std::vector<LanClock::time_point> failures_; // within the last kPairingLockout
};

// A Host header a DNS-rebinding page cannot present: an IP address, localhost,
// a .local (mDNS) name, or one of `names` (the device's configured names).
bool isTrustedHost(std::string_view host, const std::vector<std::string>& names);

// `origin` (the browser's Origin header) names the same host and port as `host`
// (the Host header of the request), the device's own pages.
bool isSameOrigin(std::string_view origin, std::string_view host);

// The file under `root` that a URL path names ("/" and "dir/" mean index.html),
// or nothing for a missing file, a dotfile, a type the UI does not use
// (contentTypeFor is empty) or a path that would leave `root`.
std::optional<std::filesystem::path> resolveStaticPath(const std::filesystem::path& root, std::string_view urlPath);

// The UI's file types; empty for anything else.
std::string contentTypeFor(const std::filesystem::path& file);

} // namespace hep::control
