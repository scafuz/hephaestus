#include "lan_gate.hpp"

#include "hep/control/protocol.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <regex>

namespace hep::cli {
namespace fs = std::filesystem;
using json = nlohmann::json;
namespace {

constexpr std::uintmax_t kMaxFileBytes = 16 * 1024 * 1024; // the largest UI file is far below
constexpr std::size_t kMaxPairingMessage = 1024;
constexpr std::size_t kTypeWindow = 256; // where the "type" of a message is looked for
// What the device serves: the pages and what they load. Not the developer
// console, the tools or the tests.
constexpr std::array<std::string_view, 8> kServedFolders{"editor", "live", "pair", "lib", "locales", "presets", "rigs", "brand"};

bool servable(std::string_view uri) {
    const std::string_view path = uri.substr(0, uri.find_first_of("?#"));
    if (path.size() < 2 || path.front() != '/') return false;
    const std::size_t slash = path.find('/', 1);
    const std::string_view first = path.substr(1, slash == std::string_view::npos ? std::string_view::npos : slash - 1);
    if (std::find(kServedFolders.begin(), kServedFolders.end(), first) == kServedFolders.end()) return false;
    return path.find("/test/") == std::string_view::npos;
}

json reply(const json& id, const std::string& type) {
    json r{{"type", type}};
    if (!id.is_null()) r["id"] = id;
    return r;
}

std::string error(const json& id, const std::string& code, const std::string& message) {
    json r = reply(id, "error");
    r["code"] = code;
    r["message"] = message;
    return r.dump();
}

json idOf(const json& msg) {
    const auto it = msg.find("id");
    return it != msg.end() && (it->is_number_integer() || it->is_string()) ? *it : json();
}

std::string text(const json& msg, const char* key) {
    const auto it = msg.find(key);
    return it != msg.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

} // namespace

std::optional<std::string> queryValue(std::string_view uri, std::string_view key) {
    const std::size_t q = uri.find('?');
    if (q == std::string_view::npos) return std::nullopt;
    std::string_view rest = uri.substr(q + 1);
    rest = rest.substr(0, rest.find('#'));
    while (!rest.empty()) {
        const std::size_t amp = rest.find('&');
        const std::string_view pair = rest.substr(0, amp);
        const std::size_t eq = pair.find('=');
        if (pair.substr(0, eq) == key) return std::string(eq == std::string_view::npos ? "" : pair.substr(eq + 1));
        if (amp == std::string_view::npos) break;
        rest = rest.substr(amp + 1);
    }
    return std::nullopt;
}

std::string printable(std::string_view text, std::size_t max) {
    std::string out;
    for (char c : text.substr(0, max)) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x20 && u != 0x7f) out += c;
    }
    return out;
}

LanGate::LanGate(fs::path uiRoot, fs::path clientsFile, std::vector<std::string> hostNames)
    : uiRoot_(std::move(uiRoot)), hostNames_(std::move(hostNames)),
      announce_([](const std::string& line) { std::cerr << "serve: " << line << "\n"; }),
      registry_(std::move(clientsFile)) {}

void LanGate::announce(const std::string& line) const {
    if (announce_) announce_(line);
}

bool LanGate::acceptsHost(std::string_view host) const { return control::isTrustedHost(host, hostNames_); }

HttpReply LanGate::serve(std::string_view method, std::string_view uri, std::string_view host) const {
    if (!acceptsHost(host)) return {421, "text/plain; charset=utf-8", "unknown host name\n", {}};
    if (method != "GET" && method != "HEAD") return {405, "text/plain; charset=utf-8", "method not allowed\n", {}};
    if (uri == "/") return {302, "text/plain; charset=utf-8", {}, "/editor/"};
    if (uri == "/favicon.ico") return {204, "image/x-icon", {}, {}}; // browsers ask on their own
    const auto file = servable(uri) ? control::resolveStaticPath(uiRoot_, uri) : std::nullopt;
    std::error_code ec;
    if (!file || fs::file_size(*file, ec) > kMaxFileBytes || ec) return {404, "text/plain; charset=utf-8", "not found\n", {}};
    HttpReply r{200, control::contentTypeFor(*file), {}, {}};
    if (method == "HEAD") return r;
    std::ifstream in(*file, std::ios::binary);
    r.body.resize(static_cast<std::size_t>(fs::file_size(*file, ec)));
    if (!in.read(r.body.data(), static_cast<std::streamsize>(r.body.size()))) return {500, "text/plain; charset=utf-8", "read error\n", {}};
    return r;
}

