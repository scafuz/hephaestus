#include "hep/control/lan_access.hpp"

#include "file_util.hpp"
#include "hep/control/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <ctime>
#include <fstream>
#include <random>

namespace hep::control {
namespace fs = std::filesystem;
namespace {

constexpr const char* kFormat = "hephaestus.clients";
constexpr int kVersion = 1;
constexpr std::size_t kMaxFileBytes = 1024 * 1024;

std::string randomHex(std::size_t bytes) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::random_device rd;
    std::string out;
    out.reserve(bytes * 2);
    for (std::size_t i = 0; i < bytes; ++i) {
        const auto b = static_cast<unsigned>(rd() & 0xFFu);
        out += kHex[b >> 4];
        out += kHex[b & 0xFu];
    }
    return out;
}

std::string randomCode() {
    std::random_device rd;
    std::uniform_int_distribution<int> digit(0, 9);
    std::string code;
    for (int i = 0; i < 6; ++i) code += static_cast<char>('0' + digit(rd));
    return code;
}

std::string hashOf(std::string_view token) {
    return sha256Hex({reinterpret_cast<const std::uint8_t*>(token.data()), token.size()});
}

// Same length always here (hex hashes): no early exit on the first difference.
bool equalConstantTime(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned>(a[i] ^ b[i]);
    return diff == 0;
}

// Without C0/C1 controls, DEL and bidi overrides: the name is printed on the
// device's console and shown in pages.
std::string withoutControls(const std::string& in) {
    std::string out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto c = static_cast<unsigned char>(in[i]);
        if (c < 0x20 || c == 0x7f) continue;
        if (c == 0xc2 && i + 1 < in.size() && static_cast<unsigned char>(in[i + 1]) >= 0x80 &&
            static_cast<unsigned char>(in[i + 1]) <= 0x9f) {
            ++i; // U+0080..U+009F
            continue;
        }
        if (c == 0xe2 && i + 2 < in.size()) {
            const auto b1 = static_cast<unsigned char>(in[i + 1]);
            const auto b2 = static_cast<unsigned char>(in[i + 2]);
            const bool embedding = b1 == 0x80 && b2 >= 0xaa && b2 <= 0xae; // U+202A..U+202E
            const bool isolate = b1 == 0x81 && b2 >= 0xa6 && b2 <= 0xa9;   // U+2066..U+2069
            if (embedding || isolate) {
                i += 2;
                continue;
            }
        }
        out += in[i];
    }
    return out;
}

std::string cleanName(std::string name) {
    name = withoutControls(name);
    const auto first = name.find_first_not_of(' ');
    name = first == std::string::npos ? std::string{} : name.substr(first, name.find_last_not_of(' ') - first + 1);
    if (name.size() > kMaxClientNameBytes) {
        std::size_t cut = kMaxClientNameBytes;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0u) == 0x80u) --cut; // whole UTF-8 characters
        name.resize(cut);
    }
    return name.empty() ? std::string("Client") : name;
}

std::string nowIso() {
    const std::time_t t = std::time(nullptr);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &t);
#else
    gmtime_r(&t, &utc);
#endif
    std::array<char, 32> buf{};
    std::strftime(buf.data(), buf.size(), "%Y-%m-%dT%H:%M:%SZ", &utc);
    return buf.data();
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

} // namespace

ClientRegistry::ClientRegistry(fs::path file) : file_(std::move(file)) { load(); }

void ClientRegistry::load() {
    std::error_code ec;
    if (!fs::is_regular_file(file_, ec) || fs::file_size(file_, ec) > kMaxFileBytes) return;
    std::ifstream in(file_, std::ios::binary);
    const auto doc = nlohmann::json::parse(in, nullptr, false);
    if (!doc.is_object() || doc.value("format", "") != kFormat || !doc.contains("clients") || !doc["clients"].is_array()) return;
    for (const auto& c : doc["clients"]) {
        if (!c.is_object() || stored_.size() >= kMaxClients) continue;
        const auto str = [&](const char* k) { return c.contains(k) && c[k].is_string() ? c[k].get<std::string>() : std::string{}; };
        Stored s{{str("id"), str("name"), str("pairedAt")}, str("tokenSha256")};
        if (s.client.id.empty() || s.tokenHash.size() != 64) continue;
        clients_.push_back(s.client);
        stored_.push_back(std::move(s));
    }
}

