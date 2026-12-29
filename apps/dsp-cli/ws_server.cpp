#include "ws_server.hpp"

#include "hep/control/protocol.hpp"
#include "lan_gate.hpp"

#include <ixwebsocket/IXHttpServer.h>
#include <ixwebsocket/IXNetSystem.h>

#include <iostream>

namespace hep::cli {
namespace {

// An asset.import carries a whole file in base64: the store accepts 32 MB, i.e.
// about 43 MB of text. Loopback only and token-protected, so the cap is about
// mistakes, not hostile peers.
constexpr std::size_t kMaxMessageBytes = 48 * 1024 * 1024;
constexpr std::size_t kMaxConnections = 8;
constexpr std::size_t kMaxLanConnections = 32; // pages load their files over parallel connections
// Pairing needs no credentials: few connections, each for one request and a
// short while, so strangers on the LAN cannot hold the server's slots.
constexpr std::size_t kMaxPairingConnections = 2;
constexpr auto kPairingConnectionLifetime = std::chrono::seconds(30);
constexpr std::size_t kMaxQueuedBytes = 64 * 1024 * 1024; // all clients, between two control-thread polls
constexpr std::size_t kMaxSendBuffer = 1024 * 1024;    // per client: beyond this it is not reading
constexpr std::uint16_t kPolicyViolation = 1008;

void reject(const WsServer::Client& weak, const char* reason) {
    if (const auto c = weak.lock()) c->close(kPolicyViolation, reason);
}

// Scripts and styles from the device only (plus the fonts the pages name),
// connections to the device's WebSocket and to the model library the editor
// downloads from; no plugins, frames or foreign forms.
constexpr const char* kContentSecurityPolicy =
    "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; "
    "font-src 'self' https://fonts.gstatic.com; img-src 'self' data: blob:; connect-src 'self' ws: wss: https:; "
    "object-src 'none'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'";

ix::HttpResponsePtr toResponse(const HttpReply& r) {
    ix::WebSocketHttpHeaders headers{{"Content-Type", r.contentType},
                                     {"Cache-Control", "no-cache"},
                                     {"X-Content-Type-Options", "nosniff"},
                                     {"X-Frame-Options", "DENY"},
                                     {"Referrer-Policy", "no-referrer"},
                                     {"Content-Security-Policy", kContentSecurityPolicy}};
    if (!r.location.empty()) headers["Location"] = r.location;
    const char* description = r.status == 200   ? "OK"
                              : r.status == 204 ? "No Content"
                              : r.status == 302 ? "Found"
                              : r.status == 404 ? "Not Found"
                              : r.status == 421 ? "Misdirected Request"
                                                : "Error";
    return std::make_shared<ix::HttpResponse>(r.status, description, ix::HttpErrorCode::Ok, headers, r.body);
}

std::unique_ptr<ix::WebSocketServer> makeServer(const std::string& host, int port, LanGate* lan) {
    if (lan == nullptr) {
        return std::make_unique<ix::WebSocketServer>(port, host, ix::SocketServer::kDefaultTcpBacklog, kMaxConnections);
    }
    auto http = std::make_unique<ix::HttpServer>(port, host, ix::SocketServer::kDefaultTcpBacklog, kMaxLanConnections);
    http->setOnConnectionCallback([lan](ix::HttpRequestPtr request, std::shared_ptr<ix::ConnectionState>) {
        const auto hostHeader = request->headers.find("Host");
        const std::string requestHost = hostHeader != request->headers.end() ? hostHeader->second : "";
        return toResponse(lan->serve(request->method, request->uri, requestHost));
    });
    return http;
}

} // namespace

WsServer::WsServer(const std::string& host, int port, std::string token, LanGate* lan)
    : server_(makeServer(host, port, lan)), lan_(lan), token_(std::move(token)) {
    server_->setMaxMessageSize(kMaxMessageBytes);
    server_->disablePerMessageDeflate();
    server_->setOnConnectionCallback([this](std::weak_ptr<ix::WebSocket> weak, std::shared_ptr<ix::ConnectionState> state) {
        if (const auto ws = weak.lock()) {
            auto conn = std::make_shared<Connection>();
            conn->ip = state ? state->getRemoteIp() : std::string{};
            ws->setOnMessageCallback([this, weak, conn](const ix::WebSocketMessagePtr& msg) { onMessage(weak, msg, *conn); });
        }
    });
}

// IXWebSocket network thread.
WsServer::Role WsServer::admit(const ix::WebSocketMessagePtr& msg, Connection& conn) const {
    const auto& headers = msg->openInfo.headers;
    const auto originIt = headers.find("Origin");
    const auto hostIt = headers.find("Host");
    conn.origin = originIt != headers.end() ? originIt->second : "";
    const std::string host = hostIt != headers.end() ? hostIt->second : "";
    const std::string& uri = msg->openInfo.uri;
    const std::string who = " (" + printable(conn.ip, 46) + ")";
    if (lan_ != nullptr && !lan_->acceptsHost(host)) {
        std::cerr << "serve: rejected connection for host '" << printable(host) << "'" << who << "\n";
        return Role::None;
    }
    if (lan_ != nullptr && LanGate::isPairing(uri)) {
        if (LanGate::acceptsPairingOrigin(conn.origin, host)) return Role::Pairing;
        std::cerr << "serve: rejected pairing from origin '" << printable(conn.origin) << "'" << who << "\n";
        return Role::None;
    }
    const bool originOk = lan_ != nullptr ? LanGate::acceptsOrigin(conn.origin, host) : control::isAllowedOrigin(conn.origin);
    if (!originOk) {
        std::cerr << "serve: rejected connection from origin '" << printable(conn.origin) << "'" << who << "\n";
        return Role::None;
    }
    if (control::uriHasToken(uri, token_)) return Role::Protocol;
    if (lan_ != nullptr) {
        if (auto id = lan_->clientOf(uri)) {
            conn.client = std::move(*id);
            return Role::Protocol;
        }
    }
    std::cerr << "serve: rejected connection without a valid token" << who << "\n";
    return Role::None;
}

bool WsServer::track(const Client& weak, const Connection& conn) {
    const auto now = std::chrono::steady_clock::now();
    const std::lock_guard lock(mutex_);
    if (conn.role == Role::Pairing) {
        std::erase_if(pairing_, [](const Tracked& t) { return t.client.expired(); });
        if (pairing_.size() >= kMaxPairingConnections) return false;
        pairing_.push_back({weak, now, {}});
    } else if (!conn.client.empty()) {
        std::erase_if(paired_, [](const Tracked& t) { return t.client.expired(); });
        paired_.push_back({weak, now, conn.client});
    }
    return true;
}

// Control thread, from drain(): pairing connections that outstayed their time close.
void WsServer::sweep() {
    std::vector<Client> late;
    {
        const std::lock_guard lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        for (const auto& t : pairing_) {
            if (now - t.since > kPairingConnectionLifetime) late.push_back(t.client);
        }
        std::erase_if(pairing_, [&](const Tracked& t) { return t.client.expired() || now - t.since > kPairingConnectionLifetime; });
    }
    for (const auto& c : late) reject(c, "pairing took too long");
}

void WsServer::closeClient(const std::string& id) {
    std::vector<Client> theirs;
    {
        const std::lock_guard lock(mutex_);
        for (const auto& t : paired_) {
            if (t.id == id) theirs.push_back(t.client);
        }
        std::erase_if(paired_, [&](const Tracked& t) { return t.id == id || t.client.expired(); });
    }
    for (const auto& c : theirs) reject(c, "client revoked");
}

// IXWebSocket network thread.
void WsServer::onMessage(const Client& weak, const ix::WebSocketMessagePtr& msg, Connection& conn) {
    switch (msg->type) {
    case ix::WebSocketMessageType::Open:
        conn.role = admit(msg, conn);
        if (conn.role == Role::None) return reject(weak, "not allowed");
        if (!track(weak, conn)) {
            conn.role = Role::None;
            return reject(weak, "busy");
        }
        if (conn.role == Role::Protocol) push({Event::Kind::Open, weak, {}});
        break;
    case ix::WebSocketMessageType::Message:
        if (msg->binary) break;
        if (conn.role == Role::Protocol && !push({Event::Kind::Message, weak, msg->str})) reject(weak, "too many messages");
        if (conn.role == Role::Pairing) {
            conn.role = Role::None; // one request per connection
            send(weak, lan_->pair(msg->str, {conn.ip, conn.origin}));
            if (const auto ws = weak.lock()) ws->close();
        }
        break;
    case ix::WebSocketMessageType::Close:
        if (conn.role == Role::Protocol) push({Event::Kind::Close, weak, {}});
        break;
    default: break;
    }
}

WsServer::~WsServer() { stop(); }

std::string WsServer::start() {
    // Windows: Winsock must be started once per process before any socket call (a no-op
    // elsewhere). A test or a plugin may be the first user of sockets in its process.
    static const bool net = ix::initNetSystem();
    if (!net) return "cannot start the network system";
    const auto [ok, error] = server_->listen();
    if (!ok) return error;
    started_ = true; // stop() must run even if start() fails half way
    server_->start();
    return {};
}

void WsServer::stop() {
    if (started_) {
        server_->stop();
        started_ = false;
    }
}

bool WsServer::push(Event event) {
    const std::lock_guard lock(mutex_);
    // Open/Close are tiny and must never be lost; only payloads count.
    if (event.kind == Event::Kind::Message && queuedBytes_ + event.text.size() > kMaxQueuedBytes) {
        ++dropped_;
        return false;
    }
    queuedBytes_ += event.text.size();
    inbox_.push_back(std::move(event));
    return true;
}

std::vector<WsServer::Event> WsServer::drain() {
    if (lan_ != nullptr) sweep();
    const std::lock_guard lock(mutex_);
    std::vector<Event> out;
    out.swap(inbox_);
    queuedBytes_ = 0;
    return out;
}

std::size_t WsServer::droppedEvents() const {
    const std::lock_guard lock(mutex_);
    return dropped_;
}

void WsServer::send(const Client& client, const std::string& text, bool essential) {
    const auto ws = client.lock();
    if (!ws) return;
    if (ws->bufferedAmount() > kMaxSendBuffer) {
        if (essential) ws->close(kPolicyViolation, "client not reading");
        return; // telemetry is dropped for a slow client; it catches up with the next frame
    }
    ws->sendText(text);
}

} // namespace hep::cli