bool LanGate::acceptsOrigin(std::string_view origin, std::string_view host) {
    return control::isAllowedOrigin(origin) || control::isSameOrigin(origin, host);
}

bool LanGate::acceptsPairingOrigin(std::string_view origin, std::string_view host) {
    return control::isSameOrigin(origin, host); // not null, file:// or absent: a page of this device
}

std::optional<std::string> LanGate::clientOf(std::string_view uri) const {
    const auto token = queryValue(uri, "client");
    if (!token || token->empty()) return std::nullopt;
    const std::lock_guard lock(mutex_);
    return registry_.clientOf(*token);
}

void LanGate::openPairing(control::LanClock::duration length) {
    {
        const std::lock_guard lock(mutex_);
        registry_.openPairing(control::LanClock::now(), length);
    }
    const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(length).count();
    announce("pairing open for " + std::to_string(minutes) + " minutes");
}

bool LanGate::isPairing(std::string_view uri) { return queryValue(uri, "pair") == "1"; }

std::string LanGate::pair(std::string_view message, const LanPeer& peer) {
    std::string announcement;
    std::string reply = pairLocked(message, peer, announcement);
    if (!announcement.empty()) announce(announcement);
    return reply;
}

std::string LanGate::pairLocked(std::string_view message, const LanPeer& peer, std::string& log) {
    if (message.size() > kMaxPairingMessage) return error(json(), "too_large", "pairing messages are short");
    const json msg = json::parse(message, nullptr, false);
    if (!msg.is_object()) return error(json(), "bad_request", "not a JSON object");
    const json id = idOf(msg);
    const std::string type = text(msg, "type");
    const auto now = control::LanClock::now();
    const std::lock_guard lock(mutex_);
    if (type == "pair.request") {
        const std::string name = text(msg, "name");
        const auto request = registry_.requestPairing(name, now);
        if (!request.code) return error(id, request.error, "no pairing code now");
        log = "pairing code for '" + printable(registry_.pendingName()) + "' (" + printable(peer.ip, 46) + ", " +
              printable(peer.origin) + "): " + *request.code;
        return reply(id, "ack").dump();
    }
    if (type == "pair.confirm") {
        const auto result = registry_.confirm(text(msg, "code"), now);
        if (!result.token) return error(id, result.error, "pairing failed");
        json r = reply(id, "ack");
        r["client"] = *result.token;
        log = "paired '" + printable(registry_.clients().back().name) + "' (" + printable(peer.ip, 46) + ")";
        return r.dump();
    }
    return error(id, "bad_request", "only pair.request and pair.confirm before pairing");
}

bool LanGate::isDeviceMessage(std::string_view message) {
    static const std::regex type(R"re("type"\s*:\s*"(clients\.list|clients\.revoke|pair\.open)")re");
    const std::string head(message.substr(0, kTypeWindow));
    return std::regex_search(head, type);
}

std::string LanGate::clientsMessage() const {
    json list = json::array();
    const std::lock_guard lock(mutex_);
    for (const auto& c : registry_.clients()) list.push_back({{"id", c.id}, {"name", c.name}, {"pairedAt", c.pairedAt}});
    return json{{"type", "clients"}, {"clients", list}}.dump();
}

DeviceReply LanGate::device(std::string_view message) {
    const json msg = json::parse(message, nullptr, false);
    if (!msg.is_object()) return {{error(json(), "bad_request", "not a JSON object")}, false, {}};
    const json id = idOf(msg);
    const std::string type = text(msg, "type");
    if (type == "clients.list") return {{reply(id, "ack").dump(), clientsMessage()}, false, {}};
    if (type == "pair.open") {
        openPairing(kPairingOnRequest);
        json r = reply(id, "ack");
        r["seconds"] = std::chrono::duration_cast<std::chrono::seconds>(kPairingOnRequest).count();
        return {{r.dump()}, false, {}};
    }
    if (type != "clients.revoke") return {{error(id, "bad_request", "unknown device message")}, false, {}};
    const std::string client = text(msg, "client");
    bool revoked = false;
    {
        const std::lock_guard lock(mutex_);
        revoked = registry_.revoke(client);
    }
    if (!revoked) return {{error(id, "not_found", "no such client")}, false, {}};
    return {{reply(id, "ack").dump()}, true, client};
}

} // namespace hep::cli