bool ClientRegistry::save() const {
    nlohmann::json list = nlohmann::json::array();
    for (const auto& s : stored_) {
        list.push_back({{"id", s.client.id}, {"name", s.client.name}, {"pairedAt", s.client.pairedAt}, {"tokenSha256", s.tokenHash}});
    }
    const std::string text = nlohmann::json{{"format", kFormat}, {"version", kVersion}, {"clients", list}}.dump(2);
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    if (!detail::writeAtomically(file_, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()})) return false;
    fs::permissions(file_, fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace, ec); // the owner's only
    return true;
}

bool ClientRegistry::locked(LanClock::time_point now) {
    std::erase_if(failures_, [&](LanClock::time_point t) { return now - t > kPairingLockout; });
    return failures_.size() >= static_cast<std::size_t>(kMaxPairingFailures);
}

void ClientRegistry::openPairing(LanClock::time_point now, LanClock::duration length) { openUntil_ = now + length; }

PairingRequest ClientRegistry::requestPairing(std::string clientName, LanClock::time_point now) {
    if (locked(now)) return {std::nullopt, "locked"};
    if (!pairingOpen(now)) return {std::nullopt, "closed"};
    if (pending_ && now <= pending_->expires) return {std::nullopt, "busy"}; // the code on the screen stays
    pending_ = Pending{randomCode(), cleanName(std::move(clientName)), now + kPairingCodeLifetime, 0};
    return {pending_->code, {}};
}

std::optional<std::string> ClientRegistry::pendingCode(LanClock::time_point now) const {
    if (!pending_ || now > pending_->expires) return std::nullopt;
    return pending_->code;
}

PairingResult ClientRegistry::confirm(std::string_view code, LanClock::time_point now) {
    if (locked(now)) {
        pending_.reset();
        return {std::nullopt, "locked"};
    }
    if (!pending_) return {std::nullopt, "no_pairing"};
    if (now > pending_->expires) {
        pending_.reset();
        return {std::nullopt, "expired"};
    }
    if (!equalConstantTime(code, pending_->code)) {
        failures_.push_back(now);
        if (++pending_->attempts >= kMaxPairingAttempts) pending_.reset();
        return {std::nullopt, "wrong_code"};
    }
    const std::string name = pending_->name;
    pending_.reset();
    if (stored_.size() >= kMaxClients) return {std::nullopt, "too_many_clients"};
    std::string token = randomHex(32);
    stored_.push_back({{randomHex(8), name, nowIso()}, hashOf(token)});
    clients_.push_back(stored_.back().client);
    if (!save()) {
        stored_.pop_back();
        clients_.pop_back();
        return {std::nullopt, "io_error"};
    }
    return {std::move(token), {}};
}

std::optional<std::string> ClientRegistry::clientOf(std::string_view token) const {
    if (token.empty()) return std::nullopt;
    const std::string hash = hashOf(token);
    std::optional<std::string> found;
    for (const auto& s : stored_) {
        if (equalConstantTime(hash, s.tokenHash)) found = s.client.id; // no early exit
    }
    return found;
}

bool ClientRegistry::revoke(std::string_view id) {
    const auto it = std::find_if(stored_.begin(), stored_.end(), [&](const Stored& s) { return s.client.id == id; });
    if (it == stored_.end()) return false;
    const auto index = static_cast<std::ptrdiff_t>(it - stored_.begin());
    stored_.erase(it);
    clients_.erase(clients_.begin() + index);
    save();
    return true;
}

namespace {

bool isIpv4(std::string_view s) {
    int parts = 0;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t end = std::min(s.find('.', start), s.size());
        const std::string_view part = s.substr(start, end - start);
        if (part.empty() || part.size() > 3 || !std::all_of(part.begin(), part.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            return false;
        }
        if (std::stoi(std::string(part)) > 255) return false;
        ++parts;
        start = end + 1;
    }
    return parts == 4;
}

} // namespace

bool isTrustedHost(std::string_view hostHeader, const std::vector<std::string>& names) {
    std::string host = lower(hostHeader);
    if (host.empty()) return false;
    if (host.front() == '[') { // [IPv6]:port
        const auto close = host.find(']');
        return close != std::string::npos && close > 1 &&
               host.find_first_not_of("0123456789abcdef:.%", 1) == close;
    }
    if (const auto colon = host.rfind(':'); colon != std::string::npos) host.resize(colon);
    if (host.empty()) return false;
    if (isIpv4(host) || host == "localhost") return true;
    const std::string_view local = ".local";
    if (host.size() > local.size() && host.compare(host.size() - local.size(), local.size(), local) == 0) return true;
    return std::any_of(names.begin(), names.end(), [&](const std::string& n) { return lower(n) == host; });
}

bool isSameOrigin(std::string_view origin, std::string_view host) {
    if (origin.empty() || host.empty()) return false;
    const std::string o = lower(origin);
    std::string rest;
    std::string defaultPort;
    if (o.rfind("http://", 0) == 0) {
        rest = o.substr(7);
        defaultPort = "80";
    } else if (o.rfind("https://", 0) == 0) {
        rest = o.substr(8);
        defaultPort = "443";
    } else {
        return false;
    }
    if (rest.empty() || rest.find_first_of("/?#@") != std::string::npos) return false;
    const auto withPort = [](std::string hp, const std::string& port) {
        const auto colon = hp.rfind(':');
        const bool hasPort = colon != std::string::npos && hp.find(']', colon) == std::string::npos;
        return hasPort ? hp : hp + ":" + port;
    };
    return withPort(rest, defaultPort) == withPort(lower(host), "80");
}

namespace {

std::optional<std::string> percentDecode(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        if (i + 2 >= s.size() || !std::isxdigit(static_cast<unsigned char>(s[i + 1])) ||
            !std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            return std::nullopt;
        }
        out += static_cast<char>(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16));
        i += 2;
    }
    return out;
}

} // namespace

std::optional<fs::path> resolveStaticPath(const fs::path& root, std::string_view urlPath) {
    const std::string_view path = urlPath.substr(0, urlPath.find_first_of("?#"));
    if (path.empty() || path.front() != '/') return std::nullopt;
    auto decoded = percentDecode(path);
    if (!decoded || decoded->find('\\') != std::string::npos || decoded->find('\0') != std::string::npos) return std::nullopt;
    fs::path rel;
    std::size_t start = 1;
    while (start <= decoded->size()) {
        const std::size_t end = std::min(decoded->find('/', start), decoded->size());
        const std::string seg = decoded->substr(start, end - start);
        if (!seg.empty() && seg.front() == '.') return std::nullopt; // "..", ".", dotfiles
        if (seg.find(':') != std::string::npos) return std::nullopt; // drive or stream names on Windows
        if (!seg.empty()) rel /= seg;
        start = end + 1;
    }
    if (decoded->back() == '/') rel /= "index.html";
    if (contentTypeFor(rel).empty()) return std::nullopt;
    std::error_code ec;
    const fs::path base = fs::weakly_canonical(root, ec);
    if (ec) return std::nullopt;
    const fs::path full = fs::weakly_canonical(base / rel, ec);
    if (ec || !fs::is_regular_file(full, ec)) return std::nullopt;
    const auto [rootEnd, fullIt] = std::mismatch(base.begin(), base.end(), full.begin(), full.end());
    if (rootEnd != base.end()) return std::nullopt; // a link pointing outside
    return full;
}

std::string contentTypeFor(const fs::path& file) {
    const std::string ext = lower(file.extension().string());
    if (ext == ".html") return "text/html; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".json") return "application/json";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".ico") return "image/x-icon";
    if (ext == ".woff2") return "font/woff2";
    if (ext == ".woff") return "font/woff";
    if (ext == ".wav") return "audio/wav";
    return {};
}

} // namespace hep::control
